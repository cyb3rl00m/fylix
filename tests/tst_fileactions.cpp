#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "filesystem/FileClipboard.h"
#include "filesystem/Jobs.h"
#include "mainwindow/MainWindow.h"
#include "platform/DesktopApps.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/FileDialogs.h"
#include "ui/PropertiesDialog.h"
#include "ui/Sidebar.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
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

// Every action text in a menu, submenus as "Sub > Item".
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

QAction* find(const QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
        if (action->menu() != nullptr) {
            if (QAction* inner = find(action->menu(), text)) {
                return inner;
            }
        }
    }
    return nullptr;
}

void waitForRows(FileBrowser& browser, int rows) {
    DirectoryModel* model = browser.model();
    QTRY_COMPARE(model->rowCount(model->index(browser.currentPath())), rows);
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
    QCOMPARE(browser.selectedItemCount(), names.size());
}

bool waitJobs() {
    return JobManager::instance().waitForIdle(30000);
}

} // namespace

class FileActionsTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();
    void fileMenuHasEverything();
    void runMenuForPrograms();
    void folderAndArchiveMenus();
    void backgroundMenu();
    void keyboardCopyPasteDuplicate();
    void cutPasteMovesAndClearsClipboard();
    void pasteAsksAboutConflicts();
    void pasteIntoFolderAndMoveToNewFolder();
    void dropCopiesMovesAndLinks();
    void extractAndCompressFromMenu();
    void deletePermanentlyAsksFirst();
    void propertiesShowSizeAndEditPermissions();
    void openWithLaunchesTheChosenApp();
    void mouseSideButtonsNavigate();
    void jobPanelShowsProgress();

  private:
    QTemporaryDir m_xdg;
};

void FileActionsTest::initTestCase() {
    TestSupport::isolateSettings();
    const QString mime = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                QStringLiteral("mime"),
                                                QStandardPaths::LocateDirectory);
    QDir().mkpath(m_xdg.path() + QStringLiteral("/system"));
    QVERIFY(QFile::link(mime, m_xdg.path() + QStringLiteral("/system/mime")));
    // Desktop files under our control only.
    qputenv("XDG_DATA_HOME", QFile::encodeName(m_xdg.path() + QStringLiteral("/data")));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(m_xdg.path() + QStringLiteral("/system")));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_xdg.path() + QStringLiteral("/config")));
    write(m_xdg.path() + QStringLiteral("/system/applications/textedit.desktop"),
          "[Desktop Entry]\nType=Application\nName=Text Editor\nExec=true "
          "%F\nMimeType=text/plain;\n");
    write(m_xdg.path() + QStringLiteral("/system/applications/foldertool.desktop"),
          "[Desktop Entry]\nType=Application\nName=Folder Tool\nExec=true "
          "%F\nMimeType=inode/directory;\n");
    write(m_xdg.path() + QStringLiteral("/system/applications/fylix.desktop"),
          "[Desktop Entry]\nType=Application\nName=Fylix\nExec=fylix "
          "%U\nMimeType=inode/directory;\n");
    write(m_xdg.path() + QStringLiteral("/system/applications/other.desktop"),
          "[Desktop Entry]\nType=Application\nName=Other Editor\nExec=true "
          "%F\nMimeType=text/plain;\n");
    DesktopApps::reload();
}

void FileActionsTest::init() {
    TestSupport::clearSettings();
    FileClipboard::clear();
}

