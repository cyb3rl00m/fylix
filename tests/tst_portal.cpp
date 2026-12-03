#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "mainwindow/MainWindow.h"
#include "platform/Devices.h"
#include "platform/Portal.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/FileChooserDialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDragEnterEvent>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using Portal::Filter;
using Portal::FilterPattern;

namespace {

Filter filter(const QString& name, const QList<FilterPattern>& patterns) {
    return Filter{name, patterns};
}

const QList<Filter> imageFilters = {
    filter(QStringLiteral("JPEG image"),
           {{0, QStringLiteral("*.jpg")}, {1, QStringLiteral("image/jpeg")}}),
    filter(QStringLiteral("PNG image"), {{0, QStringLiteral("*.png")}}),
};

void touch(const QString& path) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}

template <typename T> T* findTopLevel() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (auto* found = qobject_cast<T*>(widget); found != nullptr && found->isVisible()) {
            return found;
        }
    }
    return nullptr;
}

// Stands in for Ark's drag source object.
class FakeArk final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.ark.DndExtract")

  public:
    QStringList folders;

  public slots:
    void extractSelectedFilesTo(const QString& path) {
        folders.append(path);
    }
};

} // namespace

class PortalTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void portalsConfigEditing();
    void mimeFiltersBecomeGlobs();
    void saveDialogNamesAndTypes();
    void saveDialogAsksBeforeReplacing();
    void openDialogFiltersAndPicks();
    void saveFilesNeverOverwrites();
    void dbusSaveOpenAndClose();
    void showItemsOpensWindow();
    void integrationToggleWritesFiles();
    void dropFromArkExtracts();

  private:
    QTemporaryDir m_dir;
    QTemporaryDir m_busDir;
    QProcess m_bus;
    QString m_busAddress;
};

void PortalTest::initTestCase() {
    TestSupport::isolateSettings();
    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    DeviceManager::instance().setUseDBus(false); // no system services in tests
    Portal::registerTypes();
    // A private session bus, set before anything connects to the real one.
    if (!QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) {
        m_bus.start(
            QStringLiteral("dbus-daemon"),
            {QStringLiteral("--session"),
             QStringLiteral("--nofork"),
             QStringLiteral("--print-address"),
             QStringLiteral("--address=unix:path=") + m_busDir.path() + QStringLiteral("/bus")});
        QVERIFY(m_bus.waitForReadyRead(5000));
        m_busAddress = QString::fromUtf8(m_bus.readLine().trimmed());
        qputenv("DBUS_SESSION_BUS_ADDRESS", m_busAddress.toUtf8());
    }
}

void PortalTest::cleanupTestCase() {
    m_bus.kill();
    m_bus.waitForFinished(3000);
}

void PortalTest::init() {
    TestSupport::clearSettings();
}

void PortalTest::portalsConfigEditing() {
    const QString kde =
        QStringLiteral("[preferred]\ndefault=kde\norg.freedesktop.impl.portal.Settings=kde;gtk\n");
    const QString on = Portal::editedPortalsConfig(kde, true);
    QCOMPARE(on,
             QStringLiteral("[preferred]\norg.freedesktop.impl.portal.FileChooser=fylix;kde\n"
                            "default=kde\norg.freedesktop.impl.portal.Settings=kde;gtk\n"));
    // Enabling twice keeps one entry; disabling gives back the original.
    QCOMPARE(Portal::editedPortalsConfig(on, true), on);
    QCOMPARE(Portal::editedPortalsConfig(on, false), kde);
    // A file without [preferred] gets one.
    QCOMPARE(Portal::editedPortalsConfig(QString(), true),
             QStringLiteral(
                 "[preferred]\norg.freedesktop.impl.portal.FileChooser=fylix;kde\ndefault=kde\n"));
    // Another app's choice is replaced, not duplicated.
    const QString other =
        QStringLiteral("[preferred]\ndefault=kde\norg.freedesktop.impl.portal.FileChooser=gtk\n");
    QVERIFY(!Portal::editedPortalsConfig(other, true).contains(QStringLiteral("=gtk")));
}

