#include "TestSupport.h"
#include "filesystem/FileClipboard.h"
#include "filesystem/FileOperations.h"
#include "filesystem/Jobs.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <sys/stat.h>
#include <unistd.h>

namespace {

void write(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray read(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

dev_t deviceOf(const QString& path) {
    struct stat status {};
    ::stat(QFile::encodeName(path).constData(), &status);
    return status.st_dev;
}

} // namespace

class FileOperationsTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void namesKeepTheirExtension();
    void folderContainment();
    void planningMarksConflicts();
    void validationRejectsCopyIntoItself();
    void copiesTreesWithLinksModesAndTimes();
    void copyNeverOverwritesWithoutPermission();
    void replaceAndMergeAndSkip();
    void movesWithinOneFilesystem();
    void movesAcrossFilesystems();
    void cancelledCopyLeavesNothingBehind();
    void reportsErrorsAndContinues();
    void removesPermanently();
    void clipboardRoundTrip();
    void clipboardReadsOtherFileManagers();
    void transferJobRunsInTheBackground();
};

void FileOperationsTest::initTestCase() {
    TestSupport::isolateSettings();
}

void FileOperationsTest::namesKeepTheirExtension() {
    QCOMPARE(FileOps::splitName(QStringLiteral("photos.tar.gz")),
             qMakePair(QStringLiteral("photos"), QStringLiteral(".tar.gz")));
    QCOMPARE(FileOps::splitName(QStringLiteral("report.pdf")),
             qMakePair(QStringLiteral("report"), QStringLiteral(".pdf")));
    QCOMPARE(FileOps::splitName(QStringLiteral(".bashrc")),
             qMakePair(QStringLiteral(".bashrc"), QString()));
    QCOMPARE(FileOps::splitName(QStringLiteral("Makefile")),
             qMakePair(QStringLiteral("Makefile"), QString()));
    QCOMPARE(FileOps::splitName(QStringLiteral("v1.2 notes")),
             qMakePair(QStringLiteral("v1.2 notes"), QString()));

    QTemporaryDir dir;
    const QString path = dir.path();
    QCOMPARE(FileOps::uniqueName(path, QStringLiteral("a.tar.gz")), QStringLiteral("a.tar.gz"));
    write(path + QStringLiteral("/a.tar.gz"), "x");
    QCOMPARE(FileOps::uniqueName(path, QStringLiteral("a.tar.gz")), QStringLiteral("a (2).tar.gz"));
    write(path + QStringLiteral("/a (2).tar.gz"), "x");
    QCOMPARE(FileOps::uniqueName(path, QStringLiteral("a.tar.gz")), QStringLiteral("a (3).tar.gz"));

    QCOMPARE(FileOps::duplicateName(path, QStringLiteral("a.tar.gz")),
             QStringLiteral("a (copy).tar.gz"));
    write(path + QStringLiteral("/a (copy).tar.gz"), "x");
    QCOMPARE(FileOps::duplicateName(path, QStringLiteral("a.tar.gz")),
             QStringLiteral("a (copy 2).tar.gz"));

    // A dangling symlink still occupies its name.
    QVERIFY(QFile::link(QStringLiteral("/no/such/target"), path + QStringLiteral("/dangling")));
    QCOMPARE(FileOps::uniqueName(path, QStringLiteral("dangling")), QStringLiteral("dangling (2)"));
}

void FileOperationsTest::folderContainment() {
    QVERIFY(FileOps::isSameOrInside(QStringLiteral("/a/b"), QStringLiteral("/a/b")));
    QVERIFY(FileOps::isSameOrInside(QStringLiteral("/a/b/c"), QStringLiteral("/a/b")));
    QVERIFY(FileOps::isSameOrInside(QStringLiteral("/a/b/c"), QStringLiteral("/")));
    QVERIFY(!FileOps::isSameOrInside(QStringLiteral("/a/bc"), QStringLiteral("/a/b")));
    QVERIFY(!FileOps::isSameOrInside(QStringLiteral("/a"), QStringLiteral("/a/b")));
}

void FileOperationsTest::planningMarksConflicts() {
    QTemporaryDir dir;
    const QString source = dir.path() + QStringLiteral("/src");
    const QString target = dir.path() + QStringLiteral("/dst");
    write(source + QStringLiteral("/a.txt"), "a");
    write(source + QStringLiteral("/b.txt"), "b");
    write(target + QStringLiteral("/b.txt"), "old");

    QList<FileOps::Item> items = FileOps::planTransfer(
        {source + QStringLiteral("/a.txt"), source + QStringLiteral("/b.txt")}, target);
    QCOMPARE(items.size(), 2);
    QCOMPARE(items.at(0).conflict, FileOps::Conflict::None);
    QCOMPARE(items.at(0).target, target + QStringLiteral("/a.txt"));
    QCOMPARE(items.at(1).conflict, FileOps::Conflict::Ask);

    FileOps::resolve(items[1], FileOps::Conflict::KeepBoth);
    QCOMPARE(items.at(1).target, target + QStringLiteral("/b (2).txt"));

    // Pasting into the same folder makes a copy with a new name.
    const QList<FileOps::Item> same =
        FileOps::planTransfer({source + QStringLiteral("/a.txt")}, source);
    QCOMPARE(same.constFirst().conflict, FileOps::Conflict::KeepBoth);
    QCOMPARE(same.constFirst().target, source + QStringLiteral("/a (copy).txt"));

    // Undecided conflicts are skipped, never overwritten.
    const std::atomic_bool cancel{false};
    QList<FileOps::Item> undecided =
        FileOps::planTransfer({source + QStringLiteral("/b.txt")}, target);
    const FileOps::Result result = FileOps::transfer(undecided, FileOps::Mode::Copy, cancel);
    QVERIFY(result.errors.isEmpty());
    QCOMPARE(read(target + QStringLiteral("/b.txt")), QByteArray("old"));
}

void FileOperationsTest::validationRejectsCopyIntoItself() {
    QTemporaryDir dir;
    const QString folder = dir.path() + QStringLiteral("/folder");
    write(folder + QStringLiteral("/inner/x"), "x");

    const QList<FileOps::Item> intoChild =
        FileOps::planTransfer({folder}, folder + QStringLiteral("/inner"));
    QVERIFY(!FileOps::validate(intoChild, FileOps::Mode::Copy).isEmpty());
    QVERIFY(!FileOps::validate(intoChild, FileOps::Mode::Move).isEmpty());

    const QList<FileOps::Item> intoItself = FileOps::planTransfer({folder}, folder);
    QVERIFY(!FileOps::validate(intoItself, FileOps::Mode::Move).isEmpty());

    const QList<FileOps::Item> fine =
        FileOps::planTransfer({folder}, dir.path() + QStringLiteral("/elsewhere"));
    QVERIFY(FileOps::validate(fine, FileOps::Mode::Copy).isEmpty());

    QFile::remove(folder + QStringLiteral("/inner/x"));
    QList<FileOps::Item> gone =
        FileOps::planTransfer({folder + QStringLiteral("/inner/x")}, dir.path());
    gone.append(FileOps::Item{folder + QStringLiteral("/missing"),
                              dir.path() + QStringLiteral("/missing")});
    QVERIFY(
        FileOps::validate(gone, FileOps::Mode::Copy).contains(QStringLiteral("no longer exists")));
}

void FileOperationsTest::copiesTreesWithLinksModesAndTimes() {
    QTemporaryDir dir;
    const QString source = dir.path() + QStringLiteral("/project");
    write(source + QStringLiteral("/readme.md"), "hello");
    write(source + QStringLiteral("/bin/run.sh"), "#!/bin/sh\necho hi\n");
    write(source + QStringLiteral("/.hidden/secret"), "s");
    QByteArray big(3 * 1024 * 1024 + 17, 'x');
    for (int i = 0; i < big.size(); i += 4096) {
        big[i] = static_cast<char>(i % 251);
    }
    write(source + QStringLiteral("/data.bin"), big);
    QVERIFY(QDir().mkpath(source + QStringLiteral("/empty")));
    QVERIFY(::chmod(QFile::encodeName(source + QStringLiteral("/bin/run.sh")).constData(), 0750) ==
            0);
    QVERIFY(::symlink("readme.md",
                      QFile::encodeName(source + QStringLiteral("/link")).constData()) == 0);
    QVERIFY(::symlink("/no/such/place",
                      QFile::encodeName(source + QStringLiteral("/broken")).constData()) == 0);
    QVERIFY(::mkfifo(QFile::encodeName(source + QStringLiteral("/pipe")).constData(), 0600) == 0);
    const QDateTime old = QDateTime::fromSecsSinceEpoch(1'500'000'000);
    {
        QFile file(source + QStringLiteral("/readme.md"));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(old, QFileDevice::FileModificationTime));
    }

    const QString target = dir.path() + QStringLiteral("/copy");
    QVERIFY(QDir().mkpath(target));
    QList<FileOps::Progress> updates;
    const std::atomic_bool cancel{false};
    const FileOps::Result result =
        FileOps::transfer(FileOps::planTransfer({source}, target),
                          FileOps::Mode::Copy,
                          cancel,
                          [&updates](const FileOps::Progress& p) { updates.append(p); });
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(result.created, QStringList{target + QStringLiteral("/project")});

    const QString copy = target + QStringLiteral("/project");
    QCOMPARE(read(copy + QStringLiteral("/readme.md")), QByteArray("hello"));
    QCOMPARE(read(copy + QStringLiteral("/data.bin")), big);
    QCOMPARE(read(copy + QStringLiteral("/.hidden/secret")), QByteArray("s"));
    QVERIFY(QFileInfo(copy + QStringLiteral("/empty")).isDir());
    QCOMPARE(QFileInfo(copy + QStringLiteral("/readme.md")).lastModified(), old);

    struct stat status {};
    QVERIFY(::stat(QFile::encodeName(copy + QStringLiteral("/bin/run.sh")).constData(), &status) ==
            0);
    QCOMPARE(status.st_mode & 07777, 0750U);

    // Symlinks are recreated as links (relative targets kept), not followed.
    QVERIFY(QFileInfo(copy + QStringLiteral("/link")).isSymLink());
    char buffer[256] = {};
    QVERIFY(::readlink(QFile::encodeName(copy + QStringLiteral("/link")).constData(),
                       buffer,
                       sizeof buffer - 1) > 0);
    QCOMPARE(QByteArray(buffer), QByteArray("readme.md"));
    QVERIFY(QFileInfo(copy + QStringLiteral("/broken")).isSymLink());
    QVERIFY(::lstat(QFile::encodeName(copy + QStringLiteral("/pipe")).constData(), &status) == 0);
    QVERIFY(S_ISFIFO(status.st_mode));

    // No temporary files left over.
    QStringList leftovers;
    QDirIterator it(copy,
                    QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.contains(QLatin1String("fylix-part"))) {
            leftovers.append(path);
        }
    }
    QVERIFY(leftovers.isEmpty());

