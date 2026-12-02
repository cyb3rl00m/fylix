#include "Portal.h"

#include "mainwindow/MainWindow.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/FileChooserDialog.h"
#include "ui/PropertiesDialog.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QWindow>

// --- D-Bus marshalling ---------------------------------------------------------

QDBusArgument& operator<<(QDBusArgument& argument, const Portal::FilterPattern& value) {
    argument.beginStructure();
    argument << value.type << value.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::FilterPattern& value) {
    argument.beginStructure();
    argument >> value.type >> value.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const Portal::Filter& value) {
    argument.beginStructure();
    argument << value.name << value.patterns;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::Filter& value) {
    argument.beginStructure();
    argument >> value.name >> value.patterns;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const Portal::ChoiceOption& value) {
    argument.beginStructure();
    argument << value.id << value.label;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::ChoiceOption& value) {
    argument.beginStructure();
    argument >> value.id >> value.label;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const Portal::Choice& value) {
    argument.beginStructure();
    argument << value.id << value.label << value.options << value.value;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, Portal::Choice& value) {
    argument.beginStructure();
    argument >> value.id >> value.label >> value.options >> value.value;
    argument.endStructure();
    return argument;
}

namespace Portal {

namespace {

// org.freedesktop.impl.portal.Request at the request's handle: the portal
// calls Close when the app gives up waiting.
class Request final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")

  public:
    explicit Request(QDialog* dialog) : QObject(dialog), m_dialog(dialog) {}

  public slots:
    void Close() {
        m_dialog->reject();
    }

  private:
    QDialog* m_dialog;
};

QString bytesToPath(const QVariant& value) {
    QByteArray bytes = value.toByteArray();
    while (bytes.endsWith('\0')) {
        bytes.chop(1);
    }
    return QFile::decodeName(bytes);
}

QString localPath(const QString& uri) {
    const QUrl url(uri);
    return url.isLocalFile() ? QDir::cleanPath(url.toLocalFile()) : QString();
}

// Lets KWin (or another compositor) raise windows the user asked for from
// another app.
void useActivationToken(const QString& startupId) {
    if (startupId.isEmpty()) {
        return;
    }
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        qputenv("XDG_ACTIVATION_TOKEN", startupId.toUtf8());
    } else {
        qputenv("DESKTOP_STARTUP_ID", startupId.toUtf8());
    }
}

QString desktopName() {
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP")
        .split(QLatin1Char(':'), Qt::SkipEmptyParts)
        .value(0)
        .toLower();
}

const QRegularExpression& chooserKey() {
    static const QRegularExpression key(
        QStringLiteral("^\\s*org\\.freedesktop\\.impl\\.portal\\.FileChooser\\s*="));
    return key;
}

