#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

class QAbstractItemView;
class QAction;
class QListView;
class QTreeView;
class QStackedWidget;
class QModelIndex;

class DirectoryModel;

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

    void createFolder();
    void createEmptyFile();
    void renameSelected();
    void moveSelectedToTrash();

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
    void showProperties();
    void copySelectedPaths();
    void applyRootIndex();

    [[nodiscard]] QString selectedPath() const;
    [[nodiscard]] QString promptForNewName(const QString& title,
                                           const QString& label,
                                           const QString& initialText = QString());

    DirectoryModel* m_model = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    QListView* m_iconView = nullptr;
    QTreeView* m_detailsView = nullptr;
    QListView* m_compactView = nullptr;

    QAction* m_renameAction = nullptr;
    QAction* m_trashAction = nullptr;

    QString m_currentPath;
    ViewMode m_viewMode = ViewMode::Icons;
};
