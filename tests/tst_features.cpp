#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "filesystem/Jobs.h"
#include "filesystem/RecentItems.h"
#include "filesystem/Search.h"
#include "filesystem/Trash.h"
#include "filesystem/UndoManager.h"
#include "mainwindow/MainWindow.h"
#include "platform/Devices.h"
#include "platform/Network.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/FileDialogs.h"
#include "ui/PathBar.h"
#include "ui/PathListModel.h"
#include "ui/Sidebar.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>
#include <sys/stat.h>

namespace {

void write(const QString& path, const QByteArray& data = "x") {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray read(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

QStringList texts(const QMenu* menu, const QString& prefix = QString()) {
    QStringList list;
    for (QAction* action : menu->actions()) {
        if (action->isSeparator()) {
            continue;
        }
        list.append(prefix + action->text());
        if (action->menu() != nullptr) {
            list += texts(action->menu(), prefix + action->text() + QStringLiteral(" > "));
        }
    }
    return list;
}

QStringList searchNames(const Search::Query& query) {
    const std::atomic_bool cancel{false};
    QStringList names;
    Search::run(query, cancel, [&names](const QList<Search::Result>& batch) {
        for (const Search::Result& result : batch) {
            names.append(QFileInfo(result.path).fileName());
        }
    });
    names.sort();
    return names;
}

QStringList listPaths(const FileBrowser& browser) {
    QStringList paths;
    for (int row = 0; row < browser.listModel()->rowCount(); ++row) {
        paths.append(browser.listModel()->pathAt(row));
    }
    return paths;
}

void select(FileBrowser& browser, const QStringList& names) {
    QAbstractItemView* view = browser.activeView();
    view->clearSelection();
    for (const QString& name : names) {
        const QModelIndex index =
            browser.model()->index(QDir(browser.currentPath()).filePath(name));
        QVERIFY2(index.isValid(), qPrintable(name));
        view->selectionModel()->select(index,
                                       QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
}

void waitForRows(FileBrowser& browser, int rows) {
    QTRY_COMPARE(browser.model()->rowCount(browser.model()->index(browser.currentPath())), rows);
}

void touchDaysAgo(const QString& path, int days) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-days),
                             QFileDevice::FileModificationTime));
}

} // namespace

class FeaturesTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();
    // First: points the process's D-Bus connections at fake services.
    void devicesFromUDisksAndKdeConnect();
    void cleanupTestCase();

    void matcherRules();
    void searchWalksFolders();
    void searchStopsAtLimitAndCancels();
    void searchInBrowser();
    void searchBarRunsAndCloses();

    void recentFilesAndLocations();
    void recentListsInBrowser();

    void trashRestoreAndEmpty();
    void trashMenusAndBar();

    void undoRedoFileOperations();

    void splitViewPanes();
    void mainMenuEntries();
    void filterZoomSortSelectionMode();
    void createNewMenu();

    void networkHelpers();
    void devicesAndSidebarSections();

  private:
    QString dataHome() const;
    QProcess m_bus;
    QProcess m_fakeServices;
    QTemporaryDir m_busDir;
};

QString FeaturesTest::dataHome() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

void FeaturesTest::initTestCase() {
    TestSupport::isolateSettings();
    DeviceManager::instance().setUseDBus(false); // no system services in tests
}

void FeaturesTest::init() {
    TestSupport::clearSettings();
    UndoManager::instance().clear();
}

void FeaturesTest::cleanupTestCase() {
    DeviceManager::instance().setUseDBus(false);
    for (QProcess* process : {&m_fakeServices, &m_bus}) {
        process->kill();
        process->waitForFinished(3000);
    }
}

