#include "TestSupport.h"
#include "mainwindow/MainWindow.h"
#include "platform/WindowEffects.h"
#include "themes/ThemeManager.h"
#include "ui/BrowserTab.h"
#include "ui/Icons.h"
#include "ui/PathBar.h"
#include "ui/SettingsDialog.h"
#include "ui/Sidebar.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QDir>
#include <QLineEdit>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest>

class AppearanceTest final : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase();
    void init();

    void everyThemeApplies();
    void unknownThemeIsRejected();
    void themesHaveReadableContrast();
    void iconsRenderInThemeColours();
    void opacityMakesTheWindowTranslucent();
    void opacityIsClampedAndPersisted();
    void corruptedThemeFallsBackToDefault();
    void settingsDialogAppliesLive();
    void blurWithoutSupportIsHarmless();
    void pathBarShowsCrumbsAndEdits();
    void pathBarElidesLongPaths();
    void tabBarHidesWithOneTab();
    void sidebarHighlightsCurrentPlace();

  private:
    QTemporaryDir m_root;
};

void AppearanceTest::initTestCase() {
    TestSupport::isolateSettings();
    QVERIFY(m_root.isValid());
}

void AppearanceTest::init() {
    TestSupport::clearSettings();
    QVERIFY(ThemeManager::apply(QString::fromLatin1(ThemeManager::DefaultTheme)));
}

void AppearanceTest::everyThemeApplies() {
    const QStringList themes = ThemeManager::availableThemes();
    QVERIFY(themes.size() >= 10);
    QVERIFY(themes.contains(QString::fromLatin1(ThemeManager::DefaultTheme)));

    QSignalSpy spy(&ThemeManager::instance(), &ThemeManager::themeChanged);
    for (const QString& name : themes) {
        QVERIFY2(ThemeManager::apply(name), qPrintable(name));
        QCOMPARE(ThemeManager::current().name, name);
        QCOMPARE(QApplication::palette().color(QPalette::Highlight),
                 ThemeManager::current().accent);
        QVERIFY(!qApp->styleSheet().isEmpty());
        // Every placeholder was substituted.
        QVERIFY2(!qApp->styleSheet().contains(QLatin1Char('@')), qPrintable(name));
    }
    QCOMPARE(spy.count(), themes.size());
}

void AppearanceTest::unknownThemeIsRejected() {
    QVERIFY(!ThemeManager::apply(QStringLiteral("No Such Theme")));
    QCOMPARE(ThemeManager::current().name, QString::fromLatin1(ThemeManager::DefaultTheme));
}

void AppearanceTest::themesHaveReadableContrast() {
    // WCAG contrast between text and background must be at least 4.5:1 for
    // primary text on both the file area and the sidebar.
    const auto luminance = [](const QColor& color) {
        const auto channel = [](qreal value) {
            return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) +
               0.0722 * channel(color.blueF());
    };
    const auto contrast = [&luminance](const QColor& a, const QColor& b) {
        const qreal la = luminance(a);
        const qreal lb = luminance(b);
        return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
    };

    for (const QString& name : ThemeManager::availableThemes()) {
        const Theme theme = *ThemeManager::theme(name);
        QVERIFY2(contrast(theme.text, theme.base) >= 4.5, qPrintable(name));
        QVERIFY2(contrast(theme.text, theme.sidebar) >= 4.5, qPrintable(name));
        QVERIFY2(contrast(theme.text, theme.surface) >= 4.5, qPrintable(name));
        QVERIFY2(contrast(theme.muted, theme.base) >= 3.0, qPrintable(name));
        QVERIFY2(contrast(theme.onAccent(), theme.accent) >= 3.0, qPrintable(name));
    }
}

void AppearanceTest::iconsRenderInThemeColours() {
    const auto dominantColour = [](const QPixmap& pixmap) {
        const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
        int opaque = 0;
        QColor found;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor c = image.pixelColor(x, y);
                if (c.alpha() == 255) {
                    ++opaque;
                    found = c;
                }
            }
        }
        return std::pair{opaque, found};
    };

    for (int name = 0; name <= static_cast<int>(Icons::Name::Info); ++name) {
        const QIcon icon = Icons::icon(static_cast<Icons::Name>(name));
        QVERIFY(!icon.isNull());
        const auto [opaque, colour] = dominantColour(icon.pixmap(QSize(48, 48)));
        QVERIFY2(opaque > 10, qPrintable(QStringLiteral("icon %1 is empty").arg(name)));
    }

    const QIcon home = Icons::icon(Icons::Name::Home);
    QCOMPARE(dominantColour(home.pixmap(QSize(48, 48))).second, ThemeManager::current().text);
    QCOMPARE(dominantColour(home.pixmap(QSize(48, 48), QIcon::Normal, QIcon::On)).second,
             ThemeManager::current().accent);

    // Switching theme recolours existing icons.
    QVERIFY(ThemeManager::apply(QStringLiteral("Fylix Light")));
    QCOMPARE(dominantColour(home.pixmap(QSize(48, 48))).second, ThemeManager::current().text);
}

