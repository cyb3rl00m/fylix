#include "MainWindow.h"

#include "filesystem/DirectoryModel.h"
#include "filesystem/Jobs.h"
#include "filesystem/PathUtils.h"
#include "platform/WindowEffects.h"
#include "themes/ThemeManager.h"
#include "ui/BrowserTab.h"
#include "ui/FileBrowser.h"
#include "ui/Icons.h"
#include "ui/PathBar.h"
#include "ui/SettingsDialog.h"
#include "ui/Sidebar.h"

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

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

constexpr int HeaderHeight = 52;

} // namespace

MainWindow::MainWindow(const QStringList& initialPaths, QWidget* parent) : QMainWindow(parent) {
    // An alpha-capable window surface is always requested; at 100 % opacity
    // everything is painted opaque, so this looks identical on desktops
    // without a compositor and lets opacity change without recreating the window.
    setAttribute(Qt::WA_TranslucentBackground, true);

    QSettings settings;
    m_opacity = qBound(
        MinimumOpacity, settings.value(QStringLiteral("appearance/opacity"), 100).toInt(), 100);
    m_blur = settings.value(QStringLiteral("appearance/blur"), true).toBool();

    m_themeName = settings
                      .value(QStringLiteral("appearance/theme"),
                             QString::fromLatin1(ThemeManager::DefaultTheme))
                      .toString();
    if (!ThemeManager::apply(m_themeName)) {
        // Unknown or corrupted theme name in the config file.
        m_themeName = QString::fromLatin1(ThemeManager::DefaultTheme);
        (void)ThemeManager::apply(m_themeName);
    }

    setupActions();
    setupInterface();
    setupConnections();
    setupShortcuts();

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

    setMinimumSize(640, 400);
    if (!restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray())) {
        resize(1120, 720);
    }
    if (!m_splitter->restoreState(
            settings.value(QStringLiteral("window/splitter")).toByteArray())) {
        m_splitter->setSizes({224, 896});
    }

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, [this]() { update(); });

    // Mouse side buttons (back/forward on gaming and office mice) navigate
    // wherever the pointer is in the window. Watching the application is
    // needed because the file views otherwise treat them as normal clicks.
    qApp->installEventFilter(this);

    updateWindowTitle();
}

// --- accessors ---------------------------------------------------------------

QTabWidget* MainWindow::tabWidget() const noexcept {
    return m_tabs;
}

Sidebar* MainWindow::sidebar() const noexcept {
    return m_sidebar;
}

PathBar* MainWindow::pathBar() const noexcept {
    return m_pathBar;
}

QLineEdit* MainWindow::locationEdit() const {
    return m_pathBar->lineEdit();
}

QString MainWindow::statusText() const {
    return m_statusLabel->text();
}

QString MainWindow::themeName() const {
    return m_themeName;
}

int MainWindow::opacity() const noexcept {
    return m_opacity;
}

bool MainWindow::blurEnabled() const noexcept {
    return m_blur;
}

BrowserTab* MainWindow::currentBrowserTab() const {
    return qobject_cast<BrowserTab*>(m_tabs->currentWidget());
}

// --- construction ------------------------------------------------------------