void FeaturesTest::devicesFromUDisksAndKdeConnect() {
    // A private D-Bus with fake UDisks2 and KDE Connect services.
    QString python;
    for (const char* candidate : {"python3.12", "python3.13", "python3.11", "python3"}) {
        const QString path = QStandardPaths::findExecutable(QString::fromLatin1(candidate));
        if (!path.isEmpty() &&
            QProcess::execute(path, {QStringLiteral("-c"), QStringLiteral("import dbus, gi")}) ==
                0) {
            python = path;
            break;
        }
    }
    if (python.isEmpty() ||
        QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) {
        QSKIP("needs dbus-daemon and python3 with dbus-python and PyGObject");
    }
    m_bus.start(
        QStringLiteral("dbus-daemon"),
        {QStringLiteral("--session"),
         QStringLiteral("--nofork"),
         QStringLiteral("--print-address"),
         QStringLiteral("--address=unix:path=") + m_busDir.path() + QStringLiteral("/bus")});
    QVERIFY(m_bus.waitForReadyRead(5000));
    const QByteArray address = m_bus.readLine().trimmed();
    qputenv("DBUS_SESSION_BUS_ADDRESS", address);
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", address);

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QString::fromUtf8(address));
    m_fakeServices.setProcessEnvironment(environment);
    m_fakeServices.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_fakeServices.start(
        python, {QStringLiteral(FYLIX_TEST_DATA "/fake-desktop-services.py"), m_busDir.path()});
    QVERIFY(m_fakeServices.waitForReadyRead(10000));
    QVERIFY(m_fakeServices.readAll().contains("ready"));

    DeviceManager& manager = DeviceManager::instance();
    QSignalSpy changed(&manager, &DeviceManager::devicesChanged);
    manager.setUseDBus(true);
    manager.refresh();
    QVERIFY(changed.wait(10000));

    QStringList labels;
    for (const Device& device : manager.devices()) {
        labels.append(device.label);
    }
    // EFI, swap, recovery, ignored and loop devices are left out; the system
    // disk comes first, then other drives, then removable ones and phones.
    QCOMPARE(labels, (QStringList{"root", "Windows", "USBSTICK", "Galaxy S25 FE"}));
    const QList<Device> devices = manager.devices();
    QCOMPARE(devices.at(0).mountPath, QStringLiteral("/"));
    QVERIFY(!devices.at(0).canUnmount);
    QVERIFY(devices.at(0).bytesTotal > 0);
    QVERIFY(devices.at(1).mountPath.isEmpty());
    QCOMPARE(devices.at(1).kind, Device::Kind::Drive);
    QVERIFY(!devices.at(1).canEject);
    QCOMPARE(devices.at(2).kind, Device::Kind::Removable);
    QVERIFY(devices.at(2).canEject);
    QVERIFY(devices.at(2).detail.contains(QStringLiteral("Cruzer Blade")));
    QCOMPARE(devices.at(3).kind, Device::Kind::Phone);

    // Mounting the USB stick through UDisks2.
    QString mounted;
    QString error;
    bool done = false;
    QObject context;
    manager.mount(devices.at(2), &context, [&](const QString& path, const QString& message) {
        mounted = path;
        error = message;
        done = true;
    });
    QTRY_VERIFY(done);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(mounted, QStringLiteral("/run/media/me/USBSTICK"));
    QTRY_COMPARE(manager.devices().at(2).mountPath, QStringLiteral("/run/media/me/USBSTICK"));
    QVERIFY(manager.devices().at(2).canUnmount);

    // Safely Remove: unmount, then power the USB drive off.
    done = false;
    manager.eject(manager.devices().at(2), &context, [&](const QString&, const QString& message) {
        error = message;
        done = true;
    });
    QTRY_VERIFY(done);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QFile log(m_busDir.path() + QStringLiteral("/calls.log"));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QByteArray calls = log.readAll();
    QVERIFY2(calls.contains("Unmount /org/freedesktop/UDisks2/block_devices/sda1") &&
                 calls.contains("PowerOff /org/freedesktop/UDisks2/drives/SanDisk_Cruzer"),
             calls.constData());

    // The phone opens in its storage folder through KDE Connect.
    done = false;
    manager.mount(devices.at(3), &context, [&](const QString& path, const QString& message) {
        mounted = path;
        error = message;
        done = true;
    });
    QTRY_VERIFY(done);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(mounted, m_busDir.path() + QStringLiteral("/phone/storage/emulated/0"));
    QVERIFY(QFileInfo(mounted).isDir());

    // The sidebar shows the same devices.
    Sidebar sidebar;
    QTRY_COMPARE(sidebar.devicesSection()->childCount(), 4);
    QCOMPARE(sidebar.devicesSection()->child(3)->text(0), QStringLiteral("Galaxy S25 FE"));

    manager.setUseDBus(false);
    manager.refresh();
    changed.wait(5000);
}

// --- search ------------------------------------------------------------------

void FeaturesTest::matcherRules() {
    Search::Query query;
    query.text = QStringLiteral("hol  REP");
    Search::Matcher words(query);
    QVERIFY(words.nameMatches(QStringLiteral("Holiday report.pdf")));
    QVERIFY(words.nameMatches(QStringLiteral("report-holland")));
    QVERIFY(!words.nameMatches(QStringLiteral("holiday.pdf")));

    query.text = QStringLiteral("*.JPG");
    Search::Matcher wildcard(query);
    QVERIFY(wildcard.nameMatches(QStringLiteral("cat.jpg")));
    QVERIFY(!wildcard.nameMatches(QStringLiteral("cat.jpg.txt")));
    query.text = QStringLiteral("img_??.png");
    QVERIFY(Search::Matcher(query).nameMatches(QStringLiteral("IMG_01.png")));
    QVERIFY(!Search::Matcher(query).nameMatches(QStringLiteral("IMG_001.png")));

    query.text.clear();
    query.type = Search::Type::Images;
    Search::Matcher images(query);
    const QDateTime now = QDateTime::currentDateTime();
    QVERIFY(images.matches(QStringLiteral("a.PNG"), false, 10, now));
    QVERIFY(!images.matches(QStringLiteral("a.png"), true, 0, now));
    QVERIFY(!images.matches(QStringLiteral("a.txt"), false, 10, now));

    query.type = Search::Type::Folders;
    QVERIFY(Search::Matcher(query).matches(QStringLiteral("x"), true, 0, now));
    QVERIFY(!Search::Matcher(query).matches(QStringLiteral("x"), false, 0, now));
    query.type = Search::Type::Archives;
    QVERIFY(Search::Matcher(query).matches(QStringLiteral("x.tar.gz"), false, 0, now));

    query.type = Search::Type::Any;
    query.size = Search::Size::Large;
    QVERIFY(Search::Matcher(query).matches(QStringLiteral("big"), false, 200LL * 1024 * 1024, now));
    QVERIFY(!Search::Matcher(query).matches(QStringLiteral("small"), false, 1024, now));

    query.size = Search::Size::Any;
    query.modified = Search::Modified::Week;
    QVERIFY(Search::Matcher(query).matches(QStringLiteral("new"), false, 0, now.addDays(-2)));
    QVERIFY(!Search::Matcher(query).matches(QStringLiteral("old"), false, 0, now.addDays(-20)));

    QVERIFY(Search::isSkippedFolder(QStringLiteral("/proc")));
    QVERIFY(Search::isSkippedFolder(QStringLiteral("/data/.snapshots")));
    QVERIFY(!Search::isSkippedFolder(QStringLiteral("/home/u/Documents")));
}

