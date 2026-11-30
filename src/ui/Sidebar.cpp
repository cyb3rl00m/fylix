#include "Sidebar.h"

#include "Icons.h"
#include "ItemDelegates.h"
#include "themes/ThemeManager.h"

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
#include <QMimeData>
#include <QPainter>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QTreeWidgetItem>
#include <QUrl>

namespace {

constexpr Qt::ItemFlags FixedItemFlags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
constexpr Qt::ItemFlags BookmarkItemFlags =
    Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;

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

        const QRect textRect = rect.adjusted(46, 0, -14, 0);
        painter->setPen(option.palette.color(QPalette::Text));
        if (selected) {
            QFont font = option.font;
            font.setWeight(QFont::DemiBold);
            painter->setFont(font);
        }
        painter->drawText(
            textRect,
            Qt::AlignLeft | Qt::AlignVCenter,
            painter->fontMetrics().elidedText(option.text, Qt::ElideRight, textRect.width()));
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

    m_devicesSection = new QTreeWidgetItem(this, {QStringLiteral("Devices")});
    m_devicesSection->setFlags(Qt::ItemIsEnabled);
    m_devicesSection->setExpanded(true);

    setupLocations();
    loadBookmarks();
    refreshDevices();

    // Pick up drives that are mounted or unmounted while Fylix is running.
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
    static const QSet<QByteArray> hiddenTypes = {"squashfs",
                                                 "overlay",
                                                 "tmpfs",
                                                 "devtmpfs",
                                                 "ramfs",
                                                 "efivarfs",
                                                 "autofs",
                                                 "fuse.snapfuse",
                                                 "fuse.portal",
                                                 "fuse.gvfsd-fuse",
                                                 "nsfs",
                                                 "tracefs",
                                                 "bpf"};

    if (hiddenTypes.contains(fileSystemType)) {
        return false;
    }

    if (mountPath.isEmpty() || mountPath == QStringLiteral("/")) {
        return false;
    }

    // System directories that are often separate mounts (btrfs subvolumes on
    // Arch/CachyOS/openSUSE, LVM volumes) but are not "drives" to a user.
    // /home is reachable through Home already.
    static const QStringList hiddenExact = {QStringLiteral("/home")};
    if (hiddenExact.contains(mountPath)) {
        return false;
    }

    static const QStringList hiddenPrefixes = {QStringLiteral("/boot"),
                                               QStringLiteral("/root"),
                                               QStringLiteral("/srv"),
                                               QStringLiteral("/opt"),
                                               QStringLiteral("/usr"),
                                               QStringLiteral("/var"),
                                               QStringLiteral("/tmp"),
                                               QStringLiteral("/nix"),
                                               QStringLiteral("/gnu"),
                                               QStringLiteral("/snap"),
                                               QStringLiteral("/var/snap"),
                                               QStringLiteral("/var/lib"),
                                               QStringLiteral("/proc"),
                                               QStringLiteral("/sys"),
                                               QStringLiteral("/dev"),
                                               QStringLiteral("/efi"),
                                               QStringLiteral("/recovery")};

    for (const QString& prefix : hiddenPrefixes) {
        if (mountPath == prefix || mountPath.startsWith(prefix + QLatin1Char('/'))) {
            return false;
        }
    }

    // Under /run only removable media mounted by udisks is interesting.
    if (mountPath.startsWith(QStringLiteral("/run/")) &&
        !mountPath.startsWith(QStringLiteral("/run/media/"))) {
        return false;
    }

    return true;
}