void FileActionsTest::runMenuForPrograms() {
    QTemporaryDir dir;
    const QString log = dir.filePath(QStringLiteral("ran.txt"));
    qputenv("FYLIX_RUN_LOG", QFile::encodeName(log));
    write(dir.filePath(QStringLiteral("Tool.AppImage")),
          "#!/bin/sh\necho ran > \"$FYLIX_RUN_LOG\"\n");
    write(dir.filePath(QStringLiteral("notes.txt")), "hello");
    FileBrowser browser(dir.path());
    waitForRows(browser, 2);

    select(browser, {QStringLiteral("notes.txt")});
    QMenu textMenu;
    browser.populateContextMenu(&textMenu, true);
    QVERIFY(textMenu.findChild<QAction*>(QStringLiteral("runAction")) == nullptr);

    select(browser, {QStringLiteral("Tool.AppImage")});
    QMenu menu;
    browser.populateContextMenu(&menu, true);
    QCOMPARE(texts(&menu).constFirst(), QStringLiteral("Run"));

    // Not executable yet: Cancel leaves it alone, then allowing it runs it.
    TestSupport::respondToNext<QMessageBox>([](QMessageBox* box) { box->reject(); });
    find(&menu, QStringLiteral("Run"))->trigger();
    QVERIFY(!QFileInfo(dir.filePath(QStringLiteral("Tool.AppImage"))).isExecutable());
    TestSupport::respondToNext<QMessageBox>([](QMessageBox* box) {
        for (QAbstractButton* button : box->buttons()) {
            if (button->text() == QStringLiteral("Make Executable and Run")) {
                button->click();
            }
        }
    });
    find(&menu, QStringLiteral("Run"))->trigger();
    QVERIFY(QFileInfo(dir.filePath(QStringLiteral("Tool.AppImage"))).isExecutable());
    QTRY_COMPARE(read(log), QByteArray("ran\n"));

    // Double-click runs it too (no app opens AppImages).
    QFile::remove(log);
    browser.openSelected();
    QTRY_COMPARE(read(log), QByteArray("ran\n"));
}

void FileActionsTest::fileMenuHasEverything() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/notes.txt"), "hello");
    FileBrowser browser(dir.path());
    waitForRows(browser, 1);
    select(browser, {QStringLiteral("notes.txt")});

    QMenu menu;
    browser.populateContextMenu(&menu, true);
    const QStringList entries = texts(&menu);
    // No default configured: the alphabetically first app is the default.
    for (const QString& expected : {QStringLiteral("Open with Other Editor"),
                                    QStringLiteral("Open With > Text Editor"),
                                    QStringLiteral("Open With > Other Editor"),
                                    QStringLiteral("Open With > Other Application…"),
                                    QStringLiteral("Cut"),
                                    QStringLiteral("Copy"),
                                    QStringLiteral("Copy Location"),
                                    QStringLiteral("Duplicate Here"),
                                    QStringLiteral("Rename…"),
                                    QStringLiteral("Move to Trash"),
                                    QStringLiteral("Move to New Folder…"),
                                    QStringLiteral("Compress > Here as \"notes.zip\""),
                                    QStringLiteral("Compress > Here as \"notes.tar.gz\""),
                                    QStringLiteral("Compress > Compress to…"),
                                    QStringLiteral("Properties")}) {
        QVERIFY2(entries.contains(expected),
                 qPrintable(expected + QStringLiteral(" missing from:\n") + entries.join('\n')));
    }
    QVERIFY(!entries.join('\n').contains(QStringLiteral("Extract")));
    QVERIFY(!entries.contains(QStringLiteral("Delete Permanently"))); // only with Shift held

    // Shortcuts are shown next to the entries.
    QCOMPARE(find(&menu, QStringLiteral("Cut"))->shortcut(), QKeySequence(QKeySequence::Cut));
    QCOMPARE(find(&menu, QStringLiteral("Copy Location"))->shortcut(),
             QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C));
    QCOMPARE(find(&menu, QStringLiteral("Duplicate Here"))->shortcut(),
             QKeySequence(Qt::CTRL | Qt::Key_D));
    QCOMPARE(find(&menu, QStringLiteral("Rename…"))->shortcut(), QKeySequence(Qt::Key_F2));
    QCOMPARE(find(&menu, QStringLiteral("Properties"))->shortcut(),
             QKeySequence(Qt::ALT | Qt::Key_Return));

    // Copy Location puts the path on the clipboard.
    find(&menu, QStringLiteral("Copy Location"))->trigger();
    QCOMPARE(QGuiApplication::clipboard()->text(), dir.path() + QStringLiteral("/notes.txt"));
}