void FeaturesTest::searchWalksFolders() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/Report 2026.pdf"));
    write(dir.path() + QStringLiteral("/deep/er/still/report.txt"));
    write(dir.path() + QStringLiteral("/.hidden/report-secret.txt"));
    write(dir.path() + QStringLiteral("/photo.jpg"));
    QDir().mkpath(dir.path() + QStringLiteral("/Reports"));
    QVERIFY(
        QFile::link(dir.path() + QStringLiteral("/deep"), dir.path() + QStringLiteral("/loop")));
    touchDaysAgo(dir.path() + QStringLiteral("/photo.jpg"), 40);

    Search::Query query;
    query.roots = {dir.path()};
    query.text = QStringLiteral("report");
    // Symlinked folders are not followed, hidden ones are skipped.
    QCOMPARE(searchNames(query), (QStringList{"Report 2026.pdf", "Reports", "report.txt"}));

    query.includeHidden = true;
    QCOMPARE(searchNames(query),
             (QStringList{"Report 2026.pdf", "Reports", "report-secret.txt", "report.txt"}));

    query.includeHidden = false;
    query.type = Search::Type::Folders;
    QCOMPARE(searchNames(query), QStringList{"Reports"});

    // Filters alone (no text): images changed in the past week.
    query.text.clear();
    query.type = Search::Type::Images;
    QCOMPARE(searchNames(query), QStringList{"photo.jpg"});
    query.modified = Search::Modified::Week;
    QVERIFY(searchNames(query).isEmpty());
}

void FeaturesTest::searchStopsAtLimitAndCancels() {
    QTemporaryDir dir;
    for (int i = 0; i < 300; ++i) {
        write(dir.path() + QStringLiteral("/f%1/match%1.txt").arg(i));
    }
    Search::Query query;
    query.roots = {dir.path()};
    query.text = QStringLiteral("match");
    query.maxResults = 50;
    QCOMPARE(searchNames(query).size(), 50);

    const std::atomic_bool cancelled{true};
    int found = 0;
    Search::run(query, cancelled, [&found](const QList<Search::Result>& batch) {
        found += int(batch.size());
    });
    QCOMPARE(found, 0);
}

void FeaturesTest::searchInBrowser() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/a/budget.ods"));
    write(dir.path() + QStringLiteral("/b/budget-old.ods"));
    QDir().mkpath(dir.path() + QStringLiteral("/budget folder"));
    FileBrowser browser(dir.path());
    QSignalSpy changes(&browser, &FileBrowser::listChanged);

    Search::Query query;
    query.roots = {dir.path()};
    query.text = QStringLiteral("budget");
    browser.runSearch(query);
    QCOMPARE(browser.listKind(), FileBrowser::ListKind::Search);
    QTRY_VERIFY(!browser.isSearchRunning());
    QTRY_COMPARE(browser.listModel()->rowCount(), 3);
    QVERIFY(browser.statusText().startsWith(QStringLiteral("3 results")));
    QVERIFY(changes.count() >= 2);

    // Results can be sorted by any column.
    browser.listModel()->sort(PathListModel::NameColumn, Qt::AscendingOrder);
    const QString first = browser.listModel()->pathAt(0);
    const QString last = browser.listModel()->pathAt(2);
    browser.listModel()->sort(PathListModel::NameColumn, Qt::DescendingOrder);
    QCOMPARE(browser.listModel()->pathAt(0), last);
    QCOMPARE(browser.listModel()->pathAt(2), first);
    browser.listModel()->sort(PathListModel::SizeColumn, Qt::AscendingOrder);
    QVERIFY(browser.listModel()->isDirAt(0)); // folders have no size

    // The results menu offers the folder of a result.
    QAbstractItemView* list = browser.activeView();
    QCOMPARE(list->objectName(), QStringLiteral("resultsView"));
    list->selectionModel()->select(browser.listModel()->index(1, 0),
                                   QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QCOMPARE(browser.selectedPaths().size(), 1);
    QMenu menu;
    browser.populateContextMenu(&menu, true);
    QVERIFY(texts(&menu).contains(QStringLiteral("Open Containing Folder")));
    QVERIFY(texts(&menu).contains(QStringLiteral("Move to Trash")));

    // Opening a folder result navigates there and closes the list.
    BrowserTab tab(dir.path());
    Search::Query again = query;
    tab.browser()->runSearch(again);
    QTRY_VERIFY(!tab.browser()->isSearchRunning());
    QTRY_COMPARE(tab.browser()->listModel()->rowCount(), 3);
    int folderRow = -1;
    for (int row = 0; row < 3; ++row) {
        if (tab.browser()->listModel()->isDirAt(row)) {
            folderRow = row;
        }
    }
    QVERIFY(folderRow >= 0);
    emit tab.browser()->activeView()->activated(tab.browser()->listModel()->index(folderRow, 0));
    QCOMPARE(tab.currentPath(), dir.path() + QStringLiteral("/budget folder"));
    QVERIFY(!tab.browser()->isShowingList());
    QVERIFY(tab.browser()->activeView()->objectName() != QStringLiteral("resultsView"));

    // A new search replaces a running one without mixing results.
    browser.runSearch(query);
    query.text = QStringLiteral("-old"); // "folder" contains "old" too
    browser.runSearch(query);
    QTRY_VERIFY(!browser.isSearchRunning());
    QTRY_COMPARE(browser.listModel()->rowCount(), 1);
}

