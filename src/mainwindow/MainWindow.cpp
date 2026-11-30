#include "MainWindow.h"

#include "filesystem/DirectoryModel.h"
#include "filesystem/PathUtils.h"
#include "themes/ThemeManager.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/Sidebar.h"

#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>
#include <QWidget>

namespace {

const QString DefaultTheme = QStringLiteral("Fylix Dark");

FileBrowser::ViewMode viewModeFromInt(int value) {
    switch (value) {
    case 1:
        return FileBrowser::ViewMode::Details;
    case 2:
        return FileBrowser::ViewMode::Compact;
    default:
        return FileBrowser::ViewMode::Icons;
    }
}

} // namespace

MainWindow::MainWindow(const QStringList& initialPaths, QWidget* parent) : QMainWindow(parent) {
    setupInterface();
    setupToolbar();
    setupConnections();
    setupShortcuts();

    QSettings settings;

    {
        // Restoring the toggle must not overwrite the stored value or touch tabs.
        const QSignalBlocker blocker(m_hiddenFilesAction);
        m_hiddenFilesAction->setChecked(
            settings.value(QStringLiteral("view/showHidden"), false).toBool());
    }

    if (initialPaths.isEmpty()) {
        const QString lastPath =
            settings.value(QStringLiteral("navigation/lastPath"), QDir::homePath()).toString();
        createTab(QFileInfo(lastPath).isDir() ? lastPath : QDir::homePath());
    } else {
        for (const QString& path : initialPaths) {
            createTab(path);
        }
        m_tabs->setCurrentIndex(0);
    }

    setMinimumSize(720, 440);
    if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray())) {
        resize(1120, 740);
    }
    restoreState(settings.value(QStringLiteral("window/state")).toByteArray());

    const QString theme =
        settings.value(QStringLiteral("appearance/theme"), DefaultTheme).toString();
    if (!ThemeManager::apply(theme)) {
        // Unknown or corrupted theme name in the config file.
        (void)ThemeManager::apply(DefaultTheme);
    }

    updateWindowTitle();
}

QTabWidget* MainWindow::tabWidget() const noexcept {
    return m_tabs;
}

Sidebar* MainWindow::sidebar() const noexcept {
    return m_sidebar;
}

QLineEdit* MainWindow::locationEdit() const noexcept {
    return m_locationEdit;
}

QString MainWindow::statusText() const {
    return m_statusLabel->text();
}

void MainWindow::setupInterface() {
    setObjectName(QStringLiteral("fylixMainWindow"));
    setWindowTitle(QStringLiteral("Fylix File Manager"));

    auto* centralWidget = new QWidget(this);
    auto* mainLayout = new QHBoxLayout(centralWidget);

    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* splitter = new QSplitter(Qt::Horizontal, centralWidget);
    splitter->setObjectName(QStringLiteral("mainSplitter"));

    m_sidebar = new Sidebar(splitter);
    m_sidebar->setMinimumWidth(150);
    m_sidebar->setMaximumWidth(360);

    m_tabs = new QTabWidget(splitter);
    m_tabs->setObjectName(QStringLiteral("browserTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setElideMode(Qt::ElideMiddle);

    splitter->addWidget(m_sidebar);
    splitter->addWidget(m_tabs);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 900});

    mainLayout->addWidget(splitter);
    setCentralWidget(centralWidget);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    statusBar()->addWidget(m_statusLabel, 1);
    statusBar()->setSizeGripEnabled(true);
}

