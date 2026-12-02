#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <functional>

// Network places (SMB/Windows shares, SFTP, FTP, WebDAV, NFS).
//
// Fylix does not speak these protocols itself. It asks a helper that is
// already on the system to mount the share and then browses the local folder:
//  1. kio-fuse (KDE): every protocol KIO knows; KIO asks for passwords;
//  2. gio / gvfs (GNOME and most desktops);
//  3. sshfs for sftp:// when neither is installed.
namespace Network {

struct Place {
    QString label;
    QString url;
};

struct Share {
    QString label;
    QString path; // local folder of the mounted share
    QString url;  // remote address when known
};

[[nodiscard]] QList<Place> savedPlaces();
void savePlace(const Place& place);
void removePlace(const QString& url);

// Shares mounted right now (gvfs, sshfs, CIFS/NFS mounts).
[[nodiscard]] QList<Share> mountedShares();

// Turns "server/share", "\\server\share" or "smb://server" into a URL.
[[nodiscard]] QString normalizeUrl(const QString& text);
// Helpers found on this system, for messages ("kio-fuse", "gio", "sshfs").
[[nodiscard]] QStringList availableHelpers();

using Done = std::function<void(const QString& localPath, const QString& error)>;

// Connects in the background and calls done on the GUI thread (in context).
// user/password are optional; passwords are never stored.
void connectTo(
    const QString& url, const QString& user, const QString& password, QObject* context, Done done);
// Unmounts a share mounted through gvfs or sshfs.
void disconnect(const Share& share, QObject* context, Done done);

// Servers announced on the local network (avahi-browse), as label/URL pairs.
// Runs for about two seconds; call it from a worker thread.
[[nodiscard]] QList<Place> discoverServers();

} // namespace Network
