#include "Sidebar.h"

#include "Icons.h"
#include "ItemDelegates.h"
#include "filesystem/Trash.h"
#include "platform/Devices.h"
#include "platform/Network.h"
#include "themes/ThemeManager.h"
#include "ui/FileDialogs.h"

#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QTreeWidgetItem>
#include <QUrl>
#include <tuple>

namespace {

constexpr Qt::ItemFlags FixedItemFlags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
constexpr Qt::ItemFlags BookmarkItemFlags =
    Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;

// Paint-only roles for devices.
constexpr int UsageRole = Qt::UserRole + 10;   // used fraction 0..1, or absent
constexpr int MountedRole = Qt::UserRole + 11; // false: drawn muted
constexpr int EjectRole = Qt::UserRole + 12;   // shows an eject button
constexpr int EjectWidth = 30;

// Paints section titles as small muted labels and entries as rounded rows,
// with the accent colour for the selected place.
class SidebarDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        if (!index.parent().isValid()) {
            return {option.rect.width(), index.row() == 0 ? 28 : 38};
        }
        return {option.rect.width(), 32};
    }

    void paint(QPainter* painter,
               const QStyleOptionViewItem& styleOption,
               const QModelIndex& index) const override {
        QStyleOptionViewItem option(styleOption);
        initStyleOption(&option, index);
        const QRect rect = option.rect;

        painter->save();
        if (!index.parent().isValid()) {
            QFont font = option.font;
            font.setPointSizeF(font.pointSizeF() * 0.86);
            font.setWeight(QFont::DemiBold);
            font.setCapitalization(QFont::AllUppercase);
            font.setLetterSpacing(QFont::PercentageSpacing, 106);
            painter->setFont(font);
            painter->setPen(option.palette.color(QPalette::PlaceholderText));
            painter->drawText(
                rect.adjusted(18, 0, -12, -6), Qt::AlignLeft | Qt::AlignBottom, option.text);
            painter->restore();
            return;
        }

        paintItemBackground(painter, QRectF(rect).adjusted(8, 1, -8, -1), option, 8);

        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const QRect iconRect(rect.x() + 18, rect.y() + (rect.height() - 18) / 2, 18, 18);
        option.icon.paint(
            painter, iconRect, Qt::AlignCenter, selected ? QIcon::Selected : QIcon::Normal);

        const bool eject = index.data(EjectRole).toBool();
        const QVariant usage = index.data(UsageRole);
        QRect textRect = rect.adjusted(46, 0, eject ? -EjectWidth - 4 : -14, 0);
        if (usage.isValid()) {
            textRect.adjust(0, -1, 0, -7);
        }
        const bool mounted = index.data(MountedRole).isNull() || index.data(MountedRole).toBool();
        painter->setPen(option.palette.color(mounted ? QPalette::Text : QPalette::PlaceholderText));
        if (selected) {
            QFont font = option.font;
            font.setWeight(QFont::DemiBold);
            painter->setFont(font);
        }
        painter->drawText(
            textRect,
            Qt::AlignLeft | Qt::AlignVCenter,
            painter->fontMetrics().elidedText(option.text, Qt::ElideRight, textRect.width()));

        if (usage.isValid()) {
            // Capacity bar, as in Dolphin; red when nearly full.
            const double used = qBound(0.0, usage.toDouble(), 1.0);
            const QRectF track(textRect.left(), rect.bottom() - 8.5, textRect.width(), 3);
            QColor trackColor = option.palette.color(QPalette::Text);
            trackColor.setAlpha(40);
            painter->setPen(Qt::NoPen);
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setBrush(trackColor);
            painter->drawRoundedRect(track, 1.5, 1.5);
            painter->setBrush(used > 0.92 ? QColor(0xe0, 0x6c, 0x75)
                                          : option.palette.color(QPalette::Highlight));
            painter->drawRoundedRect(
                QRectF(track.left(), track.top(), track.width() * used, track.height()), 1.5, 1.5);
        }
        if (eject) {
            const QRect ejectRect(
                rect.right() - EjectWidth + 4, rect.y() + (rect.height() - 16) / 2, 16, 16);
            Icons::icon(Icons::Name::Eject).paint(painter, ejectRect);
        }
        painter->restore();
    }
};

} // namespace

