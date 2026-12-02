#include "Devices.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QStorageInfo>
#include <QThreadPool>
#include <QUrl>
#include <unistd.h>

using InterfaceMap = QMap<QString, QVariantMap>;
using ObjectMap = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ObjectMap)

namespace {

const QString udisksService = QStringLiteral("org.freedesktop.UDisks2");
const QString blockInterface = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString filesystemInterface = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString driveInterface = QStringLiteral("org.freedesktop.UDisks2.Drive");
const QString partitionInterface = QStringLiteral("org.freedesktop.UDisks2.Partition");
const QString kdeConnectService = QStringLiteral("org.kde.kdeconnect");

// Network filesystems belong in the sidebar's Remote section, not Devices.
const QSet<QByteArray>& networkTypes() {
    static const QSet<QByteArray> types = {"cifs",
                                           "smb3",
                                           "smbfs",
                                           "nfs",
                                           "nfs4",
                                           "fuse.sshfs",
                                           "fuse.rclone",
                                           "davfs",
                                           "fuse.davfs2",
                                           "9p"};
    return types;
}

QByteArray bytes(const QVariant& value) {
    QByteArray data = value.toByteArray();
    if (data.endsWith('\0')) {
        data.chop(1);
    }
    return data;
}

QList<QByteArray> byteArrays(const QVariant& value) {
    QList<QByteArray> list;
    if (value.canConvert<QDBusArgument>()) {
        value.value<QDBusArgument>() >> list;
    } else {
        list = value.value<QList<QByteArray>>();
    }
    for (QByteArray& entry : list) {
        if (entry.endsWith('\0')) {
            entry.chop(1);
        }
    }
    return list;
}

QString objectPath(const QVariant& value) {
    return value.value<QDBusObjectPath>().path();
}

void fillUsage(Device& device) {
    if (device.mountPath.isEmpty()) {
        return;
    }
    const QStorageInfo storage(device.mountPath);
    if (storage.isValid() && storage.isReady()) {
        device.bytesTotal = storage.bytesTotal();
        device.bytesAvailable = storage.bytesAvailable();
    }
}

QString sizeLabel(qint64 size) {
    return QLocale().formattedDataSize(size, 1);
}

// Plain calls instead of QDBusInterface, which would first ask each object
// to describe itself (a slow extra round trip per call).
QDBusMessage call(const QDBusConnection& bus,
                  const QString& service,
                  const QString& path,
                  const QString& interface,
                  const QString& method,
                  const QVariantList& arguments = {},
                  int timeoutMs = 2000) {
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(arguments);
    return bus.call(message, QDBus::Block, timeoutMs);
}

QVariant firstResult(const QDBusMessage& reply) {
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()
               ? reply.arguments().constFirst()
               : QVariant();
}

QVariant dbusProperty(const QDBusConnection& bus,
                      const QString& service,
                      const QString& path,
                      const QString& interface,
                      const QString& name) {
    const QVariant value = firstResult(call(bus,
                                            service,
                                            path,
                                            QStringLiteral("org.freedesktop.DBus.Properties"),
                                            QStringLiteral("Get"),
                                            {interface, name}));
    return value.canConvert<QDBusVariant>() ? value.value<QDBusVariant>().variant() : value;
}

} // namespace

bool isUserVisibleMount(const QString& mountPath, const QByteArray& fileSystemType) {
    static const QSet<QByteArray> hiddenTypes = {"squashfs",
                                                 "overlay",
                                                 "tmpfs",
                                                 "devtmpfs",
                                                 "ramfs",
                                                 "efivarfs",
                                                 "autofs",
                                                 "fuse.snapfuse",
                                                 "fuse.portal",
                                                 "fuse.gvfsd-fuse",
                                                 "nsfs",
                                                 "tracefs",
                                                 "bpf",
                                                 "fuse.kio-fuse"};
    if (hiddenTypes.contains(fileSystemType) || mountPath.isEmpty() ||
        mountPath == QStringLiteral("/")) {
        return false;
    }
    // System directories that are often separate mounts (btrfs subvolumes on
    // Arch/CachyOS/openSUSE, LVM volumes) but are not "drives" to a user.
    // /home is reachable through Home already.
    if (mountPath == QStringLiteral("/home")) {
        return false;
    }
    static const QStringList hiddenPrefixes = {QStringLiteral("/boot"),
                                               QStringLiteral("/root"),
                                               QStringLiteral("/srv"),
                                               QStringLiteral("/opt"),
                                               QStringLiteral("/usr"),
                                               QStringLiteral("/var"),
                                               QStringLiteral("/tmp"),
                                               QStringLiteral("/nix"),
                                               QStringLiteral("/gnu"),
                                               QStringLiteral("/snap"),
                                               QStringLiteral("/proc"),
                                               QStringLiteral("/sys"),
                                               QStringLiteral("/dev"),
                                               QStringLiteral("/efi"),
                                               QStringLiteral("/recovery")};
    for (const QString& prefix : hiddenPrefixes) {
        if (mountPath == prefix || mountPath.startsWith(prefix + QLatin1Char('/'))) {
            return false;
        }
    }
    // Under /run only removable media mounted by udisks is interesting.
    return !mountPath.startsWith(QStringLiteral("/run/")) ||
           mountPath.startsWith(QStringLiteral("/run/media/"));
}

