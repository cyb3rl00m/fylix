#include "filesystem/PathUtils.h"
#include "mainwindow/MainWindow.h"
#include "themes/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSettings>

namespace {

// Window-manager sessions (Hyprland, Sway, i3, ...) often run Qt without a
// platform theme, which leaves file icons blank. Pick an installed icon theme
// that matches the light or dark Fylix theme in that case.
void ensureIconTheme() {
    const QString current = QIcon::themeName();
    if (!current.isEmpty() && current != QStringLiteral("hicolor")) {
        return;
    }

    QSettings settings;
    const std::optional<Theme> theme =
        ThemeManager::theme(settings
                                .value(QStringLiteral("appearance/theme"),
                                       QString::fromLatin1(ThemeManager::DefaultTheme))
                                .toString());
    const bool dark = !theme || theme->dark;

    const QStringList candidates = dark ? QStringList{QStringLiteral("breeze-dark"),
                                                      QStringLiteral("Papirus-Dark"),
                                                      QStringLiteral("Adwaita"),
                                                      QStringLiteral("breeze"),
                                                      QStringLiteral("Papirus")}
                                        : QStringList{QStringLiteral("breeze"),
                                                      QStringLiteral("Papirus"),
                                                      QStringLiteral("Adwaita"),
                                                      QStringLiteral("Papirus-Light")};

    for (const QString& candidate : candidates) {
        for (const QString& searchPath : QIcon::themeSearchPaths()) {
            if (QFileInfo::exists(searchPath + QLatin1Char('/') + candidate +
                                  QStringLiteral("/index.theme"))) {
                QIcon::setThemeName(candidate);
                return;
            }
        }
    }
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);

    QCoreApplication::setApplicationName(QStringLiteral("Fylix"));
    QCoreApplication::setApplicationVersion(QStringLiteral(FYLIX_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("Fylix"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("fylix.filemanager"));

    application.setApplicationDisplayName(QStringLiteral("Fylix"));
    application.setDesktopFileName(QStringLiteral("fylix"));
    application.setWindowIcon(QIcon(QStringLiteral(":/icons/fylix.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A modern, lightweight Linux file manager"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(
        QStringLiteral("locations"),
        QStringLiteral("Folders, files or file:// URLs to open. A file opens its folder."),
        QStringLiteral("[locations...]"));
    parser.process(application);

    // The desktop entry uses "Exec=fylix %U", so other applications may pass
    // folders as file:// URLs. Each usable location opens in its own tab.
    QStringList initialPaths;
    for (const QString& argument : parser.positionalArguments()) {
        const QString directory = PathUtils::directoryForArgument(argument, QDir::currentPath());
        if (!directory.isEmpty() && !initialPaths.contains(directory)) {
            initialPaths.append(directory);
        }
    }

    ensureIconTheme();

    MainWindow window(initialPaths);
    window.show();

    return application.exec();
}
