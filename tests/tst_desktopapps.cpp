#include "TestSupport.h"
#include "platform/DesktopApps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

void write(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QStringList ids(const QList<DesktopApp>& apps) {
    QStringList list;
    for (const DesktopApp& app : apps) {
        list.append(app.id);
    }
    return list;
}

} // namespace

class DesktopAppsTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();
    void splitsExecLines();
    void expandsFieldCodes();
    void readsInstalledApps();
    void ordersAppsForAType();
    void honoursMimeappsList();
    void inheritsFromParentTypes();
    void intersectsForSeveralFiles();
    void savesDefaults();
    void launchesWithFiles();
    void runsFiles();

  private:
    void app(const QString& id, const QByteArray& body, const QString& dir = QString());

    QTemporaryDir m_root;
    QString m_data;   // XDG_DATA_HOME
    QString m_system; // XDG_DATA_DIRS
    QString m_config; // XDG_CONFIG_HOME
    QString m_mimeDatabase;
};

void DesktopAppsTest::initTestCase() {
    TestSupport::isolateSettings();
    m_mimeDatabase = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                            QStringLiteral("mime"),
                                            QStandardPaths::LocateDirectory);
}

void DesktopAppsTest::init() {
    static int round = 0;
    const QString base = m_root.path() + QStringLiteral("/r%1").arg(++round);
    m_data = base + QStringLiteral("/data");
    m_system = base + QStringLiteral("/system");
    m_config = base + QStringLiteral("/config");
    QDir().mkpath(m_data + QStringLiteral("/applications"));
    QDir().mkpath(m_system + QStringLiteral("/applications"));
    QDir().mkpath(m_config);
    // The fake data dir still needs the system MIME database.
    QVERIFY(QFile::link(m_mimeDatabase, m_system + QStringLiteral("/mime")));
    qputenv("XDG_DATA_HOME", QFile::encodeName(m_data));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(m_system));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_config));
    qputenv("XDG_CONFIG_DIRS", QFile::encodeName(base + QStringLiteral("/etc")));
    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    DesktopApps::reload();
}

void DesktopAppsTest::app(const QString& id, const QByteArray& body, const QString& dir) {
    const QString directory = dir.isEmpty() ? m_system + QStringLiteral("/applications") : dir;
    write(directory + QLatin1Char('/') + id, "[Desktop Entry]\nType=Application\n" + body);
}

void DesktopAppsTest::splitsExecLines() {
    QCOMPARE(DesktopApps::splitExec(QStringLiteral("okular %U")), (QStringList{"okular", "%U"}));
    QCOMPARE(DesktopApps::splitExec(QStringLiteral("  a   b  ")), (QStringList{"a", "b"}));
    QCOMPARE(DesktopApps::splitExec(QStringLiteral("\"/opt/My App/run\" --x \"two words\" %f")),
             (QStringList{"/opt/My App/run", "--x", "two words", "%f"}));
    QCOMPARE(DesktopApps::splitExec(QStringLiteral("sh -c \"echo \\\"hi\\\" \\$HOME\"")),
             (QStringList{"sh", "-c", "echo \"hi\" $HOME"}));
    QCOMPARE(DesktopApps::splitExec(QStringLiteral("app \"\"")), (QStringList{"app", ""}));
}

