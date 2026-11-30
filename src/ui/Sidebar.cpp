#include "Sidebar.h"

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

} // namespace

Sidebar::Sidebar(QWidget* parent) : QTreeWidget(parent) {
    setObjectName(QStringLiteral("navigationSidebar"));
    setHeaderHidden(true);
    setRootIsDecorated(true);
    setIndentation(16);
    setAnimated(true);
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

    m_locationsSection = new QTreeWidgetItem(this, {QStringLiteral("Locations")});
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

    addLocationItem(m_locationsSection, QStringLiteral("Home"), home, QStringLiteral("user-home"));

    const QList<QPair<QString, QStandardPaths::StandardLocation>> directories = {
        {QStringLiteral("Desktop"), QStandardPaths::DesktopLocation},
        {QStringLiteral("Documents"), QStandardPaths::DocumentsLocation},
        {QStringLiteral("Downloads"), QStandardPaths::DownloadLocation},
        {QStringLiteral("Pictures"), QStandardPaths::PicturesLocation},
        {QStringLiteral("Music"), QStandardPaths::MusicLocation},
        {QStringLiteral("Videos"), QStandardPaths::MoviesLocation}};

    QSet<QString> addedPaths;
    addedPaths.insert(QDir::cleanPath(home));

    for (const auto& entry : directories) {
        const QString path = QStandardPaths::writableLocation(entry.second);
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            continue;
        }

        const QString cleanPath = QDir::cleanPath(path);
        if (addedPaths.contains(cleanPath)) {
            continue;
        }

        addedPaths.insert(cleanPath);
        addLocationItem(m_locationsSection, entry.first, cleanPath, QStringLiteral("folder"));
    }

    const QString trashPath =
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
            .filePath(QStringLiteral("Trash/files"));

    if (QFileInfo(trashPath).isDir()) {
        addLocationItem(m_locationsSection,
                        QStringLiteral("Trash"),
                        QDir::cleanPath(trashPath),
                        QStringLiteral("user-trash"));
    }

    addLocationItem(m_locationsSection,
                    QStringLiteral("Root Filesystem"),
                    QStringLiteral("/"),
                    QStringLiteral("drive-harddisk"));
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

    static const QStringList hiddenPrefixes = {QStringLiteral("/boot"),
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
    };

    QList<Volume> volumes;
    QSet<QString> knownMountPoints;

    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        if (!storage.isValid() || !storage.isReady()) {
            continue;
        }

        const QString mountPath = QDir::cleanPath(storage.rootPath());
        if (knownMountPoints.contains(mountPath) ||
            !isUserVisibleVolume(mountPath, storage.fileSystemType())) {
            continue;
        }

        knownMountPoints.insert(mountPath);

        QString label = storage.displayName();
        if (label.isEmpty()) {
            label = mountPath;
        }

        const QLocale locale;
        const QString tooltip = QStringLiteral("%1\nFilesystem: %2\nAvailable: %3 of %4")
                                    .arg(mountPath,
                                         QString::fromLocal8Bit(storage.fileSystemType()),
                                         locale.formattedDataSize(storage.bytesAvailable()),
                                         locale.formattedDataSize(storage.bytesTotal()));

        volumes.append({mountPath, label, tooltip});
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
        item->setIcon(0, QIcon::fromTheme(QStringLiteral("drive-removable-media")));
        item->setData(0, PathRole, volume.path);
        item->setToolTip(0, volume.tooltip);
        item->setFlags(FixedItemFlags);
    }
}

void Sidebar::addLocationItem(QTreeWidgetItem* section,
                              const QString& label,
                              const QString& path,
                              const QString& iconName) {
    auto* item = new QTreeWidgetItem(section);
    item->setText(0, label);
    item->setIcon(0, QIcon::fromTheme(iconName));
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
    item->setIcon(0, QIcon::fromTheme(QStringLiteral("folder-bookmark")));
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
        item->setIcon(0, QIcon::fromTheme(QStringLiteral("folder-bookmark")));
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

    QAction* bookmarkAction = menu.addAction(QIcon::fromTheme(QStringLiteral("folder-bookmark")),
                                             QStringLiteral("Add to Bookmarks"));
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