Sidebar::Sidebar(QWidget* parent) : QTreeWidget(parent) {
    setObjectName(QStringLiteral("navigationSidebar"));
    setHeaderHidden(true);
    setRootIsDecorated(false);
    setItemsExpandable(false);
    setIndentation(0);
    setFrameShape(QFrame::NoFrame);
    setMouseTracking(true);
    setIconSize(QSize(18, 18));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    setItemDelegate(new SidebarDelegate(this));
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::SingleSelection);

    // Bookmarks can be reordered by dragging, and folders dragged in from the
    // file view (or another application) become new bookmarks. Section headers,
    // locations and devices are neither draggable nor drop targets, and the
    // invisible root refuses drops so items cannot escape their section.
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    invisibleRootItem()->setFlags(Qt::ItemIsEnabled);

    m_locationsSection = new QTreeWidgetItem(this, {QStringLiteral("Places")});
    m_locationsSection->setFlags(Qt::ItemIsEnabled);
    m_locationsSection->setExpanded(true);

    m_bookmarksSection = new QTreeWidgetItem(this, {QStringLiteral("Bookmarks")});
    m_bookmarksSection->setFlags(Qt::ItemIsEnabled | Qt::ItemIsDropEnabled);
    m_bookmarksSection->setExpanded(true);

    m_remoteSection = new QTreeWidgetItem(this, {QStringLiteral("Remote")});
    m_remoteSection->setFlags(Qt::ItemIsEnabled);
    m_remoteSection->setExpanded(true);

    m_recentSection = new QTreeWidgetItem(this, {QStringLiteral("Recent")});
    m_recentSection->setFlags(Qt::ItemIsEnabled);
    m_recentSection->setExpanded(true);

    m_devicesSection = new QTreeWidgetItem(this, {QStringLiteral("Devices")});
    m_devicesSection->setFlags(Qt::ItemIsEnabled);
    m_devicesSection->setExpanded(true);

    setupLocations();
    loadBookmarks();

    for (const auto& [kind, label, icon] :
         {std::tuple{Kind::RecentFiles, QStringLiteral("Recent Files"), Icons::Name::Recent},
          std::tuple{
              Kind::RecentLocations, QStringLiteral("Recent Locations"), Icons::Name::Folder}}) {
        auto* item = new QTreeWidgetItem(m_recentSection);
        item->setText(0, label);
        item->setIcon(0, Icons::icon(icon));
        item->setData(0, KindRole, static_cast<int>(kind));
        item->setFlags(FixedItemFlags);
    }

    rebuildRemote();
    rebuildDevices();
    connect(
        &DeviceManager::instance(), &DeviceManager::devicesChanged, this, &Sidebar::rebuildDevices);
    DeviceManager::instance().refresh();

    // Pick up drives, phones and shares that appear while Fylix is running.
    m_deviceTimer = new QTimer(this);
    m_deviceTimer->setInterval(4000);
    connect(m_deviceTimer, &QTimer::timeout, this, &Sidebar::refreshDevices);
    m_deviceTimer->start();

    connect(this, &QTreeWidget::itemClicked, this, &Sidebar::activateItem);
    connect(this, &QTreeWidget::itemActivated, this, &Sidebar::activateItem);

    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &Sidebar::showItemContextMenu);
}

QTreeWidgetItem* Sidebar::bookmarksSection() const noexcept {
    return m_bookmarksSection;
}

QTreeWidgetItem* Sidebar::remoteSection() const noexcept {
    return m_remoteSection;
}

QTreeWidgetItem* Sidebar::recentSection() const noexcept {
    return m_recentSection;
}

QTreeWidgetItem* Sidebar::devicesSection() const noexcept {
    return m_devicesSection;
}

QStringList Sidebar::bookmarkPaths() const {
    QStringList paths;
    for (int index = 0; index < m_bookmarksSection->childCount(); ++index) {
        paths.append(m_bookmarksSection->child(index)->data(0, PathRole).toString());
    }
    return paths;
}

QStringList Sidebar::devicePaths() const {
    QStringList paths;
    for (int index = 0; index < m_devicesSection->childCount(); ++index) {
        paths.append(m_devicesSection->child(index)->data(0, PathRole).toString());
    }
    return paths;
}