void FileActionsTest::folderAndArchiveMenus() {
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + QStringLiteral("/Photos"));
    write(dir.path() + QStringLiteral("/backup.rar"));
    write(dir.path() + QStringLiteral("/music.tar.gz"));
    FileBrowser browser(dir.path());
    waitForRows(browser, 3);

    select(browser, {QStringLiteral("Photos")});
    QMenu folderMenu;
    browser.populateContextMenu(&folderMenu, true);
    QStringList entries = texts(&folderMenu);
    QVERIFY(entries.contains(QStringLiteral("Open")));
    QVERIFY(entries.contains(QStringLiteral("Open in New Tab")));
    QVERIFY(entries.contains(QStringLiteral("Open Terminal Here")));
    QVERIFY(entries.contains(QStringLiteral("Open With > Folder Tool")));
    QVERIFY(!entries.contains(QStringLiteral("Open With > Fylix")));
    QVERIFY(entries.contains(QStringLiteral("Compress > Here as \"Photos.zip\"")));
    QVERIFY(!entries.contains(QStringLiteral("Paste Into Folder"))); // clipboard is empty

    FileClipboard::put({dir.path() + QStringLiteral("/backup.rar")}, false);
    QMenu withClipboard;
    browser.populateContextMenu(&withClipboard, true);
    QVERIFY(texts(&withClipboard).contains(QStringLiteral("Paste Into Folder")));

    select(browser, {QStringLiteral("backup.rar")});
    QMenu rarMenu;
    browser.populateContextMenu(&rarMenu, true);
    entries = texts(&rarMenu);
    if (!Archive::extractorFor(dir.path() + QStringLiteral("/backup.rar")).isEmpty()) {
        QVERIFY2(entries.contains(QStringLiteral("Extract > Extract Here")),
                 qPrintable(entries.join('\n')));
        QVERIFY(entries.contains(QStringLiteral("Extract > Extract to \"backup/\"")));
        QVERIFY(entries.contains(QStringLiteral("Extract > Extract to…")));
    }

    select(browser, {QStringLiteral("backup.rar"), QStringLiteral("music.tar.gz")});
    QMenu both;
    browser.populateContextMenu(&both, true);
    entries = texts(&both);
    QVERIFY(entries.contains(QStringLiteral("Extract > Extract Each to Its Own Folder")));
    QVERIFY(entries.contains(QStringLiteral("Compress > Here as \"Archive.zip\"")));

    // A folder mixed with files: no Open With.
    select(browser, {QStringLiteral("Photos"), QStringLiteral("music.tar.gz")});
    QMenu mixed;
    browser.populateContextMenu(&mixed, true);
    QVERIFY(!texts(&mixed).join('\n').contains(QStringLiteral("Open With")));
    QVERIFY(!texts(&mixed).join('\n').contains(QStringLiteral("Extract")));
}

void FileActionsTest::backgroundMenu() {
    QTemporaryDir dir;
    FileBrowser browser(dir.path());
    auto* icons = new QAction(QStringLiteral("Icons"), &browser);
    auto* hidden = new QAction(QStringLiteral("Show Hidden Files"), &browser);
    browser.setViewActions({icons}, hidden);

    QMenu menu;
    browser.populateContextMenu(&menu, false);
    const QStringList entries = texts(&menu);
    for (const QString& expected : {QStringLiteral("Create New > Folder…"),
                                    QStringLiteral("Create New > Empty File…"),
                                    QStringLiteral("Paste"),
                                    QStringLiteral("Select All"),
                                    QStringLiteral("View > Icons"),
                                    QStringLiteral("View > Show Hidden Files"),
                                    QStringLiteral("Open Terminal Here"),
                                    QStringLiteral("Refresh"),
                                    QStringLiteral("Properties")}) {
        QVERIFY2(entries.contains(expected),
                 qPrintable(expected + QStringLiteral(" missing from:\n") + entries.join('\n')));
    }
    QVERIFY(!find(&menu, QStringLiteral("Paste"))->isEnabled());

    FileClipboard::put({QStringLiteral("/etc/hostname"), QStringLiteral("/etc/hosts")}, false);
    QMenu again;
    browser.populateContextMenu(&again, false);
    QAction* paste = find(&again, QStringLiteral("Paste 2 Items"));
    QVERIFY(paste != nullptr);
    QVERIFY(paste->isEnabled());
}

void FileActionsTest::keyboardCopyPasteDuplicate() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/report.pdf"), "pdf");
    FileBrowser browser(dir.path());
    browser.show();
    QVERIFY(QTest::qWaitForWindowExposed(&browser));
    waitForRows(browser, 1);
    select(browser, {QStringLiteral("report.pdf")});
    browser.activeView()->setFocus();

    QTest::keyClick(browser.activeView(), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(FileClipboard::current().paths,
             QStringList{dir.path() + QStringLiteral("/report.pdf")});
    QVERIFY(!FileClipboard::current().cut);

    // Pasting into the same folder makes a copy.
    QTest::keyClick(browser.activeView(), Qt::Key_V, Qt::ControlModifier);
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/report (copy).pdf")), QByteArray("pdf"));

    // Ctrl+D duplicates again with the next free name, and selects the copy.
    select(browser, {QStringLiteral("report.pdf")});
    QTest::keyClick(browser.activeView(), Qt::Key_D, Qt::ControlModifier);
    QVERIFY(waitJobs());
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/report (copy 2).pdf")));
    QTRY_COMPARE(browser.selectedPaths(),
                 QStringList{dir.path() + QStringLiteral("/report (copy 2).pdf")});
}

