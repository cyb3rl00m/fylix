#include "TestSupport.h"
#include "ui/Sidebar.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QMimeData>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>
#include <memory>

class SidebarTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();

    void acceptsExternalFolderDrags();
    void rejectsFileDrags();
    void droppingFolderAddsBookmark();
    void builtInItemsCannotBeDraggedOrNested();
    void bookmarksPersistAcrossInstances();
    void duplicateBookmarksAreIgnored();
    void missingBookmarkFoldersAreKept();
    void activatingItemEmitsPath();
    void filtersSystemVolumes_data();
    void filtersSystemVolumes();

  private:
    static std::unique_ptr<QMimeData> urlsMime(const QStringList& paths);
};

void SidebarTest::initTestCase() {
    TestSupport::isolateSettings();
}

void SidebarTest::init() {
    TestSupport::clearSettings();
}

std::unique_ptr<QMimeData> SidebarTest::urlsMime(const QStringList& paths) {
    auto mime = std::make_unique<QMimeData>();
    QList<QUrl> urls;
    for (const QString& path : paths) {
        urls.append(QUrl::fromLocalFile(path));
    }
    mime->setUrls(urls);
    return mime;
}

void SidebarTest::acceptsExternalFolderDrags() {
    // Regression: QTreeWidget only accepts its own mime type, so folders dragged
    // from the file view were rejected before reaching dropEvent.
    QTemporaryDir directory;
    Sidebar sidebar;
    const auto mime = urlsMime({directory.path()});

    QDragEnterEvent event(QPoint(10, 10),
                          Qt::CopyAction | Qt::MoveAction | Qt::LinkAction,
                          mime.get(),
                          Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(sidebar.viewport(), &event);
    QVERIFY(event.isAccepted());
}

void SidebarTest::rejectsFileDrags() {
    QTemporaryDir directory;
    const QString file = QDir(directory.path()).filePath(QStringLiteral("f.txt"));
    QFile handle(file);
    QVERIFY(handle.open(QIODevice::WriteOnly));
    handle.close();

    Sidebar sidebar;
    const auto mime = urlsMime({file});
    QDragEnterEvent event(QPoint(10, 10),
                          Qt::CopyAction | Qt::LinkAction,
                          mime.get(),
                          Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(sidebar.viewport(), &event);
    QVERIFY(!event.isAccepted());
}

void SidebarTest::droppingFolderAddsBookmark() {
    QTemporaryDir directory;
    Sidebar sidebar;
    const auto mime = urlsMime({directory.path()});

    // Qt delivers a drop only to the widget that accepted the drag-enter.
    QDragEnterEvent enter(QPoint(10, 10),
                          Qt::CopyAction | Qt::LinkAction,
                          mime.get(),
                          Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(sidebar.viewport(), &enter);
    QVERIFY(enter.isAccepted());

    QDropEvent event(QPointF(10, 10),
                     Qt::CopyAction | Qt::LinkAction,
                     mime.get(),
                     Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(sidebar.viewport(), &event);

    QVERIFY(event.isAccepted());
    // The source must never be asked to delete what was dragged.
    QCOMPARE(event.dropAction(), Qt::LinkAction);
    QCOMPARE(sidebar.bookmarkPaths(), QStringList{QDir::cleanPath(directory.path())});
}

void SidebarTest::builtInItemsCannotBeDraggedOrNested() {
    // Regression: "Home" and other locations could be dragged into Bookmarks
    // (removing them from Locations), and bookmarks could be dropped onto other
    // items and then vanish from the saved list.
    QTemporaryDir directory;
    Sidebar sidebar;
    QVERIFY(sidebar.addBookmark(directory.path()));

    QVERIFY(!(sidebar.invisibleRootItem()->flags() & Qt::ItemIsDropEnabled));

    for (int section = 0; section < sidebar.topLevelItemCount(); ++section) {
        QTreeWidgetItem* sectionItem = sidebar.topLevelItem(section);
        QVERIFY(!(sectionItem->flags() & Qt::ItemIsDragEnabled));

        const bool isBookmarks = sectionItem == sidebar.bookmarksSection();
        QCOMPARE(bool(sectionItem->flags() & Qt::ItemIsDropEnabled), isBookmarks);

        for (int child = 0; child < sectionItem->childCount(); ++child) {
            const Qt::ItemFlags flags = sectionItem->child(child)->flags();
            QVERIFY(!(flags & Qt::ItemIsDropEnabled));
            QCOMPARE(bool(flags & Qt::ItemIsDragEnabled), isBookmarks);
        }
    }
}

void SidebarTest::bookmarksPersistAcrossInstances() {
    QTemporaryDir first;
    QTemporaryDir second;
    {
        Sidebar sidebar;
        QVERIFY(sidebar.addBookmark(first.path(), QStringLiteral("First")));
        QVERIFY(sidebar.addBookmark(second.path()));
    }

    Sidebar reloaded;
    QCOMPARE(reloaded.bookmarkPaths(),
             (QStringList{QDir::cleanPath(first.path()), QDir::cleanPath(second.path())}));
    QCOMPARE(reloaded.bookmarksSection()->child(0)->text(0), QStringLiteral("First"));
}

void SidebarTest::duplicateBookmarksAreIgnored() {
    QTemporaryDir directory;
    Sidebar sidebar;
    QVERIFY(sidebar.addBookmark(directory.path()));
    QVERIFY(!sidebar.addBookmark(directory.path() + QStringLiteral("/")));
    QVERIFY(!sidebar.addBookmark(QStringLiteral("/no/such/dir")));
    QCOMPARE(sidebar.bookmarkPaths().size(), 1);
}

void SidebarTest::missingBookmarkFoldersAreKept() {
    // Regression: a bookmark to an unmounted drive was dropped on load and then
    // erased from the config by the next save.
    {
        QSettings settings;
        settings.setValue(QStringLiteral("bookmarks/paths"),
                          QStringList{QStringLiteral("/media/usb-stick/photos")});
        settings.setValue(QStringLiteral("bookmarks/labels"),
                          QStringList{QStringLiteral("Photos")});
    }

    QTemporaryDir directory;
    {
        Sidebar sidebar;
        QCOMPARE(sidebar.bookmarkPaths(), QStringList{QStringLiteral("/media/usb-stick/photos")});
        QVERIFY(sidebar.addBookmark(directory.path())); // triggers a save
    }

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("bookmarks/paths")).toStringList(),
             (QStringList{QStringLiteral("/media/usb-stick/photos"),
                          QDir::cleanPath(directory.path())}));
}

void SidebarTest::activatingItemEmitsPath() {
    QTemporaryDir directory;
    Sidebar sidebar;
    QVERIFY(sidebar.addBookmark(directory.path()));
    QSignalSpy spy(&sidebar, &Sidebar::locationActivated);

    QTreeWidgetItem* bookmark = sidebar.bookmarksSection()->child(0);
    emit sidebar.itemClicked(bookmark, 0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QDir::cleanPath(directory.path()));

    // Section headers do nothing.
    emit sidebar.itemClicked(sidebar.bookmarksSection(), 0);
    QCOMPARE(spy.count(), 1);
}

void SidebarTest::filtersSystemVolumes_data() {
    QTest::addColumn<QString>("path");
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<bool>("visible");

    QTest::newRow("usb") << QStringLiteral("/media/alex/USB") << QByteArray("vfat") << true;
    QTest::newRow("udisks") << QStringLiteral("/run/media/alex/Data") << QByteArray("ext4") << true;
    QTest::newRow("mnt") << QStringLiteral("/mnt/backup") << QByteArray("btrfs") << true;
    // /home is reachable through "Home"; btrfs subvolumes of the system disk
    // (CachyOS, Arch, openSUSE) are not drives.
    QTest::newRow("home-partition") << QStringLiteral("/home") << QByteArray("ext4") << false;
    QTest::newRow("btrfs-root-subvol") << QStringLiteral("/root") << QByteArray("btrfs") << false;
    QTest::newRow("btrfs-srv") << QStringLiteral("/srv") << QByteArray("btrfs") << false;
    QTest::newRow("btrfs-var-cache")
        << QStringLiteral("/var/cache") << QByteArray("btrfs") << false;
    QTest::newRow("btrfs-var-log") << QStringLiteral("/var/log") << QByteArray("btrfs") << false;
    QTest::newRow("drive-in-home")
        << QStringLiteral("/home/alex/Games") << QByteArray("ext4") << true;
    QTest::newRow("root") << QStringLiteral("/") << QByteArray("ext4") << false;
    QTest::newRow("snap") << QStringLiteral("/snap/core22/1380") << QByteArray("squashfs") << false;
    QTest::newRow("snap-fuse") << QStringLiteral("/snap/x/1") << QByteArray("fuse.snapfuse")
                               << false;
    QTest::newRow("efi") << QStringLiteral("/boot/efi") << QByteArray("vfat") << false;
    QTest::newRow("boot") << QStringLiteral("/boot") << QByteArray("ext4") << false;
    QTest::newRow("docker") << QStringLiteral("/var/lib/docker/overlay2/x/merged")
                            << QByteArray("overlay") << false;
    QTest::newRow("run-user") << QStringLiteral("/run/user/1000/doc") << QByteArray("fuse.portal")
                              << false;
    QTest::newRow("tmpfs") << QStringLiteral("/tmp") << QByteArray("tmpfs") << false;
    QTest::newRow("bootstrap-lookalike")
        << QStringLiteral("/bootstrap") << QByteArray("ext4") << true;
}

void SidebarTest::filtersSystemVolumes() {
    QFETCH(QString, path);
    QFETCH(QByteArray, type);
    QFETCH(bool, visible);

    QCOMPARE(Sidebar::isUserVisibleVolume(path, type), visible);
}

QTEST_MAIN(SidebarTest)

#include "tst_sidebar.moc"