void AppearanceTest::opacityMakesTheWindowTranslucent() {
    MainWindow window({m_root.path()});
    window.resize(900, 600);
    QVERIFY(window.testAttribute(Qt::WA_TranslucentBackground));

    const auto alphaAt = [&window](const QPoint& point) {
        return window.grab().toImage().pixelColor(point).alpha();
    };
    // A point in empty file area and one in the sidebar below its items.
    const QPoint contentPoint(window.width() - 40, window.height() - 60);
    const QPoint sidebarPoint(20, window.height() - 20);

    QCOMPARE(alphaAt(contentPoint), 255);
    QCOMPARE(alphaAt(sidebarPoint), 255);

    window.setOpacity(60);
    QVERIFY(qAbs(alphaAt(contentPoint) - 153) <= 2);
    QVERIFY(qAbs(alphaAt(sidebarPoint) - 153) <= 2);
}

void AppearanceTest::opacityIsClampedAndPersisted() {
    {
        MainWindow window({m_root.path()});
        window.setOpacity(5);
        QCOMPARE(window.opacity(), MainWindow::MinimumOpacity);
        window.setOpacity(250);
        QCOMPARE(window.opacity(), 100);
        window.setOpacity(75);
        window.setBlurEnabled(false);
        QVERIFY(window.applyTheme(QStringLiteral("Nord")));
    }

    MainWindow reopened({m_root.path()});
    QCOMPARE(reopened.opacity(), 75);
    QVERIFY(!reopened.blurEnabled());
    QCOMPARE(reopened.themeName(), QStringLiteral("Nord"));
    QCOMPARE(ThemeManager::current().name, QStringLiteral("Nord"));
}

void AppearanceTest::corruptedThemeFallsBackToDefault() {
    {
        QSettings settings;
        settings.setValue(QStringLiteral("appearance/theme"), QStringLiteral("Vela Dark"));
        settings.setValue(QStringLiteral("appearance/opacity"), -40);
    }
    MainWindow window({m_root.path()});
    QCOMPARE(window.themeName(), QString::fromLatin1(ThemeManager::DefaultTheme));
    QCOMPARE(window.opacity(), MainWindow::MinimumOpacity);
}

void AppearanceTest::settingsDialogAppliesLive() {
    MainWindow window({m_root.path()});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QPointer<SettingsDialog> dialog = window.showSettings();
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());

    QAbstractButton* draculaCard = nullptr;
    for (QToolButton* card : dialog->findChildren<QToolButton*>(QStringLiteral("themeCard"))) {
        if (card->property("themeName").toString() == QStringLiteral("Dracula")) {
            draculaCard = card;
        }
    }
    QVERIFY(draculaCard != nullptr);
    draculaCard->click();
    QCOMPARE(window.themeName(), QStringLiteral("Dracula"));
    QCOMPARE(ThemeManager::current().name, QStringLiteral("Dracula"));

    auto* slider = dialog->findChild<QSlider*>(QStringLiteral("opacitySlider"));
    QVERIFY(slider != nullptr);
    slider->setValue(70);
    QCOMPARE(window.opacity(), 70);

    auto* blur = dialog->findChild<QCheckBox*>(QStringLiteral("blurCheck"));
    QVERIFY(blur != nullptr);
    // Without a blur-capable compositor the option is greyed out.
    QCOMPARE(blur->isEnabled(), WindowEffects::blurSupported());

    dialog->accept();
    QTRY_VERIFY(dialog.isNull()); // deleted on close

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("appearance/theme")).toString(),
             QStringLiteral("Dracula"));
    QCOMPARE(settings.value(QStringLiteral("appearance/opacity")).toInt(), 70);
}

void AppearanceTest::blurWithoutSupportIsHarmless() {
    MainWindow window({m_root.path()});
    window.setOpacity(50);
    window.setBlurEnabled(true);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.setBlurEnabled(false);
    window.setBlurEnabled(true);
    WindowEffects::setBlurBehind(nullptr, true);
    QVERIFY(window.isVisible());
}

