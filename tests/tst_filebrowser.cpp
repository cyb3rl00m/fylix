#include "TestSupport.h"
#include "filesystem/DirectoryModel.h"
#include "ui/FileBrowser.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

void touch(const QString& path) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
}

// Answers the next QInputDialog with text.
void answerInputDialog(const QString& text) {
    TestSupport::respondToNext<QInputDialog>([text](QInputDialog* dialog) {
        dialog->setTextValue(text);
        dialog->accept();
    });
}

void pressMessageBoxButton(QMessageBox::StandardButton button, QString* textOut = nullptr) {
    TestSupport::respondToNext<QMessageBox>([button, textOut](QMessageBox* box) {
        if (textOut != nullptr) {
            *textOut = box->text();
        }
        QAbstractButton* target = box->button(button);
        if (target == nullptr) {
            target = box->buttons().constFirst();
        }
        target->click();
    });
}

} // namespace

class FileBrowserTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();

    void rejectsInvalidDirectories();
    void modelIsReadOnly();
    void doubleClickDoesNotStartInlineEditing();
    void selectedPathsWorksInListViews();
    void statusTextCountsItemsAndSelection();
    void contentsChangedFiresWhenFilesAppear();
    void createFolderRejectsPaths();
    void createFolderRefusesExistingName();
    void createFolderCreatesDirectory();
    void renameRefusesToOverwrite();
    void renameRenames();
    void refreshAfterDirectoryDeletedMovesToParent();
    void trashesEverySelectedItem();
    void viewModesSwitch();

  private:
    void waitForEntries(FileBrowser& browser, int count);
};

void FileBrowserTest::initTestCase() {
    TestSupport::isolateSettings();
}

void FileBrowserTest::waitForEntries(FileBrowser& browser, int count) {
    DirectoryModel* model = browser.model();
    QTRY_COMPARE(model->rowCount(model->index(browser.currentPath())), count);
}

void FileBrowserTest::rejectsInvalidDirectories() {
    QTemporaryDir directory;
    FileBrowser browser(directory.path());
    const QString before = browser.currentPath();

    touch(QDir(directory.path()).filePath(QStringLiteral("file.txt")));

    QVERIFY(!browser.setDirectory(QDir(directory.path()).filePath(QStringLiteral("file.txt"))));
    QVERIFY(!browser.setDirectory(QStringLiteral("/no/such/dir")));
    QCOMPARE(browser.currentPath(), before);
}

void FileBrowserTest::modelIsReadOnly() {
    QTemporaryDir directory;
    touch(QDir(directory.path()).filePath(QStringLiteral("a.txt")));

    FileBrowser browser(directory.path());
    waitForEntries(browser, 1);

    const QModelIndex index =
        browser.model()->index(QDir(directory.path()).filePath(QStringLiteral("a.txt")));
    QVERIFY(index.isValid());
    QVERIFY(!(browser.model()->flags(index) & Qt::ItemIsEditable));
    QVERIFY(!(browser.model()->flags(index) & Qt::ItemIsDropEnabled));
}

void FileBrowserTest::doubleClickDoesNotStartInlineEditing() {
    // Regression: the writable model plus default edit triggers opened an
    // inline rename editor on every double-click.
    QTemporaryDir directory;
    QVERIFY(QDir(directory.path()).mkdir(QStringLiteral("inner")));

    FileBrowser browser(directory.path());
    browser.resize(600, 400);
    browser.setViewMode(FileBrowser::ViewMode::Compact);
    browser.show();
    QVERIFY(QTest::qWaitForWindowExposed(&browser));
    waitForEntries(browser, 1);

    QSignalSpy activatedSpy(&browser, &FileBrowser::directoryActivated);

    auto* view = qobject_cast<QListView*>(browser.activeView());
    QVERIFY(view != nullptr);
    const QModelIndex index = view->model()->index(0, 0, view->rootIndex());
    QTRY_VERIFY(view->visualRect(index).isValid());
    const QPoint centre = view->visualRect(index).center();

    QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, centre);
    QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, centre);

    // No inline editor was opened on the item.
    for (const QLineEdit* editor : view->viewport()->findChildren<QLineEdit*>()) {
        QVERIFY(!editor->isVisible());
    }
    QTRY_COMPARE(activatedSpy.count(), 1);
    QCOMPARE(activatedSpy.at(0).at(0).toString(),
             QDir::cleanPath(QDir(directory.path()).filePath(QStringLiteral("inner"))));
}