void PortalTest::mimeFiltersBecomeGlobs() {
    const QStringList jpeg = Portal::globsFor(imageFilters.at(0));
    QCOMPARE(jpeg.constFirst(), QStringLiteral("*.jpg"));
    QVERIFY(jpeg.contains(QStringLiteral("*.jpeg")));
    QCOMPARE(jpeg.count(QStringLiteral("*.jpg")), 1);
    const QStringList images =
        Portal::globsFor(filter(QStringLiteral("Images"), {{1, QStringLiteral("image/*")}}));
    QVERIFY(images.contains(QStringLiteral("*.png")));
    QVERIFY(images.contains(QStringLiteral("*.gif")));
    QVERIFY(!images.contains(QStringLiteral("*.txt")));
}

void PortalTest::saveDialogNamesAndTypes() {
    FileChooserDialog dialog(FileChooserDialog::Mode::Save);
    dialog.setFilters(imageFilters, 0);
    dialog.setCurrentFolder(m_dir.path());
    dialog.setCurrentName(QStringLiteral("photo.jpg"));
    dialog.show();
    QCOMPARE(dialog.nameField()->selectedText(), QStringLiteral("photo"));
    QTRY_COMPARE(dialog.browser()->currentPath(), m_dir.path());

    // Picking PNG switches the extension.
    dialog.filterBox()->setCurrentIndex(1);
    QCOMPARE(dialog.nameField()->text(), QStringLiteral("photo.png"));

    // No extension typed: the type's is added.
    dialog.nameField()->setText(QStringLiteral("whale"));
    dialog.tryAccept();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.selectedFiles(), QStringList{m_dir.filePath(QStringLiteral("whale.png"))});
    QCOMPARE(dialog.currentFilter(), 1);

    // A folder name opens the folder instead of saving.
    QDir(m_dir.path()).mkdir(QStringLiteral("pictures"));
    FileChooserDialog second(FileChooserDialog::Mode::Save);
    second.setCurrentFolder(m_dir.path());
    second.nameField()->setText(QStringLiteral("pictures"));
    second.tryAccept();
    QVERIFY(second.selectedFiles().isEmpty());
    QTRY_COMPARE(second.browser()->currentPath(), m_dir.filePath(QStringLiteral("pictures")));
    QVERIFY(second.nameField()->text().isEmpty());
}

void PortalTest::saveDialogAsksBeforeReplacing() {
    const QString existing = m_dir.filePath(QStringLiteral("taken.txt"));
    touch(existing);
    FileChooserDialog dialog(FileChooserDialog::Mode::Save);
    dialog.setCurrentFolder(m_dir.path());
    dialog.setCurrentName(QStringLiteral("taken.txt"));
    dialog.show();

    TestSupport::respondToNext<QMessageBox>([](QMessageBox* box) { box->reject(); });
    dialog.tryAccept();
    QVERIFY(dialog.selectedFiles().isEmpty());
    QVERIFY(dialog.isVisible());

    TestSupport::respondToNext<QMessageBox>([](QMessageBox* box) {
        for (QAbstractButton* button : box->buttons()) {
            if (button->text() == QStringLiteral("Replace")) {
                button->click();
            }
        }
    });
    dialog.tryAccept();
    QCOMPARE(dialog.selectedFiles(), QStringList{existing});
}