void MainWindow::setupActions() {
    const auto makeAction = [this](Icons::Name icon,
                                   const QString& text,
                                   const QString& objectName,
                                   const QString& toolTip) {
        auto* action = new QAction(Icons::icon(icon), text, this);
        action->setObjectName(objectName);
        action->setToolTip(toolTip);
        addAction(action); // shortcuts work even without a visible button
        return action;
    };

    m_backAction = makeAction(Icons::Name::Back,
                              QStringLiteral("Back"),
                              QStringLiteral("backAction"),
                              QStringLiteral("Back (Alt+Left)"));
    m_backAction->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::Key_Back)});
    m_backAction->setEnabled(false);

    m_forwardAction = makeAction(Icons::Name::Forward,
                                 QStringLiteral("Forward"),
                                 QStringLiteral("forwardAction"),
                                 QStringLiteral("Forward (Alt+Right)"));
    m_forwardAction->setShortcuts(
        {QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(Qt::Key_Forward)});
    m_forwardAction->setEnabled(false);

    m_upAction = makeAction(Icons::Name::Up,
                            QStringLiteral("Up"),
                            QStringLiteral("upAction"),
                            QStringLiteral("Parent folder (Alt+Up)"));
    m_upAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));

    m_refreshAction = makeAction(Icons::Name::Refresh,
                                 QStringLiteral("Refresh"),
                                 QStringLiteral("refreshAction"),
                                 QStringLiteral("Refresh (F5)"));
    m_refreshAction->setShortcut(QKeySequence(Qt::Key_F5));

    m_newFolderAction = makeAction(Icons::Name::NewFolder,
                                   QStringLiteral("New Folder"),
                                   QStringLiteral("newFolderAction"),
                                   QStringLiteral("New folder (Ctrl+Shift+N)"));
    m_newFolderAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));

    m_newTabAction = makeAction(Icons::Name::NewTab,
                                QStringLiteral("New Tab"),
                                QStringLiteral("newTabAction"),
                                QStringLiteral("New tab (Ctrl+T)"));
    m_newTabAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));

    m_settingsAction = makeAction(Icons::Name::Settings,
                                  QStringLiteral("Appearance"),
                                  QStringLiteral("settingsAction"),
                                  QStringLiteral("Appearance (Ctrl+,)"));
    m_settingsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));

    m_viewModeGroup = new QActionGroup(this);
    m_viewModeGroup->setExclusive(true);

    m_viewIconsAction = makeAction(Icons::Name::Grid,
                                   QStringLiteral("Icons"),
                                   QStringLiteral("viewIconsAction"),
                                   QStringLiteral("Icons (Ctrl+1)"));
    m_viewIconsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    m_viewDetailsAction = makeAction(Icons::Name::List,
                                     QStringLiteral("Details"),
                                     QStringLiteral("viewDetailsAction"),
                                     QStringLiteral("Details (Ctrl+2)"));
    m_viewDetailsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    m_viewCompactAction = makeAction(Icons::Name::Compact,
                                     QStringLiteral("Compact"),
                                     QStringLiteral("viewCompactAction"),
                                     QStringLiteral("Compact (Ctrl+3)"));
    m_viewCompactAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));

    int mode = 0;
    for (QAction* action : {m_viewIconsAction, m_viewDetailsAction, m_viewCompactAction}) {
        action->setCheckable(true);
        action->setData(mode++);
        m_viewModeGroup->addAction(action);
    }

    m_hiddenFilesAction = makeAction(Icons::Name::Eye,
                                     QStringLiteral("Hidden Files"),
                                     QStringLiteral("hiddenFilesAction"),
                                     QStringLiteral("Show hidden files (Ctrl+H)"));
    m_hiddenFilesAction->setCheckable(true);
    m_hiddenFilesAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
}

