#pragma once

#include <QDBusArgument>
#include <QDBusContext>
#include <QDBusObjectPath>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class QDBusConnection;
class QDBusMessage;

// Fylix as the desktop's file dialog and "Show in Folder" handler.
//
// Browsers and other apps ask xdg-desktop-portal for a file dialog
// (org.freedesktop.portal.FileChooser). The portal forwards the request to a
// backend chosen in ~/.config/xdg-desktop-portal/<desktop>-portals.conf;
// Fylix provides that backend (org.freedesktop.impl.portal.FileChooser).
// "Show in Folder" goes to org.freedesktop.FileManager1.
namespace Portal {

inline constexpr char ServiceName[] = "org.freedesktop.impl.portal.desktop.fylix";
inline constexpr char ObjectPath[] = "/org/freedesktop/portal/desktop";
inline constexpr char FileManagerService[] = "org.freedesktop.FileManager1";
inline constexpr char FileManagerPath[] = "/org/freedesktop/FileManager1";

// (us): 0 = glob such as "*.jpg", 1 = MIME type such as "image/jpeg".
struct FilterPattern {
    uint type = 0;
    QString pattern;
};
// (sa(us)): "JPEG image", [(0, "*.jpg"), (1, "image/jpeg")]
struct Filter {
    QString name;
    QList<FilterPattern> patterns;
};
// (ss): an option of a choice.
struct ChoiceOption {
    QString id;
    QString label;
};
// (ssa(ss)s): a combo box, or a check box when options is empty
// (its value is then "true" or "false").
struct Choice {
    QString id;
    QString label;
    QList<ChoiceOption> options;
    QString value;
};

// Registers the D-Bus types above. Safe to call more than once.
void registerTypes();

// Glob patterns ("*.jpg") for a filter; MIME types become their globs.
[[nodiscard]] QStringList globsFor(const Filter& filter);

// The FileChooser backend. Each request shows a FileChooserDialog and is
// answered when the dialog closes; the event loop keeps running meanwhile.
class FileChooser final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    Q_PROPERTY(uint version READ version CONSTANT)

  public:
    explicit FileChooser(QObject* parent = nullptr);

    [[nodiscard]] uint version() const noexcept {
        return 4;
    }
    // Dialogs or requests still open.
    [[nodiscard]] int pendingCount() const noexcept;

  public slots:
    uint OpenFile(const QDBusObjectPath& handle,
                  const QString& app_id,
                  const QString& parent_window,
                  const QString& title,
                  const QVariantMap& options,
                  QVariantMap& results);
    uint SaveFile(const QDBusObjectPath& handle,
                  const QString& app_id,
                  const QString& parent_window,
                  const QString& title,
                  const QVariantMap& options,
                  QVariantMap& results);
    uint SaveFiles(const QDBusObjectPath& handle,
                   const QString& app_id,
                   const QString& parent_window,
                   const QString& title,
                   const QVariantMap& options,
                   QVariantMap& results);

  private:
    enum class Mode { Open, Save, SaveFiles };
    void start(Mode mode,
               const QDBusObjectPath& handle,
               const QString& parentWindow,
               const QString& title,
               const QVariantMap& options);
    int m_pending = 0;
};

// org.freedesktop.FileManager1: "Show in Folder" and friends.
class FileManager1 final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")

  public:
    using QObject::QObject;

  public slots:
    void ShowFolders(const QStringList& URIs, const QString& StartupId);
    void ShowItems(const QStringList& URIs, const QString& StartupId);
    void ShowItemProperties(const QStringList& URIs, const QString& StartupId);
};

// Registers the services on connection (the session bus by default).
// fileManager1 also claims org.freedesktop.FileManager1 when it is free.
// Returns the FileChooser so callers can tell when requests are pending.
FileChooser* registerServices(const QDBusConnection& connection, bool fileManager1);

// --- turning the integration on and off for the current user ---

// ~/.config/xdg-desktop-portal/<desktop>-portals.conf
[[nodiscard]] QString portalsConfigPath();
// ~/.local/share/dbus-1/services/org.freedesktop.FileManager1.service
[[nodiscard]] QString fileManagerServicePath();
[[nodiscard]] bool isIntegrationEnabled();
// Writes or removes both files above, then asks the portal and D-Bus to
// reload. Returns false with a message when something could not be written.
bool setIntegrationEnabled(bool enabled, QString* error = nullptr);
// Text of a portals.conf with Fylix chosen (or removed) as the file chooser.
[[nodiscard]] QString editedPortalsConfig(const QString& current, bool enabled);

} // namespace Portal

Q_DECLARE_METATYPE(Portal::FilterPattern)
Q_DECLARE_METATYPE(Portal::Filter)
Q_DECLARE_METATYPE(Portal::ChoiceOption)
Q_DECLARE_METATYPE(Portal::Choice)

QDBusArgument& operator<<(QDBusArgument& argument, const Portal::FilterPattern& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::FilterPattern& value);
QDBusArgument& operator<<(QDBusArgument& argument, const Portal::Filter& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::Filter& value);
QDBusArgument& operator<<(QDBusArgument& argument, const Portal::ChoiceOption& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::ChoiceOption& value);
QDBusArgument& operator<<(QDBusArgument& argument, const Portal::Choice& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::Choice& value);