void MainWindow::setupToolbar() {
    m_toolbar = addToolBar(QStringLiteral("Navigation"));
    m_toolbar->setObjectName(QStringLiteral("navigationToolbar"));
    m_toolbar->setMovable(false);
    m_toolbar->setFloatable(false);
    m_toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_toolbar->setIconSize(QSize(18, 18));

    m_backAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("go-previous")),
                                        QStringLiteral("Back"));
    m_backAction->setObjectName(QStringLiteral("backAction"));
    m_backAction->setToolTip(QStringLiteral("Back (Alt+Left)"));
    m_backAction->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::Key_Back)});
    m_backAction->setEnabled(false);

    m_forwardAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("go-next")),
                                           QStringLiteral("Forward"));
    m_forwardAction->setObjectName(QStringLiteral("forwardAction"));
    m_forwardAction->setToolTip(QStringLiteral("Forward (Alt+Right)"));
    m_forwardAction->setShortcuts(
        {QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(Qt::Key_Forward)});
    m_forwardAction->setEnabled(false);

    m_upAction =
        m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("go-up")), QStringLiteral("Up"));
    m_upAction->setObjectName(QStringLiteral("upAction"));
    m_upAction->setToolTip(QStringLiteral("Parent directory (Alt+Up)"));
    m_upAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));

    m_refreshAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")),
                                           QStringLiteral("Refresh"));
    m_refreshAction->setObjectName(QStringLiteral("refreshAction"));
    m_refreshAction->setToolTip(QStringLiteral("Refresh directory (F5)"));
    m_refreshAction->setShortcut(QKeySequence(Qt::Key_F5));

    m_toolbar->addSeparator();

    m_locationEdit = new QLineEdit(m_toolbar);
    m_locationEdit->setObjectName(QStringLiteral("locationEdit"));
    m_locationEdit->setPlaceholderText(QStringLiteral("Enter a folder path"));
    m_locationEdit->setClearButtonEnabled(true);
    m_locationEdit->setMinimumWidth(220);
    m_toolbar->addWidget(m_locationEdit);

    m_toolbar->addSeparator();

    m_newFolderAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("folder-new")),
                                             QStringLiteral("New Folder"));
    m_newFolderAction->setObjectName(QStringLiteral("newFolderAction"));
    m_newFolderAction->setToolTip(QStringLiteral("Create a folder (Ctrl+Shift+N)"));
    m_newFolderAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));

    m_newTabAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("tab-new")),
                                          QStringLiteral("New Tab"));
    m_newTabAction->setObjectName(QStringLiteral("newTabAction"));
    m_newTabAction->setToolTip(QStringLiteral("Open a new tab (Ctrl+T)"));
    m_newTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));

    m_toolbar->addSeparator();

    m_viewModeGroup = new QActionGroup(this);
    m_viewModeGroup->setExclusive(true);

    m_viewIconsAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-grid")),
                                             QStringLiteral("Icons"));
    m_viewIconsAction->setObjectName(QStringLiteral("viewIconsAction"));
    m_viewIconsAction->setToolTip(QStringLiteral("Icon view"));
    m_viewIconsAction->setCheckable(true);
    m_viewIconsAction->setData(0);
    m_viewModeGroup->addAction(m_viewIconsAction);

    m_viewDetailsAction = m_toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("view-list-details")), QStringLiteral("Details"));
    m_viewDetailsAction->setObjectName(QStringLiteral("viewDetailsAction"));
    m_viewDetailsAction->setToolTip(QStringLiteral("Detailed list view"));
    m_viewDetailsAction->setCheckable(true);
    m_viewDetailsAction->setData(1);
    m_viewModeGroup->addAction(m_viewDetailsAction);

    m_viewCompactAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-list-text")),
                                               QStringLiteral("Compact"));
    m_viewCompactAction->setObjectName(QStringLiteral("viewCompactAction"));
    m_viewCompactAction->setToolTip(QStringLiteral("Compact list view"));
    m_viewCompactAction->setCheckable(true);
    m_viewCompactAction->setData(2);
    m_viewModeGroup->addAction(m_viewCompactAction);

    m_hiddenFilesAction = m_toolbar->addAction(QIcon::fromTheme(QStringLiteral("view-hidden")),
                                               QStringLiteral("Hidden Files"));
    m_hiddenFilesAction->setObjectName(QStringLiteral("hiddenFilesAction"));
    m_hiddenFilesAction->setCheckable(true);
    m_hiddenFilesAction->setToolTip(QStringLiteral("Show hidden files (Ctrl+H)"));
    m_hiddenFilesAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));

    m_splitViewAction = m_toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("view-split-left-right")), QStringLiteral("Split View"));
    m_splitViewAction->setObjectName(QStringLiteral("splitViewAction"));
    m_splitViewAction->setCheckable(true);
    m_splitViewAction->setToolTip(QStringLiteral("Split view is not available yet"));
    m_splitViewAction->setEnabled(false);

    m_toolbar->addSeparator();

    auto* settingsAction = m_toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("preferences-system")), QStringLiteral("Settings"));
    settingsAction->setObjectName(QStringLiteral("settingsAction"));
    settingsAction->setToolTip(QStringLiteral("Change application appearance"));
    connect(settingsAction, &QAction::triggered, this, &MainWindow::showAppearanceDialog);
}

void MainWindow::showAppearanceDialog() {
    QSettings settings;

    const QStringList themes = ThemeManager::availableThemes();
    const QString currentTheme =
        settings.value(QStringLiteral("appearance/theme"), DefaultTheme).toString();
    const int currentIndex = static_cast<int>(qMax<qsizetype>(0, themes.indexOf(currentTheme)));

    bool accepted = false;
    const QString selectedTheme = QInputDialog::getItem(this,
                                                        QStringLiteral("Appearance"),
                                                        QStringLiteral("Choose a built-in theme:"),
                                                        themes,
                                                        currentIndex,
                                                        false,
                                                        &accepted);

    if (!accepted || selectedTheme.isEmpty()) {
        return;
    }

    if (!ThemeManager::apply(selectedTheme)) {
        QMessageBox::warning(this,
                             QStringLiteral("Theme Error"),
                             QStringLiteral("Fylix could not apply the selected theme."));
        return;
    }

    settings.setValue(QStringLiteral("appearance/theme"), selectedTheme);
    settings.sync();
}