void PortalTest::openDialogFiltersAndPicks() {
    QTemporaryDir folder;
    for (const char* name : {"a.jpg", "b.png", "c.txt"}) {
        touch(folder.filePath(QString::fromLatin1(name)));
    }
    QDir(folder.path()).mkdir(QStringLiteral("sub"));

    FileChooserDialog dialog(FileChooserDialog::Mode::Open);
    dialog.setMultiple(true);
    dialog.setFilters(imageFilters, 0);
    dialog.setCurrentFolder(folder.path());
    dialog.show();
    FileBrowser* files = dialog.browser();
    QTRY_COMPARE(files->model()->rowCount(files->model()->index(folder.path())), 2); // sub, a.jpg

    // Double-clicking a file picks it.
    QTRY_VERIFY(files->model()->index(folder.filePath(QStringLiteral("a.jpg"))).isValid());
    files->selectPaths({folder.filePath(QStringLiteral("a.jpg"))});
    files->openSelected();
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.selectedFiles(), QStringList{folder.filePath(QStringLiteral("a.jpg"))});

    // Typed names, several at once.
    FileChooserDialog typed(FileChooserDialog::Mode::Open);
    typed.setMultiple(true);
    typed.setCurrentFolder(folder.path());
    typed.nameField()->setText(QStringLiteral("\"a.jpg\" \"c.txt\""));
    typed.tryAccept();
    QCOMPARE(typed.selectedFiles(),
             (QStringList{folder.filePath(QStringLiteral("a.jpg")),
                          folder.filePath(QStringLiteral("c.txt"))}));

    // Folder mode returns the folder.
    FileChooserDialog folders(FileChooserDialog::Mode::Open);
    folders.setDirectoryMode(true);
    folders.setCurrentFolder(folder.path());
    folders.tryAccept();
    QCOMPARE(folders.selectedFiles(), QStringList{folder.path()});
}

void PortalTest::saveFilesNeverOverwrites() {
    QTemporaryDir folder;
    touch(folder.filePath(QStringLiteral("one.txt")));
    FileChooserDialog dialog(FileChooserDialog::Mode::SaveFiles);
    dialog.setCurrentFolder(folder.path());
    dialog.setFileNames(
        {QStringLiteral("one.txt"), QStringLiteral("two.txt"), QStringLiteral("two.txt")});
    dialog.tryAccept();
    QCOMPARE(dialog.selectedFiles(),
             (QStringList{folder.filePath(QStringLiteral("one (2).txt")),
                          folder.filePath(QStringLiteral("two.txt")),
                          folder.filePath(QStringLiteral("two (2).txt"))}));
}