void FeaturesTest::searchBarRunsAndCloses() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/sub/needle.txt"));
    write(dir.path() + QStringLiteral("/haystack.txt"));
    FileBrowser browser(dir.path());
    browser.show();
    QVERIFY(QTest::qWaitForWindowExposed(&browser));
    browser.openSearch();
    QLineEdit* field = browser.searchField();
    QVERIFY(field != nullptr && field->isVisible());
    QCOMPARE(browser.findChild<QComboBox*>(QStringLiteral("searchScope"))->currentText(),
             QStringLiteral("In This Folder"));
    QTest::keyClicks(field, QStringLiteral("needle"));
    QTRY_COMPARE(browser.listModel() != nullptr ? browser.listModel()->rowCount() : -1, 1);
    QTRY_VERIFY(!browser.isSearchRunning());
    QCOMPARE(listPaths(browser), QStringList{dir.path() + QStringLiteral("/sub/needle.txt")});

    // Filters: only folders.
    browser.findChild<QComboBox*>(QStringLiteral("searchType"))->setCurrentIndex(2);
    QTRY_COMPARE(browser.listModel()->rowCount(), 0);

    // Escape goes back to the folder.
    QTest::keyClick(field, Qt::Key_Escape);
    QVERIFY(!browser.isShowingList());
    QVERIFY(!field->isVisible());
    QCOMPARE(browser.statusText(), QStringLiteral("2 items"));
}

// --- recent ------------------------------------------------------------------

void FeaturesTest::recentFilesAndLocations() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/old.txt"));
    write(dir.path() + QStringLiteral("/new file.txt"));
    write(dir.path() + QStringLiteral("/kde.odt"));
    const QString xbel = dataHome() + QStringLiteral("/recently-used.xbel");
    write(
        xbel,
        QStringLiteral("<?xml version=\"1.0\"?>\n<xbel version=\"1.0\">\n"
                       "<bookmark href=\"file://%1/old.txt\" added=\"2026-01-01T00:00:00Z\" "
                       "modified=\"2026-01-01T00:00:00Z\" visited=\"2026-01-01T00:00:00Z\"/>\n"
                       "<bookmark href=\"file://%1/new%20file.txt\" added=\"2026-11-01T00:00:00Z\" "
                       "modified=\"2026-11-02T00:00:00Z\" visited=\"2026-11-01T00:00:00Z\"/>\n"
                       "<bookmark href=\"file://%1/deleted.txt\" added=\"2026-11-03T00:00:00Z\"/>\n"
                       "<bookmark href=\"https://example.org/x\" added=\"2026-11-03T00:00:00Z\"/>\n"
                       "</xbel>\n")
            .arg(dir.path())
            .toUtf8());
    write(dataHome() + QStringLiteral("/RecentDocuments/kde.odt.desktop"),
          QStringLiteral(
              "[Desktop Entry]\nType=Link\nURL[$e]=file://%1/kde.odt\nURL=file://%1/kde.odt\n")
              .arg(dir.path())
              .toUtf8());

    const QStringList files = RecentItems::files();
    QCOMPARE(files.size(), 3);
    // KDE's entry was written just now, so it is the newest.
    QCOMPARE(files,
             (QStringList{dir.path() + QStringLiteral("/kde.odt"),
                          dir.path() + QStringLiteral("/new file.txt"),
                          dir.path() + QStringLiteral("/old.txt")}));

    QDir().mkpath(dir.path() + QStringLiteral("/visited"));
    RecentItems::addLocation(dir.path() + QStringLiteral("/visited"));
    const QStringList locations = RecentItems::locations();
    QCOMPARE(locations.value(0), dir.path() + QStringLiteral("/visited"));
    QVERIFY(locations.contains(dir.path()));
    QCOMPARE(locations.count(dir.path()), 1);

    QFile::remove(xbel);
    QDir(dataHome() + QStringLiteral("/RecentDocuments")).removeRecursively();
    QVERIFY(RecentItems::files().isEmpty());
}

void FeaturesTest::recentListsInBrowser() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/recent.txt"));
    write(dataHome() + QStringLiteral("/recently-used.xbel"),
          QStringLiteral("<xbel><bookmark href=\"file://%1/recent.txt\" "
                         "visited=\"2026-11-01T00:00:00Z\"/></xbel>")
              .arg(dir.path())
              .toUtf8());
    QDir().mkpath(dir.path() + QStringLiteral("/somewhere"));

    BrowserTab tab(dir.path());
    tab.navigateTo(dir.path() + QStringLiteral("/somewhere"));
    tab.browser()->showRecentFiles();
    QCOMPARE(tab.browser()->listKind(), FileBrowser::ListKind::RecentFiles);
    QCOMPARE(listPaths(*tab.browser()), QStringList{dir.path() + QStringLiteral("/recent.txt")});
    QCOMPARE(tab.browser()->statusText(), QStringLiteral("1 item"));

    tab.browser()->showRecentLocations();
    QVERIFY(listPaths(*tab.browser()).contains(dir.path() + QStringLiteral("/somewhere")));
    // Clicking the current folder from the list just closes it.
    QVERIFY(tab.navigateTo(dir.path() + QStringLiteral("/somewhere")));
    QVERIFY(!tab.browser()->isShowingList());
    QFile::remove(dataHome() + QStringLiteral("/recently-used.xbel"));
}

