#pragma once

#include "filesystem/Archive.h"
#include "filesystem/FileOperations.h"

#include <QElapsedTimer>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>

class QAbstractItemView;
class QAction;
class QListView;
class QMenu;
class QMimeData;
class QTreeView;
class QStackedWidget;
class QModelIndex;

class DirectoryModel;
class PathListModel;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QThread;
class QTimer;
class QToolButton;
class QTreeView;
struct DesktopApp;
namespace Search {
struct Query;
}

class FileBrowser final : public QWidget {
    Q_OBJECT

  public:
    enum class ViewMode { Icons, Details, Compact };
    Q_ENUM(ViewMode)

    // What the browser shows instead of a folder, if anything.
    enum class ListKind { None, Search, RecentFiles, RecentLocations };

    static constexpr int MinimumZoom = 0;
    static constexpr int MaximumZoom = 4;

    explicit FileBrowser(const QString& initialPath, QWidget* parent = nullptr);
    ~FileBrowser() override;

    [[nodiscard]] DirectoryModel* model() const noexcept;
    [[nodiscard]] QString currentPath() const;
    [[nodiscard]] QString statusText() const;
    [[nodiscard]] ViewMode viewMode() const noexcept;
    [[nodiscard]] QAbstractItemView* activeView() const;
    [[nodiscard]] QStringList selectedPaths() const;
    [[nodiscard]] qsizetype selectedItemCount() const;
    // "12.3 GB free of 500 GB" for the volume holding the current folder.
    [[nodiscard]] QString freeSpaceText() const;

    // Returns false (and changes nothing) when path is not an existing directory.
    bool setDirectory(const QString& path);
    void setViewMode(ViewMode mode);
    void selectAll();
    void refresh();
    // Selects the given paths (now or as soon as they appear in the folder).
    void selectPaths(const QStringList& paths);

    // View-mode and hidden-files actions shown in the background menu.
    void setViewActions(const QList<QAction*>& viewModes, QAction* showHidden);

    // Fills menu with the right-click entries for the current selection
    // (onItems) or for the folder background.
    void populateContextMenu(QMenu* menu, bool onItems);

    // --- lists: search results and recent items ---
    void showRecentFiles();
    void showRecentLocations();
    // Shows the search bar (and the results once something is typed).
    void openSearch();
    // Runs a search right away (the search bar calls this, debounced).
    void runSearch(const Search::Query& query);
    // Back to the folder view.
    void closeList();
    [[nodiscard]] ListKind listKind() const noexcept;
    [[nodiscard]] bool isShowingList() const noexcept;
    [[nodiscard]] bool isSearchRunning() const noexcept;
    [[nodiscard]] PathListModel* listModel() const noexcept;
    [[nodiscard]] QLineEdit* searchField() const noexcept;

    // --- filter bar (Ctrl+I): hides names that do not contain the text ---
    void showFilterBar();
    void setNameFilter(const QString& text);
    [[nodiscard]] QString nameFilter() const;

    // --- view options ---
    void setZoomLevel(int level);
    [[nodiscard]] int zoomLevel() const noexcept;
    void setSort(int column, Qt::SortOrder order);
    [[nodiscard]] int sortColumn() const;
    [[nodiscard]] Qt::SortOrder sortOrder() const;
    // Clicks toggle selection instead of replacing it.
    void setSelectionModeEnabled(bool enabled);

    // Called instead of opening a file with its app (a file dialog accepts it).
    void setFileActivationHandler(std::function<void(const QString& path)> handler);

    // In a split window: the folder shown by the other pane (empty if none).
    void setOtherPaneProvider(std::function<QString()> provider);
    void copyToOtherPane();
    void moveToOtherPane();

    // --- Trash ---
    void emptyTrash();
    void restoreSelected();
    [[nodiscard]] bool isInTrash() const;

    // --- Create New ---
    void populateCreateMenu(QMenu* menu);
    void createTextFile();
    void createFromTemplate(const QString& templatePath);
    void createLinkToFile();
    void createLinkToLocation();
    // Templates folder (XDG_TEMPLATES_DIR, usually ~/Templates).
    [[nodiscard]] static QString templatesFolder();

    void createFolder();
    void createEmptyFile();
    void renameSelected();
    void moveSelectedToTrash();
    void deleteSelectedPermanently();
    void cutSelected();
    void copySelected();
    void copyLocation();
    void paste();
    void pasteInto(const QString& directory);
    void duplicateSelected();
    void moveSelectedToNewFolder();
    void openSelected();
    void openSelectedWith(const DesktopApp& app);
    void openSelectedWithOther();
    // Runs a program, AppImage, .jar, script or Windows program. Offers to
    // make programs and AppImages executable first.
    void runFile(const QString& path);
    void openTerminal();
    void showProperties();
    void showFolderProperties();
    void compressSelected(Archive::Format format);
    void compressSelectedTo();
    // Folder layout puts each archive in its own folder; Smart avoids nesting.
    void extractSelected(bool ownFolder);
    void extractSelectedTo();

