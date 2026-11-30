#pragma once

#include "filesystem/Archive.h"
#include "filesystem/FileOperations.h"

#include <QElapsedTimer>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

class QAbstractItemView;
class QAction;
class QListView;
class QMenu;
class QMimeData;
class QTreeView;
class QStackedWidget;
class QModelIndex;

class DirectoryModel;
struct DesktopApp;

class FileBrowser final : public QWidget {
    Q_OBJECT

  public:
    enum class ViewMode { Icons, Details, Compact };
    Q_ENUM(ViewMode)

    explicit FileBrowser(const QString& initialPath, QWidget* parent = nullptr);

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

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void handleActivation(const QModelIndex& index);
    void showContextMenu(QAbstractItemView* view, const QPoint& position);
    void applyRootIndex();
    void applyPendingSelection();
    void startExtraction(const QStringList& archives, const QString& destination, bool ownFolder);
    void startCompression(const QStringList& paths,
                          const QString& archive,
                          Archive::Format format,
                          const QString& password);
    void watchJob(class Job* job, const QString& directory);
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

    QStringList m_pendingSelection;
    QElapsedTimer m_pendingSince;
    bool m_applyingSelection = false;
    QString m_currentPath;
    ViewMode m_viewMode = ViewMode::Icons;
};