void Sidebar::setupLocations() {
    const QString home = QDir::homePath();

    addLocationItem(
        m_locationsSection, QStringLiteral("Home"), home, Icons::icon(Icons::Name::Home));

    struct Place {
        QString label;
        QStandardPaths::StandardLocation location;
        Icons::Name icon;
    };
    const QList<Place> directories = {
        {QStringLiteral("Desktop"), QStandardPaths::DesktopLocation, Icons::Name::Desktop},
        {QStringLiteral("Documents"), QStandardPaths::DocumentsLocation, Icons::Name::Documents},
        {QStringLiteral("Downloads"), QStandardPaths::DownloadLocation, Icons::Name::Downloads},
        {QStringLiteral("Pictures"), QStandardPaths::PicturesLocation, Icons::Name::Pictures},
        {QStringLiteral("Music"), QStandardPaths::MusicLocation, Icons::Name::Music},
        {QStringLiteral("Videos"), QStandardPaths::MoviesLocation, Icons::Name::Videos}};

    QSet<QString> addedPaths;
    addedPaths.insert(QDir::cleanPath(home));

    for (const auto& entry : directories) {
        const QString path = QStandardPaths::writableLocation(entry.location);
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            continue;
        }

        const QString cleanPath = QDir::cleanPath(path);
        if (addedPaths.contains(cleanPath)) {
            continue;
        }

        addedPaths.insert(cleanPath);
        addLocationItem(m_locationsSection, entry.label, cleanPath, Icons::icon(entry.icon));
    }

    const QString trashPath =
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
            .filePath(QStringLiteral("Trash/files"));

    if (QFileInfo(trashPath).isDir()) {
        addLocationItem(m_locationsSection,
                        QStringLiteral("Trash"),
                        QDir::cleanPath(trashPath),
                        Icons::icon(Icons::Name::Trash));
    }

    addLocationItem(m_locationsSection,
                    QStringLiteral("File System"),
                    QStringLiteral("/"),
                    Icons::icon(Icons::Name::Drive));
}

bool Sidebar::isUserVisibleVolume(const QString& mountPath, const QByteArray& fileSystemType) {
    return isUserVisibleMount(mountPath, fileSystemType);
}

void Sidebar::refreshDevices() {
    DeviceManager::instance().refresh();
    rebuildRemote();
}

void Sidebar::rebuildDevices() {
    const QList<Device> devices = DeviceManager::instance().devices();

    QStringList ids;
    for (const Device& device : devices) {
        ids.append(device.id);
    }
    QStringList currentIds;
    for (int index = 0; index < m_devicesSection->childCount(); ++index) {
        currentIds.append(m_devicesSection->child(index)->data(0, IdRole).toString());
    }
    // Same devices: update in place so the selection and hover stay.
    if (ids != currentIds) {
        qDeleteAll(m_devicesSection->takeChildren());
        for (int index = 0; index < devices.size(); ++index) {
            auto* item = new QTreeWidgetItem(m_devicesSection);
            item->setFlags(FixedItemFlags);
            item->setData(0, KindRole, static_cast<int>(Kind::Device));
        }
    }

    for (int index = 0; index < devices.size(); ++index) {
        const Device& device = devices.at(index);
        QTreeWidgetItem* item = m_devicesSection->child(index);
        item->setText(0, device.label);
        item->setIcon(0,
                      Icons::icon(device.kind == Device::Kind::Phone       ? Icons::Name::Phone
                                  : device.kind == Device::Kind::Removable ? Icons::Name::Removable
                                                                           : Icons::Name::Drive));
        item->setData(0, IdRole, device.id);
        item->setData(0, PathRole, device.mountPath);
        item->setData(
            0, MountedRole, !device.mountPath.isEmpty() || device.kind == Device::Kind::Phone);
        item->setData(0, EjectRole, device.canEject);
        if (device.bytesTotal > 0) {
            item->setData(
                0, UsageRole, 1.0 - double(device.bytesAvailable) / double(device.bytesTotal));
        } else {
            item->setData(0, UsageRole, QVariant());
        }
        const QLocale locale;
        item->setToolTip(0,
                         device.bytesTotal > 0
                             ? QStringLiteral("%1\n%2 free of %3")
                                   .arg(device.detail,
                                        locale.formattedDataSize(device.bytesAvailable, 1),
                                        locale.formattedDataSize(device.bytesTotal, 1))
                             : device.detail);
    }
}