    // Copies or moves sources into directory, asking about conflicts, in the
    // background. Returns false when nothing was started.
    bool transfer(const QStringList& sources, const QString& directory, FileOps::Mode mode);
    // Creates symbolic links to sources in directory.
    void linkInto(const QStringList& sources, const QString& directory);

  signals:
    void directoryActivated(const QString& path);
    void directoryChanged(const QString& path);
    void contentsChanged();
    void selectionChanged();
    void openInNewTabRequested(const QString& path);
    // A list was opened or closed, or a search started or finished.
    void listChanged();

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void openPath(const QString& path);
    void handleListActivation(const QModelIndex& index);
    void ensureListView();
    void showList(ListKind kind, const QString& title);
    void ensureSearchBar();
    void scheduleSearch();
    void startSearchFromBar();
    void ensureInfoBar();
    void updateInfoBar();
    void populateListMenu(QMenu* menu);
    QString createUniqueItem(const QString& title,
                             const QString& label,
                             const QString& suggestedName,
                             const std::function<bool(const QString& path)>& create);
    void handleActivation(const QModelIndex& index);
    void showContextMenu(QAbstractItemView* view, const QPoint& position);
    void applyRootIndex();
    void applyPendingSelection();
    void startExtraction(const QStringList& archives, const QString& destination, bool ownFolder);
    void startCompression(const QStringList& paths,
                          const QString& archive,
                          Archive::Format format,
                          const QString& password);
    void watchJob(class Job* job, const QString& directory, const QString& undoText = {});
    bool handleDragEvent(QAbstractItemView* view, QEvent* event);
    void dropUrls(const QStringList& sources, const QString& directory, Qt::DropAction action);
    [[nodiscard]] QString dropTargetAt(QAbstractItemView* view, const QPoint& position) const;
    [[nodiscard]] QString suggestedArchiveName(const QStringList& paths) const;

    [[nodiscard]] QString selectedPath() const;
    [[nodiscard]] QString promptForNewName(const QString& title,
                                           const QString& label,
                                           const QString& initialText = QString());

    DirectoryModel* m_model = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    QListView* m_iconView = nullptr;
    QTreeView* m_detailsView = nullptr;
    QListView* m_compactView = nullptr;

    QAction* m_cutAction = nullptr;
    QAction* m_copyAction = nullptr;
    QAction* m_pasteAction = nullptr;
    QAction* m_copyLocationAction = nullptr;
    QAction* m_duplicateAction = nullptr;
    QAction* m_renameAction = nullptr;
    QAction* m_trashAction = nullptr;
    QAction* m_deleteAction = nullptr;
    QAction* m_propertiesAction = nullptr;
    QAction* m_terminalAction = nullptr;

    QList<QAction*> m_viewModeActions;
    QAction* m_showHiddenAction = nullptr;

    // Lists (search results, recent items), created on first use.
    QTreeView* m_listView = nullptr;
    PathListModel* m_listModel = nullptr;
    ListKind m_listKind = ListKind::None;
    QString m_listTitle;
    QWidget* m_infoBar = nullptr;
    QLabel* m_infoLabel = nullptr;
    QPushButton* m_infoPrimary = nullptr;   // Empty Trash
    QPushButton* m_infoSecondary = nullptr; // Restore
    QToolButton* m_infoClose = nullptr;
    QWidget* m_searchBar = nullptr;
    QLineEdit* m_searchField = nullptr;
    QComboBox* m_searchScope = nullptr;
    QToolButton* m_searchFiltersButton = nullptr;
    QWidget* m_searchFilters = nullptr;
    QComboBox* m_searchType = nullptr;
    QComboBox* m_searchModified = nullptr;
    QComboBox* m_searchSize = nullptr;
    QCheckBox* m_searchHidden = nullptr;
    QTimer* m_searchTimer = nullptr;
    std::shared_ptr<std::atomic_bool> m_searchCancel;
    QList<QThread*> m_searchThreads;
    quint64 m_searchGeneration = 0;
    bool m_searchRunning = false;
    QString m_searchMethod;
    QWidget* m_filterBar = nullptr;
    QLineEdit* m_filterField = nullptr;
    int m_zoomLevel = 1;
    std::function<QString()> m_otherPane;
    std::function<void(const QString&)> m_fileActivation;

    QStringList m_pendingSelection;
    QElapsedTimer m_pendingSince;
    bool m_applyingSelection = false;
    QString m_currentPath;
    ViewMode m_viewMode = ViewMode::Icons;
};