void DesktopAppsTest::expandsFieldCodes() {
    DesktopApp viewer;
    viewer.id = QStringLiteral("viewer.desktop");
    viewer.name = QStringLiteral("Viewer");
    viewer.iconName = QStringLiteral("viewer-icon");
    viewer.filePath = QStringLiteral("/usr/share/applications/viewer.desktop");
    const QStringList files = {QStringLiteral("/home/u/a b.png"), QStringLiteral("/home/u/c.png")};

    viewer.exec = QStringLiteral("viewer %F");
    QCOMPARE(DesktopApps::commandsFor(viewer, files),
             (QList<QStringList>{{"viewer", "/home/u/a b.png", "/home/u/c.png"}}));

    viewer.exec = QStringLiteral("viewer %U");
    QCOMPARE(DesktopApps::commandsFor(viewer, files),
             (QList<QStringList>{{"viewer", "file:///home/u/a%20b.png", "file:///home/u/c.png"}}));

    // Single-file apps are started once per file.
    viewer.exec = QStringLiteral("viewer --open=%f");
    QCOMPARE(DesktopApps::commandsFor(viewer, files),
             (QList<QStringList>{{"viewer", "--open=/home/u/a b.png"},
                                 {"viewer", "--open=/home/u/c.png"}}));

    viewer.exec = QStringLiteral("viewer %i --title %c %k %% %d %u");
    QCOMPARE(DesktopApps::commandsFor(viewer, {files.constFirst()}),
             (QList<QStringList>{{"viewer",
                                  "--icon",
                                  "viewer-icon",
                                  "--title",
                                  "Viewer",
                                  "/usr/share/applications/viewer.desktop",
                                  "%",
                                  "file:///home/u/a%20b.png"}}));

    // Without field codes the files are appended.
    viewer.exec = QStringLiteral("viewer --new-window");
    QCOMPARE(DesktopApps::commandsFor(viewer, files),
             (QList<QStringList>{{"viewer", "--new-window", "/home/u/a b.png", "/home/u/c.png"}}));

    // No files: file codes disappear.
    viewer.exec = QStringLiteral("viewer %f");
    QCOMPARE(DesktopApps::commandsFor(viewer, {}), (QList<QStringList>{{"viewer"}}));
}

void DesktopAppsTest::readsInstalledApps() {
    app(QStringLiteral("editor.desktop"),
        "Name=Editor\nName[de]=Bearbeiter\nIcon=accessories-text-editor\nExec=editor %F\n"
        "MimeType=text/plain;\n# comment\n[Desktop Action new]\nName=Ignored\nExec=ignored\n");
    app(QStringLiteral("hidden.desktop"), "Name=Hidden\nExec=hidden\nHidden=true\n");
    app(QStringLiteral("helper.desktop"),
        "Name=Helper\nExec=helper %f\nNoDisplay=true\nMimeType=text/plain;\n");
    app(QStringLiteral("gnome-only.desktop"), "Name=Gnome Only\nExec=g\nOnlyShowIn=GNOME;\n");
    app(QStringLiteral("not-kde.desktop"), "Name=Not KDE\nExec=n\nNotShowIn=KDE;\n");
    app(QStringLiteral("missing.desktop"), "Name=Missing\nExec=missing\nTryExec=/no/such/binary\n");
    app(QStringLiteral("link.desktop"), "Name=Link\nExec=x\n", QString());
    write(m_system + QStringLiteral("/applications/link.desktop"),
          "[Desktop Entry]\nType=Link\nName=L\nURL=x\n");
    app(QStringLiteral("kde/sub.desktop"), "Name=Sub\nExec=sub\n");
    // A user copy overrides the system one with the same id.
    app(QStringLiteral("editor.desktop"),
        "Name=My Editor\nExec=myeditor %F\nMimeType=text/plain;\n",
        m_data + QStringLiteral("/applications"));

    DesktopApps::reload();
    const QStringList visible = ids(DesktopApps::all());
    QCOMPARE(visible, (QStringList{"editor.desktop", "kde-sub.desktop"}));
    QCOMPARE(DesktopApps::byId(QStringLiteral("editor.desktop")).name, QStringLiteral("My Editor"));
    QCOMPARE(DesktopApps::byId(QStringLiteral("editor.desktop")).exec,
             QStringLiteral("myeditor %F"));
    // NoDisplay apps are not listed but can still open files.
    QVERIFY(DesktopApps::byId(QStringLiteral("helper.desktop")).isValid());
    QVERIFY(!DesktopApps::byId(QStringLiteral("hidden.desktop")).isValid());
    QVERIFY(!DesktopApps::byId(QStringLiteral("missing.desktop")).isValid());
}

void DesktopAppsTest::ordersAppsForAType() {
    app(QStringLiteral("zeta.desktop"), "Name=Zeta\nExec=zeta %f\nMimeType=image/png;\n");
    app(QStringLiteral("alpha.desktop"),
        "Name=Alpha\nExec=alpha %f\nMimeType=image/png;image/jpeg;\n");
    DesktopApps::reload();
    // Without a configured default: alphabetical, and the first is the default.
    QCOMPARE(ids(DesktopApps::forMimeType(QStringLiteral("image/png"))),
             (QStringList{"alpha.desktop", "zeta.desktop"}));
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("image/png")).id,
             QStringLiteral("alpha.desktop"));
    QVERIFY(!DesktopApps::defaultFor(QStringLiteral("application/x-nothing-opens-this")).isValid());
}