QToolButton* MainWindow::makeButton(QAction* action, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setIconSize(QSize(18, 18));
    button->setFixedSize(34, 34);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

void MainWindow::setupInterface() {
    setObjectName(QStringLiteral("fylixMainWindow"));
    setWindowTitle(QStringLiteral("Fylix"));

    auto* centralWidget = new QWidget(this);
    centralWidget->setObjectName(QStringLiteral("centralWidget"));
    auto* rootLayout = new QHBoxLayout(centralWidget);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_splitter = new QSplitter(Qt::Horizontal, centralWidget);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setHandleWidth(1);
    m_splitter->setChildrenCollapsible(false);

    // Sidebar column: app title + settings, then places.
    m_sidebarPanel = new QWidget(m_splitter);
    m_sidebarPanel->setObjectName(QStringLiteral("sidebarPanel"));
    m_sidebarPanel->setMinimumWidth(170);
    m_sidebarPanel->setMaximumWidth(380);
    auto* sidebarLayout = new QVBoxLayout(m_sidebarPanel);
    sidebarLayout->setContentsMargins(0, 0, 0, 8);
    sidebarLayout->setSpacing(0);

    auto* sidebarHeader = new QWidget(m_sidebarPanel);
    sidebarHeader->setObjectName(QStringLiteral("sidebarHeader"));
    sidebarHeader->setFixedHeight(HeaderHeight);
    auto* sidebarHeaderLayout = new QHBoxLayout(sidebarHeader);
    sidebarHeaderLayout->setContentsMargins(16, 0, 8, 0);
    sidebarHeaderLayout->setSpacing(8);

    auto* logo = new QLabel(sidebarHeader);
    logo->setPixmap(QIcon(QStringLiteral(":/icons/fylix.svg")).pixmap(QSize(22, 22)));
    sidebarHeaderLayout->addWidget(logo);
    auto* title = new QLabel(QStringLiteral("Fylix"), sidebarHeader);
    title->setObjectName(QStringLiteral("appTitle"));
    sidebarHeaderLayout->addWidget(title);
    sidebarHeaderLayout->addStretch(1);
    sidebarHeaderLayout->addWidget(makeButton(m_settingsAction, sidebarHeader));
    sidebarLayout->addWidget(sidebarHeader);

    m_sidebar = new Sidebar(m_sidebarPanel);
    sidebarLayout->addWidget(m_sidebar, 1);

    // Content column: header bar, tabs, status line.
    m_contentPanel = new QWidget(m_splitter);
    m_contentPanel->setObjectName(QStringLiteral("contentPanel"));
    auto* contentLayout = new QVBoxLayout(m_contentPanel);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    m_headerBar = new QWidget(m_contentPanel);
    m_headerBar->setObjectName(QStringLiteral("headerBar"));
    m_headerBar->setAttribute(Qt::WA_StyledBackground, true);
    m_headerBar->setFixedHeight(HeaderHeight);
    auto* headerLayout = new QHBoxLayout(m_headerBar);
    headerLayout->setContentsMargins(10, 0, 10, 0);
    headerLayout->setSpacing(2);

    headerLayout->addWidget(makeButton(m_backAction, m_headerBar));
    headerLayout->addWidget(makeButton(m_forwardAction, m_headerBar));
    headerLayout->addWidget(makeButton(m_upAction, m_headerBar));
    headerLayout->addSpacing(8);

    m_pathBar = new PathBar(m_headerBar);
    headerLayout->addWidget(m_pathBar, 1);
    headerLayout->addSpacing(8);

    headerLayout->addWidget(makeButton(m_newFolderAction, m_headerBar));
    headerLayout->addSpacing(6);

    auto* segmented = new QWidget(m_headerBar);
    segmented->setObjectName(QStringLiteral("segmented"));
    segmented->setAttribute(Qt::WA_StyledBackground, true);
    auto* segmentedLayout = new QHBoxLayout(segmented);
    segmentedLayout->setContentsMargins(2, 2, 2, 2);
    segmentedLayout->setSpacing(0);
    for (QAction* action : {m_viewIconsAction, m_viewDetailsAction, m_viewCompactAction}) {
        QToolButton* button = makeButton(action, segmented);
        button->setFixedSize(32, 30);
        segmentedLayout->addWidget(button);
    }
    headerLayout->addWidget(segmented);
    headerLayout->addSpacing(4);
    headerLayout->addWidget(makeButton(m_hiddenFilesAction, m_headerBar));

    contentLayout->addWidget(m_headerBar);

    m_tabs = new QTabWidget(m_contentPanel);
    m_tabs->setObjectName(QStringLiteral("browserTabs"));
    m_tabs->setDocumentMode(true);
    m_tabs->setMovable(true);
    m_tabs->setTabsClosable(false); // own close buttons, see createTab()
    m_tabs->setTabBarAutoHide(true);
    m_tabs->setElideMode(Qt::ElideMiddle);
    m_tabs->tabBar()->setDrawBase(false);
    m_tabs->tabBar()->setExpanding(false);
    m_tabs->tabBar()->installEventFilter(this);
    contentLayout->addWidget(m_tabs, 1);

    auto* statusBar = new QWidget(m_contentPanel);
    statusBar->setObjectName(QStringLiteral("statusBar"));
    statusBar->setAttribute(Qt::WA_StyledBackground, true);
    statusBar->setFixedHeight(28);
    auto* statusLayout = new QHBoxLayout(statusBar);
    statusLayout->setContentsMargins(4, 0, 4, 0);
    m_statusLabel = new QLabel(statusBar);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_freeSpaceLabel = new QLabel(statusBar);
    m_freeSpaceLabel->setObjectName(QStringLiteral("freeSpaceLabel"));

    // Background jobs (copying, extracting, ...): label, thin bar, cancel.
    m_jobPanel = new QWidget(statusBar);
    m_jobPanel->setObjectName(QStringLiteral("jobPanel"));
    auto* jobLayout = new QHBoxLayout(m_jobPanel);
    jobLayout->setContentsMargins(0, 0, 0, 0);
    jobLayout->setSpacing(6);
    m_jobLabel = new QLabel(m_jobPanel);
    m_jobLabel->setObjectName(QStringLiteral("jobLabel"));
    m_jobProgress = new QProgressBar(m_jobPanel);
    m_jobProgress->setObjectName(QStringLiteral("jobProgress"));
    m_jobProgress->setTextVisible(false);
    m_jobProgress->setFixedWidth(140);
    m_jobCancel = new QToolButton(m_jobPanel);
    m_jobCancel->setObjectName(QStringLiteral("jobCancel"));
    m_jobCancel->setIcon(Icons::icon(Icons::Name::Close));
    m_jobCancel->setIconSize(QSize(12, 12));
    m_jobCancel->setAutoRaise(true);
    m_jobCancel->setToolTip(QStringLiteral("Cancel"));
    jobLayout->addWidget(m_jobLabel);
    jobLayout->addWidget(m_jobProgress);
    jobLayout->addWidget(m_jobCancel);
    m_jobPanel->hide();

    statusLayout->addWidget(m_statusLabel);
    statusLayout->addStretch(1);
    statusLayout->addWidget(m_jobPanel);
    statusLayout->addWidget(m_freeSpaceLabel);
    contentLayout->addWidget(statusBar);

    m_splitter->addWidget(m_sidebarPanel);
    m_splitter->addWidget(m_contentPanel);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);

    rootLayout->addWidget(m_splitter);
    setCentralWidget(centralWidget);
}