void MainWindow::setupConnections() {
    connect(m_newTabAction, &QAction::triggered, this, [this]() {
        const BrowserTab* tab = currentBrowserTab();
        createTab(tab != nullptr ? tab->currentPath() : QString());
    });

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        BrowserTab* tab = currentBrowserTab();
        if (tab == nullptr) {
            return;
        }

        updateCurrentLocation(tab->currentPath());
        updateNavigationActions();
        updateWindowTitle();
    });

    connect(m_locationEdit, &QLineEdit::returnPressed, this, [this]() {
        if (navigateCurrentTab(m_locationEdit->text())) {
            if (BrowserTab* tab = currentBrowserTab()) {
                tab->browser()->activeView()->setFocus();
            }
        }
    });

    connect(m_backAction, &QAction::triggered, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->goBack();
        }
    });

    connect(m_forwardAction, &QAction::triggered, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->goForward();
        }
    });

    connect(m_upAction, &QAction::triggered, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->goUp();
        }
    });

    connect(m_refreshAction, &QAction::triggered, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->refresh();
        }
    });

    connect(m_newFolderAction, &QAction::triggered, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->browser()->createFolder();
        }
    });

    connect(m_viewModeGroup, &QActionGroup::triggered, this, [this](QAction* action) {
        setViewModeForCurrentTab(action->data().toInt());
    });

    connect(m_hiddenFilesAction, &QAction::toggled, this, &MainWindow::setShowHiddenForAllTabs);

    connect(m_sidebar, &Sidebar::locationActivated, this, [this](const QString& path) {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->navigateTo(path);
        }
    });
}

void MainWindow::setupShortcuts() {
    auto* closeTabShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_W), this);
    connect(closeTabShortcut, &QShortcut::activated, this, [this]() {
        closeTab(m_tabs->currentIndex());
    });

    auto* focusLocationShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this);
    connect(focusLocationShortcut, &QShortcut::activated, this, [this]() {
        m_locationEdit->setFocus();
        m_locationEdit->selectAll();
    });

    // Scoped to the tab area: a window-wide Ctrl+A would steal "select all
    // text" from the location bar.
    auto* selectAllShortcut = new QShortcut(QKeySequence::SelectAll, m_tabs);
    selectAllShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(selectAllShortcut, &QShortcut::activated, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->browser()->selectAll();
        }
    });

    // Escape in the location bar discards the edit and restores the current path.
    auto* resetLocationShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_locationEdit);
    resetLocationShortcut->setContext(Qt::WidgetShortcut);
    connect(resetLocationShortcut, &QShortcut::activated, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            m_locationEdit->setText(tab->currentPath());
            tab->browser()->activeView()->setFocus();
        }
    });

    auto* nextTabShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), this);
    connect(nextTabShortcut, &QShortcut::activated, this, [this]() {
        if (m_tabs->count() > 1) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
        }
    });

    auto* previousTabShortcut =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), this);
    connect(previousTabShortcut, &QShortcut::activated, this, [this]() {
        const int count = m_tabs->count();
        if (count > 1) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() - 1 + count) % count);
        }
    });
}

BrowserTab* MainWindow::createTab(const QString& path) {
    QSettings settings;

    const QString targetPath = path.isEmpty() ? QDir::homePath() : path;
    auto* tab = new BrowserTab(targetPath, m_tabs);
    FileBrowser* browser = tab->browser();

    browser->model()->setShowHidden(m_hiddenFilesAction->isChecked());
    browser->setViewMode(viewModeFromInt(settings.value(QStringLiteral("view/mode"), 0).toInt()));

    connect(tab, &BrowserTab::locationChanged, this, [this, tab](const QString& newPath) {
        if (tab == currentBrowserTab()) {
            updateCurrentLocation(newPath);
        }
    });

    connect(tab, &BrowserTab::tabTitleChanged, this, [this, tab](const QString& title) {
        const int tabIndex = m_tabs->indexOf(tab);
        if (tabIndex >= 0) {
            m_tabs->setTabText(tabIndex, title);
            m_tabs->setTabToolTip(tabIndex, tab->currentPath());
        }

        updateWindowTitle();
    });

    connect(tab, &BrowserTab::navigationStateChanged, this, [this, tab]() {
        if (tab == currentBrowserTab()) {
            updateNavigationActions();
        }
    });

    const auto statusIfCurrent = [this, tab]() {
        if (tab == currentBrowserTab()) {
            updateStatus();
        }
    };
    connect(browser, &FileBrowser::contentsChanged, this, statusIfCurrent);
    connect(browser, &FileBrowser::selectionChanged, this, statusIfCurrent);

    const int index = m_tabs->addTab(tab, tab->tabTitle());
    m_tabs->setTabToolTip(index, tab->currentPath());
    m_tabs->setCurrentIndex(index);

    // currentChanged is not emitted for the very first tab.
    updateCurrentLocation(tab->currentPath());
    updateNavigationActions();
    updateWindowTitle();
    return tab;
}

