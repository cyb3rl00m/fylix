#include "Network.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThreadPool>
#include <QUrl>
#include <unistd.h>

namespace Network {
namespace {

const QString kioFuseService = QStringLiteral("org.kde.KIOFuse");

bool kioFuseAvailable() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return false;
    }
    QDBusConnectionInterface* interface = bus.interface();
    return interface->isServiceRegistered(kioFuseService) ||
           interface->activatableServiceNames().value().contains(kioFuseService);
}

QString gvfsRoot() {
    return QStringLiteral("/run/user/%1/gvfs").arg(::getuid());
}

QString withUser(const QString& url, const QString& user, const QString& password = {}) {
    QUrl parsed(url);
    if (!user.isEmpty()) {
        parsed.setUserName(user);
    }
    if (!password.isEmpty()) {
        parsed.setPassword(password);
    }
    return parsed.toString();
}

// Runs a program, answering its password prompts; returns stdout+stderr.
bool runInteractive(const QString& program,
                    const QStringList& arguments,
                    const QString& user,
                    const QString& password,
                    QString& output,
                    int timeoutMs = 60000,
                    const QByteArray& initialInput = {}) {
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);
    process.start(program, arguments);
    if (!process.waitForStarted(5000)) {
        output = QStringLiteral("%1 could not be started.").arg(QFileInfo(program).fileName());
        return false;
    }
    if (!initialInput.isEmpty()) {
        process.write(initialInput);
    }
    int answered = 0;
    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning && timer.elapsed() < timeoutMs) {
        process.waitForReadyRead(200);
        const QString chunk = QString::fromUtf8(process.readAll());
        output += chunk;
        const QString tail = output.right(80).trimmed().toLower();
        if (chunk.isEmpty()) {
            continue;
        }
        if (answered > 6) {
            break; // asked again and again: wrong credentials
        }
        if (tail.endsWith(QLatin1String("password:"))) {
            process.write(password.toUtf8() + '\n');
            ++answered;
        } else if (tail.contains(QLatin1String("user [")) && tail.endsWith(QLatin1Char(':'))) {
            process.write(user.toUtf8() + '\n');
            ++answered;
        } else if (tail.contains(QLatin1String("domain [")) && tail.endsWith(QLatin1Char(':'))) {
            process.write("\n");
            ++answered;
        }
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(2000);
        if (output.trimmed().isEmpty()) {
            output = QStringLiteral("The server did not answer.");
        }
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

QString firstLine(const QString& text) {
    for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty() && !trimmed.endsWith(QLatin1Char(':'))) {
            return trimmed;
        }
    }
    return text.trimmed();
}

// --- helpers, each returns the local path or sets error ---

QString mountWithKioFuse(const QString& url, QString& error) {
    QDBusMessage call = QDBusMessage::createMethodCall(kioFuseService,
                                                       QStringLiteral("/org/kde/KIOFuse"),
                                                       QStringLiteral("org.kde.KIOFuse.VFS"),
                                                       QStringLiteral("mountUrl"));
    call << url;
    call.setInteractiveAuthorizationAllowed(true);
    // KIO may show its password dialog; give the user time to type.
    const QDBusReply<QString> reply =
        QDBusConnection::sessionBus().call(call, QDBus::Block, 180000);
    if (!reply.isValid()) {
        error = reply.error().message();
        return {};
    }
    return reply.value();
}

QString
mountWithGio(const QString& url, const QString& user, const QString& password, QString& error) {
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    QString output;
    if (!runInteractive(gio, {QStringLiteral("mount"), url}, user, password, output) &&
        !output.contains(QLatin1String("already mounted"), Qt::CaseInsensitive)) {
        error = firstLine(output);
        return {};
    }
    QProcess info;
    info.start(gio, {QStringLiteral("info"), url});
    info.waitForFinished(15000);
    for (const QString& line :
         QString::fromUtf8(info.readAllStandardOutput()).split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("local path:"))) {
            return line.mid(11).trimmed();
        }
    }
    error = QStringLiteral(
        "The share was mounted, but gvfs gave no local folder. Is gvfs-fuse running?");
    return {};
}