void FileActionsTest::cutPasteMovesAndClearsClipboard() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/a/one.txt"), "1");
    write(dir.path() + QStringLiteral("/a/two.txt"), "2");
    QDir().mkpath(dir.path() + QStringLiteral("/b"));

    FileBrowser source(dir.path() + QStringLiteral("/a"));
    waitForRows(source, 2);
    select(source, {QStringLiteral("one.txt"), QStringLiteral("two.txt")});
    source.cutSelected();
    QVERIFY(FileClipboard::current().cut);

    FileBrowser target(dir.path() + QStringLiteral("/b"));
    target.paste();
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/b/one.txt")), QByteArray("1"));
    QCOMPARE(read(dir.path() + QStringLiteral("/b/two.txt")), QByteArray("2"));
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/a/one.txt")));
    QVERIFY(!FileClipboard::hasFiles());
    // The moved files are selected in the target.
    QTRY_COMPARE(target.selectedItemCount(), 2);

    // Cutting and pasting into the same folder does nothing.
    select(target, {QStringLiteral("one.txt")});
    target.cutSelected();
    QVERIFY(!target.transfer({dir.path() + QStringLiteral("/b/one.txt")},
                             dir.path() + QStringLiteral("/b"),
                             FileOps::Mode::Move));
    QCOMPARE(QDir(dir.path() + QStringLiteral("/b")).entryList(QDir::Files).size(), 2);
}

void FileActionsTest::pasteAsksAboutConflicts() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/src/a.txt"), "new a");
    write(dir.path() + QStringLiteral("/src/b.txt"), "new b");
    write(dir.path() + QStringLiteral("/src/c.txt"), "new c");
    write(dir.path() + QStringLiteral("/dst/a.txt"), "old a");
    write(dir.path() + QStringLiteral("/dst/b.txt"), "old b");
    write(dir.path() + QStringLiteral("/dst/c.txt"), "old c");
    FileBrowser browser(dir.path() + QStringLiteral("/dst"));

    // a: Keep Both; b: Replace and apply to the rest (c).
    TestSupport::respondToNext<ConflictDialog>([](ConflictDialog* dialog) {
        for (QPushButton* button : dialog->findChildren<QPushButton*>()) {
            if (button->text() == QStringLiteral("Keep Both")) {
                button->click();
            }
        }
    });
    QTimer::singleShot(400, this, []() {
        TestSupport::respondToNext<ConflictDialog>([](ConflictDialog* dialog) {
            QCheckBox* all = dialog->findChild<QCheckBox*>();
            QVERIFY(all != nullptr && all->isVisible());
            all->setChecked(true);
            for (QPushButton* button : dialog->findChildren<QPushButton*>()) {
                if (button->text() == QStringLiteral("Replace")) {
                    button->click();
                }
            }
        });
    });
    QVERIFY(browser.transfer({dir.path() + QStringLiteral("/src/a.txt"),
                              dir.path() + QStringLiteral("/src/b.txt"),
                              dir.path() + QStringLiteral("/src/c.txt")},
                             dir.path() + QStringLiteral("/dst"),
                             FileOps::Mode::Copy));
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/a.txt")), QByteArray("old a"));
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/a (2).txt")), QByteArray("new a"));
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/b.txt")), QByteArray("new b"));
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/c.txt")), QByteArray("new c"));

    // Cancel stops everything.
    TestSupport::respondToNext<ConflictDialog>([](ConflictDialog* dialog) { dialog->reject(); });
    QVERIFY(!browser.transfer({dir.path() + QStringLiteral("/src/a.txt")},
                              dir.path() + QStringLiteral("/dst"),
                              FileOps::Mode::Move));
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/src/a.txt")));

    // Copying a folder into itself is refused with an explanation.
    QString message;
    TestSupport::respondToNext<QMessageBox>([&message](QMessageBox* box) {
        message = box->text();
        box->accept();
    });
    QVERIFY(!browser.transfer({dir.path() + QStringLiteral("/dst")},
                              dir.path() + QStringLiteral("/dst"),
                              FileOps::Mode::Move));
    QVERIFY(message.contains(QStringLiteral("into itself")));
    QVERIFY(waitJobs());
}

