#include "TestSupport.h"
#include "filesystem/Archive.h"
#include "filesystem/DirectoryModel.h"
#include "filesystem/FileClipboard.h"
#include "filesystem/Jobs.h"
#include "filesystem/Search.h"
#include "mainwindow/MainWindow.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/PathListModel.h"

#include <QAbstractItemView>
#include <QAction>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenu>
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
        auto* tab = window.browserTabAt(i);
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
    int jobsStarted = 0;
    int jobsFailed = 0;
    connect(&JobManager::instance(), &JobManager::jobStarted, this, [&jobsStarted]() {
        ++jobsStarted;
    });
    connect(&JobManager::instance(), &JobManager::jobFinished, this, [&jobsFailed](Job* job) {
        jobsFailed += job->succeeded() ? 0 : 1;
    });
    QElapsedTimer timer;
    timer.start();

    for (int step = 0; step < steps; ++step) {
        BrowserTab* tab = window.currentBrowserTab();
        QVERIFY(tab != nullptr);
        const int op = random.bounded(23);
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
            if (window.tabWidget()->count() == 1) {
                // Closing the window with jobs running asks first; let them end.
                QVERIFY(JobManager::instance().waitForIdle(60000));
            }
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
        case 14:
        case 15:
        case 16:
        case 17: {
            // File operations on up to three random items, running in the
            // background while the other operations keep going (including
            // deleting folders underneath them).
            FileBrowser* browser = tab->browser();
            // Results lists can hold folders from anywhere (even /tmp itself).
            if (browser->isShowingList() ||
                !tab->currentPath().startsWith(QDir::cleanPath(m_root.path())) ||
                directories.size() > 400) {
                break;
            }
            QAbstractItemView* view = browser->activeView();
            const QModelIndex root = view->rootIndex();
            const int rows = browser->model()->rowCount(root);
            if (rows == 0) {
                break;
            }
            view->clearSelection();
            for (int i = 0; i < 1 + int(random.bounded(3)); ++i) {
                view->selectionModel()->select(
                    browser->model()->index(int(random.bounded(rows)), 0, root),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
            QMenu menu;
            browser->populateContextMenu(&menu, random.bounded(2) == 0);
            // The model can still list folders that case 13 just deleted;
            // pasting those would (rightly) show a warning dialog.
            bool allExist = !browser->selectedPaths().isEmpty();
            for (const QString& path : browser->selectedPaths()) {
                allExist = allExist && QFileInfo::exists(path);
            }
            if (!allExist) {
                break;
            }

            if (op == 14) {
                browser->duplicateSelected();
            } else if (op == 15) {
                // Paste into a brand-new folder so no conflict dialog appears.
                const QString target =
                    m_root.path() + QStringLiteral("/paste%1").arg(++churnCounter);
                QDir().mkpath(target);
                FileClipboard::put(browser->selectedPaths(), random.bounded(2) == 0);
                browser->pasteInto(target);
            } else if (op == 16) {
                browser->compressSelected(Archive::Format::Zip);
            } else {
                QStringList archives;
                for (const QString& path : browser->selectedPaths()) {
                    if (Archive::isArchive(path)) {
                        archives.append(path);
                    }
                }
                if (!archives.isEmpty()) {
                    browser->extractSelected(random.bounded(2) == 0);
                }
            }
            directories = allDirectories();
            break;
        }
        case 18:
            JobManager::instance().waitForIdle(20000);
            directories = allDirectories();
            break;
        case 19:
            // Split or unsplit; the other pane keeps working.
            window.toggleSplit();
            break;
        case 20: {
            // Start a search and leave it running while other steps happen
            // (tabs may close under it).
            Search::Query query;
            query.roots = {random.bounded(4) == 0 ? m_root.path() : tab->currentPath()};
            query.text = QString(QChar(u'a' + int(random.bounded(26))));
            query.type = static_cast<Search::Type>(random.bounded(8));
            tab->browser()->runSearch(query);
            break;
        }
        case 21:
            random.bounded(2) == 0 ? tab->browser()->showRecentLocations()
                                   : tab->browser()->showRecentFiles();
            break;
        case 22: {
            // Results are a list like any other: select, menu, close.
            FileBrowser* browser = tab->browser();
            if (browser->isShowingList() && browser->listModel()->rowCount() > 0) {
                browser->activeView()->selectionModel()->select(
                    browser->listModel()->index(
                        int(random.bounded(browser->listModel()->rowCount())), 0),
                    QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                QMenu menu;
                browser->populateContextMenu(&menu, true);
                browser->setZoomLevel(int(random.bounded(5)));
            }
            browser->closeList();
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

    QVERIFY(JobManager::instance().waitForIdle(60000));
    // Failures are expected (folders are deleted under running jobs); they
    // must simply end cleanly.
    qInfo("stress: %d background jobs, %d ended with errors", jobsStarted, jobsFailed);
    QVERIFY(jobsStarted > 0);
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

    // Right-clicking 20,000 selected files must open the menu promptly.
    timer.restart();
    {
        QMenu menu;
        browser->populateContextMenu(&menu, true);
        QVERIFY(!menu.actions().isEmpty());
    }
    const qint64 menuMs = timer.elapsed();
    qInfo("large folder: context menu for %d selected files built in %lld ms", count, menuMs);
    QVERIFY2(menuMs < 1500, "building the context menu for a huge selection is too slow");
}

QTEST_MAIN(StressTest)

#include "tst_stress.moc"
