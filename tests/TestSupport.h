#pragma once

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>
#include <functional>
#include <memory>

namespace TestSupport {

// Points QSettings and QStandardPaths at throwaway locations so tests never read
// or overwrite the developer's real Fylix configuration.
inline void isolateSettings() {
    static QTemporaryDir settingsDirectory;
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("FylixTests"));
    QCoreApplication::setApplicationName(QStringLiteral("FylixTests"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
}

inline void clearSettings() {
    QSettings settings;
    settings.clear();
    settings.sync();
}

// Calls handler with the next modal dialog of type T that appears (QMessageBox,
// QInputDialog, ...), so code paths that block on exec() can be tested. Waiting
// for a specific type lets several responders be registered up front for a
// chain of dialogs.
template <typename T> void respondToNext(std::function<void(T*)> handler, int timeoutMs = 5000) {
    auto* timer = new QTimer(qApp);
    auto elapsed = std::make_shared<QElapsedTimer>();
    elapsed->start();
    timer->setInterval(10);
    QObject::connect(timer, &QTimer::timeout, qApp, [timer, handler, elapsed, timeoutMs]() {
        if (auto* dialog = qobject_cast<T*>(QApplication::activeModalWidget())) {
            if (dialog->isVisible()) {
                timer->stop();
                timer->deleteLater();
                handler(dialog);
                return;
            }
        }
        if (elapsed->elapsed() > timeoutMs) {
            timer->stop();
            timer->deleteLater();
        }
    });
    timer->start();
}

} // namespace TestSupport