namespace {

// --- scanning (worker thread) ------------------------------------------------

QList<Device> scanMountTable() {
    QList<Device> devices;
    QSet<QString> known;
    const QStorageInfo root = QStorageInfo::root();
    const QByteArray rootDevice = root.device();

    Device system;
    system.id = QStringLiteral("/");
    system.mountPath = QStringLiteral("/");
    system.label = root.name().isEmpty() ? QStringLiteral("root") : root.name();
    system.detail = QStringLiteral("/ (%1)").arg(QString::fromLocal8Bit(root.fileSystemType()));
    fillUsage(system);
    devices.append(system);

    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        if (!storage.isValid() || !storage.isReady()) {
            continue;
        }
        const QString mountPath = QDir::cleanPath(storage.rootPath());
        if (known.contains(mountPath) || networkTypes().contains(storage.fileSystemType()) ||
            !isUserVisibleMount(mountPath, storage.fileSystemType())) {
            continue;
        }
        // Another subvolume of the system disk is not a separate drive.
        const bool userArea = mountPath.startsWith(QStringLiteral("/media/")) ||
                              mountPath.startsWith(QStringLiteral("/run/media/")) ||
                              mountPath.startsWith(QStringLiteral("/mnt/"));
        if (!userArea && !rootDevice.isEmpty() && storage.device() == rootDevice) {
            continue;
        }
        known.insert(mountPath);
        Device device;
        device.id = mountPath;
        device.mountPath = mountPath;
        device.label = storage.name().isEmpty() ? QFileInfo(mountPath).fileName() : storage.name();
        if (device.label.isEmpty()) {
            device.label = mountPath;
        }
        device.kind = mountPath.startsWith(QStringLiteral("/media/")) ||
                              mountPath.startsWith(QStringLiteral("/run/media/"))
                          ? Device::Kind::Removable
                          : Device::Kind::Drive;
        device.detail = QStringLiteral("%1 (%2)").arg(
            mountPath, QString::fromLocal8Bit(storage.fileSystemType()));
        fillUsage(device);
        devices.append(device);
    }
    return devices;
}