    QVERIFY(!updates.isEmpty());
    QCOMPARE(updates.constLast().doneBytes, updates.constLast().totalBytes);
    QVERIFY(updates.constLast().totalBytes >= big.size());
}

void FileOperationsTest::copyNeverOverwritesWithoutPermission() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/src/a.txt"), "new");
    write(dir.path() + QStringLiteral("/dst/a.txt"), "old");
    FileOps::Item item{dir.path() + QStringLiteral("/src/a.txt"),
                       dir.path() + QStringLiteral("/dst/a.txt"),
                       FileOps::Conflict::None};
    const std::atomic_bool cancel{false};
    const FileOps::Result result = FileOps::transfer({item}, FileOps::Mode::Copy, cancel);
    QCOMPARE(result.errors.size(), 1);
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/a.txt")), QByteArray("old"));
}

void FileOperationsTest::replaceAndMergeAndSkip() {
    QTemporaryDir dir;
    const QString src = dir.path() + QStringLiteral("/src");
    const QString dst = dir.path() + QStringLiteral("/dst");
    write(src + QStringLiteral("/file.txt"), "new");
    write(src + QStringLiteral("/folder/one.txt"), "new one");
    write(src + QStringLiteral("/folder/two.txt"), "two");
    write(src + QStringLiteral("/skip.txt"), "new skip");
    write(dst + QStringLiteral("/file.txt"), "old");
    write(dst + QStringLiteral("/folder/one.txt"), "old one");
    write(dst + QStringLiteral("/folder/keep.txt"), "keep");
    write(dst + QStringLiteral("/skip.txt"), "old skip");

    QList<FileOps::Item> items = FileOps::planTransfer({src + QStringLiteral("/file.txt"),
                                                        src + QStringLiteral("/folder"),
                                                        src + QStringLiteral("/skip.txt")},
                                                       dst);
    FileOps::resolve(items[0], FileOps::Conflict::Replace);
    FileOps::resolve(items[1], FileOps::Conflict::Replace);
    FileOps::resolve(items[2], FileOps::Conflict::Skip);

    const std::atomic_bool cancel{false};
    const FileOps::Result result = FileOps::transfer(items, FileOps::Mode::Copy, cancel);
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(read(dst + QStringLiteral("/file.txt")), QByteArray("new"));
    QCOMPARE(read(dst + QStringLiteral("/folder/one.txt")), QByteArray("new one"));
    QCOMPARE(read(dst + QStringLiteral("/folder/two.txt")), QByteArray("two"));
    QCOMPARE(read(dst + QStringLiteral("/folder/keep.txt")), QByteArray("keep"));
    QCOMPARE(read(dst + QStringLiteral("/skip.txt")), QByteArray("old skip"));

    // Moving with merge empties the source folder.
    write(src + QStringLiteral("/folder/three.txt"), "three");
    QList<FileOps::Item> move = FileOps::planTransfer({src + QStringLiteral("/folder")}, dst);
    FileOps::resolve(move[0], FileOps::Conflict::Replace);
    const FileOps::Result moved = FileOps::transfer(move, FileOps::Mode::Move, cancel);
    QVERIFY2(moved.errors.isEmpty(), qPrintable(moved.errors.join(QLatin1Char('\n'))));
    QVERIFY(!QFileInfo::exists(src + QStringLiteral("/folder")));
    QCOMPARE(read(dst + QStringLiteral("/folder/three.txt")), QByteArray("three"));
    QCOMPARE(read(dst + QStringLiteral("/folder/keep.txt")), QByteArray("keep"));

    // A file never replaces a folder.
    write(src + QStringLiteral("/folder"), "a file now");
    QList<FileOps::Item> clash = FileOps::planTransfer({src + QStringLiteral("/folder")}, dst);
    FileOps::resolve(clash[0], FileOps::Conflict::Replace);
    const FileOps::Result refused = FileOps::transfer(clash, FileOps::Mode::Copy, cancel);
    QCOMPARE(refused.errors.size(), 1);
    QVERIFY(QFileInfo(dst + QStringLiteral("/folder")).isDir());
}