void DesktopAppsTest::honoursMimeappsList() {
    app(QStringLiteral("zeta.desktop"), "Name=Zeta\nExec=zeta %f\nMimeType=image/png;\n");
    app(QStringLiteral("alpha.desktop"), "Name=Alpha\nExec=alpha %f\nMimeType=image/png;\n");
    app(QStringLiteral("beta.desktop"), "Name=Beta\nExec=beta %f\n");
    write(m_system + QStringLiteral("/applications/mimeapps.list"),
          "[Default Applications]\nimage/png=alpha.desktop;\n");
    // The user's file wins, and its desktop-specific variant wins over that.
    write(m_config + QStringLiteral("/mimeapps.list"),
          "[Default Applications]\nimage/png=uninstalled.desktop;zeta.desktop;\n"
          "[Added Associations]\nimage/png=beta.desktop;\n"
          "[Removed Associations]\nimage/png=alpha.desktop;\n");
    DesktopApps::reload();
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("image/png")).id,
             QStringLiteral("zeta.desktop"));
    QCOMPARE(ids(DesktopApps::forMimeType(QStringLiteral("image/png"))),
             (QStringList{"zeta.desktop", "beta.desktop"}));

    write(m_config + QStringLiteral("/kde-mimeapps.list"),
          "[Default Applications]\nimage/png=beta.desktop\n");
    // The cache notices changed files on its own.
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("image/png")).id,
             QStringLiteral("beta.desktop"));
}

void DesktopAppsTest::inheritsFromParentTypes() {
    app(QStringLiteral("texteditor.desktop"),
        "Name=Text Editor\nExec=te %F\nMimeType=text/plain;\n");
    app(QStringLiteral("ide.desktop"), "Name=IDE\nExec=ide %F\nMimeType=text/x-c++src;\n");
    DesktopApps::reload();
    // C++ source is a kind of text: both apps, the specific one first.
    QCOMPARE(ids(DesktopApps::forMimeType(QStringLiteral("text/x-c++src"))),
             (QStringList{"ide.desktop", "texteditor.desktop"}));
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("text/x-c++src")).id,
             QStringLiteral("ide.desktop"));
    // Aliases resolve to the canonical type.
    app(QStringLiteral("zipper.desktop"),
        "Name=Zipper\nExec=z %f\nMimeType=application/x-zip-compressed;\n");
    DesktopApps::reload();
    QCOMPARE(ids(DesktopApps::forMimeType(QStringLiteral("application/zip"))),
             QStringList{"zipper.desktop"});
}

void DesktopAppsTest::intersectsForSeveralFiles() {
    app(QStringLiteral("images.desktop"),
        "Name=Images\nExec=i %F\nMimeType=image/png;image/jpeg;\n");
    app(QStringLiteral("pngonly.desktop"), "Name=PNG Only\nExec=p %F\nMimeType=image/png;\n");
    DesktopApps::reload();
    QTemporaryDir dir;
    write(dir.path() + QStringLiteral("/a.png"), "\x89PNG\r\n\x1a\n");
    write(dir.path() + QStringLiteral("/b.jpg"), "\xff\xd8\xff\xe0");
    QCOMPARE(DesktopApps::mimeTypeOf(dir.path()), QStringLiteral("inode/directory"));
    QCOMPARE(DesktopApps::mimeTypeOf(dir.path() + QStringLiteral("/a.png")),
             QStringLiteral("image/png"));
    QCOMPARE(ids(DesktopApps::forFiles({dir.path() + QStringLiteral("/a.png")})),
             (QStringList{"images.desktop", "pngonly.desktop"}));
    QCOMPARE(ids(DesktopApps::forFiles(
                 {dir.path() + QStringLiteral("/a.png"), dir.path() + QStringLiteral("/b.jpg")})),
             QStringList{"images.desktop"});
}

