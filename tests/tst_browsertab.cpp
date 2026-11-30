#include "TestSupport.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class BrowserTabTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();

    void startsAtInitialPath();
    void fallsBackToHomeForInvalidPath();
    void recordsHistoryAndNavigatesBackAndForward();
    void newNavigationDropsForwardHistory();
    void ignoresMissingDirectories();
    void navigatingToCurrentDirectoryDoesNotGrowHistory();
    void goUpStopsAtRoot();
    void skipsDeletedDirectoriesInHistory();
    void titlesReflectLocation();
    void emitsLocationChangedOncePerNavigation();

  private:
    QTemporaryDir m_root;
    QString m_a;
    QString m_b;
    QString m_c;
};

void BrowserTabTest::initTestCase() {
    TestSupport::isolateSettings();
    QVERIFY(m_root.isValid());
}

void BrowserTabTest::init() {
    QDir root(m_root.path());
    for (const QString& name : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
        root.mkpath(name);
    }
    m_a = QDir::cleanPath(root.filePath(QStringLiteral("a")));
    m_b = QDir::cleanPath(root.filePath(QStringLiteral("b")));
    m_c = QDir::cleanPath(root.filePath(QStringLiteral("c")));
}

void BrowserTabTest::startsAtInitialPath() {
    BrowserTab tab(m_a);
    QCOMPARE(tab.currentPath(), m_a);
    QCOMPARE(tab.history(), QVector<QString>{m_a});
    QVERIFY(!tab.canGoBack());
    QVERIFY(!tab.canGoForward());
}

void BrowserTabTest::fallsBackToHomeForInvalidPath() {
    BrowserTab tab(QStringLiteral("/definitely/not/here"));
    QCOMPARE(tab.currentPath(), QDir::cleanPath(QDir::homePath()));
    // History must match what is displayed.
    QCOMPARE(tab.history(), QVector<QString>{tab.currentPath()});
}

void BrowserTabTest::recordsHistoryAndNavigatesBackAndForward() {
    BrowserTab tab(m_a);
    QVERIFY(tab.navigateTo(m_b));
    QVERIFY(tab.navigateTo(m_c));

    QCOMPARE(tab.history(), (QVector<QString>{m_a, m_b, m_c}));
    QVERIFY(tab.canGoBack());
    QVERIFY(!tab.canGoForward());

    tab.goBack();
    QCOMPARE(tab.currentPath(), m_b);
    tab.goBack();
    QCOMPARE(tab.currentPath(), m_a);
    QVERIFY(!tab.canGoBack());

    tab.goBack(); // no-op at the start
    QCOMPARE(tab.currentPath(), m_a);

    tab.goForward();
    tab.goForward();
    QCOMPARE(tab.currentPath(), m_c);
    QVERIFY(!tab.canGoForward());
}

void BrowserTabTest::newNavigationDropsForwardHistory() {
    BrowserTab tab(m_a);
    tab.navigateTo(m_b);
    tab.navigateTo(m_c);
    tab.goBack();
    tab.goBack();

    QVERIFY(tab.navigateTo(m_c));
    QCOMPARE(tab.history(), (QVector<QString>{m_a, m_c}));
    QVERIFY(!tab.canGoForward());
}

void BrowserTabTest::ignoresMissingDirectories() {
    BrowserTab tab(m_a);
    QVERIFY(!tab.navigateTo(QDir(m_root.path()).filePath(QStringLiteral("missing"))));
    QCOMPARE(tab.currentPath(), m_a);
    QCOMPARE(tab.history().size(), 1);
}

void BrowserTabTest::navigatingToCurrentDirectoryDoesNotGrowHistory() {
    BrowserTab tab(m_a);
    QVERIFY(tab.navigateTo(m_a + QStringLiteral("/")));
    QVERIFY(tab.navigateTo(m_a + QStringLiteral("/../a")));
    QCOMPARE(tab.history().size(), 1);
}

void BrowserTabTest::goUpStopsAtRoot() {
    BrowserTab tab(m_a);
    tab.goUp();
    QCOMPARE(tab.currentPath(), QDir::cleanPath(m_root.path()));

    tab.navigateTo(QStringLiteral("/"));
    const qsizetype historySize = tab.history().size();
    tab.goUp();
    QCOMPARE(tab.currentPath(), QStringLiteral("/"));
    QCOMPARE(tab.history().size(), historySize);
}

void BrowserTabTest::skipsDeletedDirectoriesInHistory() {
    // Regression: going back to a deleted folder used to move the history index
    // while the view stayed put, leaving back/forward out of sync.
    BrowserTab tab(m_a);
    tab.navigateTo(m_b);
    tab.navigateTo(m_c);

    QVERIFY(QDir(m_b).removeRecursively());

    tab.goBack();
    QCOMPARE(tab.currentPath(), m_a);
    QCOMPARE(tab.history(), (QVector<QString>{m_a, m_c}));
    QCOMPARE(tab.historyIndex(), 0);

    tab.goForward();
    QCOMPARE(tab.currentPath(), m_c);
    QCOMPARE(tab.historyIndex(), 1);

    // Forward entries that vanished are pruned too.
    tab.goBack();
    QVERIFY(QDir(m_c).removeRecursively());
    tab.goForward();
    QCOMPARE(tab.currentPath(), m_a);
    QCOMPARE(tab.history(), QVector<QString>{m_a});
    QVERIFY(!tab.canGoForward());
}

void BrowserTabTest::titlesReflectLocation() {
    BrowserTab tab(m_a);
    QCOMPARE(tab.tabTitle(), QStringLiteral("a"));

    tab.navigateTo(QStringLiteral("/"));
    QCOMPARE(tab.tabTitle(), QStringLiteral("Filesystem"));

    tab.navigateTo(QDir::homePath());
    QCOMPARE(tab.tabTitle(), QStringLiteral("Home"));
}

void BrowserTabTest::emitsLocationChangedOncePerNavigation() {
    BrowserTab tab(m_a);
    QSignalSpy locationSpy(&tab, &BrowserTab::locationChanged);
    QSignalSpy titleSpy(&tab, &BrowserTab::tabTitleChanged);

    tab.navigateTo(m_b);

    QCOMPARE(locationSpy.count(), 1);
    QCOMPARE(locationSpy.at(0).at(0).toString(), m_b);
    QCOMPARE(titleSpy.count(), 1);
    QCOMPARE(titleSpy.at(0).at(0).toString(), QStringLiteral("b"));
}

QTEST_MAIN(BrowserTabTest)

#include "tst_browsertab.moc"