void FileActionsTest::pasteIntoFolderAndMoveToNewFolder() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/x.txt"), "x");
    write(dir.path() + QStringLiteral("/y.txt"), "y");
    QDir().mkpath(dir.path() + QStringLiteral("/Folder"));
    FileBrowser browser(dir.path());
    waitForRows(browser, 3);

    FileClipboard::put({dir.path() + QStringLiteral("/x.txt")}, false);
    browser.pasteInto(dir.path() + QStringLiteral("/Folder"));
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/Folder/x.txt")), QByteArray("x"));

    select(browser, {QStringLiteral("x.txt"), QStringLiteral("y.txt")});
    TestSupport::respondToNext<QInputDialog>([](QInputDialog* dialog) {
        QCOMPARE(dialog->textValue(), QStringLiteral("New Folder"));
        dialog->setTextValue(QStringLiteral("Grouped"));
        dialog->accept();
    });
    browser.moveSelectedToNewFolder();
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/Grouped/x.txt")), QByteArray("x"));
    QCOMPARE(read(dir.path() + QStringLiteral("/Grouped/y.txt")), QByteArray("y"));
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/x.txt")));
}

void FileActionsTest::dropCopiesMovesAndLinks() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/outside/c.txt"), "copy me");
    write(dir.path() + QStringLiteral("/outside/m.txt"), "move me");
    write(dir.path() + QStringLiteral("/outside/l.txt"), "link me");
    QDir().mkpath(dir.path() + QStringLiteral("/here/Sub"));
    FileBrowser browser(dir.path() + QStringLiteral("/here"));
    browser.resize(600, 400);
    browser.show();
    QVERIFY(QTest::qWaitForWindowExposed(&browser));
    waitForRows(browser, 1);
    QWidget* viewport = browser.activeView()->viewport();

    const auto drop = [&](const QString& file, Qt::KeyboardModifiers modifiers, const QPoint& at) {
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(dir.path() + QStringLiteral("/outside/") + file)});
        QDragEnterEvent enter(
            at, Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, &data, Qt::LeftButton, modifiers);
        QApplication::sendEvent(viewport, &enter);
        QVERIFY(enter.isAccepted());
        QDragMoveEvent move(
            at, Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, &data, Qt::LeftButton, modifiers);
        QApplication::sendEvent(viewport, &move);
        QVERIFY(move.isAccepted());
        QDropEvent dropEvent(
            at, Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, &data, Qt::LeftButton, modifiers);
        QApplication::sendEvent(viewport, &dropEvent);
        QVERIFY(dropEvent.isAccepted());
        QTest::qWait(50);
        QVERIFY(waitJobs());
    };

    const QPoint empty(500, 350);
    drop(QStringLiteral("c.txt"), Qt::ControlModifier, empty);
    QCOMPARE(read(dir.path() + QStringLiteral("/here/c.txt")), QByteArray("copy me"));
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/outside/c.txt")));

    // Dropping onto a folder item puts the file inside it.
    const QRect subRect = browser.activeView()->visualRect(
        browser.model()->index(dir.path() + QStringLiteral("/here/Sub")));
    QVERIFY(subRect.isValid());
    drop(QStringLiteral("m.txt"), Qt::ShiftModifier, subRect.center());
    QCOMPARE(read(dir.path() + QStringLiteral("/here/Sub/m.txt")), QByteArray("move me"));
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/outside/m.txt")));

    drop(QStringLiteral("l.txt"), Qt::ControlModifier | Qt::ShiftModifier, empty);
    QVERIFY(QFileInfo(dir.path() + QStringLiteral("/here/l.txt")).isSymLink());
    QCOMPARE(read(dir.path() + QStringLiteral("/here/l.txt")), QByteArray("link me"));

    // Without modifiers a menu asks; choosing Copy Here copies.
    QTimer::singleShot(300, this, []() {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (auto* menu = qobject_cast<QMenu*>(widget);
                menu != nullptr && menu->isVisible() &&
                menu->objectName() == QStringLiteral("dropMenu")) {
                for (QAction* action : menu->actions()) {
                    if (action->text() == QStringLiteral("Copy Here")) {
                        menu->setActiveAction(action);
                        QTest::keyClick(menu, Qt::Key_Return);
                    }
                }
            }
        }
    });
    write(dir.path() + QStringLiteral("/outside/asked.txt"), "asked");
    drop(QStringLiteral("asked.txt"), Qt::NoModifier, empty);
    QTRY_COMPARE(read(dir.path() + QStringLiteral("/here/asked.txt")), QByteArray("asked"));

    // Dropping files back into their own folder without Ctrl does nothing.
    {
        QMimeData back;
        back.setUrls({QUrl::fromLocalFile(dir.path() + QStringLiteral("/here/c.txt"))});
        QDropEvent dropBack(
            empty, Qt::CopyAction | Qt::MoveAction, &back, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &dropBack);
        QVERIFY(!dropBack.isAccepted());
        QTest::qWait(50);
        QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/here/c (copy).txt")));
    }

    // Dragging a folder onto itself is refused.
    QMimeData self;
    self.setUrls({QUrl::fromLocalFile(dir.path() + QStringLiteral("/here/Sub"))});
    QDragMoveEvent onSelf(subRect.center(), Qt::MoveAction, &self, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &onSelf);
    QVERIFY(!onSelf.isAccepted());
}