void AppearanceTest::pathBarShowsCrumbsAndEdits() {
    PathBar bar;
    bar.resize(800, 34);
    bar.show();
    QVERIFY(QTest::qWaitForWindowExposed(&bar));

    const QString home = QDir::cleanPath(QDir::homePath());
    bar.setPath(home + QStringLiteral("/Projects/fylix"));
    QCOMPARE(bar.visibleCrumbPaths(),
             (QStringList{home,
                          home + QStringLiteral("/Projects"),
                          home + QStringLiteral("/Projects/fylix")}));
    QCOMPARE(bar.lineEdit()->text(), home + QStringLiteral("/Projects/fylix"));

    bar.setPath(QStringLiteral("/usr/share"));
    QCOMPARE(
        bar.visibleCrumbPaths(),
        (QStringList{QStringLiteral("/"), QStringLiteral("/usr"), QStringLiteral("/usr/share")}));

    QSignalSpy crumbSpy(&bar, &PathBar::crumbActivated);
    auto* usr = bar.findChildren<QToolButton*>(QStringLiteral("crumb")).at(2); // "…", "/", "usr"
    QCOMPARE(usr->text(), QStringLiteral("usr"));
    usr->click();
    QCOMPARE(crumbSpy.count(), 1);
    QCOMPARE(crumbSpy.at(0).at(0).toString(), QStringLiteral("/usr"));

    // Clicking empty space switches to editing; Escape returns.
    QSignalSpy cancelSpy(&bar, &PathBar::editCancelled);
    QTest::mouseClick(&bar, Qt::LeftButton, {}, QPoint(bar.width() - 20, 17));
    QVERIFY(bar.isEditing());
    QVERIFY(bar.lineEdit()->isVisible());
    QTRY_VERIFY(bar.lineEdit()->hasFocus());
    QCOMPARE(bar.lineEdit()->selectedText(), QStringLiteral("/usr/share"));
    QTest::keyClick(bar.lineEdit(), Qt::Key_Escape);
    QVERIFY(!bar.isEditing());
    QCOMPARE(cancelSpy.count(), 1);

    QSignalSpy submitSpy(&bar, &PathBar::editSubmitted);
    bar.startEditing();
    bar.lineEdit()->setText(QStringLiteral("~/Music"));
    QTest::keyClick(bar.lineEdit(), Qt::Key_Return);
    QCOMPARE(submitSpy.count(), 1);
    QCOMPARE(submitSpy.at(0).at(0).toString(), QStringLiteral("~/Music"));
}

void AppearanceTest::pathBarElidesLongPaths() {
    PathBar bar;
    bar.resize(300, 34);
    bar.show();
    QVERIFY(QTest::qWaitForWindowExposed(&bar));

    QString deep = QStringLiteral("/srv");
    for (int i = 0; i < 12; ++i) {
        deep += QStringLiteral("/folder-number-%1").arg(i);
    }
    bar.setPath(deep);

    const QStringList visible = bar.visibleCrumbPaths();
    QVERIFY(!visible.isEmpty());
    QCOMPARE(visible.last(), deep); // the current folder always stays
    QVERIFY(visible.size() < 14);   // leading folders were dropped

    // Widening shows them again.
    bar.resize(4000, 34);
    QTRY_COMPARE(bar.visibleCrumbPaths().size(), 14);
}

void AppearanceTest::tabBarHidesWithOneTab() {
    MainWindow window({m_root.path()});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTabBar* bar = window.tabWidget()->tabBar();
    QVERIFY(!bar->isVisible());

    window.createTab(m_root.path());
    QTRY_VERIFY(bar->isVisible());
    QVERIFY(bar->tabButton(0, QTabBar::RightSide) != nullptr);

    // The close button closes its own tab even after tabs are reordered.
    auto* secondClose = qobject_cast<QToolButton*>(bar->tabButton(1, QTabBar::RightSide));
    bar->moveTab(1, 0);
    secondClose->click();
    QCOMPARE(window.tabWidget()->count(), 1);
    QTRY_VERIFY(!bar->isVisible());
}

void AppearanceTest::sidebarHighlightsCurrentPlace() {
    MainWindow window({QDir::homePath()});
    QCOMPARE(window.sidebar()->selectedPath(), QDir::cleanPath(QDir::homePath()));

    window.currentBrowserTab()->navigateTo(QStringLiteral("/"));
    QCOMPARE(window.sidebar()->selectedPath(), QStringLiteral("/"));

    window.currentBrowserTab()->navigateTo(m_root.path());
    QVERIFY(window.sidebar()->selectedPath().isEmpty());
}

QTEST_MAIN(AppearanceTest)

#include "tst_appearance.moc"