void Sidebar::rebuildRemote() {
    struct Entry {
        Kind kind;
        QString label;
        QString path;
        QString id;
    };
    QList<Entry> entries{
        {Kind::Network, QStringLiteral("Network"), QString(), QStringLiteral("network:")}};
    const QList<Network::Share> shares = Network::mountedShares();
    QSet<QString> mountedUrls;
    for (const Network::Share& share : shares) {
        mountedUrls.insert(share.url);
    }
    for (const Network::Place& place : Network::savedPlaces()) {
        if (!mountedUrls.contains(place.url)) {
            entries.append({Kind::RemotePlace, place.label, QString(), place.url});
        }
    }
    for (const Network::Share& share : shares) {
        entries.append({Kind::Share, share.label, share.path, share.url});
    }

    QStringList ids;
    for (const Entry& entry : entries) {
        ids.append(entry.id + QLatin1Char('|') + entry.path + QLatin1Char('|') + entry.label);
    }
    QStringList currentIds;
    for (int index = 0; index < m_remoteSection->childCount(); ++index) {
        const QTreeWidgetItem* item = m_remoteSection->child(index);
        currentIds.append(item->data(0, IdRole).toString() + QLatin1Char('|') +
                          item->data(0, PathRole).toString() + QLatin1Char('|') + item->text(0));
    }
    if (ids == currentIds) {
        return;
    }

    qDeleteAll(m_remoteSection->takeChildren());
    for (const Entry& entry : entries) {
        auto* item = new QTreeWidgetItem(m_remoteSection);
        item->setText(0, entry.label);
        item->setIcon(
            0, Icons::icon(entry.kind == Kind::Share ? Icons::Name::Folder : Icons::Name::Network));
        item->setData(0, KindRole, static_cast<int>(entry.kind));
        item->setData(0, PathRole, entry.path);
        item->setData(0, IdRole, entry.id);
        item->setData(0, MountedRole, entry.kind != Kind::RemotePlace);
        item->setToolTip(0,
                         entry.kind == Kind::Network
                             ? QStringLiteral("Connect to a server or network share")
                             : entry.id);
        item->setFlags(FixedItemFlags);
    }
}

bool Sidebar::deviceFor(const QTreeWidgetItem* item, Device& device) const {
    const QString id = item->data(0, IdRole).toString();
    for (const Device& candidate : DeviceManager::instance().devices()) {
        if (candidate.id == id) {
            device = candidate;
            return true;
        }
    }
    return false;
}

void Sidebar::openDevice(const Device& device) {
    if (!device.mountPath.isEmpty() && device.kind != Device::Kind::Phone) {
        emit locationActivated(device.mountPath);
        return;
    }
    QApplication::setOverrideCursor(Qt::BusyCursor);
    QPointer<Sidebar> self(this);
    DeviceManager::instance().mount(
        device, this, [self, label = device.label](const QString& path, const QString& error) {
            QApplication::restoreOverrideCursor();
            if (self == nullptr) {
                return;
            }
            if (!error.isEmpty() || path.isEmpty()) {
                QMessageBox::warning(
                    self,
                    QStringLiteral("Unable to Open \"%1\"").arg(label),
                    error.isEmpty() ? QStringLiteral("The device could not be opened.") : error);
                return;
            }
            emit self->locationActivated(path);
        });
}

void Sidebar::ejectDevice(const Device& device) {
    QPointer<Sidebar> self(this);
    DeviceManager::instance().eject(
        device, this, [self, label = device.label](const QString&, const QString& error) {
            if (self == nullptr) {
                return;
            }
            if (!error.isEmpty()) {
                QMessageBox::warning(
                    self, QStringLiteral("Unable to Eject \"%1\"").arg(label), error);
            }
        });
}

void Sidebar::connectToServer() {
    NetworkDialog dialog(window());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (dialog.saveToSidebar()) {
        Network::savePlace({dialog.label(), dialog.url()});
        rebuildRemote();
    }
    connectAndOpen(dialog.url(), dialog.user(), dialog.password());
}

void Sidebar::connectAndOpen(const QString& url, const QString& user, const QString& password) {
    QApplication::setOverrideCursor(Qt::BusyCursor);
    QPointer<Sidebar> self(this);
    Network::connectTo(
        url, user, password, this, [self, url](const QString& path, const QString& error) {
            QApplication::restoreOverrideCursor();
            if (self == nullptr) {
                return;
            }
            self->rebuildRemote();
            if (path.isEmpty()) {
                QMessageBox::warning(
                    self,
                    QStringLiteral("Unable to Connect"),
                    QStringLiteral("Fylix could not connect to %1.\n\n%2").arg(url, error));
                return;
            }
            emit self->locationActivated(path);
        });
}