void Sidebar::refreshDevices() {
    struct Volume {
        QString path;
        QString label;
        QString tooltip;
        bool removable = false;
    };

    QList<Volume> volumes;
    QSet<QString> knownMountPoints;
    const QByteArray rootDevice = QStorageInfo::root().device();

    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        if (!storage.isValid() || !storage.isReady()) {
            continue;
        }

        const QString mountPath = QDir::cleanPath(storage.rootPath());
        if (knownMountPoints.contains(mountPath) ||
            !isUserVisibleVolume(mountPath, storage.fileSystemType())) {
            continue;
        }

        // Another subvolume of the system disk is not a separate drive.
        const bool userMountArea = mountPath.startsWith(QStringLiteral("/media/")) ||
                                   mountPath.startsWith(QStringLiteral("/run/media/")) ||
                                   mountPath.startsWith(QStringLiteral("/mnt/"));
        if (!userMountArea && !rootDevice.isEmpty() && storage.device() == rootDevice) {
            continue;
        }

        knownMountPoints.insert(mountPath);

        QString label = storage.name();
        if (label.isEmpty()) {
            label = QFileInfo(mountPath).fileName();
        }
        if (label.isEmpty()) {
            label = mountPath;
        }

        const QLocale locale;
        const QString tooltip = QStringLiteral("%1\nFilesystem: %2\nAvailable: %3 of %4")
                                    .arg(mountPath,
                                         QString::fromLocal8Bit(storage.fileSystemType()),
                                         locale.formattedDataSize(storage.bytesAvailable()),
                                         locale.formattedDataSize(storage.bytesTotal()));

        const bool removable = mountPath.startsWith(QStringLiteral("/media/")) ||
                               mountPath.startsWith(QStringLiteral("/run/media/"));
        volumes.append({mountPath, label, tooltip, removable});
    }

    // Rebuilding the list while nothing changed would reset the user's selection.
    QStringList newPaths;
    for (const Volume& volume : volumes) {
        newPaths.append(volume.path);
    }
    if (newPaths == devicePaths()) {
        return;
    }

    qDeleteAll(m_devicesSection->takeChildren());

    for (const Volume& volume : volumes) {
        auto* item = new QTreeWidgetItem(m_devicesSection);
        item->setText(0, volume.label);
        item->setIcon(0,
                      Icons::icon(volume.removable ? Icons::Name::Removable : Icons::Name::Drive));
        item->setData(0, PathRole, volume.path);
        item->setToolTip(0, volume.tooltip);
        item->setFlags(FixedItemFlags);
    }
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
    if (item == nullptr || item == m_locationsSection || item == m_bookmarksSection ||
        item == m_devicesSection) {
        return;
    }

    const QString path = item->data(0, PathRole).toString();
    if (path.isEmpty()) {
        return;
    }

    QMenu menu(this);
    ThemeManager::prepareMenu(&menu);

    if (item->data(0, BookmarkRole).toBool()) {
        QAction* renameAction = menu.addAction(QStringLiteral("Rename Bookmark"));
        QAction* removeAction = menu.addAction(QStringLiteral("Remove Bookmark"));

        QAction* chosenAction = menu.exec(viewport()->mapToGlobal(position));

        if (chosenAction == renameAction) {
            renameBookmark(item);
        } else if (chosenAction == removeAction) {
            removeBookmark(item);
        }
        return;
    }

    QAction* bookmarkAction =
        menu.addAction(Icons::icon(Icons::Name::Bookmark), QStringLiteral("Add to Bookmarks"));
    bookmarkAction->setEnabled(!bookmarkPaths().contains(QDir::cleanPath(path)));

    QAction* chosenAction = menu.exec(viewport()->mapToGlobal(position));

    if (chosenAction == bookmarkAction) {
        addBookmark(path);
    }
}

void Sidebar::activateItem(QTreeWidgetItem* item, int column) {
    Q_UNUSED(column)

    if (item == nullptr) {
        return;
    }

    const QString path = item->data(0, PathRole).toString();
    if (path.isEmpty()) {
        return;
    }

    if (QFileInfo(path).isDir()) {
        emit locationActivated(path);
    }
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

    for (QTreeWidgetItem* section : {m_locationsSection, m_bookmarksSection, m_devicesSection}) {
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
