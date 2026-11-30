#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "mainwindow/MainWindow.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"

#include <QAbstractItemView>
#include <QAction>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QtTest>

// Randomised soak test: drives the main window through thousands of operations
// while another "process" (this test) creates and deletes directories under it.
// After every step it checks invariants that must always hold. Run with
// FYLIX_STRESS_STEPS=<n> and FYLIX_STRESS_SEED=<n> to change the workload.
class StressTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void randomOperations();
    void rapidTabChurn();
    void browsesRealSystemDirectories();
    void largeFolderStaysFast();

  private:
    void buildTree(const QString& root, int depth, int breadth);
    QStringList allDirectories() const;
    static void checkInvariants(MainWindow& window, const QString& context);

    QTemporaryDir m_root;
};

void StressTest::initTestCase() {
    TestSupport::isolateSettings();
    TestSupport::clearSettings();
    QVERIFY(m_root.isValid());
    buildTree(m_root.path(), 3, 4);
}

void StressTest::buildTree(const QString& root, int depth, int breadth) {
    if (depth == 0) {
        return;
    }
    QDir dir(root);
    for (int i = 0; i < breadth; ++i) {
        const QString name = QStringLiteral("d%1_%2").arg(depth).arg(i);
        dir.mkpath(name);
        QFile file(dir.filePath(QStringLiteral("file%1.txt").arg(i)));
        if (file.open(QIODevice::WriteOnly)) {
            file.write("x");
        }
        QFile hidden(dir.filePath(QStringLiteral(".hidden%1").arg(i)));
        if (hidden.open(QIODevice::WriteOnly)) {
            hidden.write("h");
        }
        buildTree(dir.filePath(name), depth - 1, breadth);
    }
}

QStringList StressTest::allDirectories() const {
    QStringList directories{QDir::cleanPath(m_root.path())};
    QDirIterator it(m_root.path(), QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        directories.append(QDir::cleanPath(it.next()));
    }
    return directories;
}

void StressTest::checkInvariants(MainWindow& window, const QString& context) {
    const QByteArray where = context.toUtf8();
    QVERIFY2(window.tabWidget()->count() >= 1, where.constData());

    for (int i = 0; i < window.tabWidget()->count(); ++i) {
        auto* tab = qobject_cast<BrowserTab*>(window.tabWidget()->widget(i));
        QVERIFY2(tab != nullptr, where.constData());

        const QVector<QString> history = tab->history();
        QVERIFY2(!history.isEmpty(), where.constData());
        QVERIFY2(tab->historyIndex() >= 0 && tab->historyIndex() < history.size(),
                 where.constData());
        // The history entry under the cursor is what the view shows.
        QVERIFY2(history.at(tab->historyIndex()) == tab->currentPath(), where.constData());
        QVERIFY2(tab->canGoBack() == (tab->historyIndex() > 0), where.constData());
    }

    if (BrowserTab* current = window.currentBrowserTab()) {
        QVERIFY2(window.locationEdit()->text() == current->currentPath(), where.constData());
    }
}

void StressTest::randomOperations() {
    const int steps = qEnvironmentVariableIsSet("FYLIX_STRESS_STEPS")
                          ? qEnvironmentVariableIntValue("FYLIX_STRESS_STEPS")
                          : 1500;
    const quint32 seed =
        qEnvironmentVariableIsSet("FYLIX_STRESS_SEED")
            ? static_cast<quint32>(qEnvironmentVariableIntValue("FYLIX_STRESS_SEED"))
            : 20261130u;
    QRandomGenerator random(seed);
    qInfo("stress: %d steps, seed %u", steps, seed);

    MainWindow window({m_root.path()});
    window.resize(1000, 700);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* hiddenAction = window.findChild<QAction*>(QStringLiteral("hiddenFilesAction"));
    const QList<QAction*> viewActions = {
        window.findChild<QAction*>(QStringLiteral("viewIconsAction")),
        window.findChild<QAction*>(QStringLiteral("viewDetailsAction")),
        window.findChild<QAction*>(QStringLiteral("viewCompactAction"))};

    QStringList directories = allDirectories();
    int churnCounter = 0;
    QElapsedTimer timer;
    timer.start();

    for (int step = 0; step < steps; ++step) {
        BrowserTab* tab = window.currentBrowserTab();
        QVERIFY(tab != nullptr);
        const int op = random.bounded(14);
        QString context =
            QStringLiteral("step %1 op %2 at %3").arg(step).arg(op).arg(tab->currentPath());

        switch (op) {
        case 0:
        case 1:
        case 2:
            tab->navigateTo(directories.at(random.bounded(directories.size())));
            break;
        case 3:
            tab->goBack();
            break;
        case 4:
            tab->goForward();
            break;
        case 5:
            tab->goUp();
            break;
        case 6:
            tab->refresh();
            break;
        case 7:
            if (window.tabWidget()->count() < 12) {
                window.createTab(directories.at(random.bounded(directories.size())));
            }
            break;
        case 8:
            window.closeTab(random.bounded(window.tabWidget()->count()));
            if (!window.isVisible()) {
                window.show(); // closing the last tab hides the window; keep going
            }
            break;
        case 9:
            window.tabWidget()->setCurrentIndex(random.bounded(window.tabWidget()->count()));
            break;
        case 10:
            hiddenAction->toggle();
            break;
        case 11:
            viewActions.at(random.bounded(viewActions.size()))->trigger();
            tab->browser()->selectAll();
            (void)tab->browser()->statusText();
            break;
        case 12: {
            // Create a directory, sometimes inside the folder being viewed.
            const QString parent = random.bounded(2) == 0
                                       ? tab->currentPath()
                                       : directories.at(random.bounded(directories.size()));
            if (parent.startsWith(QDir::cleanPath(m_root.path()))) {
                QDir(parent).mkdir(QStringLiteral("churn%1").arg(++churnCounter));
            }
            directories = allDirectories();
            break;
        }
        case 13: {
            // Delete a directory, sometimes the one currently displayed or one in
            // the history, then poke the UI.
            const QStringList history = tab->history().toList();
            QString victim = random.bounded(3) == 0 ? tab->currentPath()
                                                    : history.at(random.bounded(history.size()));
            if (victim == QDir::cleanPath(m_root.path()) ||
                !victim.startsWith(QDir::cleanPath(m_root.path()))) {
                break;
            }
            QDir(victim).removeRecursively();
            directories = allDirectories();
            tab->refresh();
            break;
        }
        }

        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        checkInvariants(window, context);
        if (QTest::currentTestFailed()) {
            return;
        }

        // Keep the tree from being hollowed out completely.
        if (directories.size() < 20) {
            buildTree(m_root.path(), 2, 3);
            directories = allDirectories();
        }
    }

    qInfo("stress: finished %d steps in %lld ms with %d tabs open",
          steps,
          timer.elapsed(),
          window.tabWidget()->count());
}

