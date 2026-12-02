#include "filesystem/PathUtils.h"
#include "mainwindow/MainWindow.h"
#include "platform/Portal.h"
#include "themes/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSettings>
#include <QTimer>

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
    const QCommandLineOption serviceOption(
        QStringLiteral("service"),
        QStringLiteral("Run in the background as the file dialog (xdg-desktop-portal) and "
                       "\"Show in Folder\" service. Started by D-Bus when needed."));
    parser.addOption(serviceOption);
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

    if (parser.isSet(serviceOption)) {
        // No main window: dialogs and windows open on request. The process
        // leaves a minute after the last one closes, so it costs nothing idle.
        QSettings settings;
        (void)ThemeManager::apply(settings
                                      .value(QStringLiteral("appearance/theme"),
                                             QString::fromLatin1(ThemeManager::DefaultTheme))
                                      .toString());
        application.setQuitOnLastWindowClosed(false);
        const Portal::FileChooser* chooser =
            Portal::registerServices(QDBusConnection::sessionBus(), true);
        QTimer idle;
        int idleChecks = 0;
        QObject::connect(&idle, &QTimer::timeout, &application, [&]() {
            bool busy = chooser->pendingCount() > 0;
            for (const QWidget* widget : QApplication::topLevelWidgets()) {
                busy = busy || widget->isVisible();
            }
            idleChecks = busy ? 0 : idleChecks + 1;
            if (idleChecks >= 4) {
                QApplication::quit();
            }
        });
        idle.start(15000);
        return application.exec();
    }

    MainWindow window(initialPaths);
    window.show();

    return application.exec();
}