void MainWindow::setupConnections() {
    connect(m_newTabAction, &QAction::triggered, this, [this]() {
        const BrowserTab* tab = currentBrowserTab();
        createTab(tab != nullptr ? tab->currentPath() : QString());
    });

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        BrowserTab* tab = currentBrowserTab();
        if (tab == nullptr) {
            return;
        }
        updateCurrentLocation(tab->currentPath());
        updateNavigationActions();
        updateWindowTitle();
    });

    connect(m_pathBar, &PathBar::crumbActivated, this, [this](const QString& path) {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->navigateTo(path);
        }
    });
    connect(m_pathBar, &PathBar::editSubmitted, this, [this](const QString& text) {
        if (navigateCurrentTab(text)) {
            m_pathBar->finishEditing();
            focusCurrentView();
        }
    });
    connect(m_pathBar, &PathBar::editCancelled, this, &MainWindow::focusCurrentView);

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
    connect(m_settingsAction, &QAction::triggered, this, [this]() { showSettings(); });

    connect(m_viewModeGroup, &QActionGroup::triggered, this, [this](QAction* action) {
        setViewModeForCurrentTab(action->data().toInt());
    });
    connect(m_hiddenFilesAction, &QAction::toggled, this, &MainWindow::setShowHiddenForAllTabs);

    connect(m_sidebar, &Sidebar::locationActivated, this, [this](const QString& path) {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->navigateTo(path);
        }
    });

    JobManager& jobs = JobManager::instance();
    connect(&jobs, &JobManager::jobStarted, this, &MainWindow::updateJobPanel);
    connect(&jobs, &JobManager::jobProgress, this, &MainWindow::updateJobPanel);
    connect(&jobs, &JobManager::jobFinished, this, [this](Job* job) {
        updateJobPanel();
        updateFreeSpace();
        if (!job->wasCancelled() && !job->errors().isEmpty() && isActiveWindow()) {
            reportJobErrors(job->title(), job->errors());
        }
    });
    connect(m_jobCancel, &QToolButton::clicked, this, []() {
        const QList<Job*> active = JobManager::instance().activeJobs();
        if (!active.isEmpty()) {
            active.constFirst()->cancel();
        }
    });

    // The sidebar background is painted by the window; repaint as it resizes.
    connect(m_splitter, &QSplitter::splitterMoved, this, [this]() { update(); });
}

void MainWindow::setupShortcuts() {
    auto* closeTabShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_W), this);
    connect(closeTabShortcut, &QShortcut::activated, this, [this]() {
        closeTab(m_tabs->currentIndex());
    });

    auto* focusLocationShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this);
    connect(focusLocationShortcut, &QShortcut::activated, m_pathBar, &PathBar::startEditing);

    // Scoped to the file area: a window-wide Ctrl+A would steal "select all
    // text" from the location field.
    auto* selectAllShortcut = new QShortcut(QKeySequence::SelectAll, m_tabs);
    selectAllShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(selectAllShortcut, &QShortcut::activated, this, [this]() {
        if (BrowserTab* tab = currentBrowserTab()) {
            tab->browser()->selectAll();
        }
    });

    auto* backspaceShortcut = new QShortcut(QKeySequence(Qt::Key_Backspace), m_tabs);
    backspaceShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(backspaceShortcut, &QShortcut::activated, m_backAction, &QAction::trigger);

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