void DesktopAppsTest::savesDefaults() {
    app(QStringLiteral("one.desktop"), "Name=One\nExec=one %f\nMimeType=text/plain;\n");
    app(QStringLiteral("two.desktop"), "Name=Two\nExec=two %f\nMimeType=text/plain;\n");
    write(m_config + QStringLiteral("/mimeapps.list"),
          "[Added Associations]\ntext/plain=two.desktop;\n\n[Default "
          "Applications]\ntext/plain=one.desktop;\n"
          "image/png=keep.desktop;\n");
    DesktopApps::reload();
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("text/plain")).id,
             QStringLiteral("one.desktop"));

    QVERIFY(DesktopApps::setDefault(QStringLiteral("text/plain"), QStringLiteral("two.desktop")));
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("text/plain")).id,
             QStringLiteral("two.desktop"));
    QFile file(m_config + QStringLiteral("/mimeapps.list"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray content = file.readAll();
    QVERIFY(content.contains("text/plain=two.desktop;"));
    QVERIFY(content.contains("image/png=keep.desktop;"));
    QVERIFY(content.contains("[Added Associations]"));
    QCOMPARE(content.count("text/plain="), 2); // added + default

    // Works without an existing file too.
    QFile::remove(m_config + QStringLiteral("/mimeapps.list"));
    QVERIFY(DesktopApps::setDefault(QStringLiteral("text/plain"), QStringLiteral("one.desktop")));
    QCOMPARE(DesktopApps::defaultFor(QStringLiteral("text/plain")).id,
             QStringLiteral("one.desktop"));
}

void DesktopAppsTest::launchesWithFiles() {
    QTemporaryDir dir;
    const QString log = dir.path() + QStringLiteral("/log.txt");
    const QString script = dir.path() + QStringLiteral("/record.sh");
    write(script,
          "#!/bin/sh\nfor a in \"$@\"; do echo \"$a\"; done > \"$FYLIX_TEST_LOG.tmp\"\n"
          "mv \"$FYLIX_TEST_LOG.tmp\" \"$FYLIX_TEST_LOG\"\n");
    QVERIFY(QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    qputenv("FYLIX_TEST_LOG", QFile::encodeName(log));

    app(QStringLiteral("recorder.desktop"),
        "Name=Recorder\nExec=\"" + QFile::encodeName(script) +
            "\" --flag %F\nMimeType=text/plain;\n");
    DesktopApps::reload();
    const DesktopApp recorder = DesktopApps::byId(QStringLiteral("recorder.desktop"));
    QVERIFY(recorder.isValid());

    const QStringList files = {dir.path() + QStringLiteral("/first file.txt"),
                               dir.path() + QStringLiteral("/$(x).txt")};
    QString error;
    QVERIFY2(DesktopApps::launch(recorder, files, &error), qPrintable(error));
    QTRY_VERIFY(QFileInfo::exists(log));
    QFile output(log);
    QVERIFY(output.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(output.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts),
             QStringList({QStringLiteral("--flag")}) + files);

    DesktopApp broken;
    broken.id = QStringLiteral("broken.desktop");
    broken.exec = QStringLiteral("/no/such/program %f");
    QVERIFY(!DesktopApps::launch(broken, files, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(
        !DesktopApps::launchCommand(QStringLiteral("definitely-not-installed-xyz"), files, &error));
    QVERIFY(error.contains(QStringLiteral("not installed")));
}

void DesktopAppsTest::runsFiles() {
    using DesktopApps::RunKind;
    QTemporaryDir dir;
    const QString log = dir.filePath(QStringLiteral("ran.txt"));
    qputenv("FYLIX_RUN_LOG", QFile::encodeName(log));

    const QString appImage = dir.filePath(QStringLiteral("Tool-x86_64.AppImage"));
    write(appImage, "#!/bin/sh\npwd > \"$FYLIX_RUN_LOG\"\n");
    QVERIFY(QFile::setPermissions(appImage, QFile::ReadOwner | QFile::WriteOwner));
    const QString jar = dir.filePath(QStringLiteral("game.jar"));
    write(jar, QByteArray("PK\x03\x04", 4) + QByteArray(40, '\0'));
    const QString exe = dir.filePath(QStringLiteral("setup.exe"));
    write(exe, "MZ" + QByteArray(200, '\0'));
    const QString msi = dir.filePath(QStringLiteral("setup.msi"));
    write(msi, QByteArray(64, '\0'));
    const QString script = dir.filePath(QStringLiteral("build.sh"));
    write(script, "#!/bin/sh\necho hi\n");
    const QString program = dir.filePath(QStringLiteral("program"));
    QVERIFY(QFile::copy(QStandardPaths::findExecutable(QStringLiteral("true")), program));
    const QString notes = dir.filePath(QStringLiteral("notes.txt"));
    write(notes, "just text");

    QCOMPARE(DesktopApps::runKindOf(appImage), RunKind::AppImage);
    QCOMPARE(DesktopApps::runKindOf(jar), RunKind::Java);
    QCOMPARE(DesktopApps::runKindOf(exe), RunKind::Windows);
    QCOMPARE(DesktopApps::runKindOf(msi), RunKind::Windows);
    QCOMPARE(DesktopApps::runKindOf(script), RunKind::Script);
    QCOMPARE(DesktopApps::runKindOf(program), RunKind::Program);
    // A downloaded program has no executable permission yet; a library is not a program.
    QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner));
    QCOMPARE(DesktopApps::runKindOf(program), RunKind::Program);
    QVERIFY(DesktopApps::runNeedsExecutable(program));
    const QString library = dir.filePath(QStringLiteral("libthing.so.1"));
    QVERIFY(QFile::copy(program, library));
    QCOMPARE(DesktopApps::runKindOf(library), RunKind::None);
    QCOMPARE(DesktopApps::runKindOf(notes), RunKind::None);
    QCOMPARE(DesktopApps::runKindOf(dir.path()), RunKind::None);
    QCOMPARE(DesktopApps::runLabel(RunKind::Java), QStringLiteral("Run with Java"));

    // An AppImage must be made executable first; then it runs in its folder.
    QVERIFY(DesktopApps::runNeedsExecutable(appImage));
    QVERIFY(!DesktopApps::runNeedsExecutable(jar));
    QVERIFY(
        QFile::setPermissions(appImage, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QVERIFY(!DesktopApps::runNeedsExecutable(appImage));
    QString error;
    QVERIFY2(DesktopApps::run(appImage, &error), qPrintable(error));
    QTRY_VERIFY(QFileInfo(log).size() > 0);
    QFile ran(log);
    QVERIFY(ran.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(ran.readAll().trimmed()), QFileInfo(dir.path()).canonicalFilePath());

    // Missing tools are named; present ones are used.
    QTemporaryDir bin;
    const QByteArray oldPath = qgetenv("PATH");
    const QByteArray oldTerminal = qgetenv("TERMINAL");
    qputenv("PATH", QFile::encodeName(bin.path()));
    qunsetenv("TERMINAL");
    QVERIFY(DesktopApps::runCommand(jar, &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("Java")));
    QVERIFY(DesktopApps::runCommand(exe, &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("Wine")));
    QVERIFY(DesktopApps::runCommand(script, &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("terminal")));
    QVERIFY(!DesktopApps::run(notes, &error));
    for (const char* tool : {"java", "wine", "konsole"}) {
        const QString path = bin.filePath(QString::fromLatin1(tool));
        write(path, "#!/bin/sh\n");
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::ExeOwner));
    }
    QCOMPARE(DesktopApps::runCommand(jar),
             (QStringList{QStringLiteral("java"), QStringLiteral("-jar"), jar}));
    QCOMPARE(DesktopApps::runCommand(exe), (QStringList{QStringLiteral("wine"), exe}));
    QCOMPARE(DesktopApps::runCommand(msi),
             (QStringList{
                 QStringLiteral("wine"), QStringLiteral("msiexec"), QStringLiteral("/i"), msi}));
    // A script without the executable permission goes through its interpreter, in a terminal.
    const QStringList terminal = DesktopApps::runCommand(script);
    QCOMPARE(terminal.mid(0, 2), (QStringList{QStringLiteral("konsole"), QStringLiteral("-e")}));
    QCOMPARE(terminal.mid(terminal.size() - 2), (QStringList{QStringLiteral("bash"), script}));
    qputenv("PATH", oldPath);
    qputenv("TERMINAL", oldTerminal);
}

QTEST_MAIN(DesktopAppsTest)
#include "tst_desktopapps.moc"
