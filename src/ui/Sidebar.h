#pragma once

#include <QString>
#include <QStringList>
#include <QTreeWidget>

struct Device;
class QDragEnterEvent;
class QMouseEvent;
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
    [[nodiscard]] QTreeWidgetItem* remoteSection() const noexcept;
    [[nodiscard]] QTreeWidgetItem* recentSection() const noexcept;
    [[nodiscard]] QTreeWidgetItem* devicesSection() const noexcept;

    // Returns true when a bookmark was added.
    bool addBookmark(const QString& path, const QString& label = QString());
    // Rescans drives, phones and network shares (also done every few seconds).
    void refreshDevices();
    // Opens the "Connect to Server" dialog.
    void connectToServer();
    // Highlights the entry for path, if there is one.
    void setCurrentLocation(const QString& path);
    [[nodiscard]] QString selectedPath() const;

    // Filters out system, snap and pseudo mounts so only volumes a user cares
    // about appear under "Devices".
    [[nodiscard]] static bool isUserVisibleVolume(const QString& mountPath,
                                                  const QByteArray& fileSystemType);

  signals:
    void locationActivated(const QString& path);
    void openInNewTabRequested(const QString& path);
    // Recent Files (files = true) or Recent Locations was clicked.
    void recentRequested(bool files);

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    enum class Kind { Path, Network, RemotePlace, Share, RecentFiles, RecentLocations, Device };
    static constexpr int PathRole = Qt::UserRole;
    static constexpr int BookmarkRole = Qt::UserRole + 1;
    static constexpr int KindRole = Qt::UserRole + 2;
    static constexpr int IdRole = Qt::UserRole + 3; // device id, remote URL

    QTreeWidgetItem* m_locationsSection = nullptr;
    QTreeWidgetItem* m_bookmarksSection = nullptr;
    QTreeWidgetItem* m_remoteSection = nullptr;
    QTreeWidgetItem* m_recentSection = nullptr;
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
    void rebuildDevices();
    void rebuildRemote();
    void openDevice(const Device& device);
    void ejectDevice(const Device& device);
    void connectAndOpen(const QString& url, const QString& user, const QString& password);
    [[nodiscard]] bool deviceFor(const QTreeWidgetItem* item, Device& device) const;

    [[nodiscard]] static QStringList localDirectoriesFrom(const QDropEvent* event);
};