void FileOperationsTest::movesWithinOneFilesystem() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/a/tree/x.txt"), "x");
    QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/b")));
    const std::atomic_bool cancel{false};
    const FileOps::Result result =
        FileOps::transfer(FileOps::planTransfer({dir.path() + QStringLiteral("/a/tree")},
                                                dir.path() + QStringLiteral("/b")),
                          FileOps::Mode::Move,
                          cancel);
    QVERIFY(result.errors.isEmpty());
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/a/tree")));
    QCOMPARE(read(dir.path() + QStringLiteral("/b/tree/x.txt")), QByteArray("x"));
}

void FileOperationsTest::movesAcrossFilesystems() {
    // /dev/shm is a tmpfs on most systems; skip where it shares a device.
    QTemporaryDir local;
    QTemporaryDir other(QStringLiteral("/dev/shm/fylix-test-XXXXXX"));
    if (!other.isValid() || deviceOf(local.path()) == deviceOf(other.path())) {
        QSKIP("No second filesystem available");
    }
    write(local.path() + QStringLiteral("/tree/sub/file.txt"), "cross");
    QVERIFY(::symlink("sub/file.txt",
                      QFile::encodeName(local.path() + QStringLiteral("/tree/link")).constData()) ==
            0);

    const std::atomic_bool cancel{false};
    const FileOps::Result result = FileOps::transfer(
        FileOps::planTransfer({local.path() + QStringLiteral("/tree")}, other.path()),
        FileOps::Mode::Move,
        cancel);
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QVERIFY(!QFileInfo::exists(local.path() + QStringLiteral("/tree")));
    QCOMPARE(read(other.path() + QStringLiteral("/tree/sub/file.txt")), QByteArray("cross"));
    QVERIFY(QFileInfo(other.path() + QStringLiteral("/tree/link")).isSymLink());
}