void Sidebar::addLocationItem(QTreeWidgetItem* section,
                              const QString& label,
                              const QString& path,
                              const QIcon& icon) {
    auto* item = new QTreeWidgetItem(section);
    item->setText(0, label);
    item->setIcon(0, icon);
    item->setData(0, PathRole, path);
    item->setToolTip(0, path);
    item->setFlags(FixedItemFlags);
}

bool Sidebar::addBookmark(const QString& path, const QString& label) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir()) {
        return false;
    }

    const QString cleanPath = QDir::cleanPath(info.absoluteFilePath());
    if (bookmarkPaths().contains(cleanPath)) {
        return false;
    }

    QString displayName = label.trimmed();
    if (displayName.isEmpty()) {
        displayName = info.fileName();
    }

    if (displayName.isEmpty()) {
        displayName = cleanPath;
    }

    auto* item = new QTreeWidgetItem(m_bookmarksSection);
    item->setText(0, displayName);
    item->setIcon(0, Icons::icon(Icons::Name::Bookmark));
    item->setData(0, PathRole, cleanPath);
    item->setData(0, BookmarkRole, true);
    item->setToolTip(0, cleanPath);
    item->setFlags(BookmarkItemFlags);

    saveBookmarks();
    return true;
}

void Sidebar::removeBookmark(QTreeWidgetItem* item) {
    if (item == nullptr || !item->data(0, BookmarkRole).toBool()) {
        return;
    }

    delete item;
    saveBookmarks();
}

void Sidebar::renameBookmark(QTreeWidgetItem* item) {
    if (item == nullptr || !item->data(0, BookmarkRole).toBool()) {
        return;
    }

    bool accepted = false;
    const QString newName = QInputDialog::getText(this,
                                                  QStringLiteral("Rename Bookmark"),
                                                  QStringLiteral("Bookmark name:"),
                                                  QLineEdit::Normal,
                                                  item->text(0),
                                                  &accepted)
                                .trimmed();

    if (!accepted || newName.isEmpty()) {
        return;
    }

    item->setText(0, newName);
    saveBookmarks();
}

void Sidebar::loadBookmarks() {
    QSettings settings;
    const QStringList paths = settings.value(QStringLiteral("bookmarks/paths")).toStringList();
    const QStringList labels = settings.value(QStringLiteral("bookmarks/labels")).toStringList();

    // Bookmarks to folders that are currently missing (e.g. an unmounted drive)
    // are kept in the settings rather than silently discarded.
    QSignalBlocker blocker(this);
    for (qsizetype index = 0; index < paths.size(); ++index) {
        const QString path = QDir::cleanPath(paths.at(index));
        const QString label = index < labels.size() ? labels.at(index) : QString();

        if (path.isEmpty() || bookmarkPaths().contains(path)) {
            continue;
        }

        QString displayName = label.trimmed();
        if (displayName.isEmpty()) {
            displayName = QFileInfo(path).fileName();
        }
        if (displayName.isEmpty()) {
            displayName = path;
        }

        auto* item = new QTreeWidgetItem(m_bookmarksSection);
        item->setText(0, displayName);
        item->setIcon(0, Icons::icon(Icons::Name::Bookmark));
        item->setData(0, PathRole, path);
        item->setData(0, BookmarkRole, true);
        item->setToolTip(0, path);
        item->setFlags(BookmarkItemFlags);
    }
}

void Sidebar::saveBookmarks() {
    QStringList paths;
    QStringList labels;

    for (int index = 0; index < m_bookmarksSection->childCount(); ++index) {
        QTreeWidgetItem* item = m_bookmarksSection->child(index);
        if (!item->data(0, BookmarkRole).toBool()) {
            continue;
        }
        paths.append(item->data(0, PathRole).toString());
        labels.append(item->text(0));
    }

    QSettings settings;
    settings.setValue(QStringLiteral("bookmarks/paths"), paths);
    settings.setValue(QStringLiteral("bookmarks/labels"), labels);
    settings.sync();
}