// --- tabs --------------------------------------------------------------------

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

    connect(browser, &FileBrowser::contentsChanged, this, [this, tab]() {
        if (tab == currentBrowserTab()) {
            updateStatus();
            updateFreeSpace();
        }
    });
    connect(browser, &FileBrowser::selectionChanged, this, [this, tab]() {
        if (tab == currentBrowserTab()) {
            updateStatus();
        }
    });
    browser->setViewActions({m_viewIconsAction, m_viewDetailsAction, m_viewCompactAction},
                            m_hiddenFilesAction);
    connect(browser, &FileBrowser::openInNewTabRequested, this, [this](const QString& folder) {
        const int previous = m_tabs->currentIndex();
        createTab(folder);
        m_tabs->setCurrentIndex(previous); // open in the background, like a browser
    });

    const int index = m_tabs->addTab(tab, tab->tabTitle());
    m_tabs->setTabToolTip(index, tab->currentPath());

    auto* closeButton = new QToolButton(m_tabs->tabBar());
    closeButton->setObjectName(QStringLiteral("tabClose"));
    closeButton->setIcon(Icons::icon(Icons::Name::Close));
    closeButton->setIconSize(QSize(12, 12));
    closeButton->setFixedSize(20, 20);
    closeButton->setAutoRaise(true);
    closeButton->setFocusPolicy(Qt::NoFocus);
    closeButton->setToolTip(QStringLiteral("Close tab (Ctrl+W)"));
    connect(closeButton, &QToolButton::clicked, this, [this, tab]() {
        closeTab(m_tabs->indexOf(tab));
    });
    m_tabs->tabBar()->setTabButton(index, QTabBar::RightSide, closeButton);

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

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if ((type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease ||
         type == QEvent::MouseButtonDblClick) &&
        watched->isWidgetType()) {
        const auto* mouseEvent = static_cast<QMouseEvent*>(event);
        const Qt::MouseButton button = mouseEvent->button();
        if ((button == Qt::BackButton || button == Qt::ForwardButton) &&
            static_cast<QWidget*>(watched)->window() == this) {
            // Act on press; swallow the release and double-click too so no
            // view ever treats a side button as a normal click.
            if (type == QEvent::MouseButtonPress) {
                (button == Qt::BackButton ? m_backAction : m_forwardAction)->trigger();
            }
            return true;
        }
    }

    // Middle-click closes a tab, as in browsers.
    if (watched == m_tabs->tabBar() && event->type() == QEvent::MouseButtonRelease) {
        const auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::MiddleButton) {
            const int index = m_tabs->tabBar()->tabAt(mouseEvent->position().toPoint());
            if (index >= 0) {
                closeTab(index);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// --- state updates -----------------------------------------------------------

void MainWindow::updateCurrentLocation(const QString& path) {
    m_pathBar->setPath(path);
    m_sidebar->setCurrentLocation(path);
    updateStatus();
    updateFreeSpace();
}

void MainWindow::updateStatus() {
    if (BrowserTab* tab = currentBrowserTab()) {
        m_statusLabel->setText(tab->browser()->statusText());
    }
}

void MainWindow::updateJobPanel() {
    const QList<Job*> active = JobManager::instance().activeJobs();
    if (active.isEmpty()) {
        m_jobPanel->hide();
        return;
    }
    const Job* job = active.constFirst();
    QString text = job->title();
    if (!job->detail().isEmpty()) {
        text += QStringLiteral(" · ") + job->detail();
    }
    if (active.size() > 1) {
        text += QStringLiteral("  (+%1 more)").arg(active.size() - 1);
    }
    m_jobLabel->setText(m_jobLabel->fontMetrics().elidedText(text, Qt::ElideMiddle, 420));
    m_jobLabel->setToolTip(text);
    if (job->percent() < 0) {
        m_jobProgress->setRange(0, 0); // busy indicator
    } else {
        m_jobProgress->setRange(0, 100);
        m_jobProgress->setValue(job->percent());
    }
    m_jobPanel->show();
}

void MainWindow::reportJobErrors(const QString& title, const QStringList& errors) {
    auto* box = new QMessageBox(
        QMessageBox::Warning,
        QStringLiteral("Problem While %1").arg(title.section(QLatin1Char(' '), 0, 0)),
        title,
        QMessageBox::Ok,
        this);
    const QStringList shown = errors.mid(0, 12);
    QString details = shown.join(QLatin1Char('\n'));
    if (errors.size() > shown.size()) {
        details += QStringLiteral("\n… and %1 more").arg(errors.size() - shown.size());
    }
    box->setInformativeText(details);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

void MainWindow::updateFreeSpace() {
    if (BrowserTab* tab = currentBrowserTab()) {
        m_freeSpaceLabel->setText(tab->browser()->freeSpaceText());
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
    setWindowTitle(tab == nullptr ? QStringLiteral("Fylix")
                                  : QStringLiteral("%1 — Fylix").arg(tab->tabTitle()));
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

void MainWindow::focusCurrentView() {
    if (BrowserTab* tab = currentBrowserTab()) {
        if (QAbstractItemView* view = tab->browser()->activeView()) {
            view->setFocus();
        }
    }
}

bool MainWindow::navigateCurrentTab(const QString& path) {
    BrowserTab* tab = currentBrowserTab();
    if (tab == nullptr) {
        return false;
    }

    const QString resolvedPath = PathUtils::resolveLocation(path, tab->currentPath());
    if (resolvedPath.isEmpty()) {
        m_pathBar->finishEditing();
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
    m_pathBar->setPath(tab->currentPath());
    if (!m_pathBar->isEditing()) {
        m_pathBar->lineEdit()->setText(tab->currentPath());
    }
    return true;
}

// --- appearance --------------------------------------------------------------

bool MainWindow::applyTheme(const QString& name) {
    if (!ThemeManager::apply(name)) {
        return false;
    }
    m_themeName = name;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/theme"), name);
    update();
    return true;
}

void MainWindow::setOpacity(int percent) {
    const int clamped = qBound(MinimumOpacity, percent, 100);
    if (clamped == m_opacity) {
        return;
    }
    m_opacity = clamped;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/opacity"), m_opacity);
    applyBlur();
    update();
}

void MainWindow::setBlurEnabled(bool enabled) {
    if (enabled == m_blur) {
        return;
    }
    m_blur = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("appearance/blur"), m_blur);
    applyBlur();
}

void MainWindow::applyBlur() {
    WindowEffects::setBlurBehind(this, m_blur && m_opacity < 100);
}

SettingsDialog* MainWindow::showSettings() {
    auto* dialog = new SettingsDialog(m_themeName, m_opacity, m_blur, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &SettingsDialog::themeSelected, this, &MainWindow::applyTheme);
    connect(dialog, &SettingsDialog::opacityChanged, this, &MainWindow::setOpacity);
    connect(dialog, &SettingsDialog::blurChanged, this, &MainWindow::setBlurEnabled);
    dialog->open();
    return dialog;
}

// --- events ------------------------------------------------------------------

void MainWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event)

    const Theme& theme = ThemeManager::current();
    const qreal alpha = m_opacity / 100.0;

    QColor base = theme.base;
    base.setAlpha(qRound(255.0 * (alpha)));
    QColor sidebar = theme.sidebar;
    sidebar.setAlpha(qRound(255.0 * (alpha)));

    // Source composition replaces pixels outright, so the window really is as
    // transparent as requested instead of building up layers.
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), base);
    painter.fillRect(QRect(m_sidebarPanel->mapTo(this, QPoint(0, 0)), m_sidebarPanel->size()),
                     sidebar);
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    // The native window exists now; Wayland needs the request after mapping.
    applyBlur();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!JobManager::instance().activeJobs().isEmpty()) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this,
            QStringLiteral("Operations Still Running"),
            QStringLiteral(
                "Files are still being copied, moved or extracted. Stop them and close Fylix?"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) {
            event->ignore();
            return;
        }
        JobManager::instance().cancelAll();
        JobManager::instance().waitForIdle(10000);
    }

    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/splitter"), m_splitter->saveState());

    if (BrowserTab* tab = currentBrowserTab()) {
        settings.setValue(QStringLiteral("navigation/lastPath"), tab->currentPath());
    }

    settings.sync();
    QMainWindow::closeEvent(event);
}
