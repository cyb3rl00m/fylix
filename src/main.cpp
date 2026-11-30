#include "filesystem/PathUtils.h"
#include "mainwindow/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);

    QCoreApplication::setApplicationName(QStringLiteral("Fylix"));
    QCoreApplication::setApplicationVersion(QStringLiteral(FYLIX_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("Fylix"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("fylix.filemanager"));

    application.setApplicationDisplayName(QStringLiteral("Fylix File Manager"));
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

    MainWindow window(initialPaths);
    window.show();

    return application.exec();
}