void FileActionsTest::extractAndCompressFromMenu() {
    if (QStandardPaths::findExecutable(QStringLiteral("bsdtar")).isEmpty() &&
        QStandardPaths::findExecutable(QStringLiteral("7z")).isEmpty()) {
        QSKIP("needs bsdtar or 7z");
    }
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/docs/a.txt"), "a");
    write(dir.path() + QStringLiteral("/docs/b.txt"), "b");
    FileBrowser browser(dir.path());
    waitForRows(browser, 1);
    select(browser, {QStringLiteral("docs")});

    QMenu menu;
    browser.populateContextMenu(&menu, true);
    find(&menu, QStringLiteral("Here as \"docs.zip\""))->trigger();
    QVERIFY(waitJobs());
    QVERIFY(QFileInfo(dir.path() + QStringLiteral("/docs.zip")).size() > 0);
    QTRY_COMPARE(browser.selectedPaths(), QStringList{dir.path() + QStringLiteral("/docs.zip")});

    QMenu archiveMenu;
    browser.populateContextMenu(&archiveMenu, true);
    find(&archiveMenu, QStringLiteral("Extract Here"))->trigger();
    QVERIFY(waitJobs());
    // "docs" already exists, so the extracted copy gets a new name.
    QCOMPARE(read(dir.path() + QStringLiteral("/docs (2)/a.txt")), QByteArray("a"));
    QTRY_COMPARE(browser.selectedPaths(), QStringList{dir.path() + QStringLiteral("/docs (2)")});

    // Compress to… with the dialog.
    select(browser, {QStringLiteral("docs")});
    TestSupport::respondToNext<CompressDialog>([](CompressDialog* dialog) {
        dialog->findChild<QLineEdit*>(QStringLiteral("archiveName"))
            ->setText(QStringLiteral("custom"));
        auto* format = dialog->findChild<QComboBox*>(QStringLiteral("archiveFormat"));
        format->setCurrentIndex(format->findText(QStringLiteral("TAR.XZ")));
        dialog->accept();
    });
    browser.compressSelectedTo();
    QVERIFY(waitJobs());
    QVERIFY(QFileInfo(dir.path() + QStringLiteral("/custom.tar.xz")).size() > 0);

    // Double-clicking an archive with no application extracts it.
    QDir(dir.path() + QStringLiteral("/docs (2)")).removeRecursively();
    browser.activeView()->activated(
        browser.model()->index(dir.path() + QStringLiteral("/custom.tar.xz")));
    QVERIFY(waitJobs());
    QCOMPARE(read(dir.path() + QStringLiteral("/docs (2)/b.txt")), QByteArray("b"));
}