// --- trash -------------------------------------------------------------------

void FeaturesTest::trashRestoreAndEmpty() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/sub/keep me.txt"), "precious");
    QString trashed;
    QVERIFY(QFile::moveToTrash(dir.path() + QStringLiteral("/sub/keep me.txt"), &trashed));
    QVERIFY(Trash::isTrashedItem(trashed));
    QVERIFY(Trash::isTrashFolder(QFileInfo(trashed).absolutePath()));
    QVERIFY(!Trash::isTrashFolder(dir.path()));
    QVERIFY(!Trash::isEmpty());
    QCOMPARE(Trash::originalPath(trashed), dir.path() + QStringLiteral("/sub/keep me.txt"));

    // Restoring recreates the folder and never overwrites.
    QDir(dir.path() + QStringLiteral("/sub")).removeRecursively();
    QStringList restored;
    QVERIFY(Trash::restore({trashed}, &restored).isEmpty());
    QCOMPARE(restored, QStringList{dir.path() + QStringLiteral("/sub/keep me.txt")});
    QCOMPARE(read(restored.constFirst()), QByteArray("precious"));
    QVERIFY(!QFileInfo::exists(trashed));

    QVERIFY(QFile::moveToTrash(restored.constFirst(), &trashed));
    write(dir.path() + QStringLiteral("/sub/keep me.txt"), "new one");
    restored.clear();
    QVERIFY(Trash::restore({trashed}, &restored).isEmpty());
    QCOMPARE(restored, QStringList{dir.path() + QStringLiteral("/sub/keep me (2).txt")});
    QCOMPARE(read(dir.path() + QStringLiteral("/sub/keep me.txt")), QByteArray("new one"));

    // Empty Trash asks first; Cancel keeps everything.
    QVERIFY(QFile::moveToTrash(restored.constFirst(), &trashed));
    TestSupport::respondToNext<QMessageBox>(
        [](QMessageBox* box) { box->button(QMessageBox::Cancel)->click(); });
    QVERIFY(!FileDialogs::emptyTrash(nullptr));
    QVERIFY(QFileInfo::exists(trashed));
    QString question;
    TestSupport::respondToNext<QMessageBox>([&question](QMessageBox* box) {
        question = box->text();
        for (QAbstractButton* button : box->buttons()) {
            if (button->text() == QStringLiteral("Empty Trash")) {
                button->click();
            }
        }
    });
    QVERIFY(FileDialogs::emptyTrash(nullptr));
    QVERIFY(JobManager::instance().waitForIdle());
    QVERIFY(question.contains(QStringLiteral("Permanently delete")));
    QVERIFY(Trash::isEmpty());
    QVERIFY(!QFileInfo::exists(trashed));
}

void FeaturesTest::trashMenusAndBar() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/doc.txt"), "doc");
    QString trashed;
    QVERIFY(QFile::moveToTrash(dir.path() + QStringLiteral("/doc.txt"), &trashed));
    const QString trashFolder = QFileInfo(trashed).absolutePath();

    FileBrowser browser(trashFolder);
    QVERIFY(browser.isInTrash());
    QTRY_VERIFY(browser.model()->index(trashed).isValid());
    auto* bar = browser.findChild<QWidget*>(QStringLiteral("infoBar"));
    QVERIFY(bar != nullptr);
    QVERIFY(!bar->isHidden());
    QVERIFY(browser.findChild<QPushButton*>(QStringLiteral("infoPrimary"))->text() ==
            QStringLiteral("Empty Trash"));

    select(browser, {QFileInfo(trashed).fileName()});
    QMenu menu;
    browser.populateContextMenu(&menu, true);
    const QStringList entries = texts(&menu);
    QVERIFY(entries.contains(QStringLiteral("Restore")));
    QVERIFY(entries.contains(QStringLiteral("Delete Permanently")));
    QVERIFY(!entries.contains(QStringLiteral("Move to Trash")));

    QMenu background;
    browser.populateContextMenu(&background, false);
    QVERIFY(texts(&background).contains(QStringLiteral("Empty Trash")));

    browser.restoreSelected();
    QCOMPARE(read(dir.path() + QStringLiteral("/doc.txt")), QByteArray("doc"));
    // Restoring can be undone (back into the Trash).
    QVERIFY(UndoManager::instance().canUndo());
    QVERIFY(UndoManager::instance().undo().isEmpty());
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/doc.txt")));

    // The bar disappears outside the Trash.
    browser.setDirectory(dir.path());
    QVERIFY(bar->isHidden());
}

// --- undo --------------------------------------------------------------------