void Sidebar::showItemContextMenu(const QPoint& position) {
    QTreeWidgetItem* item = itemAt(position);
    if (item == nullptr || item->parent() == nullptr) {
        return;
    }

    const QString path = item->data(0, PathRole).toString();
    const auto kind = static_cast<Kind>(item->data(0, KindRole).toInt());

    QMenu menu(this);
    ThemeManager::prepareMenu(&menu);

    const auto addOpenInNewTab = [this, &menu, path]() {
        if (!path.isEmpty()) {
            QAction* action =
                menu.addAction(Icons::icon(Icons::Name::NewTab), QStringLiteral("Open in New Tab"));
            connect(action, &QAction::triggered, this, [this, path]() {
                emit openInNewTabRequested(path);
            });
        }
    };

    switch (kind) {
    case Kind::Device: {
        Device device;
        if (!deviceFor(item, device)) {
            return;
        }
        QAction* open = menu.addAction(Icons::icon(Icons::Name::Open), QStringLiteral("Open"));
        connect(open, &QAction::triggered, this, [this, device]() { openDevice(device); });
        addOpenInNewTab();
        if (device.canUnmount) {
            menu.addSeparator();
            QAction* unmount =
                menu.addAction(Icons::icon(Icons::Name::Eject),
                               device.kind == Device::Kind::Phone ? QStringLiteral("Disconnect")
                                                                  : QStringLiteral("Unmount"));
            connect(unmount, &QAction::triggered, this, [this, device]() {
                QPointer<Sidebar> self(this);
                DeviceManager::instance().unmount(
                    device, this, [self](const QString&, const QString& error) {
                        if (self != nullptr && !error.isEmpty()) {
                            QMessageBox::warning(self, QStringLiteral("Unable to Unmount"), error);
                        }
                    });
            });
        }
        if (device.canEject) {
            QAction* eject =
                menu.addAction(Icons::icon(Icons::Name::Eject), QStringLiteral("Safely Remove"));
            connect(eject, &QAction::triggered, this, [this, device]() { ejectDevice(device); });
        }
        break;
    }
    case Kind::Network: {
        QAction* connectAction =
            menu.addAction(Icons::icon(Icons::Name::Network), QStringLiteral("Connect to Server…"));
        connect(connectAction, &QAction::triggered, this, &Sidebar::connectToServer);
        break;
    }
    case Kind::RemotePlace: {
        const QString url = item->data(0, IdRole).toString();
        QAction* connectAction =
            menu.addAction(Icons::icon(Icons::Name::Network), QStringLiteral("Connect"));
        connect(
            connectAction, &QAction::triggered, this, [this, item]() { activateItem(item, 0); });
        QAction* remove =
            menu.addAction(Icons::icon(Icons::Name::Close), QStringLiteral("Remove from Sidebar"));
        connect(remove, &QAction::triggered, this, [this, url]() {
            Network::removePlace(url);
            rebuildRemote();
        });
        break;
    }
    case Kind::Share: {
        addOpenInNewTab();
        const Network::Share share{item->text(0), path, item->data(0, IdRole).toString()};
        QAction* disconnectAction =
            menu.addAction(Icons::icon(Icons::Name::Eject), QStringLiteral("Disconnect"));
        connect(disconnectAction, &QAction::triggered, this, [this, share]() {
            QPointer<Sidebar> self(this);
            Network::disconnect(share, this, [self](const QString&, const QString& error) {
                if (self == nullptr) {
                    return;
                }
                self->rebuildRemote();
                if (!error.isEmpty()) {
                    QMessageBox::warning(self, QStringLiteral("Unable to Disconnect"), error);
                }
            });
        });
        break;
    }
    case Kind::RecentFiles:
    case Kind::RecentLocations:
        return;
    case Kind::Path:
        if (item->data(0, BookmarkRole).toBool()) {
            addOpenInNewTab();
            menu.addSeparator();
            QAction* renameAction = menu.addAction(QStringLiteral("Rename Bookmark"));
            connect(
                renameAction, &QAction::triggered, this, [this, item]() { renameBookmark(item); });
            QAction* removeAction = menu.addAction(QStringLiteral("Remove Bookmark"));
            connect(
                removeAction, &QAction::triggered, this, [this, item]() { removeBookmark(item); });
            break;
        }
        if (Trash::isTrashFolder(path)) {
            QAction* empty =
                menu.addAction(Icons::icon(Icons::Name::Delete), QStringLiteral("Empty Trash"));
            empty->setEnabled(!Trash::isEmpty());
            connect(
                empty, &QAction::triggered, this, [this]() { FileDialogs::emptyTrash(window()); });
            menu.addSeparator();
        }
        addOpenInNewTab();
        QAction* bookmarkAction =
            menu.addAction(Icons::icon(Icons::Name::Bookmark), QStringLiteral("Add to Bookmarks"));
        bookmarkAction->setEnabled(!bookmarkPaths().contains(QDir::cleanPath(path)));
        connect(bookmarkAction, &QAction::triggered, this, [this, path]() { addBookmark(path); });
        break;
    }

    if (!menu.isEmpty()) {
        menu.exec(viewport()->mapToGlobal(position));
    }
}