void FileActionsTest::deletePermanentlyAsksFirst() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/keep.txt"));
    write(dir.path() + QStringLiteral("/gone/inner.txt"));
    FileBrowser browser(dir.path());
    waitForRows(browser, 2);

    select(browser, {QStringLiteral("keep.txt")});
    TestSupport::respondToNext<QMessageBox>(
        [](QMessageBox* box) { box->button(QMessageBox::Cancel)->click(); });
    browser.deleteSelectedPermanently();
    QVERIFY(QFileInfo::exists(dir.path() + QStringLiteral("/keep.txt")));

    select(browser, {QStringLiteral("gone")});
    QString text;
    TestSupport::respondToNext<QMessageBox>([&text](QMessageBox* box) {
        text = box->text() + box->informativeText();
        for (QAbstractButton* button : box->buttons()) {
            if (button->text() == QStringLiteral("Delete")) {
                button->click();
            }
        }
    });
    browser.deleteSelectedPermanently();
    QVERIFY(waitJobs());
    QVERIFY(text.contains(QStringLiteral("cannot be undone")));
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/gone")));
}

void FileActionsTest::propertiesShowSizeAndEditPermissions() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/folder/a.bin"), QByteArray(2048, 'a'));
    write(dir.path() + QStringLiteral("/folder/sub/b.bin"), QByteArray(1000, 'b'));
    write(dir.path() + QStringLiteral("/script.sh"), "#!/bin/sh\n");

    {
        PropertiesDialog dialog({dir.path() + QStringLiteral("/folder")});
        QTRY_VERIFY(!dialog.isCounting());
        QVERIFY2(dialog.sizeText().contains(QLocale().toString(3048) + QStringLiteral(" bytes")),
                 qPrintable(dialog.sizeText()));
        bool foundContains = false;
        for (QLabel* label : dialog.findChildren<QLabel*>()) {
            foundContains = foundContains || label->text() == QStringLiteral("2 files, 1 folder");
        }
        QVERIFY(foundContains);
    }
    {
        PropertiesDialog dialog(
            {dir.path() + QStringLiteral("/folder"), dir.path() + QStringLiteral("/script.sh")});
        QTRY_VERIFY(!dialog.isCounting());
        QVERIFY(dialog.sizeText().contains(QLocale().toString(3058) + QStringLiteral(" bytes")));
    }
    {
        QVERIFY(::chmod(QFile::encodeName(dir.path() + QStringLiteral("/script.sh")).constData(),
                        0644) == 0);
        PropertiesDialog dialog({dir.path() + QStringLiteral("/script.sh")});
        QCOMPARE(dialog.sizeText(), QStringLiteral("10 bytes"));
        auto* ownerRun = dialog.findChild<QCheckBox*>(QStringLiteral("perm02"));
        QVERIFY(ownerRun != nullptr);
        QVERIFY(!ownerRun->isChecked());
        QVERIFY(dialog.findChild<QCheckBox*>(QStringLiteral("perm00"))->isChecked());
        ownerRun->setChecked(true);
        dialog.findChild<QCheckBox*>(QStringLiteral("perm21"))->setChecked(true); // others write
        dialog.accept();
        struct stat status {};
        QVERIFY(::stat(QFile::encodeName(dir.path() + QStringLiteral("/script.sh")).constData(),
                       &status) == 0);
        QCOMPARE(status.st_mode & 0777, 0746U);
    }
    {
        // Cancel changes nothing.
        PropertiesDialog dialog({dir.path() + QStringLiteral("/script.sh")});
        dialog.findChild<QCheckBox*>(QStringLiteral("perm00"))->setChecked(false);
        dialog.reject();
        struct stat status {};
        QVERIFY(::stat(QFile::encodeName(dir.path() + QStringLiteral("/script.sh")).constData(),
                       &status) == 0);
        QCOMPARE(status.st_mode & 0777, 0746U);
    }
    {
        // Closing while still counting a big tree must not crash or hang.
        auto* dialog = new PropertiesDialog({QStringLiteral("/usr")});
        delete dialog;
    }
}

