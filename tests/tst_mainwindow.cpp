#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "mainwindow/MainWindow.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"

#include <QAbstractItemView>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QtTest>

class MainWindowTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();

    void opensOneTabPerInitialPath();
    void restoresLastPathWhenStartedWithoutArguments();
    void locationBarResolvesRelativeToCurrentFolder();
    void locationBarWarnsAboutMissingFolders();
    void ctrlAInLocationBarSelectsTextNotFiles();
    void ctrlAInFileViewSelectsFiles();
    void hiddenFilesSettingAppliesToAllAndNewTabs();
    void statusBarFollowsDirectoryContents();
    void closingTabsKeepsLastTab();
    void viewModeIsRememberedForNewTabs();

  private:
    QTemporaryDir m_root;
    QString path(const QString& relative) const {
        return QDir::cleanPath(QDir(m_root.path()).filePath(relative));
    }
};

void MainWindowTest::initTestCase() {
    TestSupport::isolateSettings();
    QVERIFY(m_root.isValid());

    QDir root(m_root.path());
    QVERIFY(root.mkpath(QStringLiteral("alpha/inner")));
    QVERIFY(root.mkpath(QStringLiteral("beta")));

    QFile hidden(root.filePath(QStringLiteral("alpha/.secret")));
    QVERIFY(hidden.open(QIODevice::WriteOnly));
    hidden.close();
}

void MainWindowTest::init() {
    TestSupport::clearSettings();
}

void MainWindowTest::opensOneTabPerInitialPath() {
    MainWindow window({path(QStringLiteral("alpha")), path(QStringLiteral("beta"))});
    QCOMPARE(window.tabWidget()->count(), 2);
    QCOMPARE(window.tabWidget()->currentIndex(), 0);
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("alpha")));
    QCOMPARE(window.locationEdit()->text(), path(QStringLiteral("alpha")));
    QCOMPARE(window.tabWidget()->tabText(1), QStringLiteral("beta"));
}

void MainWindowTest::restoresLastPathWhenStartedWithoutArguments() {
    {
        MainWindow window({path(QStringLiteral("beta"))});
        window.close();
    }

    MainWindow window;
    QCOMPARE(window.tabWidget()->count(), 1);
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("beta")));
}

void MainWindowTest::locationBarResolvesRelativeToCurrentFolder() {
    MainWindow window({path(QStringLiteral("alpha"))});

    QVERIFY(window.navigateCurrentTab(QStringLiteral("inner")));
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("alpha/inner")));

    QVERIFY(window.navigateCurrentTab(QStringLiteral("../../beta")));
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("beta")));
    QCOMPARE(window.locationEdit()->text(), path(QStringLiteral("beta")));

    QVERIFY(window.navigateCurrentTab(QStringLiteral("file://") + path(QStringLiteral("alpha"))));
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("alpha")));
}

void MainWindowTest::locationBarWarnsAboutMissingFolders() {
    MainWindow window({path(QStringLiteral("alpha"))});

    QString warning;
    TestSupport::respondToNext<QMessageBox>([&warning](QMessageBox* box) {
        warning = box->text();
        box->accept();
    });

    QVERIFY(!window.navigateCurrentTab(QStringLiteral("nope")));
    QVERIFY(warning.contains(QStringLiteral("does not exist")));
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("alpha")));
}

void MainWindowTest::ctrlAInLocationBarSelectsTextNotFiles() {
    // Regression: a window-wide Ctrl+A shortcut selected every file while the
    // user was trying to select the text in the location bar.
    MainWindow window({path(QStringLiteral("alpha"))});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Ctrl+L switches the breadcrumb bar to its text field.
    QTest::keyClick(&window, Qt::Key_L, Qt::ControlModifier);
    QLineEdit* edit = window.locationEdit();
    QTRY_VERIFY(edit->hasFocus());
    edit->deselect();

    QTest::keyClick(edit, Qt::Key_A, Qt::ControlModifier);

    QCOMPARE(edit->selectedText(), edit->text());
    QVERIFY(window.currentBrowserTab()->browser()->selectedPaths().isEmpty());
}