void StressTest::rapidTabChurn() {
    MainWindow window({m_root.path()});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    for (int round = 0; round < 40; ++round) {
        for (int i = 0; i < 8; ++i) {
            window.createTab(m_root.path());
        }
        while (window.tabWidget()->count() > 1) {
            window.closeTab(window.tabWidget()->count() - 1);
        }
        QCoreApplication::processEvents();
    }

    // deleteLater'd tabs are destroyed here; a dangling connection would crash.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTest::qWait(50);
    checkInvariants(window, QStringLiteral("after tab churn"));
}

void StressTest::browsesRealSystemDirectories() {
    // Large, permission-restricted and virtual directories.
    const QStringList candidates = {QStringLiteral("/"),
                                    QStringLiteral("/usr/share"),
                                    QStringLiteral("/usr/lib"),
                                    QStringLiteral("/etc"),
                                    QStringLiteral("/proc"),
                                    QStringLiteral("/proc/self"),
                                    QStringLiteral("/sys/class"),
                                    QStringLiteral("/dev"),
                                    QStringLiteral("/root"),
                                    QStringLiteral("/var/log")};

    MainWindow window({QStringLiteral("/")});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* hiddenAction = window.findChild<QAction*>(QStringLiteral("hiddenFilesAction"));

    for (int pass = 0; pass < 2; ++pass) {
        hiddenAction->setChecked(pass == 1);
        for (const QString& candidate : candidates) {
            if (!QFileInfo(candidate).isDir()) {
                continue;
            }
            qInfo("browsing %s (pass %d)", qPrintable(candidate), pass);
            BrowserTab* tab = window.currentBrowserTab();
            tab->navigateTo(candidate);
            tab->browser()->setViewMode(pass == 0 ? FileBrowser::ViewMode::Details
                                                  : FileBrowser::ViewMode::Icons);
            QTest::qWait(150);
            tab->browser()->selectAll();
            (void)tab->browser()->statusText();
            tab->refresh();
            checkInvariants(window, candidate);
        }
    }
}

void StressTest::largeFolderStaysFast() {
    // 20,000 entries: loading must not block, and painting a full screen of
    // items must stay well under a frame budget in every view mode.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const int count = 20000;
    for (int i = 0; i < count; ++i) {
        QFile file(QDir(directory.path())
                       .filePath(QStringLiteral("file-%1-with-a-longer-name.txt").arg(i)));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }

    MainWindow window({directory.path()});
    window.resize(1280, 800);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    FileBrowser* browser = window.currentBrowserTab()->browser();
    QElapsedTimer timer;
    timer.start();
    QTRY_COMPARE_WITH_TIMEOUT(
        browser->model()->rowCount(browser->model()->index(directory.path())), count, 30000);
    const qint64 loadMs = timer.elapsed();

    for (const auto mode : {FileBrowser::ViewMode::Icons,
                            FileBrowser::ViewMode::Details,
                            FileBrowser::ViewMode::Compact}) {
        browser->setViewMode(mode);
        QAbstractItemView* view = browser->activeView();
        QCoreApplication::processEvents();
        (void)view->viewport()->grab(); // first paint lays items out

        timer.restart();
        const int frames = 20;
        for (int frame = 0; frame < frames; ++frame) {
            view->verticalScrollBar()->setValue(view->verticalScrollBar()->maximum() * frame /
                                                frames);
            (void)view->viewport()->grab();
        }
        const qint64 perFrame = timer.elapsed() / frames;
        qInfo("large folder: view mode %d paints a full viewport in %lld ms",
              static_cast<int>(mode),
              perFrame);
        QVERIFY2(perFrame < 250, "painting a large folder is too slow");
    }

    timer.restart();
    browser->selectAll();
    (void)browser->statusText();
    qInfo("large folder: %d entries loaded in %lld ms, select-all + status in %lld ms",
          count,
          loadMs,
          timer.elapsed());
}

QTEST_MAIN(StressTest)

#include "tst_stress.moc"