void FeaturesTest::undoRedoFileOperations() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/a.txt"), "a");
    write(dir.path() + QStringLiteral("/b.txt"), "b");
    QDir().mkpath(dir.path() + QStringLiteral("/target"));
    FileBrowser browser(dir.path());
    waitForRows(browser, 3);
    UndoManager& undo = UndoManager::instance();

    // Rename.
    select(browser, {QStringLiteral("a.txt")});
    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        dialog->setTextValue(QStringLiteral("renamed.txt"));
        dialog->accept();
    });
    browser.renameSelected();
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/renamed.txt")));
    QCOMPARE(undo.undoText(), QStringLiteral("Undo: Rename"));
    QVERIFY(undo.undo().isEmpty());
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/a.txt")));
    QVERIFY(undo.canRedo());
    QVERIFY(undo.redo().isEmpty());
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/renamed.txt")));
    QVERIFY(undo.undo().isEmpty());

    // New folder: undo moves it to the Trash, redo brings it back.
    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        dialog->setTextValue(QStringLiteral("Fresh"));
        dialog->accept();
    });
    browser.createFolder();
    QVERIFY(QFileInfo(dir.path() + QStringLiteral("/Fresh")).isDir());
    QVERIFY(undo.undo().isEmpty());
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/Fresh")));
    QVERIFY(undo.redo().isEmpty());
    QVERIFY(QFileInfo(dir.path() + QStringLiteral("/Fresh")).isDir());

    // Move to Trash.
    waitForRows(browser, 4);
    select(browser, {QStringLiteral("b.txt")});
    browser.moveSelectedToTrash();
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/b.txt")));
    QCOMPARE(undo.undoText(), QStringLiteral("Undo: Move to Trash"));
    QVERIFY(undo.undo().isEmpty());
    QCOMPARE(read(dir.path() + QStringLiteral("/b.txt")), QByteArray("b"));

    // Copy and move jobs.
    QVERIFY(browser.transfer({dir.path() + QStringLiteral("/a.txt")},
                             dir.path() + QStringLiteral("/target"),
                             FileOps::Mode::Copy));
    QVERIFY(JobManager::instance().waitForIdle());
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/target/a.txt")));
    QCOMPARE(undo.undoText(), QStringLiteral("Undo: Copy"));
    QVERIFY(undo.undo().isEmpty());
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/target/a.txt")));
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/a.txt")));

    QVERIFY(browser.transfer({dir.path() + QStringLiteral("/b.txt")},
                             dir.path() + QStringLiteral("/target"),
                             FileOps::Mode::Move));
    QVERIFY(JobManager::instance().waitForIdle());
    QCOMPARE(undo.undoText(), QStringLiteral("Undo: Move"));
    QVERIFY(undo.undo().isEmpty());
    QCOMPARE(read(dir.path() + QStringLiteral("/b.txt")), QByteArray("b"));
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/target/b.txt")));

    // Undo never overwrites something new in the way.
    QVERIFY(undo.redo().isEmpty());
    write(dir.path() + QStringLiteral("/b.txt"), "someone else");
    QVERIFY(!undo.undo().isEmpty());
    QCOMPARE(read(dir.path() + QStringLiteral("/b.txt")), QByteArray("someone else"));
}

// --- window ------------------------------------------------------------------

void FeaturesTest::splitViewPanes() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/left/file.txt"), "left");
    QDir().mkpath(dir.path() + QStringLiteral("/right"));
    MainWindow window({dir.path() + QStringLiteral("/left")});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!window.isSplit());
    BrowserTab* left = window.currentBrowserTab();

    window.toggleSplit();
    QVERIFY(window.isSplit());
    QCOMPARE(window.currentPanes().size(), 2);
    BrowserTab* right = window.currentBrowserTab();
    QVERIFY(right != left);
    QCOMPARE(right->currentPath(), left->currentPath());
    QCOMPARE(window.browserTabAt(0), right);

    // Navigating the active pane leaves the other one alone.
    QVERIFY(window.navigateCurrentTab(dir.path() + QStringLiteral("/right")));
    QCOMPARE(right->currentPath(), dir.path() + QStringLiteral("/right"));
    QCOMPARE(left->currentPath(), dir.path() + QStringLiteral("/left"));
    QCOMPARE(window.pathBar()->path(), dir.path() + QStringLiteral("/right"));

    // Focusing the left pane makes it active.
    left->browser()->activeView()->setFocus();
    QTRY_COMPARE(window.currentBrowserTab(), left);
    QCOMPARE(window.pathBar()->path(), dir.path() + QStringLiteral("/left"));

    // Copy to the other pane.
    waitForRows(*left->browser(), 1);
    select(*left->browser(), {QStringLiteral("file.txt")});
    QMenu menu;
    left->browser()->populateContextMenu(&menu, true);
    QVERIFY(texts(&menu).contains(QStringLiteral("Copy to Other Pane")));
    left->browser()->copyToOtherPane();
    QVERIFY(JobManager::instance().waitForIdle());
    QCOMPARE(read(dir.path() + QStringLiteral("/right/file.txt")), QByteArray("left"));

    // F3 closes the other pane and keeps the active one.
    window.toggleSplit();
    QVERIFY(!window.isSplit());
    QCOMPARE(window.currentBrowserTab(), left);

    // Each tab can be split on its own.
    window.createTab(dir.path());
    QVERIFY(!window.isSplit());
    QCOMPARE(window.tabWidget()->count(), 2);
}

