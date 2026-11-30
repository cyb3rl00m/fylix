#pragma once

#include <QString>
#include <QStringList>
#include <QTreeWidget>

class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QTimer;
class QTreeWidgetItem;

class Sidebar final : public QTreeWidget {
    Q_OBJECT

  public:
    explicit Sidebar(QWidget* parent = nullptr);

    [[nodiscard]] QStringList bookmarkPaths() const;
    [[nodiscard]] QStringList devicePaths() const;
    [[nodiscard]] QTreeWidgetItem* bookmarksSection() const noexcept;

    // Returns true when a bookmark was added.
    bool addBookmark(const QString& path, const QString& label = QString());
    void refreshDevices();
    // Highlights the entry for path, if there is one.
    void setCurrentLocation(const QString& path);
    [[nodiscard]] QString selectedPath() const;

    // Filters out system, snap and pseudo mounts so only volumes a user cares
    // about appear under "Devices".
    [[nodiscard]] static bool isUserVisibleVolume(const QString& mountPath,
                                                  const QByteArray& fileSystemType);

  signals:
    void locationActivated(const QString& path);

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

  private:
    static constexpr int PathRole = Qt::UserRole;
    static constexpr int BookmarkRole = Qt::UserRole + 1;

    QTreeWidgetItem* m_locationsSection = nullptr;
    QTreeWidgetItem* m_bookmarksSection = nullptr;
    QTreeWidgetItem* m_devicesSection = nullptr;
    QTimer* m_deviceTimer = nullptr;

    void setupLocations();
    void addLocationItem(QTreeWidgetItem* section,
                         const QString& label,
                         const QString& path,
                         const QIcon& icon);

    void removeBookmark(QTreeWidgetItem* item);
    void renameBookmark(QTreeWidgetItem* item);
    void loadBookmarks();
    void saveBookmarks();
    void showItemContextMenu(const QPoint& position);
    void activateItem(QTreeWidgetItem* item, int column);

    [[nodiscard]] static QStringList localDirectoriesFrom(const QDropEvent* event);
};