void FileBrowserTest::selectedPathsWorksInListViews() {
    QTemporaryDir directory;
    for (int i = 0; i < 3; ++i) {
        touch(QDir(directory.path()).filePath(QStringLiteral("f%1.txt").arg(i)));
    }

    FileBrowser browser(directory.path());
    waitForEntries(browser, 3);

    for (const auto mode : {FileBrowser::ViewMode::Icons,
                            FileBrowser::ViewMode::Compact,
                            FileBrowser::ViewMode::Details}) {
        browser.setViewMode(mode);
        browser.activeView()->clearSelection();
        QVERIFY(browser.selectedPaths().isEmpty());

        browser.selectAll();
        QCOMPARE(browser.selectedPaths().size(), 3);
        QCOMPARE(browser.selectedItemCount(), 3);
    }
}

void FileBrowserTest::statusTextCountsItemsAndSelection() {
    QTemporaryDir directory;
    touch(QDir(directory.path()).filePath(QStringLiteral("one.txt")));

    FileBrowser browser(directory.path());
    waitForEntries(browser, 1);
    QCOMPARE(browser.statusText(), QStringLiteral("1 item"));

    touch(QDir(directory.path()).filePath(QStringLiteral("two.txt")));
    browser.refresh();
    waitForEntries(browser, 2);
    QCOMPARE(browser.statusText(), QStringLiteral("2 items"));

    browser.selectAll();
    QCOMPARE(browser.statusText(), QStringLiteral("2 items, 2 selected"));
}

void FileBrowserTest::contentsChangedFiresWhenFilesAppear() {
    QTemporaryDir directory;
    FileBrowser browser(directory.path());
    waitForEntries(browser, 0);

    QSignalSpy spy(&browser, &FileBrowser::contentsChanged);
    touch(QDir(directory.path()).filePath(QStringLiteral("late.txt")));

    // Picked up by the model's file watcher without a manual refresh.
    QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 10000);
    waitForEntries(browser, 1);
}

void FileBrowserTest::createFolderRejectsPaths() {
    QTemporaryDir directory;
    FileBrowser browser(directory.path());

    QString warning;
    answerInputDialog(QStringLiteral("../escape"));
    pressMessageBoxButton(QMessageBox::Ok, &warning);
    browser.createFolder();

    QVERIFY(warning.contains(QStringLiteral("not a path")));
    QVERIFY(!QFileInfo::exists(QDir(directory.path()).filePath(QStringLiteral("../escape"))));
}

void FileBrowserTest::createFolderRefusesExistingName() {
    QTemporaryDir directory;
    touch(QDir(directory.path()).filePath(QStringLiteral("taken")));
    FileBrowser browser(directory.path());

    QString warning;
    answerInputDialog(QStringLiteral("taken"));
    pressMessageBoxButton(QMessageBox::Ok, &warning);
    browser.createFolder();

    QVERIFY(warning.contains(QStringLiteral("already exists")));
    QVERIFY(QFileInfo(QDir(directory.path()).filePath(QStringLiteral("taken"))).isFile());
}

void FileBrowserTest::createFolderCreatesDirectory() {
    QTemporaryDir directory;
    FileBrowser browser(directory.path());

    answerInputDialog(QStringLiteral("  New Folder  "));
    browser.createFolder();

    QVERIFY(QFileInfo(QDir(directory.path()).filePath(QStringLiteral("New Folder"))).isDir());
    waitForEntries(browser, 1);
}