void FeaturesTest::mainMenuEntries() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/one.txt"));
    MainWindow window({dir.path()});
    window.populateMainMenu();
    QStringList entries = texts(window.mainMenu());
    for (const QString& expected : {QStringLiteral("Create New > Folder…"),
                                    QStringLiteral("Create New > Text File…"),
                                    QStringLiteral("Select Files and Folders"),
                                    QStringLiteral("Actions"),
                                    QStringLiteral("Undo"),
                                    QStringLiteral("Redo"),
                                    QStringLiteral("Filter…"),
                                    QStringLiteral("Search…"),
                                    QStringLiteral("New Window"),
                                    QStringLiteral("New Tab"),
                                    QStringLiteral("Open Terminal"),
                                    QStringLiteral("Split View"),
                                    QStringLiteral("Show Panels > Places"),
                                    QStringLiteral("Show Panels > Status Bar"),
                                    QStringLiteral("View > Sort By > Size"),
                                    QStringLiteral("View > Zoom In"),
                                    QStringLiteral("Go > Recent Files"),
                                    QStringLiteral("Go > Trash"),
                                    QStringLiteral("Go > Connect to Server…"),
                                    QStringLiteral("Configure > Keyboard Shortcuts…"),
                                    QStringLiteral("Help > About Fylix"),
                                    QStringLiteral("Quit")}) {
        QVERIFY2(entries.contains(expected),
                 qPrintable(expected + QStringLiteral(" missing:\n") + entries.join('\n')));
    }

    BrowserTab* tab = window.currentBrowserTab();
    waitForRows(*tab->browser(), 1);
    select(*tab->browser(), {QStringLiteral("one.txt")});
    window.populateMainMenu();
    entries = texts(window.mainMenu());
    QVERIFY(entries.contains(QStringLiteral("Actions for \"one.txt\" > Copy")));

    // Places (F9) hides the sidebar.
    QAction* places = window.findChild<QAction*>(QStringLiteral("placesAction"));
    places->trigger();
    QVERIFY(window.sidebar()->isHidden() || !window.sidebar()->isVisibleTo(&window));
    places->trigger();

    // New Window opens another window on the same folder.
    window.findChild<QAction*>(QStringLiteral("newWindowAction"))->trigger();
    MainWindow* other = nullptr;
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (auto* candidate = qobject_cast<MainWindow*>(widget);
            candidate != nullptr && candidate != &window) {
            other = candidate;
        }
    }
    QVERIFY(other != nullptr);
    QCOMPARE(other->currentBrowserTab()->currentPath(), dir.path());
    other->close();
}

void FeaturesTest::filterZoomSortSelectionMode() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/Report.pdf"), QByteArray(10, 'x'));
    write(dir.path() + QStringLiteral("/photo.jpg"), QByteArray(1000, 'x'));
    write(dir.path() + QStringLiteral("/notes.md"), QByteArray(100, 'x'));
    FileBrowser browser(dir.path());
    waitForRows(browser, 3);

    browser.setNameFilter(QStringLiteral("REP"));
    waitForRows(browser, 1);
    browser.setNameFilter(QString());
    waitForRows(browser, 3);

    browser.setZoomLevel(3);
    QCOMPARE(browser.zoomLevel(), 3);
    QCOMPARE(browser.findChild<QListView*>(QStringLiteral("iconFileView"))->iconSize(),
             QSize(96, 96));
    browser.setZoomLevel(99);
    QCOMPARE(browser.zoomLevel(), FileBrowser::MaximumZoom);

    browser.setSort(1, Qt::DescendingOrder);
    QCOMPARE(browser.sortColumn(), 1);
    const QModelIndex root = browser.model()->index(dir.path());
    QTRY_COMPARE(browser.model()->fileName(browser.model()->index(0, 0, root)),
                 QStringLiteral("photo.jpg"));

    browser.setSelectionModeEnabled(true);
    QCOMPARE(browser.activeView()->selectionMode(), QAbstractItemView::MultiSelection);
    browser.setSelectionModeEnabled(false);
    QCOMPARE(browser.activeView()->selectionMode(), QAbstractItemView::ExtendedSelection);
}

void FeaturesTest::createNewMenu() {
    QTemporaryDir dir;
    // Templates come from XDG_TEMPLATES_DIR in user-dirs.dirs.
    const QString templates = dir.path() + QStringLiteral("/My Templates");
    write(templates + QStringLiteral("/Spreadsheet.ods"), "ods-template");
    write(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
              QStringLiteral("/user-dirs.dirs"),
          QStringLiteral("XDG_TEMPLATES_DIR=\"%1\"\n").arg(templates).toUtf8());
    QCOMPARE(FileBrowser::templatesFolder(), templates);

    const QString work = dir.path() + QStringLiteral("/work");
    QDir().mkpath(work);
    FileBrowser browser(work);
    QMenu menu;
    browser.populateCreateMenu(&menu);
    const QStringList entries = texts(&menu);
    QVERIFY(entries.contains(QStringLiteral("Spreadsheet…")));
    QVERIFY(entries.contains(QStringLiteral("Link to Location (URL)…")));

    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        QCOMPARE(dialog->textValue(), QStringLiteral("Spreadsheet.ods"));
        dialog->accept();
    });
    browser.createFromTemplate(templates + QStringLiteral("/Spreadsheet.ods"));
    QCOMPARE(read(work + QStringLiteral("/Spreadsheet.ods")), QByteArray("ods-template"));

    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        QCOMPARE(dialog->textValue(), QStringLiteral("New Text File.txt"));
        dialog->accept();
    });
    browser.createTextFile();
    QVERIFY(QFileInfo(work + QStringLiteral("/New Text File.txt")).isFile());

    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        dialog->setTextValue(QStringLiteral("https://example.org/docs"));
        dialog->accept();
    });
    QTimer::singleShot(300, this, []() {
        TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) { dialog->accept(); });
    });
    browser.createLinkToLocation();
    const QByteArray link = read(work + QStringLiteral("/example.org.desktop"));
    QVERIFY2(link.contains("Type=Link") && link.contains("URL=https://example.org/docs"),
             link.constData());

    TestSupport::respondToNext<QInputDialog>([templates](QInputDialog* dialog) {
        dialog->setTextValue(templates);
        dialog->accept();
    });
    QTimer::singleShot(300, this, []() {
        TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) { dialog->accept(); });
    });
    browser.createLinkToFile();
    QVERIFY(QFileInfo(work + QStringLiteral("/My Templates")).isSymLink());
}