void PortalTest::dbusSaveOpenAndClose() {
    if (m_busAddress.isEmpty()) {
        QSKIP("needs dbus-daemon");
    }

    const Portal::FileChooser* chooser =
        Portal::registerServices(QDBusConnection::sessionBus(), true);
    QDBusConnection client = QDBusConnection::connectToBus(m_busAddress, QStringLiteral("client"));
    QVERIFY(client.isConnected());

    // What xdg-desktop-portal sends for Firefox's "Save Image As…".
    QDBusMessage call =
        QDBusMessage::createMethodCall(QString::fromLatin1(Portal::ServiceName),
                                       QString::fromLatin1(Portal::ObjectPath),
                                       QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
                                       QStringLiteral("SaveFile"));
    const QDBusObjectPath handle(QStringLiteral("/org/freedesktop/portal/desktop/request/1_9/t"));
    QVariantMap options{
        {QStringLiteral("current_name"), QStringLiteral("v2-iocqt-3jwco.jpg")},
        {QStringLiteral("filters"), QVariant::fromValue(imageFilters)},
        {QStringLiteral("current_folder"), QByteArray(m_dir.path().toUtf8() + '\0')}};
    call << QVariant::fromValue(handle) << QStringLiteral("org.mozilla.firefox") << QString()
         << QStringLiteral("Save Image") << options;
    QDBusPendingReply<uint, QVariantMap> reply = client.asyncCall(call, 60000);

    FileChooserDialog* dialog = nullptr;
    QTRY_VERIFY((dialog = findTopLevel<FileChooserDialog>()) != nullptr);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Save Image"));
    QCOMPARE(dialog->nameField()->text(), QStringLiteral("v2-iocqt-3jwco.jpg"));
    QCOMPARE(chooser->pendingCount(), 1);
    dialog->nameField()->setText(QStringLiteral("blue whale"));
    dialog->acceptButton()->click();
    reply.waitForFinished();
    QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
    QCOMPARE(reply.argumentAt<0>(), 0U);
    const QVariantMap results = reply.argumentAt<1>();
    QCOMPARE(results.value(QStringLiteral("uris")).toStringList(),
             QStringList{QUrl::fromLocalFile(m_dir.filePath(QStringLiteral("blue whale.jpg")))
                             .toString(QUrl::FullyEncoded)});
    QCOMPARE(qdbus_cast<Filter>(results.value(QStringLiteral("current_filter"))).name,
             QStringLiteral("JPEG image"));
    QTRY_COMPARE(chooser->pendingCount(), 0);

    // The app gives up: the portal calls Request.Close and gets "cancelled".
    QDBusMessage open =
        QDBusMessage::createMethodCall(QString::fromLatin1(Portal::ServiceName),
                                       QString::fromLatin1(Portal::ObjectPath),
                                       QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
                                       QStringLiteral("OpenFile"));
    open << QVariant::fromValue(handle) << QString() << QString() << QString() << QVariantMap();
    QDBusPendingReply<uint, QVariantMap> openReply = client.asyncCall(open, 60000);
    QTRY_VERIFY(findTopLevel<FileChooserDialog>() != nullptr);
    client.call(
        QDBusMessage::createMethodCall(QString::fromLatin1(Portal::ServiceName),
                                       handle.path(),
                                       QStringLiteral("org.freedesktop.impl.portal.Request"),
                                       QStringLiteral("Close")),
        QDBus::BlockWithGui);
    openReply.waitForFinished();
    QVERIFY(openReply.isValid());
    QCOMPARE(openReply.argumentAt<0>(), 1U);
    QTRY_VERIFY(findTopLevel<FileChooserDialog>() == nullptr);

    // The portal reads the interface version.
    const QDBusMessage version = client.call(
        QDBusMessage::createMethodCall(QString::fromLatin1(Portal::ServiceName),
                                       QString::fromLatin1(Portal::ObjectPath),
                                       QStringLiteral("org.freedesktop.DBus.Properties"),
                                       QStringLiteral("Get"))
            << QStringLiteral("org.freedesktop.impl.portal.FileChooser")
            << QStringLiteral("version"),
        QDBus::BlockWithGui);
    QCOMPARE(version.arguments().value(0).value<QDBusVariant>().variant().toUInt(), 4U);
}

void PortalTest::showItemsOpensWindow() {
    if (m_busAddress.isEmpty()) {
        QSKIP("needs dbus-daemon");
    }
    const QString item = m_dir.filePath(QStringLiteral("shown.txt"));
    touch(item);
    QDBusConnection client = QDBusConnection::connectToBus(m_busAddress, QStringLiteral("client"));
    QDBusMessage show =
        QDBusMessage::createMethodCall(QString::fromLatin1(Portal::FileManagerService),
                                       QString::fromLatin1(Portal::FileManagerPath),
                                       QStringLiteral("org.freedesktop.FileManager1"),
                                       QStringLiteral("ShowItems"));
    show << QStringList{QUrl::fromLocalFile(item).toString()} << QString();
    client.asyncCall(show);
    MainWindow* window = nullptr;
    QTRY_VERIFY((window = findTopLevel<MainWindow>()) != nullptr);
    QCOMPARE(window->currentBrowserTab()->currentPath(), m_dir.path());
    QTRY_COMPARE(window->currentBrowserTab()->browser()->selectedPaths(), QStringList{item});
    window->close();
}

