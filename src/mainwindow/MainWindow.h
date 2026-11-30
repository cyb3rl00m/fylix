#pragma once

#include <QMainWindow>
#include <QString>
#include <QStringList>

class QAction;
class QActionGroup;
class QLabel;
class QLineEdit;
class QTabWidget;
class QToolBar;

class BrowserTab;
class Sidebar;

class MainWindow final : public QMainWindow {
    Q_OBJECT

  public:
    // initialPaths: directories to open, one tab each. When empty, the last
    // visited directory (or home) is opened.
    explicit MainWindow(const QStringList& initialPaths = {}, QWidget* parent = nullptr);

    [[nodiscard]] BrowserTab* currentBrowserTab() const;
    [[nodiscard]] QTabWidget* tabWidget() const noexcept;
    [[nodiscard]] Sidebar* sidebar() const noexcept;
    [[nodiscard]] QLineEdit* locationEdit() const noexcept;
    [[nodiscard]] QString statusText() const;

    BrowserTab* createTab(const QString& path = QString());
    void closeTab(int index);
    // Resolves text typed into the location bar against the current tab.
    bool navigateCurrentTab(const QString& path);

  protected:
    void closeEvent(QCloseEvent* event) override;

  private:
    void setupInterface();
    void setupToolbar();
    void setupConnections();
    void setupShortcuts();
    void updateCurrentLocation(const QString& path);
    void updateStatus();
    void updateNavigationActions();
    void updateWindowTitle();
    void setViewModeForCurrentTab(int mode);
    void setShowHiddenForAllTabs(bool enabled);
    void showAppearanceDialog();

    QTabWidget* m_tabs = nullptr;
    Sidebar* m_sidebar = nullptr;
    QToolBar* m_toolbar = nullptr;
    QLineEdit* m_locationEdit = nullptr;
    QLabel* m_statusLabel = nullptr;

    QAction* m_backAction = nullptr;
    QAction* m_forwardAction = nullptr;
    QAction* m_upAction = nullptr;
    QAction* m_refreshAction = nullptr;
    QAction* m_newTabAction = nullptr;
    QAction* m_newFolderAction = nullptr;
    QActionGroup* m_viewModeGroup = nullptr;
    QAction* m_viewIconsAction = nullptr;
    QAction* m_viewDetailsAction = nullptr;
    QAction* m_viewCompactAction = nullptr;
    QAction* m_hiddenFilesAction = nullptr;
    QAction* m_splitViewAction = nullptr;
};
