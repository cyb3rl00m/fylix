#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>

// Installed applications and file associations, read directly from the
// freedesktop.org .desktop files and mimeapps.list. This is what powers
// "Open With", without depending on KDE or GNOME libraries.
struct DesktopApp {
    QString id;       // "org.kde.okular.desktop"
    QString filePath; // full path of the .desktop file
    QString name;
    QString iconName;
    QString exec;
    QStringList mimeTypes;
    bool terminal = false;
    bool noDisplay = false;

    [[nodiscard]] bool isValid() const {
        return !id.isEmpty() && !exec.isEmpty();
    }
    [[nodiscard]] QIcon icon() const;
};

namespace DesktopApps {

// Every application that should appear in menus, sorted by name.
[[nodiscard]] QList<DesktopApp> all();
[[nodiscard]] DesktopApp byId(const QString& id);

// Applications that can open files of mimeType; the default one first.
[[nodiscard]] QList<DesktopApp> forMimeType(const QString& mimeType);
[[nodiscard]] DesktopApp defaultFor(const QString& mimeType);

// MIME type of a file (by name, then by content for regular files).
[[nodiscard]] QString mimeTypeOf(const QString& path);
// Applications that can open all given files; the default for the first first.
[[nodiscard]] QList<DesktopApp> forFiles(const QStringList& paths);

// Writes "mimeType=app.desktop" into ~/.config/mimeapps.list.
bool setDefault(const QString& mimeType, const QString& appId);

// Splits an Exec value into arguments following the Desktop Entry spec.
[[nodiscard]] QStringList splitExec(const QString& exec);
// The command lines (program first) that open paths with app. Apps that take a
// single file get one command per file.
[[nodiscard]] QList<QStringList> commandsFor(const DesktopApp& app, const QStringList& paths);

bool launch(const DesktopApp& app, const QStringList& paths, QString* error = nullptr);
// Runs a custom command line ("gimp -n") with the files appended.
bool launchCommand(const QString& commandLine, const QStringList& paths, QString* error = nullptr);

// The preferred terminal emulator, or empty when none is installed.
[[nodiscard]] QString terminal();
bool openTerminal(const QString& directory, QString* error = nullptr);

// Running a file itself: programs, AppImages, Java archives, scripts and
// Windows programs.
enum class RunKind { None, Program, AppImage, Java, Script, Windows };
[[nodiscard]] RunKind runKindOf(const QString& path);
// The context menu text: "Run", "Run with Java", "Run in Terminal", "Run with Wine".
[[nodiscard]] QString runLabel(RunKind kind);
// Programs and AppImages need the executable permission before they can run.
[[nodiscard]] bool runNeedsExecutable(const QString& path);
// The command Run starts. Empty with *error set when a tool (java, wine, a
// terminal) is missing.
[[nodiscard]] QStringList runCommand(const QString& path, QString* error = nullptr);
// Starts the file in its own folder. Scripts open in a terminal that stays
// open until Enter is pressed, so their output can be read.
bool run(const QString& path, QString* error = nullptr);

// Forget cached data (tests change XDG directories).
void reload();

} // namespace DesktopApps