void Sidebar::activateItem(QTreeWidgetItem* item, int column) {
    Q_UNUSED(column)

    if (item == nullptr || item->parent() == nullptr) {
        return;
    }

    const QString path = item->data(0, PathRole).toString();
    switch (static_cast<Kind>(item->data(0, KindRole).toInt())) {
    case Kind::Network:
        connectToServer();
        return;
    case Kind::RemotePlace:
        connectAndOpen(item->data(0, IdRole).toString(), {}, {});
        return;
    case Kind::RecentFiles:
        emit recentRequested(true);
        return;
    case Kind::RecentLocations:
        emit recentRequested(false);
        return;
    case Kind::Device: {
        Device device;
        if (deviceFor(item, device)) {
            openDevice(device);
        }
        return;
    }
    case Kind::Share:
    case Kind::Path:
        if (!path.isEmpty() && QFileInfo(path).isDir()) {
            emit locationActivated(path);
        }
        return;
    }
}

void Sidebar::mouseReleaseEvent(QMouseEvent* event) {
    // The eject button at the right end of removable drives.
    QTreeWidgetItem* item = itemAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && item != nullptr && item->data(0, EjectRole).toBool() &&
        event->position().x() > viewport()->width() - EjectWidth) {
        Device device;
        if (deviceFor(item, device)) {
            ejectDevice(device);
        }
        event->accept();
        return;
    }
    QTreeWidget::mouseReleaseEvent(event);
}

QStringList Sidebar::localDirectoriesFrom(const QDropEvent* event) {
    QStringList directories;
    if (event->mimeData() == nullptr || !event->mimeData()->hasUrls()) {
        return directories;
    }

    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir()) {
            directories.append(url.toLocalFile());
        }
    }
    return directories;
}

void Sidebar::dragEnterEvent(QDragEnterEvent* event) {
    if (event->source() != this) {
        if (!localDirectoriesFrom(event).isEmpty()) {
            event->setDropAction(Qt::LinkAction);
            event->accept();
        } else {
            event->ignore();
        }
        return;
    }

    QTreeWidget::dragEnterEvent(event);
}

void Sidebar::dragMoveEvent(QDragMoveEvent* event) {
    if (event->source() != this) {
        if (!localDirectoriesFrom(event).isEmpty()) {
            event->setDropAction(Qt::LinkAction);
            event->accept();
        } else {
            event->ignore();
        }
        return;
    }

    QTreeWidget::dragMoveEvent(event);
}

void Sidebar::dropEvent(QDropEvent* event) {
    if (event->source() != this) {
        const QStringList directories = localDirectoriesFrom(event);
        if (directories.isEmpty()) {
            event->ignore();
            return;
        }

        for (const QString& directory : directories) {
            addBookmark(directory);
        }

        // LinkAction: the source must never delete or move the dragged folders.
        event->setDropAction(Qt::LinkAction);
        event->accept();
        return;
    }

    // Internal drag: only bookmarks are draggable and only the bookmarks
    // section accepts drops, so this is a reorder.
    QTreeWidget::dropEvent(event);
    saveBookmarks();
}

void Sidebar::setCurrentLocation(const QString& path) {
    const QString cleanPath = QDir::cleanPath(path);
    QTreeWidgetItem* match = nullptr;

    for (QTreeWidgetItem* section :
         {m_locationsSection, m_bookmarksSection, m_remoteSection, m_devicesSection}) {
        for (int index = 0; index < section->childCount() && match == nullptr; ++index) {
            QTreeWidgetItem* item = section->child(index);
            if (item->data(0, PathRole).toString() == cleanPath) {
                match = item;
            }
        }
    }

    const QSignalBlocker blocker(this);
    if (match != nullptr) {
        setCurrentItem(match);
    } else {
        clearSelection();
        setCurrentItem(nullptr);
    }
}

QString Sidebar::selectedPath() const {
    const QList<QTreeWidgetItem*> items = selectedItems();
    return items.isEmpty() ? QString() : items.constFirst()->data(0, PathRole).toString();
}