void FileActionsTest::openWithLaunchesTheChosenApp() {
    QTemporaryDir dir;
    const QString log = dir.path() + QStringLiteral("/opened.txt");
    const QString script = dir.path() + QStringLiteral("/fake-editor.sh");
    write(script,
          "#!/bin/sh\necho \"$@\" > \"" + QFile::encodeName(log) + ".tmp\"\nmv \"" +
              QFile::encodeName(log) + ".tmp\" \"" + QFile::encodeName(log) + "\"\n");
    QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    write(m_xdg.path() + QStringLiteral("/data/applications/fake.desktop"),
          "[Desktop Entry]\nType=Application\nName=Fake Editor\nExec=" + QFile::encodeName(script) +
              " %F\nMimeType=text/plain;\n");
    DesktopApps::reload();

    write(dir.path() + QStringLiteral("/doc.txt"), "text");
    FileBrowser browser(dir.path());
    QTRY_VERIFY(browser.model()->index(dir.path() + QStringLiteral("/doc.txt")).isValid());
    select(browser, {QStringLiteral("doc.txt")});

    QMenu menu;
    browser.populateContextMenu(&menu, true);
    QAction* fake = find(&menu, QStringLiteral("Fake Editor"));
    QVERIFY(fake != nullptr);
    fake->trigger();
    QTRY_COMPARE(read(log).trimmed(), (dir.path() + QStringLiteral("/doc.txt")).toUtf8());
    QFile::remove(log);

    // "Other Application…": pick from the list and remember it as default.
    TestSupport::respondToNext<OpenWithDialog>([](OpenWithDialog* dialog) {
        dialog->findChild<QLineEdit*>(QStringLiteral("appSearch"))->setText(QStringLiteral("fake"));
        dialog->findChild<QCheckBox*>(QStringLiteral("rememberChoice"))->setChecked(true);
        QCOMPARE(dialog->selectedApp().id, QStringLiteral("fake.desktop"));
        dialog->accept();
    });
    browser.openSelectedWithOther();
    QTRY_VERIFY(QFileInfo::exists(log));
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("text/plain")).id,
             QStringLiteral("fake.desktop"));

    // The default is used on double-click and named in the menu.
    QFile::remove(log);
    QMenu again;
    browser.populateContextMenu(&again, true);
    QVERIFY(find(&again, QStringLiteral("Open with Fake Editor")) != nullptr);
    browser.activeView()->activated(
        browser.model()->index(dir.path() + QStringLiteral("/doc.txt")));
    QTRY_VERIFY(QFileInfo::exists(log));
}

void FileActionsTest::mouseSideButtonsNavigate() {
    QTemporaryDir dir;
    QDir().mkpath(dir.path() + QStringLiteral("/deeper"));
    MainWindow window({dir.path()});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    BrowserTab* tab = window.currentBrowserTab();
    QVERIFY(window.navigateCurrentTab(dir.path() + QStringLiteral("/deeper")));
    QCOMPARE(tab->currentPath(), dir.path() + QStringLiteral("/deeper"));

    QWidget* viewport = tab->browser()->activeView()->viewport();
    const auto click = [](QWidget* target, Qt::MouseButton button) {
        const QPointF at(20, 20);
        QMouseEvent press(
            QEvent::MouseButtonPress, at, target->mapToGlobal(at), button, button, Qt::NoModifier);
        QApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease,
                            at,
                            target->mapToGlobal(at),
                            button,
                            Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(target, &release);
    };

    click(viewport, Qt::BackButton);
    QCOMPARE(tab->currentPath(), dir.path());
    click(viewport, Qt::ForwardButton);
    QCOMPARE(tab->currentPath(), dir.path() + QStringLiteral("/deeper"));
    // Works over the sidebar and header too.
    click(window.sidebar(), Qt::BackButton);
    QCOMPARE(tab->currentPath(), dir.path());
    // Side buttons never select items in the view.
    QCOMPARE(tab->browser()->selectedItemCount(), 0);
}

void FileActionsTest::jobPanelShowsProgress() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/src/big.bin"), QByteArray(48 * 1024 * 1024, 'z'));
    QDir().mkpath(dir.path() + QStringLiteral("/dst"));
    MainWindow window({dir.path() + QStringLiteral("/dst")});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto* panel = window.findChild<QWidget*>(QStringLiteral("jobPanel"));
    QVERIFY(panel != nullptr);
    QVERIFY(!panel->isVisible());

    window.currentBrowserTab()->browser()->transfer({dir.path() + QStringLiteral("/src/big.bin")},
                                                    dir.path() + QStringLiteral("/dst"),
                                                    FileOps::Mode::Copy);
    QVERIFY(panel->isVisible());
    QVERIFY(window.findChild<QLabel*>(QStringLiteral("jobLabel"))
                ->text()
                .contains(QStringLiteral("Copying")));
    QVERIFY(waitJobs());
    QTRY_VERIFY(!panel->isVisible());
    QCOMPARE(QFileInfo(dir.path() + QStringLiteral("/dst/big.bin")).size(), 48LL * 1024 * 1024);
}

QTEST_MAIN(FileActionsTest)
#include "tst_fileactions.moc"