QString
mountWithSshfs(const QString& url, const QString& user, const QString& password, QString& error) {
    const QUrl parsed(url);
    const QString login = user.isEmpty() ? parsed.userName() : user;
    const QString host = parsed.host();
    const QString target = QStringLiteral("%1%2:%3").arg(
        login.isEmpty() ? QString() : login + QLatin1Char('@'),
        host,
        parsed.path().isEmpty() ? QStringLiteral("/") : parsed.path());
    const QString mountPoint =
        QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) +
        QStringLiteral("/fylix/sftp/") + (login.isEmpty() ? host : login + QLatin1Char('@') + host);
    QDir().mkpath(mountPoint);
    QStringList arguments = {target, mountPoint, QStringLiteral("-o"), QStringLiteral("reconnect")};
    if (parsed.port() > 0) {
        arguments << QStringLiteral("-p") << QString::number(parsed.port());
    }
    if (password.isEmpty()) {
        // Keys or an agent only: never hang on a terminal prompt.
        arguments << QStringLiteral("-o") << QStringLiteral("BatchMode=yes");
    } else {
        // ssh reads passwords from the terminal; sshfs can take it on stdin.
        arguments << QStringLiteral("-o") << QStringLiteral("password_stdin");
    }
    QString output;
    if (!runInteractive(QStandardPaths::findExecutable(QStringLiteral("sshfs")),
                        arguments,
                        login,
                        {},
                        output,
                        60000,
                        password.isEmpty() ? QByteArray() : password.toUtf8() + '\n')) {
        error = firstLine(output);
        return {};
    }
    return mountPoint;
}

} // namespace

QList<Place> savedPlaces() {
    QList<Place> places;
    const QStringList entries = QSettings().value(QStringLiteral("network/places")).toStringList();
    for (const QString& entry : entries) {
        const qsizetype tab = entry.indexOf(QLatin1Char('\t'));
        if (tab > 0) {
            places.append({entry.left(tab), entry.mid(tab + 1)});
        }
    }
    return places;
}

void savePlace(const Place& place) {
    QStringList entries;
    for (const Place& existing : savedPlaces()) {
        if (existing.url != place.url) {
            entries.append(existing.label + QLatin1Char('\t') + existing.url);
        }
    }
    entries.append(place.label + QLatin1Char('\t') + place.url);
    QSettings().setValue(QStringLiteral("network/places"), entries);
}

void removePlace(const QString& url) {
    QStringList entries;
    for (const Place& existing : savedPlaces()) {
        if (existing.url != url) {
            entries.append(existing.label + QLatin1Char('\t') + existing.url);
        }
    }
    QSettings().setValue(QStringLiteral("network/places"), entries);
}

QList<Share> mountedShares() {
    QList<Share> shares;
    // gvfs: "smb-share:server=nas,share=media", "sftp:host=pi,user=me", ...
    const QDir gvfs(gvfsRoot());
    for (const QString& name : gvfs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name.startsWith(QLatin1String("mtp:")) || name.startsWith(QLatin1String("gphoto2:"))) {
            continue; // phones are devices
        }
        const QString scheme = name.section(QLatin1Char(':'), 0, 0);
        QString server;
        QString shareName;
        for (const QString& part : name.section(QLatin1Char(':'), 1).split(QLatin1Char(','))) {
            const QString key = part.section(QLatin1Char('='), 0, 0);
            const QString value =
                QUrl::fromPercentEncoding(part.section(QLatin1Char('='), 1).toUtf8());
            if (key == QLatin1String("server") || key == QLatin1String("host")) {
                server = value;
            } else if (key == QLatin1String("share")) {
                shareName = value;
            }
        }
        const QString urlScheme =
            scheme == QLatin1String("smb-share") ? QStringLiteral("smb") : scheme;
        shares.append(
            {shareName.isEmpty() ? server : QStringLiteral("%1 on %2").arg(shareName, server),
             gvfs.filePath(name),
             QStringLiteral("%1://%2/%3").arg(urlScheme, server, shareName)});
    }
    static const QSet<QByteArray> networkTypes = {"cifs",
                                                  "smb3",
                                                  "smbfs",
                                                  "nfs",
                                                  "nfs4",
                                                  "fuse.sshfs",
                                                  "fuse.rclone",
                                                  "davfs",
                                                  "fuse.davfs2"};
    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        if (networkTypes.contains(storage.fileSystemType())) {
            const QString device = QString::fromLocal8Bit(storage.device());
            shares.append({QFileInfo(storage.rootPath()).fileName().isEmpty()
                               ? device
                               : QFileInfo(storage.rootPath()).fileName(),
                           storage.rootPath(),
                           device});
        }
    }
    return shares;
}

QString normalizeUrl(const QString& text) {
    QString value = text.trimmed();
    if (value.startsWith(QLatin1String("\\\\"))) {
        value =
            QStringLiteral("smb://") + value.mid(2).replace(QLatin1Char('\\'), QLatin1Char('/'));
    } else if (value.startsWith(QLatin1String("//"))) {
        value = QStringLiteral("smb:") + value;
    } else if (!value.contains(QLatin1String("://")) && !value.isEmpty()) {
        value = QStringLiteral("smb://") + value;
    }
    QUrl url(value);
    if (url.scheme() == QLatin1String("webdav")) {
        url.setScheme(QStringLiteral("dav"));
    } else if (url.scheme() == QLatin1String("webdavs")) {
        url.setScheme(QStringLiteral("davs"));
    } else if (url.scheme() == QLatin1String("ssh")) {
        url.setScheme(QStringLiteral("sftp"));
    }
    return url.isValid() && !url.host().isEmpty() ? url.toString() : QString();
}