bool scanUDisks(QList<Device>& devices) {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        return false;
    }
    QDBusMessage call =
        QDBusMessage::createMethodCall(udisksService,
                                       QStringLiteral("/org/freedesktop/UDisks2"),
                                       QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                       QStringLiteral("GetManagedObjects"));
    const QDBusReply<ObjectMap> reply = bus.call(call, QDBus::Block, 3000);
    if (!reply.isValid()) {
        return false;
    }
    const ObjectMap objects = reply.value();

    QList<Device> drives;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const InterfaceMap& interfaces = it.value();
        if (!interfaces.contains(blockInterface) || !interfaces.contains(filesystemInterface)) {
            continue;
        }
        const QVariantMap block = interfaces.value(blockInterface);
        const QVariantMap filesystem = interfaces.value(filesystemInterface);
        if (block.value(QStringLiteral("HintIgnore")).toBool() ||
            block.value(QStringLiteral("IdUsage")).toString() != QLatin1String("filesystem")) {
            continue;
        }
        const QByteArray deviceFile = bytes(block.value(QStringLiteral("Device")));
        const QByteArray type = block.value(QStringLiteral("IdType")).toString().toUtf8();

        // The mount point to open: "/" for the system disk, else the first
        // one a user would care about.
        QString mountPath;
        bool mounted = false;
        for (const QByteArray& point :
             byteArrays(filesystem.value(QStringLiteral("MountPoints")))) {
            mounted = true;
            const QString path = QFile::decodeName(point);
            if (path == QLatin1String("/")) {
                mountPath = path;
                break;
            }
            if (mountPath.isEmpty() && isUserVisibleMount(path, type)) {
                mountPath = path;
            }
        }
        if (mounted && mountPath.isEmpty()) {
            continue; // /boot, /boot/efi and other system-only mounts
        }
        if (!mounted && deviceFile.startsWith("/dev/loop")) {
            continue; // unmounted loop images
        }
        if (!mounted && interfaces.contains(partitionInterface)) {
            static const QSet<QString> skippedPartitionTypes = {
                QStringLiteral("c12a7328-f81f-11d2-ba4b-00a0c93ec93b"), // EFI system
                QStringLiteral("0xef"),
                QStringLiteral("21686148-6449-6e6f-744e-656564454649"), // BIOS boot
                QStringLiteral("de94bba4-06d1-4d40-a16a-bfd50179d6ac"), // Windows recovery
            };
            if (skippedPartitionTypes.contains(interfaces.value(partitionInterface)
                                                   .value(QStringLiteral("Type"))
                                                   .toString()
                                                   .toLower())) {
                continue;
            }
        }

        const QString drivePath = objectPath(block.value(QStringLiteral("Drive")));
        const QVariantMap drive =
            objects.value(QDBusObjectPath(drivePath.isEmpty() ? QStringLiteral("/") : drivePath))
                .value(driveInterface);
        const bool removable =
            drive.value(QStringLiteral("Removable")).toBool() ||
            drive.value(QStringLiteral("MediaRemovable")).toBool() ||
            drive.value(QStringLiteral("ConnectionBus")).toString() == QLatin1String("usb");

        Device device;
        device.id = it.key().path();
        device.mountPath = mountPath;
        device.kind = removable ? Device::Kind::Removable : Device::Kind::Drive;
        device.canUnmount = mounted && mountPath != QLatin1String("/");
        device.canEject = removable && (drive.value(QStringLiteral("Ejectable")).toBool() ||
                                        drive.value(QStringLiteral("CanPowerOff")).toBool());
        const qint64 size = block.value(QStringLiteral("Size")).toLongLong();
        device.label = block.value(QStringLiteral("IdLabel")).toString();
        if (device.label.isEmpty()) {
            device.label = block.value(QStringLiteral("HintName")).toString();
        }
        if (device.label.isEmpty()) {
            device.label = mountPath == QLatin1String("/")
                               ? QStringLiteral("root")
                               : QStringLiteral("%1 %2").arg(sizeLabel(size),
                                                             removable ? QStringLiteral("Drive")
                                                                       : QStringLiteral("Volume"));
        }
        const QString model = drive.value(QStringLiteral("Model")).toString().trimmed();
        device.detail =
            QStringLiteral("%1%2 · %3 · %4%5")
                .arg(QString::fromLocal8Bit(deviceFile),
                     model.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(model),
                     QString::fromUtf8(type),
                     sizeLabel(size),
                     mountPath.isEmpty() ? QStringLiteral("\nNot mounted: click to mount")
                                         : QStringLiteral("\nMounted at %1").arg(mountPath));
        fillUsage(device);
        drives.append(device);
    }

    // System disk first, then by name.
    std::sort(drives.begin(), drives.end(), [](const Device& a, const Device& b) {
        if ((a.mountPath == QLatin1String("/")) != (b.mountPath == QLatin1String("/"))) {
            return a.mountPath == QLatin1String("/");
        }
        if (a.kind != b.kind) {
            return a.kind == Device::Kind::Drive;
        }
        return a.label.localeAwareCompare(b.label) < 0;
    });
    devices += drives;
    return true;
}

void scanKdeConnect(QList<Device>& devices) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(kdeConnectService)) {
        return;
    }
    const QStringList ids = firstResult(call(bus,
                                             kdeConnectService,
                                             QStringLiteral("/modules/kdeconnect"),
                                             QStringLiteral("org.kde.kdeconnect.daemon"),
                                             QStringLiteral("devices"),
                                             {true, true}))
                                .toStringList();
    for (const QString& id : ids) {
        const QString path = QStringLiteral("/modules/kdeconnect/devices/") + id;
        const QString deviceInterface = QStringLiteral("org.kde.kdeconnect.device");
        const QVariant hasSftp = firstResult(call(bus,
                                                  kdeConnectService,
                                                  path,
                                                  deviceInterface,
                                                  QStringLiteral("hasPlugin"),
                                                  {QStringLiteral("kdeconnect_sftp")}));
        if (hasSftp.isValid() && !hasSftp.toBool()) {
            continue;
        }
        Device device;
        device.id = QStringLiteral("kdeconnect:") + id;
        device.label =
            dbusProperty(bus, kdeConnectService, path, deviceInterface, QStringLiteral("name"))
                .toString();
        if (device.label.isEmpty()) {
            device.label = QStringLiteral("Phone");
        }
        device.kind = Device::Kind::Phone;
        device.detail = QStringLiteral("Connected with KDE Connect");
        const QString sftpPath = path + QStringLiteral("/sftp");
        const QString sftpInterface = QStringLiteral("org.kde.kdeconnect.device.sftp");
        if (firstResult(
                call(bus, kdeConnectService, sftpPath, sftpInterface, QStringLiteral("isMounted")))
                .toBool()) {
            device.mountPath = firstResult(call(bus,
                                                kdeConnectService,
                                                sftpPath,
                                                sftpInterface,
                                                QStringLiteral("mountPoint")))
                                   .toString();
            device.canUnmount = !device.mountPath.isEmpty();
        }
        devices.append(device);
    }
}