// --- network and devices -----------------------------------------------------

void FeaturesTest::networkHelpers() {
    QCOMPARE(Network::normalizeUrl(QStringLiteral("nas/media")), QStringLiteral("smb://nas/media"));
    QCOMPARE(Network::normalizeUrl(QStringLiteral("\\\\NAS\\Media Share")),
             QStringLiteral("smb://nas/Media Share")); // host names are case-insensitive
    QCOMPARE(Network::normalizeUrl(QStringLiteral("//server/share")),
             QStringLiteral("smb://server/share"));
    QCOMPARE(Network::normalizeUrl(QStringLiteral("ssh://me@pi:2222/home")),
             QStringLiteral("sftp://me@pi:2222/home"));
    QCOMPARE(Network::normalizeUrl(QStringLiteral("webdavs://cloud.example.org/dav")),
             QStringLiteral("davs://cloud.example.org/dav"));
    QVERIFY(Network::normalizeUrl(QStringLiteral("   ")).isEmpty());
    QVERIFY(Network::normalizeUrl(QStringLiteral("smb://")).isEmpty());

    Network::savePlace({QStringLiteral("NAS"), QStringLiteral("smb://nas/media")});
    Network::savePlace({QStringLiteral("Pi"), QStringLiteral("sftp://pi/")});
    Network::savePlace({QStringLiteral("NAS again"), QStringLiteral("smb://nas/media")});
    QCOMPARE(Network::savedPlaces().size(), 2);
    QCOMPARE(Network::savedPlaces().constLast().label, QStringLiteral("NAS again"));
    Network::removePlace(QStringLiteral("sftp://pi/"));
    QCOMPARE(Network::savedPlaces().size(), 1);

    // Without any helper the error says what to install.
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", "/nonexistent");
    QString error;
    bool done = false;
    QObject context;
    Network::connectTo(QStringLiteral("smb://nowhere.invalid/x"),
                       {},
                       {},
                       &context,
                       [&](const QString& local, const QString& message) {
                           done = true;
                           QVERIFY(local.isEmpty());
                           error = message;
                       });
    QTRY_VERIFY_WITH_TIMEOUT(done, 20000);
    qputenv("PATH", path);
    QVERIFY(!error.isEmpty());
}

void FeaturesTest::devicesAndSidebarSections() {
    DeviceManager& devices = DeviceManager::instance();
    devices.refresh();
    QSignalSpy changed(&devices, &DeviceManager::devicesChanged);
    QTest::qWait(300);
    const QList<Device> list = devices.devices();
    QVERIFY(!list.isEmpty());
    // The system disk is always listed, with its usage.
    QCOMPARE(list.constFirst().mountPath, QStringLiteral("/"));
    QVERIFY(list.constFirst().bytesTotal > 0);
    QVERIFY(!isUserVisibleMount(QStringLiteral("/boot/efi"), "vfat"));
    QVERIFY(isUserVisibleMount(QStringLiteral("/run/media/me/USB"), "exfat"));

    Sidebar sidebar;
    QStringList sections;
    for (int index = 0; index < sidebar.topLevelItemCount(); ++index) {
        sections.append(sidebar.topLevelItem(index)->text(0));
    }
    QCOMPARE(sections, (QStringList{"Places", "Bookmarks", "Remote", "Recent", "Devices"}));
    QCOMPARE(sidebar.remoteSection()->child(0)->text(0), QStringLiteral("Network"));
    QCOMPARE(sidebar.recentSection()->childCount(), 2);
    QVERIFY(sidebar.devicesSection()->childCount() >= 1);
    QCOMPARE(sidebar.devicesSection()->child(0)->text(0).isEmpty(), false);

    QSignalSpy recent(&sidebar, &Sidebar::recentRequested);
    emit sidebar.itemClicked(sidebar.recentSection()->child(1), 0);
    QCOMPARE(recent.count(), 1);
    QCOMPARE(recent.constFirst().constFirst().toBool(), false);

    QSignalSpy opened(&sidebar, &Sidebar::locationActivated);
    emit sidebar.itemClicked(sidebar.devicesSection()->child(0), 0);
    QCOMPARE(opened.count(), 1);
    QCOMPARE(opened.constFirst().constFirst().toString(), QStringLiteral("/"));

    // Saved network places appear under Remote.
    Network::savePlace({QStringLiteral("Media NAS"), QStringLiteral("smb://nas/media")});
    sidebar.refreshDevices();
    bool found = false;
    for (int index = 0; index < sidebar.remoteSection()->childCount(); ++index) {
        found =
            found || sidebar.remoteSection()->child(index)->text(0) == QStringLiteral("Media NAS");
    }
    QVERIFY(found);
}

QTEST_MAIN(FeaturesTest)
#include "tst_features.moc"