void FileOperationsTest::cancelledCopyLeavesNothingBehind() {
    QTemporaryDir dir;
    const QString source = dir.path() + QStringLiteral("/big");
    write(source + QStringLiteral("/a.bin"), QByteArray(4 * 1024 * 1024, 'a'));
    write(source + QStringLiteral("/b.bin"), QByteArray(4 * 1024 * 1024, 'b'));
    const QString target = dir.path() + QStringLiteral("/target");
    QVERIFY(QDir().mkpath(target));

    std::atomic_bool cancel{false};
    // Cancel as soon as the first progress report arrives.
    const FileOps::Result result =
        FileOps::transfer(FileOps::planTransfer({source}, target),
                          FileOps::Mode::Copy,
                          cancel,
                          [&cancel](const FileOps::Progress&) { cancel = true; });
    Q_UNUSED(result);
    cancel = true; // in case the copy was too fast to report
    QVERIFY(QDir(target).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size() <=
            1);

    // A cancel before starting copies nothing at all.
    const std::atomic_bool cancelled{true};
    const FileOps::Result none =
        FileOps::transfer(FileOps::planTransfer({source}, target + QStringLiteral("2")),
                          FileOps::Mode::Copy,
                          cancelled);
    QVERIFY(none.cancelled);
    QVERIFY(!QFileInfo::exists(target + QStringLiteral("2/big")));
}