bool writeText(const QString& path, const QString& text, QString* error) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.toUtf8()) < 0 || !file.commit()) {
        if (error != nullptr) {
            *error = QStringLiteral("Could not write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

} // namespace

void registerTypes() {
    static const bool done = []() {
        qDBusRegisterMetaType<FilterPattern>();
        qDBusRegisterMetaType<QList<FilterPattern>>();
        qDBusRegisterMetaType<Filter>();
        qDBusRegisterMetaType<QList<Filter>>();
        qDBusRegisterMetaType<ChoiceOption>();
        qDBusRegisterMetaType<QList<ChoiceOption>>();
        qDBusRegisterMetaType<Choice>();
        qDBusRegisterMetaType<QList<Choice>>();
        qDBusRegisterMetaType<QList<QByteArray>>();
        return true;
    }();
    Q_UNUSED(done)
}

QStringList globsFor(const Filter& filter) {
    QStringList globs;
    const QMimeDatabase database;
    for (const FilterPattern& pattern : filter.patterns) {
        if (pattern.type == 0) {
            globs.append(pattern.pattern);
            continue;
        }
        if (pattern.pattern.contains(QLatin1Char('*'))) { // "image/*"
            const QRegularExpression wildcard(
                QRegularExpression::wildcardToRegularExpression(pattern.pattern));
            for (const QMimeType& type : database.allMimeTypes()) {
                if (wildcard.match(type.name()).hasMatch()) {
                    globs.append(type.globPatterns());
                }
            }
            continue;
        }
        const QMimeType type = database.mimeTypeForName(pattern.pattern);
        if (type.isValid()) {
            globs.append(type.globPatterns());
        }
    }
    globs.removeDuplicates();
    return globs;
}

// --- FileChooser -----------------------------------------------------------------

FileChooser::FileChooser(QObject* parent) : QObject(parent) {}

int FileChooser::pendingCount() const noexcept {
    return m_pending;
}

uint FileChooser::OpenFile(const QDBusObjectPath& handle,
                           const QString& app_id,
                           const QString& parent_window,
                           const QString& title,
                           const QVariantMap& options,
                           QVariantMap& results) {
    Q_UNUSED(app_id)
    Q_UNUSED(results)
    start(Mode::Open, handle, parent_window, title, options);
    return 2; // not sent: the reply is delayed
}

uint FileChooser::SaveFile(const QDBusObjectPath& handle,
                           const QString& app_id,
                           const QString& parent_window,
                           const QString& title,
                           const QVariantMap& options,
                           QVariantMap& results) {
    Q_UNUSED(app_id)
    Q_UNUSED(results)
    start(Mode::Save, handle, parent_window, title, options);
    return 2;
}

uint FileChooser::SaveFiles(const QDBusObjectPath& handle,
                            const QString& app_id,
                            const QString& parent_window,
                            const QString& title,
                            const QVariantMap& options,
                            QVariantMap& results) {
    Q_UNUSED(app_id)
    Q_UNUSED(results)
    start(Mode::SaveFiles, handle, parent_window, title, options);
    return 2;
}

void FileChooser::start(Mode mode,
                        const QDBusObjectPath& handle,
                        const QString& parentWindow,
                        const QString& title,
                        const QVariantMap& options) {
    setDelayedReply(true);
    const QDBusMessage request = message();
    QDBusConnection bus = connection();

    const auto dialogMode = mode == Mode::Open   ? FileChooserDialog::Mode::Open
                            : mode == Mode::Save ? FileChooserDialog::Mode::Save
                                                 : FileChooserDialog::Mode::SaveFiles;
    auto* dialog = new FileChooserDialog(dialogMode);
    dialog->setWindowTitle(!title.isEmpty()     ? title
                           : mode == Mode::Open ? QStringLiteral("Open File")
                                                : QStringLiteral("Save File"));
    dialog->setAcceptLabel(options.value(QStringLiteral("accept_label")).toString());
    dialog->setMultiple(options.value(QStringLiteral("multiple")).toBool());
    dialog->setDirectoryMode(options.value(QStringLiteral("directory")).toBool());

    QList<Filter> filters = qdbus_cast<QList<Filter>>(options.value(QStringLiteral("filters")));
    int currentFilter = 0;
    if (options.contains(QStringLiteral("current_filter"))) {
        const Filter current = qdbus_cast<Filter>(options.value(QStringLiteral("current_filter")));
        currentFilter = -1;
        for (qsizetype i = 0; i < filters.size(); ++i) {
            if (filters.at(i).name == current.name) {
                currentFilter = int(i);
            }
        }
        if (currentFilter < 0) {
            filters.prepend(current);
            currentFilter = 0;
        }
    }
    dialog->setFilters(filters, currentFilter);
    dialog->setChoices(qdbus_cast<QList<Choice>>(options.value(QStringLiteral("choices"))));

    if (options.contains(QStringLiteral("current_folder"))) {
        dialog->setCurrentFolder(bytesToPath(options.value(QStringLiteral("current_folder"))));
    }
    if (options.contains(QStringLiteral("current_file"))) {
        const QFileInfo file(bytesToPath(options.value(QStringLiteral("current_file"))));
        dialog->setCurrentFolder(file.absolutePath());
        dialog->setCurrentName(file.fileName());
    }
    if (options.contains(QStringLiteral("current_name"))) {
        dialog->setCurrentName(options.value(QStringLiteral("current_name")).toString());
    }
    if (mode == Mode::SaveFiles) {
        QStringList names;
        for (const QByteArray& bytes :
             qdbus_cast<QList<QByteArray>>(options.value(QStringLiteral("files")))) {
            names.append(bytesToPath(bytes));
        }
        dialog->setFileNames(names);
    }

    const QString handlePath = handle.path();
    bus.registerObject(handlePath, new Request(dialog), QDBusConnection::ExportAllSlots);

    ++m_pending;
    connect(dialog,
            &QDialog::finished,
            this,
            [this, dialog, request, bus, handlePath, filters](int result) mutable {
                uint response = 1; // cancelled
                QVariantMap results;
                if (result == QDialog::Accepted) {
                    response = 0;
                    QStringList uris;
                    for (const QString& path : dialog->selectedFiles()) {
                        uris.append(QString::fromUtf8(QUrl::fromLocalFile(path).toEncoded()));
                    }
                    results.insert(QStringLiteral("uris"), uris);
                    if (const int filter = dialog->currentFilter();
                        filter >= 0 && filter < filters.size()) {
                        results.insert(QStringLiteral("current_filter"),
                                       QVariant::fromValue(filters.at(filter)));
                    }
                    const QList<ChoiceOption> choices = dialog->choiceValues();
                    if (!choices.isEmpty()) {
                        results.insert(QStringLiteral("choices"), QVariant::fromValue(choices));
                    }
                }
                bus.unregisterObject(handlePath);
                bus.send(request.createReply({QVariant::fromValue(response), results}));
                --m_pending;
                dialog->deleteLater();
            });

    // X11: keep the dialog above the window that asked for it.
    // shortcut: Wayland handles ("wayland:…") are ignored, so the dialog is a free window there;
    // add xdg-foreign if KWin ever stacks it behind the app.
    if (parentWindow.startsWith(QLatin1String("x11:")) &&
        QGuiApplication::platformName() == QLatin1String("xcb")) {
        bool ok = false;
        const WId id = parentWindow.mid(4).toULongLong(&ok, 16);
        if (ok && id != 0) {
            dialog->winId();
            if (QWindow* foreign = QWindow::fromWinId(id)) {
                foreign->setParent(dialog->windowHandle());
                dialog->windowHandle()->setTransientParent(foreign);
            }
        }
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

// --- FileManager1 ------------------------------------------------------------

void FileManager1::ShowFolders(const QStringList& URIs, const QString& StartupId) {
    QStringList folders;
    for (const QString& uri : URIs) {
        const QString path = localPath(uri);
        if (QFileInfo(path).isDir() && !folders.contains(path)) {
            folders.append(path);
        }
    }
    if (folders.isEmpty()) {
        return;
    }
    useActivationToken(StartupId);
    auto* window = new MainWindow(folders);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    window->activateWindow();
}

void FileManager1::ShowItems(const QStringList& URIs, const QString& StartupId) {
    QStringList folders;
    QStringList items;
    for (const QString& uri : URIs) {
        const QString path = localPath(uri);
        if (path.isEmpty() || !QFileInfo::exists(path)) {
            continue;
        }
        items.append(path);
        const QString folder = QFileInfo(path).absolutePath();
        if (!folders.contains(folder)) {
            folders.append(folder);
        }
    }
    if (folders.isEmpty()) {
        return;
    }
    useActivationToken(StartupId);
    auto* window = new MainWindow(folders);
    window->setAttribute(Qt::WA_DeleteOnClose);
    for (int i = 0; BrowserTab* tab = window->browserTabAt(i); ++i) {
        QStringList here;
        for (const QString& item : items) {
            if (QFileInfo(item).absolutePath() == tab->currentPath()) {
                here.append(item);
            }
        }
        tab->browser()->selectPaths(here);
    }
    window->show();
    window->activateWindow();
}

void FileManager1::ShowItemProperties(const QStringList& URIs, const QString& StartupId) {
    QStringList paths;
    for (const QString& uri : URIs) {
        const QString path = localPath(uri);
        if (QFileInfo::exists(path)) {
            paths.append(path);
        }
    }
    if (paths.isEmpty()) {
        return;
    }
    useActivationToken(StartupId);
    auto* dialog = new PropertiesDialog(paths);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    dialog->activateWindow();
}

FileChooser* registerServices(const QDBusConnection& connection, bool fileManager1) {
    registerTypes();
    QDBusConnection bus(connection);
    auto* chooser = new FileChooser(QCoreApplication::instance());
    bus.registerObject(QString::fromLatin1(ObjectPath),
                       chooser,
                       QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties);
    bus.registerService(QString::fromLatin1(ServiceName));
    if (fileManager1) {
        auto* manager = new FileManager1(QCoreApplication::instance());
        bus.registerObject(
            QString::fromLatin1(FileManagerPath), manager, QDBusConnection::ExportAllSlots);
        bus.registerService(QString::fromLatin1(FileManagerService));
    }
    return chooser;
}

// --- integration on/off --------------------------------------------------------

QString portalsConfigPath() {
    const QString desktop = desktopName();
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/xdg-desktop-portal/") +
           (desktop.isEmpty() ? QStringLiteral("portals.conf")
                              : desktop + QStringLiteral("-portals.conf"));
}

QString fileManagerServicePath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/dbus-1/services/org.freedesktop.FileManager1.service");
}

bool isIntegrationEnabled() {
    QFile file(portalsConfigPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    for (const QString& line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
        if (chooserKey().match(line).hasMatch()) {
            return line.section(QLatin1Char('='), 1).trimmed().startsWith(QLatin1String("fylix"));
        }
    }
    return false;
}

QString editedPortalsConfig(const QString& current, bool enabled) {
    QStringList lines = current.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.constLast().isEmpty()) {
        lines.removeLast();
    }
    lines.erase(
        std::remove_if(lines.begin(),
                       lines.end(),
                       [](const QString& line) { return chooserKey().match(line).hasMatch(); }),
        lines.end());
    if (enabled) {
        const QString desktop = desktopName();
        // Falls back to the desktop's own dialog if Fylix is uninstalled.
        const QString entry = QStringLiteral("org.freedesktop.impl.portal.FileChooser=fylix;") +
                              (desktop.isEmpty() ? QStringLiteral("gtk") : desktop);
        qsizetype section = -1;
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (lines.at(i).trimmed() == QLatin1String("[preferred]")) {
                section = i;
            }
        }
        if (section < 0) {
            lines.append(QStringLiteral("[preferred]"));
            lines.append(QStringLiteral("default=") +
                         (desktop.isEmpty() ? QStringLiteral("gtk") : desktop));
            section = lines.size() - 2;
        }
        lines.insert(section + 1, entry);
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

bool setIntegrationEnabled(bool enabled, QString* error) {
    const QString configPath = portalsConfigPath();
    QString current;
    QFile existing(configPath);
    if (existing.open(QIODevice::ReadOnly)) {
        current = QString::fromUtf8(existing.readAll());
        existing.close();
    } else if (enabled) {
        // The user file replaces the desktop's (e.g.
        // /usr/share/xdg-desktop-portal/kde-portals.conf), so start from it to keep every other
        // portal as it was.
        const QString systemPath = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                          QStringLiteral("xdg-desktop-portal/") +
                                                              QFileInfo(configPath).fileName());
        QFile system(systemPath);
        if (!systemPath.isEmpty() && system.open(QIODevice::ReadOnly)) {
            current = QString::fromUtf8(system.readAll());
        }
    } else {
        current.clear();
    }

    if (enabled && QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                          QStringLiteral("xdg-desktop-portal/portals/fylix.portal"))
                       .isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral(
                "Fylix's portal file (xdg-desktop-portal/portals/fylix.portal) is not "
                "installed. Install Fylix from its package, or with cmake --install "
                "using the /usr prefix.");
        }
        return false;
    }

    if ((enabled || QFileInfo::exists(configPath)) &&
        !writeText(configPath, editedPortalsConfig(current, enabled), error)) {
        return false;
    }

    const QString servicePath = fileManagerServicePath();
    if (enabled) {
        const QString service =
            QStringLiteral(
                "[D-BUS Service]\nName=org.freedesktop.FileManager1\nExec=%1 --service\n")
                .arg(QCoreApplication::applicationFilePath());
        if (!writeText(servicePath, service, error)) {
            return false;
        }
    } else {
        QFile service(servicePath);
        if (service.open(QIODevice::ReadOnly) && service.readAll().contains("fylix")) {
            service.close();
            service.remove();
        }
    }

    // D-Bus picks up the new service file; the portal re-reads portals.conf.
    QDBusConnection::sessionBus().call(
        QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                       QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"),
                                       QStringLiteral("ReloadConfig")));
    QProcess::startDetached(QStringLiteral("systemctl"),
                            {QStringLiteral("--user"),
                             QStringLiteral("try-restart"),
                             QStringLiteral("xdg-desktop-portal.service")});
    return true;
}

} // namespace Portal

#include "Portal.moc"