void MainWindow::closeTab(int index) {
    if (index < 0 || index >= m_tabs->count()) {
        return;
    }

    if (m_tabs->count() <= 1) {
        close();
        return;
    }

    QWidget* tab = m_tabs->widget(index);
    m_tabs->removeTab(index);
    tab->deleteLater();
    updateWindowTitle();
}

void MainWindow::updateCurrentLocation(const QString& path) {
    m_locationEdit->setText(path);
    updateStatus();
}

void MainWindow::updateStatus() {
    if (BrowserTab* tab = currentBrowserTab()) {
        m_statusLabel->setText(tab->browser()->statusText());
    }
}

void MainWindow::updateNavigationActions() {
    BrowserTab* tab = currentBrowserTab();
    if (tab == nullptr) {
        return;
    }

    m_backAction->setEnabled(tab->canGoBack());
    m_forwardAction->setEnabled(tab->canGoForward());
    m_upAction->setEnabled(tab->currentPath() != QDir::rootPath());

    switch (tab->browser()->viewMode()) {
    case FileBrowser::ViewMode::Icons:
        m_viewIconsAction->setChecked(true);
        break;
    case FileBrowser::ViewMode::Details:
        m_viewDetailsAction->setChecked(true);
        break;
    case FileBrowser::ViewMode::Compact:
        m_viewCompactAction->setChecked(true);
        break;
    }
}

void MainWindow::updateWindowTitle() {
    BrowserTab* tab = currentBrowserTab();
    if (tab == nullptr) {
        setWindowTitle(QStringLiteral("Fylix File Manager"));
        return;
    }

    setWindowTitle(QStringLiteral("%1 — Fylix File Manager").arg(tab->tabTitle()));
}

void MainWindow::setViewModeForCurrentTab(int mode) {
    if (BrowserTab* tab = currentBrowserTab()) {
        tab->browser()->setViewMode(viewModeFromInt(mode));
    }

    QSettings settings;
    settings.setValue(QStringLiteral("view/mode"), mode);
}

void MainWindow::setShowHiddenForAllTabs(bool enabled) {
    for (int index = 0; index < m_tabs->count(); ++index) {
        if (auto* tab = qobject_cast<BrowserTab*>(m_tabs->widget(index))) {
            tab->browser()->model()->setShowHidden(enabled);
        }
    }

    QSettings settings;
    settings.setValue(QStringLiteral("view/showHidden"), enabled);
    updateStatus();
}

bool MainWindow::navigateCurrentTab(const QString& path) {
    BrowserTab* tab = currentBrowserTab();
    if (tab == nullptr) {
        return false;
    }

    const QString resolvedPath = PathUtils::resolveLocation(path, tab->currentPath());
    if (resolvedPath.isEmpty()) {
        m_locationEdit->setText(tab->currentPath());
        return false;
    }

    const QFileInfo target(resolvedPath);
    if (!target.isDir()) {
        QMessageBox::warning(
            this,
            QStringLiteral("Invalid Location"),
            QStringLiteral("\"%1\" does not exist or is not a folder.").arg(resolvedPath));
        return false;
    }

    if (!target.isExecutable()) {
        QMessageBox::warning(
            this,
            QStringLiteral("Permission Denied"),
            QStringLiteral("You do not have permission to open \"%1\".").arg(resolvedPath));
        return false;
    }

    if (!tab->navigateTo(resolvedPath)) {
        return false;
    }

    // Normalise what the user typed (e.g. "~/Doc/../Music") to the real path.
    m_locationEdit->setText(tab->currentPath());
    return true;
}

BrowserTab* MainWindow::currentBrowserTab() const {
    return qobject_cast<BrowserTab*>(m_tabs->currentWidget());
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());

    if (BrowserTab* tab = currentBrowserTab()) {
        settings.setValue(QStringLiteral("navigation/lastPath"), tab->currentPath());
    }

    settings.sync();
    QMainWindow::closeEvent(event);
}