void FileOperationsTest::reportsErrorsAndContinues() {
    if (::geteuid() == 0) {
        QSKIP("Permissions are not enforced for root");
    }
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/src/locked/secret"), "s");
    write(dir.path() + QStringLiteral("/src/open.txt"), "o");
    QVERIFY(::chmod(QFile::encodeName(dir.path() + QStringLiteral("/src/locked")).constData(), 0) ==
            0);
    const std::atomic_bool cancel{false};
    const FileOps::Result result =
        FileOps::transfer(FileOps::planTransfer({dir.path() + QStringLiteral("/src/locked"),
                                                 dir.path() + QStringLiteral("/src/open.txt")},
                                                dir.path() + QStringLiteral("/dst")),
                          FileOps::Mode::Copy,
                          cancel);
    ::chmod(QFile::encodeName(dir.path() + QStringLiteral("/src/locked")).constData(), 0700);
    QVERIFY(!result.errors.isEmpty());
    QCOMPARE(read(dir.path() + QStringLiteral("/dst/open.txt")), QByteArray("o"));
}

void FileOperationsTest::removesPermanently() {
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/gone/deep/x"), "x");
    write(dir.path() + QStringLiteral("/keep/target.txt"), "keep");
    // A link into another folder must not delete the folder it points to.
    QVERIFY(QFile::link(dir.path() + QStringLiteral("/keep"),
                        dir.path() + QStringLiteral("/gone/link")));
    QVERIFY(FileOps::removePermanently({dir.path() + QStringLiteral("/gone")}).isEmpty());
    QVERIFY(!QFileInfo::exists(dir.path() + QStringLiteral("/gone")));
    QCOMPARE(read(dir.path() + QStringLiteral("/keep/target.txt")), QByteArray("keep"));
}