void scanGvfsPhones(QList<Device>& devices) {
    const QString gvfs = QStringLiteral("/run/user/%1/gvfs").arg(::getuid());
    const QDir dir(gvfs);
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!name.startsWith(QLatin1String("mtp:")) &&
            !name.startsWith(QLatin1String("gphoto2:"))) {
            continue;
        }
        Device device;
        device.id = dir.filePath(name);
        device.mountPath = dir.filePath(name);
        device.kind = Device::Kind::Phone;
        QString host = name.section(QStringLiteral("host="), 1).section(QLatin1Char(','), 0, 0);
        device.label = QUrl::fromPercentEncoding(host.toUtf8())
                           .replace(QLatin1Char('_'), QLatin1Char(' '))
                           .trimmed();
        if (device.label.isEmpty()) {
            device.label = QStringLiteral("Phone");
        }
        device.detail = QStringLiteral("Connected over USB (MTP)");
        device.canUnmount = true;
        devices.append(device);
    }
}

} // namespace

// --- DeviceManager -------------------------------------------------------------

DeviceManager& DeviceManager::instance() {
    static auto* manager = new DeviceManager;
    return *manager;
}

DeviceManager::DeviceManager() {
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ObjectMap>();
    m_devices = scanMountTable(); // something to show before the first scan ends
}

QList<Device> DeviceManager::devices() const {
    return m_devices;
}

void DeviceManager::setUseDBus(bool enabled) {
    m_useDBus = enabled;
}

void DeviceManager::refresh() {
    if (m_scanning.exchange(true)) {
        return;
    }
    const bool useDBus = m_useDBus;
    QThreadPool::globalInstance()->start([this, useDBus]() {
        QList<Device> devices;
        if (!useDBus || !scanUDisks(devices)) {
            devices = scanMountTable();
        }
        if (useDBus) {
            scanKdeConnect(devices);
        }
        scanGvfsPhones(devices);
        QMetaObject::invokeMethod(this, [this, devices]() {
            m_scanning = false;
            setDevices(devices);
        });
    });
}

void DeviceManager::setDevices(const QList<Device>& devices) {
    if (devices == m_devices) {
        return;
    }
    m_devices = devices;
    emit devicesChanged();
}

namespace {

void callAsync(const QDBusConnection& bus,
               const QDBusMessage& message,
               QObject* context,
               const std::function<void(const QDBusMessage&)>& handler) {
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(message, 120000), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, handler]() {
        handler(watcher->reply());
        watcher->deleteLater();
    });
}

QDBusMessage udisksCall(const QString& path, const QString& interface, const QString& method) {
    QDBusMessage message = QDBusMessage::createMethodCall(udisksService, path, interface, method);
    message << QVariantMap();
    // Lets polkit ask for a password where the system requires one.
    message.setInteractiveAuthorizationAllowed(true);
    return message;
}

QString errorOf(const QDBusMessage& reply) {
    return reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QString();
}

} // namespace