QStringList availableHelpers() {
    QStringList helpers;
    if (kioFuseAvailable()) {
        helpers.append(QStringLiteral("kio-fuse"));
    }
    for (const char* tool : {"gio", "sshfs"}) {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(tool)).isEmpty()) {
            helpers.append(QString::fromLatin1(tool));
        }
    }
    return helpers;
}

void connectTo(
    const QString& url, const QString& user, const QString& password, QObject* context, Done done) {
    QPointer<QObject> guard(context);
    QThreadPool::globalInstance()->start([url, user, password, guard, done]() {
        QString path;
        QString error;
        const QString scheme = QUrl(url).scheme();
        QStringList tried;
        if (kioFuseAvailable()) {
            tried.append(QStringLiteral("kio-fuse"));
            path = mountWithKioFuse(withUser(url, user, password), error);
        }
        if (path.isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("gio")).isEmpty()) {
            tried.append(QStringLiteral("gio"));
            path = mountWithGio(withUser(url, user), user, password, error);
        }
        if (path.isEmpty() && scheme == QLatin1String("sftp") &&
            !QStandardPaths::findExecutable(QStringLiteral("sshfs")).isEmpty()) {
            tried.append(QStringLiteral("sshfs"));
            path = mountWithSshfs(url, user, password, error);
        }
        if (tried.isEmpty()) {
            error = QStringLiteral(
                "No network helper is installed. Install kio-fuse (KDE), gvfs with gvfs-smb "
                "(GNOME), or sshfs for SFTP.");
        }
        if (!path.isEmpty()) {
            error.clear();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, done, path, error]() {
            if (guard != nullptr) {
                done(path, error);
            }
        });
    });
}

void disconnect(const Share& share, QObject* context, Done done) {
    QPointer<QObject> guard(context);
    QThreadPool::globalInstance()->start([share, guard, done]() {
        QString output;
        bool ok = false;
        if (share.path.startsWith(gvfsRoot())) {
            ok = runInteractive(QStandardPaths::findExecutable(QStringLiteral("gio")),
                                {QStringLiteral("mount"), QStringLiteral("-u"), share.url},
                                {},
                                {},
                                output,
                                20000);
        } else {
            for (const char* tool : {"fusermount3", "fusermount"}) {
                const QString program = QStandardPaths::findExecutable(QString::fromLatin1(tool));
                if (!program.isEmpty()) {
                    ok = runInteractive(
                        program, {QStringLiteral("-u"), share.path}, {}, {}, output, 20000);
                    break;
                }
            }
            if (!ok && output.isEmpty()) {
                output = QStringLiteral("This share was mounted by the system; unmount it there.");
            }
        }
        const QString error = ok ? QString() : firstLine(output);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, done, error]() {
            if (guard != nullptr) {
                done({}, error);
            }
        });
    });
}

QList<Place> discoverServers() {
    QList<Place> places;
    const QString avahi = QStandardPaths::findExecutable(QStringLiteral("avahi-browse"));
    if (avahi.isEmpty()) {
        return places;
    }
    QProcess process;
    process.start(avahi, {QStringLiteral("-atpr")});
    process.waitForFinished(4000);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
    }
    QSet<QString> seen;
    for (const QString& line :
         QString::fromUtf8(process.readAllStandardOutput()).split(QLatin1Char('\n'))) {
        // =;iface;proto;name;type;domain;hostname;address;port;txt
        const QStringList fields = line.split(QLatin1Char(';'));
        if (fields.size() < 9 || fields.at(0) != QLatin1String("=")) {
            continue;
        }
        const QString type = fields.at(4);
        const QString host = fields.at(6);
        const QString port = fields.at(8);
        QString url;
        if (type == QLatin1String("_smb._tcp")) {
            url = QStringLiteral("smb://%1/").arg(host);
        } else if (type == QLatin1String("_sftp-ssh._tcp") || type == QLatin1String("_ssh._tcp")) {
            url = QStringLiteral("sftp://%1/").arg(host);
        } else if (type == QLatin1String("_webdav._tcp")) {
            url = QStringLiteral("dav://%1:%2/").arg(host, port);
        } else if (type == QLatin1String("_ftp._tcp")) {
            url = QStringLiteral("ftp://%1/").arg(host);
        } else if (type == QLatin1String("_nfs._tcp")) {
            url = QStringLiteral("nfs://%1/").arg(host);
        }
        if (!url.isEmpty() && !seen.contains(url)) {
            seen.insert(url);
            // avahi escapes spaces as \032 in names.
            QString name = fields.at(3);
            name.replace(QStringLiteral("\\032"), QStringLiteral(" "));
            places.append({QStringLiteral("%1 (%2)").arg(name, QUrl(url).scheme().toUpper()), url});
        }
    }
    return places;
}

} // namespace Network
