#include "filesystem/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

class PathUtilsTest final : public QObject {
    Q_OBJECT

  private slots:
    void resolveLocation_data();
    void resolveLocation();
    void rejectsRemoteUrls();
    void directoryForArgumentHandlesFilesAndUrls();
    void validatesEntryNames_data();
    void validatesEntryNames();
};

void PathUtilsTest::resolveLocation_data() {
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("base");
    QTest::addColumn<QString>("expected");

    const QString home = QDir::cleanPath(QDir::homePath());

    QTest::newRow("empty") << QString() << QStringLiteral("/tmp") << QString();
    QTest::newRow("whitespace") << QStringLiteral("   ") << QStringLiteral("/tmp") << QString();
    QTest::newRow("absolute") << QStringLiteral("/usr/share") << QStringLiteral("/tmp")
                              << QStringLiteral("/usr/share");
    QTest::newRow("trimmed") << QStringLiteral("  /usr  ") << QStringLiteral("/tmp")
                             << QStringLiteral("/usr");
    QTest::newRow("tilde") << QStringLiteral("~") << QStringLiteral("/tmp") << home;
    QTest::newRow("tilde-sub") << QStringLiteral("~/Music") << QStringLiteral("/tmp")
                               << home + QStringLiteral("/Music");
    // Regression: relative input used to resolve against the process's working
    // directory instead of the folder being shown.
    QTest::newRow("relative") << QStringLiteral("sub/dir") << QStringLiteral("/srv/data")
                              << QStringLiteral("/srv/data/sub/dir");
    QTest::newRow("dotdot") << QStringLiteral("..") << QStringLiteral("/srv/data")
                            << QStringLiteral("/srv");
    QTest::newRow("file-url") << QStringLiteral("file:///usr/share/doc") << QStringLiteral("/tmp")
                              << QStringLiteral("/usr/share/doc");
    QTest::newRow("file-url-escaped") << QStringLiteral("file:///tmp/My%20Folder")
                                      << QStringLiteral("/") << QStringLiteral("/tmp/My Folder");
    QTest::newRow("redundant") << QStringLiteral("/usr//share/./doc/") << QStringLiteral("/")
                               << QStringLiteral("/usr/share/doc");
}

void PathUtilsTest::resolveLocation() {
    QFETCH(QString, input);
    QFETCH(QString, base);
    QFETCH(QString, expected);

    QCOMPARE(PathUtils::resolveLocation(input, base), expected);
}

void PathUtilsTest::rejectsRemoteUrls() {
    QVERIFY(PathUtils::resolveLocation(QStringLiteral("sftp://host/dir"), QStringLiteral("/"))
                .isEmpty());
    QVERIFY(PathUtils::resolveLocation(QStringLiteral("https://example.com"), QStringLiteral("/"))
                .isEmpty());
}

void PathUtilsTest::directoryForArgumentHandlesFilesAndUrls() {
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    const QDir directory(temporaryDirectory.path());
    QVERIFY(directory.mkdir(QStringLiteral("folder with space")));

    QFile file(directory.filePath(QStringLiteral("note.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    const QString folder = directory.filePath(QStringLiteral("folder with space"));

    QCOMPARE(PathUtils::directoryForArgument(folder, QStringLiteral("/")), folder);
    QCOMPARE(PathUtils::directoryForArgument(QUrl::fromLocalFile(folder).toString(),
                                             QStringLiteral("/")),
             folder);
    // A file opens its containing folder.
    QCOMPARE(PathUtils::directoryForArgument(file.fileName(), QStringLiteral("/")),
             QDir::cleanPath(temporaryDirectory.path()));
    // Relative to the given base.
    QCOMPARE(PathUtils::directoryForArgument(QStringLiteral("folder with space"), directory.path()),
             folder);
    QVERIFY(PathUtils::directoryForArgument(directory.filePath(QStringLiteral("missing")),
                                            QStringLiteral("/"))
                .isEmpty());
}

void PathUtilsTest::validatesEntryNames_data() {
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("valid");

    QTest::newRow("plain") << QStringLiteral("report.pdf") << true;
    QTest::newRow("hidden") << QStringLiteral(".config") << true;
    QTest::newRow("spaces") << QStringLiteral("My Folder") << true;
    QTest::newRow("unicode") << QStringLiteral("Документи") << true;
    QTest::newRow("empty") << QString() << false;
    QTest::newRow("dot") << QStringLiteral(".") << false;
    QTest::newRow("dotdot") << QStringLiteral("..") << false;
    QTest::newRow("slash") << QStringLiteral("a/b") << false;
    QTest::newRow("absolute") << QStringLiteral("/etc") << false;
    QTest::newRow("nul") << QStringLiteral("a") + QChar(u'\0') + QStringLiteral("b") << false;
}

void PathUtilsTest::validatesEntryNames() {
    QFETCH(QString, name);
    QFETCH(bool, valid);

    QCOMPARE(PathUtils::isValidEntryName(name), valid);
}

QTEST_GUILESS_MAIN(PathUtilsTest)

#include "tst_pathutils.moc"