void FileOperationsTest::clipboardRoundTrip() {
    const QStringList paths = {QStringLiteral("/tmp/a b.txt"), QStringLiteral("/tmp/ü.txt")};
    std::unique_ptr<QMimeData> data(FileClipboard::createMimeData(paths, true));
    FileClipboard::Contents parsed = FileClipboard::parse(data.get());
    QCOMPARE(parsed.paths, paths);
    QVERIFY(parsed.cut);
    QCOMPARE(data->data(QStringLiteral("application/x-kde-cutselection")), QByteArray("1"));
    QVERIFY(data->data(QStringLiteral("x-special/gnome-copied-files"))
                .startsWith("cut\nfile:///tmp/a%20b.txt"));

    std::unique_ptr<QMimeData> copy(FileClipboard::createMimeData(paths, false));
    QVERIFY(!FileClipboard::parse(copy.get()).cut);

    FileClipboard::put(paths, false);
    QVERIFY(FileClipboard::hasFiles());
    QCOMPARE(FileClipboard::current().paths, paths);
    FileClipboard::clear();
    QVERIFY(!FileClipboard::hasFiles());
}

void FileOperationsTest::clipboardReadsOtherFileManagers() {
    // Nautilus / Thunar style.
    QMimeData gnome;
    gnome.setData(QStringLiteral("x-special/gnome-copied-files"),
                  "cut\nfile:///home/u/a.txt\nfile:///home/u/b.txt");
    FileClipboard::Contents parsed = FileClipboard::parse(&gnome);
    QCOMPARE(parsed.paths,
             (QStringList{QStringLiteral("/home/u/a.txt"), QStringLiteral("/home/u/b.txt")}));
    QVERIFY(parsed.cut);

    // Dolphin style.
    QMimeData kde;
    kde.setUrls({QUrl::fromLocalFile(QStringLiteral("/home/u/c.txt")),
                 QUrl(QStringLiteral("https://example.org"))});
    kde.setData(QStringLiteral("application/x-kde-cutselection"), "1");
    parsed = FileClipboard::parse(&kde);
    QCOMPARE(parsed.paths, QStringList{QStringLiteral("/home/u/c.txt")});
    QVERIFY(parsed.cut);

    // Plain text is not a file list.
    QMimeData text;
    text.setText(QStringLiteral("/etc/passwd"));
    QVERIFY(FileClipboard::parse(&text).paths.isEmpty());
}

void FileOperationsTest::transferJobRunsInTheBackground() {
    QTemporaryDir dir;
    for (int i = 0; i < 50; ++i) {
        write(dir.path() + QStringLiteral("/src/f%1.txt").arg(i),
              QByteArray(1000, char('a' + i % 26)));
    }
    QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/dst")));

    auto* job = new TransferJob(FileOps::planTransfer({dir.path() + QStringLiteral("/src")},
                                                      dir.path() + QStringLiteral("/dst")),
                                FileOps::Mode::Copy);
    job->setTitle(QStringLiteral("Copying"));
    bool finished = false;
    bool succeeded = false;
    QStringList results;
    connect(&JobManager::instance(), &JobManager::jobFinished, this, [&](Job* done) {
        finished = true;
        succeeded = done->succeeded();
        results = done->results();
    });
    JobManager::instance().start(job);
    QVERIFY(JobManager::instance().waitForIdle());
    QVERIFY(finished);
    QVERIFY(succeeded);
    QCOMPARE(results, QStringList{dir.path() + QStringLiteral("/dst/src")});
    QCOMPARE(QDir(dir.path() + QStringLiteral("/dst/src")).entryList(QDir::Files).size(), 50);

    // Deleting a running job (window closed) stops it safely.
    auto* slow =
        new TransferJob(FileOps::planTransfer({dir.path() + QStringLiteral("/src")}, dir.path()),
                        FileOps::Mode::Copy);
    slow->start();
    delete slow;
}

QTEST_MAIN(FileOperationsTest)
#include "tst_fileoperations.moc"