void PortalTest::integrationToggleWritesFiles() {
    if (m_busAddress.isEmpty()) {
        QSKIP("needs dbus-daemon");
    }
    // A fake systemctl so the real portal is never restarted.
    QTemporaryDir bin;
    {
        QFile fake(bin.filePath(QStringLiteral("systemctl")));
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write("#!/bin/sh\necho \"$@\" >> \"$(dirname \"$0\")/calls\"\n");
        fake.close();
        fake.setPermissions(fake.permissions() | QFileDevice::ExeOwner);
    }
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", bin.path().toUtf8() + ':' + oldPath);

    const QString portals = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                            QStringLiteral("/xdg-desktop-portal/portals");
    QFile::remove(portals + QStringLiteral("/fylix.portal")); // from an earlier run
    QString error;
    // Without the portal file installed (here or system-wide), enabling is refused.
    if (QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                               QStringLiteral("xdg-desktop-portal/portals/fylix.portal"))
            .isEmpty()) {
        QVERIFY(!Portal::setIntegrationEnabled(true, &error));
        QVERIFY(error.contains(QStringLiteral("fylix.portal")));
    }

    QDir().mkpath(portals);
    QVERIFY(QFile::copy(QStringLiteral(FYLIX_TEST_DATA "/../../packaging/portal/fylix.portal"),
                        portals + QStringLiteral("/fylix.portal")));
    QVERIFY2(Portal::setIntegrationEnabled(true, &error), qPrintable(error));
    QVERIFY(Portal::isIntegrationEnabled());
    QVERIFY(Portal::portalsConfigPath().endsWith(
        QStringLiteral("/xdg-desktop-portal/kde-portals.conf")));
    QFile service(Portal::fileManagerServicePath());
    QVERIFY(service.open(QIODevice::ReadOnly));
    QVERIFY(service.readAll().contains("--service"));
    service.close();
    QTRY_VERIFY(QFile::exists(bin.filePath(QStringLiteral("calls"))));

    QVERIFY(Portal::setIntegrationEnabled(false, &error));
    QVERIFY(!Portal::isIntegrationEnabled());
    QVERIFY(!QFile::exists(Portal::fileManagerServicePath()));
    // Both changes restarted the portal (through the fake systemctl).
    QTRY_COMPARE(QFile(bin.filePath(QStringLiteral("calls"))).size(), qint64(2 * 46));
    qputenv("PATH", oldPath);
}

void PortalTest::dropFromArkExtracts() {
    if (m_busAddress.isEmpty()) {
        QSKIP("needs dbus-daemon");
    }
    FakeArk ark;
    QVERIFY(QDBusConnection::sessionBus().registerObject(
        QStringLiteral("/DndExtract/1"), &ark, QDBusConnection::ExportAllSlots));
    QTemporaryDir folder;
    FileBrowser browser(folder.path());
    browser.resize(700, 450);
    browser.show();
    QVERIFY(QTest::qWaitForWindowExposed(&browser));
    QWidget* viewport = browser.activeView()->viewport();

    // What Ark puts in the drag: no URLs, only where to ask for the files.
    QMimeData data;
    data.setData(QStringLiteral("application/x-kde-ark-dndextract-service"),
                 QDBusConnection::sessionBus().baseService().toUtf8());
    data.setData(QStringLiteral("application/x-kde-ark-dndextract-path"),
                 QByteArrayLiteral("/DndExtract/1"));
    const QPoint empty(400, 300);
    QDragEnterEvent enter(
        empty, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(
        empty, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QVERIFY(move.isAccepted());
    QDropEvent drop(empty, Qt::CopyAction | Qt::MoveAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(drop.dropAction(), Qt::CopyAction);
    QTRY_COMPARE(ark.folders, QStringList{folder.path()});

    // A read-only folder refuses the drop.
    QFile::setPermissions(folder.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    if (!QFileInfo(folder.path()).isWritable()) { // root ignores permissions
        QDragMoveEvent refused(empty, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &refused);
        QVERIFY(!refused.isAccepted());
    }
    QFile::setPermissions(folder.path(),
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/DndExtract/1"));
}

QTEST_MAIN(PortalTest)
#include "tst_portal.moc"
