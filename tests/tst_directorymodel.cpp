#include "../src/filesystem/DirectoryModel.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

class DirectoryModelTest final : public QObject {
    Q_OBJECT

  private slots:
    void exposesDirectoryEntries();
    void hidesHiddenFilesByDefault();
    void revealsHiddenFilesWhenEnabled();
    void identifiesDirectories();
    void returnsPathsForIndexes();
    void ignoresUnchangedHiddenFileSetting();
    void specialFilesAreListedWithoutReadingThem();
    void typeComesFromFileNameNotContents();
    void isReadOnly();
};

void DirectoryModelTest::exposesDirectoryEntries() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    QDir directory(temporaryDirectory.path());
    QVERIFY(directory.mkdir(QStringLiteral("folder")));

    QFile file(directory.filePath(QStringLiteral("document.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("Fylix test file");
    file.close();

    DirectoryModel model;
    const QModelIndex rootIndex = model.setRootPath(temporaryDirectory.path());

    QTRY_COMPARE(model.rowCount(rootIndex), 2);
}

void DirectoryModelTest::hidesHiddenFilesByDefault() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    QFile visibleFile(QDir(temporaryDirectory.path()).filePath(QStringLiteral("visible.txt")));
    QVERIFY(visibleFile.open(QIODevice::WriteOnly));
    visibleFile.close();

    QFile hiddenFile(QDir(temporaryDirectory.path()).filePath(QStringLiteral(".hidden.txt")));
    QVERIFY(hiddenFile.open(QIODevice::WriteOnly));
    hiddenFile.close();

    DirectoryModel model;
    model.setRootPath(temporaryDirectory.path());

    QTRY_COMPARE(model.rowCount(model.index(temporaryDirectory.path())), 1);
    QVERIFY(!model.showHidden());
}

void DirectoryModelTest::revealsHiddenFilesWhenEnabled() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    QFile visibleFile(QDir(temporaryDirectory.path()).filePath(QStringLiteral("visible.txt")));
    QVERIFY(visibleFile.open(QIODevice::WriteOnly));
    visibleFile.close();

    QFile hiddenFile(QDir(temporaryDirectory.path()).filePath(QStringLiteral(".hidden.txt")));
    QVERIFY(hiddenFile.open(QIODevice::WriteOnly));
    hiddenFile.close();

    DirectoryModel model;
    model.setRootPath(temporaryDirectory.path());

    QTRY_COMPARE(model.rowCount(model.index(temporaryDirectory.path())), 1);

    model.setShowHidden(true);

    QTRY_COMPARE(model.rowCount(model.index(temporaryDirectory.path())), 2);
    QVERIFY(model.showHidden());
}

void DirectoryModelTest::identifiesDirectories() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    QVERIFY(QDir(temporaryDirectory.path()).mkdir(QStringLiteral("subfolder")));

    DirectoryModel model;
    const QModelIndex rootIndex = model.setRootPath(temporaryDirectory.path());

    QTRY_VERIFY(model.rowCount(rootIndex) > 0);

    const QModelIndex folderIndex =
        model.index(QDir(temporaryDirectory.path()).filePath(QStringLiteral("subfolder")));

    QVERIFY(folderIndex.isValid());
    QVERIFY(model.isDirectory(folderIndex));
}

void DirectoryModelTest::returnsPathsForIndexes() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    const QString filePath =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("example.txt"));

    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    DirectoryModel model;
    model.setRootPath(temporaryDirectory.path());

    const QModelIndex fileIndex = model.index(filePath);
    QTRY_VERIFY(fileIndex.isValid());

    QCOMPARE(QDir::cleanPath(model.pathForIndex(fileIndex)),
             QDir::cleanPath(QFileInfo(filePath).absoluteFilePath()));
}

void DirectoryModelTest::ignoresUnchangedHiddenFileSetting() {
    DirectoryModel model;

    QVERIFY(!model.showHidden());

    model.setShowHidden(false);
    QVERIFY(!model.showHidden());

    model.setShowHidden(true);
    QVERIFY(model.showHidden());

    model.setShowHidden(true);
    QVERIFY(model.showHidden());

    model.setShowHidden(false);
    QVERIFY(!model.showHidden());
}

void DirectoryModelTest::specialFilesAreListedWithoutReadingThem() {
    // Icons and types must come from metadata only. Qt's default provider reads
    // file contents, which blocked the GUI thread forever in /proc when running
    // as root (e.g. /proc/kmsg); see tst_stress for the /proc coverage.
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    const QString fifoPath = QDir(temporaryDirectory.path()).filePath(QStringLiteral("pipe"));
    QVERIFY(::mkfifo(QFile::encodeName(fifoPath).constData(), 0600) == 0);

    QFile plain(QDir(temporaryDirectory.path()).filePath(QStringLiteral("notes.txt")));
    QVERIFY(plain.open(QIODevice::WriteOnly));
    plain.close();

    DirectoryModel model;
    model.setShowHidden(true); // FIFOs count as "system" entries
    const QModelIndex root = model.setRootPath(temporaryDirectory.path());
    QTRY_COMPARE(model.rowCount(root), 2);

    QElapsedTimer timer;
    timer.start();
    for (int row = 0; row < model.rowCount(root); ++row) {
        for (int column = 0; column < model.columnCount(root); ++column) {
            const QModelIndex index = model.index(row, column, root);
            (void)model.data(index, Qt::DisplayRole);
            (void)model.data(index, Qt::DecorationRole);
        }
    }
    QTest::qWait(300); // let the gatherer thread deliver icons and types
    QVERIFY(timer.elapsed() < 5000);

    const QModelIndex fifoIndex = model.index(fifoPath);
    QVERIFY(fifoIndex.isValid());
    QVERIFY(!model.type(fifoIndex).isEmpty());
}

void DirectoryModelTest::typeComesFromFileNameNotContents() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());

    // Text content with an image extension: only a content sniff would say "text".
    const QString path = QDir(temporaryDirectory.path()).filePath(QStringLiteral("photo.png"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("just some text, not a PNG");
    file.close();

    DirectoryModel model;
    const QModelIndex root = model.setRootPath(temporaryDirectory.path());
    QTRY_COMPARE(model.rowCount(root), 1);
    QTRY_VERIFY(model.type(model.index(path)).contains(QStringLiteral("PNG")));
}

void DirectoryModelTest::isReadOnly() {
    DirectoryModel model;
    QVERIFY(model.isReadOnly());
}

QTEST_MAIN(DirectoryModelTest)

#include "tst_directorymodel.moc"