void DeviceManager::mount(const Device& device, QObject* context, Done done) {
    if (!device.mountPath.isEmpty() && device.kind != Device::Kind::Phone) {
        done(device.mountPath, {});
        return;
    }
    if (device.id.startsWith(QLatin1String("kdeconnect:"))) {
        const QString path =
            QStringLiteral("/modules/kdeconnect/devices/%1/sftp").arg(device.id.mid(11));
        const QDBusConnection bus = QDBusConnection::sessionBus();
        const QString interface = QStringLiteral("org.kde.kdeconnect.device.sftp");
        callAsync(
            bus,
            QDBusMessage::createMethodCall(
                kdeConnectService, path, interface, QStringLiteral("mountAndWait")),
            context,
            [this, bus, path, interface, context, done](const QDBusMessage& reply) {
                if (reply.type() == QDBusMessage::ErrorMessage ||
                    (!reply.arguments().isEmpty() && !reply.arguments().constFirst().toBool())) {
                    const QString error = firstResult(call(bus,
                                                           kdeConnectService,
                                                           path,
                                                           interface,
                                                           QStringLiteral("getMountError")))
                                              .toString();
                    done({},
                         !error.isEmpty()
                             ? error
                             : QStringLiteral(
                                   "The phone did not allow browsing its files. Unlock it and "
                                   "check that \"Filesystem expose\" is enabled in KDE Connect."));
                    return;
                }
                // Prefer the phone's storage folder over the mount root.
                QVariantMap folders;
                const QVariant listed = firstResult(call(
                    bus, kdeConnectService, path, interface, QStringLiteral("getDirectories")));
                if (listed.canConvert<QDBusArgument>()) {
                    listed.value<QDBusArgument>() >> folders;
                } else {
                    folders = listed.toMap();
                }
                QString target =
                    firstResult(
                        call(bus, kdeConnectService, path, interface, QStringLiteral("mountPoint")))
                        .toString();
                if (!folders.isEmpty()) {
                    target = folders.firstKey();
                }
                refresh();
                done(target,
                     target.isEmpty() ? QStringLiteral("KDE Connect gave no folder.") : QString());
            });
        return;
    }
    if (!device.id.startsWith(QLatin1String("/org/freedesktop/UDisks2/"))) {
        done(device.mountPath,
             device.mountPath.isEmpty() ? QStringLiteral("This device cannot be mounted.")
                                        : QString());
        return;
    }
    callAsync(QDBusConnection::systemBus(),
              udisksCall(device.id, filesystemInterface, QStringLiteral("Mount")),
              context,
              [this, done](const QDBusMessage& reply) {
                  refresh();
                  const QString error = errorOf(reply);
                  done(error.isEmpty() && !reply.arguments().isEmpty()
                           ? reply.arguments().constFirst().toString()
                           : QString(),
                       error);
              });
}

void DeviceManager::unmount(const Device& device, QObject* context, Done done) {
    if (device.id.startsWith(QLatin1String("kdeconnect:"))) {
        const QString path =
            QStringLiteral("/modules/kdeconnect/devices/%1/sftp").arg(device.id.mid(11));
        callAsync(QDBusConnection::sessionBus(),
                  QDBusMessage::createMethodCall(kdeConnectService,
                                                 path,
                                                 QStringLiteral("org.kde.kdeconnect.device.sftp"),
                                                 QStringLiteral("unmount")),
                  context,
                  [this, done](const QDBusMessage& reply) {
                      refresh();
                      done({}, errorOf(reply));
                  });
        return;
    }
    if (!device.id.startsWith(QLatin1String("/org/freedesktop/UDisks2/"))) {
        done({}, QStringLiteral("Fylix can only unmount drives managed by UDisks2."));
        return;
    }
    callAsync(QDBusConnection::systemBus(),
              udisksCall(device.id, filesystemInterface, QStringLiteral("Unmount")),
              context,
              [this, done](const QDBusMessage& reply) {
                  refresh();
                  done({}, errorOf(reply));
              });
}

void DeviceManager::eject(const Device& device, QObject* context, Done done) {
    const auto ejectDrive = [this, device, context, done]() {
        // Find the drive behind the partition, then eject / power it off.
        const QDBusConnection bus = QDBusConnection::systemBus();
        const QString drive =
            dbusProperty(bus, udisksService, device.id, blockInterface, QStringLiteral("Drive"))
                .value<QDBusObjectPath>()
                .path();
        if (drive.isEmpty() || drive == QLatin1String("/")) {
            done({}, QStringLiteral("No drive to eject."));
            return;
        }
        const bool canPowerOff =
            dbusProperty(bus, udisksService, drive, driveInterface, QStringLiteral("CanPowerOff"))
                .toBool();
        callAsync(QDBusConnection::systemBus(),
                  udisksCall(drive,
                             driveInterface,
                             canPowerOff ? QStringLiteral("PowerOff") : QStringLiteral("Eject")),
                  context,
                  [this, done](const QDBusMessage& reply) {
                      refresh();
                      done({}, errorOf(reply));
                  });
    };
    if (!device.mountPath.isEmpty()) {
        unmount(device, context, [ejectDrive, done](const QString&, const QString& error) {
            if (!error.isEmpty()) {
                done({}, error);
                return;
            }
            ejectDrive();
        });
    } else {
        ejectDrive();
    }
}
