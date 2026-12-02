#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <atomic>
#include <functional>

// Drives, partitions and phones for the sidebar's Devices section.
//
// Sources, all optional and read over D-Bus (part of Qt, no extra libraries):
//  - UDisks2: every partition, mounted or not, with mount/unmount/eject
//    (polkit asks for a password when the system requires one);
//  - KDE Connect: paired phones, browsed through its SFTP mount;
//  - gvfs: phones and cameras already mounted over MTP/PTP.
// Without UDisks2 (containers, minimal systems) mounted drives are read
// from the mount table instead.
struct Device {
    enum class Kind { Drive, Removable, Phone };

    QString id; // UDisks2 object path, "kdeconnect:<id>" or a mount path
    QString label;
    QString mountPath; // empty while not mounted
    QString detail;    // tooltip text
    Kind kind = Kind::Drive;
    bool canUnmount = false;
    bool canEject = false;
    qint64 bytesTotal = 0;
    qint64 bytesAvailable = 0;

    bool operator==(const Device& other) const {
        return id == other.id && label == other.label && mountPath == other.mountPath &&
               kind == other.kind && canUnmount == other.canUnmount && canEject == other.canEject &&
               bytesTotal / 10000000 == other.bytesTotal / 10000000 &&
               bytesAvailable / 10000000 == other.bytesAvailable / 10000000;
    }
};

// False for system mounts (/boot, btrfs subvolumes, snaps, /run, ...).
[[nodiscard]] bool isUserVisibleMount(const QString& mountPath, const QByteArray& fileSystemType);

class DeviceManager final : public QObject {
    Q_OBJECT

  public:
    using Done = std::function<void(const QString& mountPath, const QString& error)>;

    static DeviceManager& instance();

    [[nodiscard]] QList<Device> devices() const;
    // Rescans in the background; devicesChanged() follows when something changed.
    void refresh();
    // For tests and systems without D-Bus: only use the mount table.
    void setUseDBus(bool enabled);

    // Mounts (or, for phones, connects) and reports the folder to open.
    void mount(const Device& device, QObject* context, Done done);
    void unmount(const Device& device, QObject* context, Done done);
    // Unmounts and then ejects or powers off the drive so it can be removed.
    void eject(const Device& device, QObject* context, Done done);

  signals:
    void devicesChanged();

  private:
    DeviceManager();
    void setDevices(const QList<Device>& devices);

    QList<Device> m_devices;
    std::atomic_bool m_scanning{false};
    bool m_useDBus = true;
};
