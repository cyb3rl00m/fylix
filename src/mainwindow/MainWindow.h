#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>

class QAction;
class QActionGroup;
class QLabel;
class QLineEdit;
class QMenu;
class QProgressBar;
class QSplitter;
class QTabWidget;
class QToolButton;

class BrowserTab;
class PathBar;
class SettingsDialog;
class Sidebar;

class MainWindow final : public QMainWindow {
    Q_OBJECT

  public:
    static constexpr int MinimumOpacity = 30;

    // initialPaths: directories to open, one tab each. When empty, the last
    // visited directory (or home) is opened.
    explicit MainWindow(const QStringList& initialPaths = {}, QWidget* parent = nullptr);

    // The active pane of the current tab (tabs can be split in two panes).
    [[nodiscard]] BrowserTab* currentBrowserTab() const;
    // The active pane of tab index.
    [[nodiscard]] BrowserTab* browserTabAt(int index) const;
    // Both panes of the current tab (one when it is not split).
    [[nodiscard]] QList<BrowserTab*> currentPanes() const;
    [[nodiscard]] bool isSplit() const;
    // Splits the current tab, or closes the inactive pane when it is split.
    void toggleSplit();
    void setActivePane(BrowserTab* pane);
    // The hamburger menu (filled when it opens).
    [[nodiscard]] QMenu* mainMenu() const noexcept;
    void populateMainMenu();
    [[nodiscard]] QTabWidget* tabWidget() const noexcept;
    [[nodiscard]] Sidebar* sidebar() const noexcept;
    [[nodiscard]] PathBar* pathBar() const noexcept;
    [[nodiscard]] QLineEdit* locationEdit() const;
    [[nodiscard]] QString statusText() const;

    [[nodiscard]] QString themeName() const;
    [[nodiscard]] int opacity() const noexcept;
    [[nodiscard]] bool blurEnabled() const noexcept;

    BrowserTab* createTab(const QString& path = QString());
    void closeTab(int index);
    // Resolves text typed into the location bar against the current tab.
    bool navigateCurrentTab(const QString& path);

    // Appearance; each change is applied immediately and saved.
    bool applyTheme(const QString& name);
    void setOpacity(int percent);
    void setBlurEnabled(bool enabled);
    SettingsDialog* showSettings();

  protected:
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    BrowserTab* createPane(QWidget* page, const QString& path);
    [[nodiscard]] QWidget* pageOf(const BrowserTab* pane) const;
    [[nodiscard]] BrowserTab* activePaneOf(QWidget* page) const;
    void showAbout();
    void showShortcuts();
    void setZoom(int level);
    void setSortForAll(int column, Qt::SortOrder order);
    void runUndo(bool redo);
    void setupInterface();
    void setupActions();
    void setupConnections();
    void setupShortcuts();
    QToolButton* makeButton(QAction* action, QWidget* parent);
    void updateCurrentLocation(const QString& path);
    void updateStatus();
    void updateFreeSpace();
    void updateNavigationActions();
    void updateWindowTitle();
    void setViewModeForCurrentTab(int mode);
    void setShowHiddenForAllTabs(bool enabled);
    void applyBlur();
    void focusCurrentView();
    void updateJobPanel();
    void reportJobErrors(const QString& title, const QStringList& errors);

    QSplitter* m_splitter = nullptr;
    QWidget* m_sidebarPanel = nullptr;
    QWidget* m_contentPanel = nullptr;
    QWidget* m_headerBar = nullptr;
    QTabWidget* m_tabs = nullptr;
    Sidebar* m_sidebar = nullptr;
    PathBar* m_pathBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_freeSpaceLabel = nullptr;
    QWidget* m_jobPanel = nullptr;
    QLabel* m_jobLabel = nullptr;
    QProgressBar* m_jobProgress = nullptr;
    QToolButton* m_jobCancel = nullptr;

    QAction* m_backAction = nullptr;
    QAction* m_forwardAction = nullptr;
    QAction* m_upAction = nullptr;
    QAction* m_refreshAction = nullptr;
    QAction* m_newTabAction = nullptr;
    QAction* m_newFolderAction = nullptr;
    QAction* m_settingsAction = nullptr;
    QActionGroup* m_viewModeGroup = nullptr;
    QAction* m_viewIconsAction = nullptr;
    QAction* m_viewDetailsAction = nullptr;
    QAction* m_viewCompactAction = nullptr;
    QAction* m_hiddenFilesAction = nullptr;
    QAction* m_splitAction = nullptr;
    QAction* m_searchAction = nullptr;
    QAction* m_newWindowAction = nullptr;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QAction* m_filterAction = nullptr;
    QAction* m_selectionModeAction = nullptr;
    QAction* m_placesAction = nullptr;
    QAction* m_statusBarAction = nullptr;
    QAction* m_zoomInAction = nullptr;
    QAction* m_zoomOutAction = nullptr;
    QAction* m_zoomResetAction = nullptr;
    QAction* m_homeAction = nullptr;
    QAction* m_quitAction = nullptr;
    QMenu* m_mainMenu = nullptr;
    QToolButton* m_splitButton = nullptr;
    QWidget* m_statusBar = nullptr;

    QString m_themeName;
    int m_opacity = 100;
    bool m_blur = true;
};