void MainWindowTest::ctrlAInFileViewSelectsFiles() {
    MainWindow window({path(QStringLiteral("alpha"))});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    FileBrowser* browser = window.currentBrowserTab()->browser();
    QTRY_COMPARE(browser->model()->rowCount(browser->model()->index(browser->currentPath())), 1);

    QAbstractItemView* view = browser->activeView();
    view->setFocus();
    QTRY_VERIFY(view->hasFocus());
    QTest::keyClick(view, Qt::Key_A, Qt::ControlModifier);

    QCOMPARE(browser->selectedPaths(), QStringList{path(QStringLiteral("alpha/inner"))});
}

void MainWindowTest::hiddenFilesSettingAppliesToAllAndNewTabs() {
    MainWindow window({path(QStringLiteral("alpha")), path(QStringLiteral("beta"))});
    auto* hiddenAction = window.findChild<QAction*>(QStringLiteral("hiddenFilesAction"));
    QVERIFY(hiddenAction != nullptr);

    hiddenAction->setChecked(true);

    for (int i = 0; i < window.tabWidget()->count(); ++i) {
        auto* tab = qobject_cast<BrowserTab*>(window.tabWidget()->widget(i));
        QVERIFY(tab->browser()->model()->showHidden());
    }

    BrowserTab* newTab = window.createTab(path(QStringLiteral("alpha")));
    QVERIFY(newTab->browser()->model()->showHidden());
    QTRY_COMPARE(newTab->browser()->model()->rowCount(
                     newTab->browser()->model()->index(path(QStringLiteral("alpha")))),
                 2);

    // Persisted for the next start.
    MainWindow second;
    QVERIFY(second.currentBrowserTab()->browser()->model()->showHidden());
    QVERIFY(second.findChild<QAction*>(QStringLiteral("hiddenFilesAction"))->isChecked());
}

void MainWindowTest::statusBarFollowsDirectoryContents() {
    QTemporaryDir directory;
    MainWindow window({directory.path()});
    QTRY_COMPARE(window.statusText(), QStringLiteral("0 items"));

    QFile file(QDir(directory.path()).filePath(QStringLiteral("new.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    // Updated by the file watcher; no manual refresh.
    QTRY_COMPARE_WITH_TIMEOUT(window.statusText(), QStringLiteral("1 item"), 10000);

    window.currentBrowserTab()->browser()->selectAll();
    QTRY_COMPARE(window.statusText(), QStringLiteral("1 item, 1 selected"));
}

void MainWindowTest::closingTabsKeepsLastTab() {
    MainWindow window({path(QStringLiteral("alpha")), path(QStringLiteral("beta"))});
    window.show();

    window.closeTab(0);
    QCOMPARE(window.tabWidget()->count(), 1);
    QCOMPARE(window.currentBrowserTab()->currentPath(), path(QStringLiteral("beta")));

    window.closeTab(5);  // out of range: ignored
    window.closeTab(-1); // ignored
    QCOMPARE(window.tabWidget()->count(), 1);

    // Closing the last tab closes the window instead of leaving it empty.
    window.closeTab(0);
    QCOMPARE(window.tabWidget()->count(), 1);
    QVERIFY(!window.isVisible());
}

void MainWindowTest::viewModeIsRememberedForNewTabs() {
    MainWindow window({path(QStringLiteral("alpha"))});
    auto* detailsAction = window.findChild<QAction*>(QStringLiteral("viewDetailsAction"));
    QVERIFY(detailsAction != nullptr);

    detailsAction->trigger();
    QCOMPARE(window.currentBrowserTab()->browser()->viewMode(), FileBrowser::ViewMode::Details);

    BrowserTab* tab = window.createTab(path(QStringLiteral("beta")));
    QCOMPARE(tab->browser()->viewMode(), FileBrowser::ViewMode::Details);
    QVERIFY(detailsAction->isChecked());
}

QTEST_MAIN(MainWindowTest)

#include "tst_mainwindow.moc"