void FileBrowserTest::renameRefusesToOverwrite() {
    QTemporaryDir directory;
    const QDir dir(directory.path());
    QFile keep(dir.filePath(QStringLiteral("keep.txt")));
    QVERIFY(keep.open(QIODevice::WriteOnly));
    keep.write("important");
    keep.close();
    touch(dir.filePath(QStringLiteral("other.txt")));

    FileBrowser browser(directory.path());
    browser.setViewMode(FileBrowser::ViewMode::Details);
    waitForEntries(browser, 2);

    const QModelIndex other = browser.model()->index(dir.filePath(QStringLiteral("other.txt")));
    browser.activeView()->selectionModel()->select(
        other, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

    QString warning;
    answerInputDialog(QStringLiteral("keep.txt"));
    pressMessageBoxButton(QMessageBox::Ok, &warning);
    browser.renameSelected();

    QVERIFY(warning.contains(QStringLiteral("already exists")));
    QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("other.txt"))));
    QFile check(dir.filePath(QStringLiteral("keep.txt")));
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), QByteArray("important"));
}

void FileBrowserTest::renameRenames() {
    QTemporaryDir directory;
    const QDir dir(directory.path());
    touch(dir.filePath(QStringLiteral("old.txt")));

    FileBrowser browser(directory.path());
    waitForEntries(browser, 1);
    browser.selectAll();

    answerInputDialog(QStringLiteral("new.txt"));
    browser.renameSelected();

    QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("new.txt"))));
    QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("old.txt"))));
}

void FileBrowserTest::refreshAfterDirectoryDeletedMovesToParent() {
    QTemporaryDir directory;
    const QString nested = QDir(directory.path()).filePath(QStringLiteral("x/y/z"));
    QVERIFY(QDir().mkpath(nested));

    FileBrowser browser(nested);
    QSignalSpy spy(&browser, &FileBrowser::directoryActivated);

    QVERIFY(QDir(QDir(directory.path()).filePath(QStringLiteral("x/y"))).removeRecursively());
    browser.refresh();

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(),
             QDir::cleanPath(QDir(directory.path()).filePath(QStringLiteral("x"))));
}

void FileBrowserTest::trashesEverySelectedItem() {
    // Regression: only the "current" item was trashed even when several were
    // selected. Trash is under the (test-mode) data location, so the files must
    // live on the same filesystem as it.
    const QString dataLocation =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QVERIFY(QDir().mkpath(dataLocation));
    QTemporaryDir directory(QDir(dataLocation).filePath(QStringLiteral("trash-test-XXXXXX")));
    QVERIFY(directory.isValid());
    const QDir dir(directory.path());

    for (int i = 0; i < 3; ++i) {
        touch(dir.filePath(QStringLiteral("t%1.txt").arg(i)));
    }

    FileBrowser browser(directory.path());
    browser.setViewMode(FileBrowser::ViewMode::Icons);
    waitForEntries(browser, 3);
    browser.selectAll();
    QCOMPARE(browser.selectedPaths().size(), 3);

    QString question;
    pressMessageBoxButton(QMessageBox::Yes, &question);
    browser.moveSelectedToTrash();

    if (QFileInfo::exists(dir.filePath(QStringLiteral("t0.txt")))) {
        QSKIP("This environment has no usable Trash for the test directory.");
    }

    QCOMPARE(question, QStringLiteral("Move 3 items to Trash?"));
    for (int i = 0; i < 3; ++i) {
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("t%1.txt").arg(i))));
    }
    waitForEntries(browser, 0);
}

void FileBrowserTest::viewModesSwitch() {
    QTemporaryDir directory;
    FileBrowser browser(directory.path());

    browser.setViewMode(FileBrowser::ViewMode::Details);
    QCOMPARE(browser.viewMode(), FileBrowser::ViewMode::Details);
    QCOMPARE(browser.activeView()->objectName(), QStringLiteral("detailsFileView"));

    browser.setViewMode(FileBrowser::ViewMode::Compact);
    QCOMPARE(browser.activeView()->objectName(), QStringLiteral("compactFileView"));

    browser.setViewMode(FileBrowser::ViewMode::Icons);
    QCOMPARE(browser.activeView()->objectName(), QStringLiteral("iconFileView"));
}

QTEST_MAIN(FileBrowserTest)

#include "tst_filebrowser.moc"
