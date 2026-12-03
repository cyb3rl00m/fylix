#include "FileBrowser.h"

#include "filesystem/DirectoryModel.h"
#include "filesystem/FileClipboard.h"
#include "filesystem/Jobs.h"
#include "filesystem/PathUtils.h"
#include "filesystem/RecentItems.h"
#include "filesystem/Trash.h"
#include "filesystem/UndoManager.h"
#include "platform/DesktopApps.h"
#include "themes/ThemeManager.h"
#include "ui/FileDialogs.h"
#include "ui/Icons.h"
#include "ui/ItemDelegates.h"
#include "ui/PathListModel.h"
#include "ui/PropertiesDialog.h"

#include <QAbstractItemView>
#include <QAction>
#include <QClipboard>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <unistd.h>

namespace {

QString itemsText(qsizetype count) {
    return count == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(count);
}

QString folderLabel(const QString& path) {
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

QStringList localPaths(const QMimeData* data) {
    QStringList paths;
    if (data == nullptr || !data->hasUrls()) {
        return paths;
    }
    const QList<QUrl> urls = data->urls();
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) {
            paths.append(QDir::cleanPath(url.toLocalFile()));
        }
    }
    return paths;
}

// Ark drags no files: it names its D-Bus object, and the drop target asks it
// to extract the selected entries into the folder (as KIO does for Dolphin).
const QString arkServiceMime = QStringLiteral("application/x-kde-ark-dndextract-service");
const QString arkPathMime = QStringLiteral("application/x-kde-ark-dndextract-path");

bool isArkDrag(const QMimeData* data) {
    return data != nullptr && data->hasFormat(arkServiceMime) && data->hasFormat(arkPathMime);
}

void extractArkDrag(const QMimeData* data, const QString& folder, QWidget* parent) {
    QDBusMessage call =
        QDBusMessage::createMethodCall(QString::fromUtf8(data->data(arkServiceMime)),
                                       QString::fromUtf8(data->data(arkPathMime)),
                                       QStringLiteral("org.kde.ark.DndExtract"),
                                       QStringLiteral("extractSelectedFilesTo"));
    call << folder;
    // Ark shows its own progress; only a failure to reach it is reported here.
    auto* watcher =
        new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 600000), parent);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, parent, [watcher, parent]() {
        const QDBusPendingReply<> reply = *watcher;
        if (reply.isError() && reply.error().type() != QDBusError::NoReply &&
            reply.error().type() != QDBusError::Timeout) {
            QMessageBox::warning(
                parent,
                QStringLiteral("Extraction Failed"),
                QStringLiteral("Ark could not extract the files: %1").arg(reply.error().message()));
        }
        watcher->deleteLater();
    });
}

} // namespace

FileBrowser::FileBrowser(const QString& initialPath, QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("fileBrowser"));

    m_model = new DirectoryModel(this);

    m_viewStack = new QStackedWidget(this);
    m_viewStack->setObjectName(QStringLiteral("fileViewStack"));

    m_iconView = new QListView(m_viewStack);
    m_iconView->setObjectName(QStringLiteral("iconFileView"));
    m_iconView->setViewMode(QListView::IconMode);
    m_iconView->setResizeMode(QListView::Adjust);
    m_iconView->setMovement(QListView::Static);
    m_iconView->setWrapping(true);
    m_iconView->setSpacing(0);
    // The delegate reports one fixed size for every item, so uniform sizes are
    // exact and layout never measures individual names.
    m_iconView->setUniformItemSizes(true);
    m_iconView->setIconSize(QSize(48, 48));
    m_iconView->setGridSize(QSize(112, 104));
    auto* gridDelegate = new GridItemDelegate(m_iconView);
    gridDelegate->setItemSize(QSize(108, 100), 48);
    m_iconView->setItemDelegate(gridDelegate);
    m_iconView->setModel(m_model);

    m_detailsView = new QTreeView(m_viewStack);
    m_detailsView->setObjectName(QStringLiteral("detailsFileView"));
    m_detailsView->setRootIsDecorated(false);
    m_detailsView->setItemsExpandable(false);
    m_detailsView->setUniformRowHeights(true);
    m_detailsView->setIndentation(0);
    m_detailsView->setAllColumnsShowFocus(true);
    m_detailsView->setIconSize(QSize(20, 20));
    m_detailsView->setItemDelegate(new RowItemDelegate(32, m_detailsView));
    m_detailsView->setSortingEnabled(true);
    m_detailsView->sortByColumn(0, Qt::AscendingOrder);
    m_detailsView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_detailsView->setModel(m_model);
    m_detailsView->setColumnWidth(0, 360);
    m_detailsView->header()->setStretchLastSection(false);
    m_detailsView->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_detailsView->header()->setHighlightSections(false);
    m_detailsView->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_detailsView->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_detailsView->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_detailsView->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    m_compactView = new QListView(m_viewStack);
    m_compactView->setObjectName(QStringLiteral("compactFileView"));
    m_compactView->setViewMode(QListView::ListMode);
    m_compactView->setFlow(QListView::TopToBottom);
    m_compactView->setWrapping(false);
    m_compactView->setUniformItemSizes(true);
    m_compactView->setIconSize(QSize(18, 18));
    m_compactView->setItemDelegate(new RowItemDelegate(28, m_compactView));
    m_compactView->setModel(m_model);

    m_viewStack->addWidget(m_iconView);
    m_viewStack->addWidget(m_detailsView);
    m_viewStack->addWidget(m_compactView);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_viewStack, 1);

    // Keyboard actions scoped to this browser so they never fire while the user
    // is typing in the location bar or another widget. The same actions appear
    // in the context menu, which therefore shows their shortcuts.
    const auto makeAction = [this](Icons::Name icon,
                                   const QString& text,
                                   const QList<QKeySequence>& shortcuts,
                                   void (FileBrowser::*slot)()) {
        auto* action = new QAction(Icons::icon(icon), text, this);
        action->setShortcuts(shortcuts);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(action, &QAction::triggered, this, slot);
        addAction(action);
        return action;
    };

    m_cutAction = makeAction(
        Icons::Name::Cut, QStringLiteral("Cut"), {QKeySequence::Cut}, &FileBrowser::cutSelected);
    m_copyAction = makeAction(Icons::Name::Copy,
                              QStringLiteral("Copy"),
                              {QKeySequence::Copy},
                              &FileBrowser::copySelected);
    m_pasteAction = makeAction(
        Icons::Name::Paste, QStringLiteral("Paste"), {QKeySequence::Paste}, &FileBrowser::paste);
    m_copyLocationAction = makeAction(Icons::Name::Link,
                                      QStringLiteral("Copy Location"),
                                      {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_C)},
                                      &FileBrowser::copyLocation);
    m_duplicateAction = makeAction(Icons::Name::Duplicate,
                                   QStringLiteral("Duplicate Here"),
                                   {QKeySequence(Qt::CTRL | Qt::Key_D)},
                                   &FileBrowser::duplicateSelected);
    m_renameAction = makeAction(Icons::Name::Rename,
                                QStringLiteral("Rename…"),
                                {QKeySequence(Qt::Key_F2)},
                                &FileBrowser::renameSelected);
    m_trashAction = makeAction(Icons::Name::Trash,
                               QStringLiteral("Move to Trash"),
                               {QKeySequence::Delete},
                               &FileBrowser::moveSelectedToTrash);
    m_deleteAction = makeAction(Icons::Name::Delete,
                                QStringLiteral("Delete Permanently"),
                                {QKeySequence(Qt::SHIFT | Qt::Key_Delete)},
                                &FileBrowser::deleteSelectedPermanently);
    m_propertiesAction =
        makeAction(Icons::Name::Info,
                   QStringLiteral("Properties"),
                   {QKeySequence(Qt::ALT | Qt::Key_Return), QKeySequence(Qt::ALT | Qt::Key_Enter)},
                   &FileBrowser::showProperties);
    m_terminalAction = makeAction(Icons::Name::Terminal,
                                  QStringLiteral("Open Terminal Here"),
                                  {QKeySequence(Qt::SHIFT | Qt::Key_F4)},
                                  &FileBrowser::openTerminal);

    const QList<QAbstractItemView*> views = {m_iconView, m_detailsView, m_compactView};

    for (QAbstractItemView* view : views) {
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
        // Renaming goes through the validated dialog. Drops are handled by
        // FileBrowser itself (see handleDragEvent): files are copied or moved
        // in the background with conflict checks, never by the model.
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setDragEnabled(true);
        view->setDragDropMode(QAbstractItemView::DragDrop);
        view->setDefaultDropAction(Qt::CopyAction);
        view->viewport()->setAcceptDrops(true);

        // The window paints the background (it may be translucent); views only
        // draw items. Mouse tracking enables hover highlights.
        view->viewport()->setAutoFillBackground(false);
        view->setMouseTracking(true);
        view->setFrameShape(QFrame::NoFrame);
        view->viewport()->installEventFilter(this);

        // activated covers double-click, Enter/Return and the platform's
        // single-click activation preference.
        connect(view, &QAbstractItemView::activated, this, &FileBrowser::handleActivation);

        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view,
                &QWidget::customContextMenuRequested,
                this,
                [this, view](const QPoint& position) { showContextMenu(view, position); });

        connect(view->selectionModel(),
                &QItemSelectionModel::selectionChanged,
                this,
                &FileBrowser::selectionChanged);
    }

    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString& loadedPath) {
        if (QDir::cleanPath(loadedPath) == QDir::cleanPath(m_currentPath)) {
            applyPendingSelection();
            emit contentsChanged();
        }
    });

    const auto notifyIfRoot = [this](const QModelIndex& parentIndex) {
        if (parentIndex == m_model->index(m_currentPath)) {
            emit contentsChanged();
        }
    };
    connect(m_model, &QAbstractItemModel::rowsInserted, this, notifyIfRoot);
    connect(m_model, &QAbstractItemModel::rowsInserted, this, [this]() {
        if (!m_pendingSelection.isEmpty()) {
            applyPendingSelection();
        }
    });
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, notifyIfRoot);
    connect(m_model, &QAbstractItemModel::modelReset, this, &FileBrowser::contentsChanged);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &FileBrowser::contentsChanged);

    const QSettings settings;
    setZoomLevel(settings.value(QStringLiteral("view/zoom"), 1).toInt());
    setSort(
        settings.value(QStringLiteral("view/sortColumn"), 0).toInt(),
        static_cast<Qt::SortOrder>(settings.value(QStringLiteral("view/sortOrder"), 0).toInt()));

    if (!setDirectory(initialPath)) {
        setDirectory(QDir::homePath());
    }
}

DirectoryModel* FileBrowser::model() const noexcept {
    return m_model;
}

QString FileBrowser::currentPath() const {
    return m_currentPath;
}

FileBrowser::ViewMode FileBrowser::viewMode() const noexcept {
    return m_viewMode;
}

QString FileBrowser::statusText() const {
    if (isShowingList()) {
        const int count = m_listModel->rowCount();
        QString text = count == 1 ? QStringLiteral("1 result")
                                  : QStringLiteral("%1 results").arg(QLocale().toString(count));
        if (m_listKind == ListKind::Search && m_searchRunning) {
            text = QStringLiteral("Searching… %1 found").arg(QLocale().toString(count));
        } else if (m_listKind != ListKind::Search) {
            text = count == 1 ? QStringLiteral("1 item")
                              : QStringLiteral("%1 items").arg(QLocale().toString(count));
        }
        const qsizetype selected = selectedItemCount();
        return selected > 0 ? text + QStringLiteral(", %1 selected").arg(selected) : text;
    }
    const QModelIndex rootIndex = m_model->index(m_currentPath);
    const int itemCount = m_model->rowCount(rootIndex);

    QString text =
        itemCount == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(itemCount);

    const qsizetype selectedCount = selectedItemCount();
    if (selectedCount > 0) {
        text += QStringLiteral(", %1 selected").arg(selectedCount);
    }

    return text;
}

bool FileBrowser::setDirectory(const QString& path) {
    const QFileInfo target(path);
    if (!target.exists() || !target.isDir()) {
        return false;
    }

    const QString resolvedPath = QDir::cleanPath(target.absoluteFilePath());
    if (isShowingList()) {
        closeList();
    }
    if (resolvedPath == m_currentPath) {
        return true;
    }

    m_currentPath = resolvedPath;
    m_pendingSelection.clear();
    m_model->setRootPath(m_currentPath);
    applyRootIndex();
    RecentItems::addLocation(m_currentPath);
    updateInfoBar();

    emit directoryChanged(m_currentPath);
    emit contentsChanged();
    return true;
}

void FileBrowser::applyRootIndex() {
    const QModelIndex rootIndex = m_model->index(m_currentPath);

    for (QAbstractItemView* view : {static_cast<QAbstractItemView*>(m_iconView),
                                    static_cast<QAbstractItemView*>(m_detailsView),
                                    static_cast<QAbstractItemView*>(m_compactView)}) {
        view->clearSelection();
        view->setRootIndex(rootIndex);
    }
}

void FileBrowser::setViewMode(ViewMode mode) {
    m_viewMode = mode;
    if (isShowingList()) {
        return; // applied when the list closes
    }

    switch (mode) {
    case ViewMode::Icons:
        m_viewStack->setCurrentWidget(m_iconView);
        break;
    case ViewMode::Details:
        m_viewStack->setCurrentWidget(m_detailsView);
        break;
    case ViewMode::Compact:
        m_viewStack->setCurrentWidget(m_compactView);
        break;
    }

    emit selectionChanged();
}

void FileBrowser::selectAll() {
    if (QAbstractItemView* view = activeView()) {
        view->selectAll();
    }
}

void FileBrowser::refresh() {
    if (m_currentPath.isEmpty()) {
        return;
    }

    // The directory may have been deleted or renamed behind our back.
    if (!QFileInfo(m_currentPath).isDir()) {
        QString fallback = m_currentPath;
        while (!QFileInfo(fallback).isDir() && fallback != QDir::rootPath()) {
            fallback = QFileInfo(fallback).absolutePath();
        }
        emit directoryActivated(fallback);
        return;
    }

    m_model->refreshDirectory(m_currentPath);
    applyRootIndex();

    emit directoryChanged(m_currentPath);
    emit contentsChanged();
}

// --- opening -----------------------------------------------------------------

void FileBrowser::handleActivation(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }

    openPath(m_model->filePath(index.siblingAtColumn(0)));
}

void FileBrowser::openPath(const QString& target) {
    const QFileInfo info(target);

    if (info.isDir()) {
        emit directoryActivated(info.absoluteFilePath());
        return;
    }

    const QString path = info.absoluteFilePath();
    if (m_fileActivation) {
        m_fileActivation(path);
        return;
    }
    const DesktopApp app = DesktopApps::defaultFor(DesktopApps::mimeTypeOf(path));
    if (app.isValid()) {
        QString error;
        if (DesktopApps::launch(app, {path}, &error)) {
            return;
        }
    }
    // Programs and AppImages have no app to open them: run them.
    if (const DesktopApps::RunKind kind = DesktopApps::runKindOf(path);
        !app.isValid() &&
        (kind == DesktopApps::RunKind::Program || kind == DesktopApps::RunKind::AppImage)) {
        runFile(path);
        return;
    }

    // No application for archives: extracting them is the useful default.
    if (!app.isValid() && Archive::isArchive(path) && !Archive::extractorFor(path).isEmpty()) {
        startExtraction({path}, m_currentPath, false);
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        QMessageBox::warning(
            this,
            QStringLiteral("Unable to Open File"),
            QStringLiteral("No application is set up to open \"%1\". Use Open With to pick one.")
                .arg(info.fileName()));
    }
}

void FileBrowser::runFile(const QString& path) {
    if (DesktopApps::runNeedsExecutable(path)) {
        QMessageBox box(
            QMessageBox::Question,
            QStringLiteral("Run Program"),
            QStringLiteral("\"%1\" is not marked as executable. Make it executable and run it?\n\n"
                           "Only run programs you trust.")
                .arg(QFileInfo(path).fileName()),
            QMessageBox::Cancel,
            this);
        QPushButton* allow =
            box.addButton(QStringLiteral("Make Executable and Run"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != allow) {
            return;
        }
        QFile file(path);
        // Execute for everyone who can read it, like chmod +x.
        QFileDevice::Permissions permissions =
            file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser;
        if (permissions.testFlag(QFileDevice::ReadGroup)) {
            permissions |= QFileDevice::ExeGroup;
        }
        if (permissions.testFlag(QFileDevice::ReadOther)) {
            permissions |= QFileDevice::ExeOther;
        }
        if (!file.setPermissions(permissions)) {
            QMessageBox::warning(this,
                                 QStringLiteral("Run Program"),
                                 QStringLiteral("Could not make \"%1\" executable: %2")
                                     .arg(QFileInfo(path).fileName(), file.errorString()));
            return;
        }
    }
    QString error;
    if (!DesktopApps::run(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("Run Program"), error);
    }
}

void FileBrowser::setFileActivationHandler(std::function<void(const QString&)> handler) {
    m_fileActivation = std::move(handler);
}

void FileBrowser::openSelected() {
    QAbstractItemView* view = activeView();
    const QStringList paths = selectedPaths();
    if (view == nullptr || paths.isEmpty()) {
        return;
    }
    if (paths.size() == 1 || m_fileActivation) {
        openPath(paths.constFirst());
        return;
    }
    // Several files: open them together with the default app of the first.
    QStringList files;
    for (const QString& path : paths) {
        if (QFileInfo(path).isDir()) {
            emit openInNewTabRequested(path);
        } else {
            files.append(path);
        }
    }
    if (!files.isEmpty()) {
        const DesktopApp app = DesktopApps::defaultFor(DesktopApps::mimeTypeOf(files.constFirst()));
        if (app.isValid()) {
            DesktopApps::launch(app, files);
        } else {
            for (const QString& file : files) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(file));
            }
        }
    }
}

void FileBrowser::openSelectedWith(const DesktopApp& app) {
    const QStringList paths = selectedPaths();
    QString error;
    if (!paths.isEmpty() && !DesktopApps::launch(app, paths, &error)) {
        QMessageBox::warning(this, QStringLiteral("Unable to Open"), error);
    }
}

void FileBrowser::openSelectedWithOther() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    OpenWithDialog dialog(paths, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    QString error;
    bool ok = false;
    if (!dialog.customCommand().isEmpty()) {
        ok = DesktopApps::launchCommand(dialog.customCommand(), paths, &error);
    } else {
        const DesktopApp app = dialog.selectedApp();
        ok = DesktopApps::launch(app, paths, &error);
        if (ok && dialog.rememberChoice()) {
            DesktopApps::setDefault(dialog.mimeType(), app.id);
        }
    }
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Unable to Open"), error);
    }
}

void FileBrowser::openTerminal() {
    const QString selected = selectedPath();
    const QString directory =
        !selected.isEmpty() && QFileInfo(selected).isDir() ? selected : m_currentPath;
    QString error;
    if (!DesktopApps::openTerminal(directory, &error)) {
        QMessageBox::warning(this, QStringLiteral("Unable to Open Terminal"), error);
    }
}

// --- context menu ------------------------------------------------------------

void FileBrowser::setViewActions(const QList<QAction*>& viewModes, QAction* showHidden) {
    m_viewModeActions = viewModes;
    m_showHiddenAction = showHidden;
}

void FileBrowser::showContextMenu(QAbstractItemView* view, const QPoint& position) {
    const QModelIndex clickedIndex = view->indexAt(position);
    if (clickedIndex.isValid() && !view->selectionModel()->isSelected(clickedIndex)) {
        view->selectionModel()->select(
            clickedIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        view->setCurrentIndex(clickedIndex);
    } else if (!clickedIndex.isValid()) {
        view->clearSelection();
    }

    QMenu menu(this);
    ThemeManager::prepareMenu(&menu);
    populateContextMenu(&menu, clickedIndex.isValid());
    menu.exec(view->viewport()->mapToGlobal(position));

    // Menu-only states must not leak into the keyboard shortcuts.
    for (QAction* action : {m_cutAction,
                            m_copyAction,
                            m_pasteAction,
                            m_copyLocationAction,
                            m_duplicateAction,
                            m_renameAction,
                            m_trashAction,
                            m_deleteAction,
                            m_propertiesAction,
                            m_terminalAction}) {
        action->setEnabled(true);
    }
    m_pasteAction->setText(QStringLiteral("Paste"));
}

void FileBrowser::populateContextMenu(QMenu* menu, bool onItems) {
    const bool canWriteHere = QFileInfo(m_currentPath).isWritable();
    const FileClipboard::Contents clipboard = FileClipboard::current();
    const bool clipboardHasFiles = !clipboard.paths.isEmpty();
    m_pasteAction->setText(clipboardHasFiles && clipboard.paths.size() > 1
                               ? QStringLiteral("Paste %1 Items").arg(clipboard.paths.size())
                               : QStringLiteral("Paste"));

    if (isShowingList()) {
        if (onItems) {
            populateListMenu(menu);
        } else {
            QAction* back =
                menu->addAction(Icons::icon(Icons::Name::Back), QStringLiteral("Back to Folder"));
            connect(back, &QAction::triggered, this, &FileBrowser::closeList);
        }
        return;
    }

    if (!onItems) {
        // --- folder background ---
        if (isInTrash()) {
            QAction* empty =
                menu->addAction(Icons::icon(Icons::Name::Delete), QStringLiteral("Empty Trash"));
            empty->setEnabled(!Trash::isEmpty());
            connect(empty, &QAction::triggered, this, &FileBrowser::emptyTrash);
            menu->addSeparator();
        }
        QMenu* create =
            menu->addMenu(Icons::icon(Icons::Name::NewFile), QStringLiteral("Create New"));
        ThemeManager::prepareMenu(create);
        populateCreateMenu(create);
        create->setEnabled(canWriteHere && !isInTrash());

        menu->addAction(m_pasteAction);
        m_pasteAction->setEnabled(clipboardHasFiles && canWriteHere);
        menu->addSeparator();

        QAction* selectAllAction =
            menu->addAction(Icons::icon(Icons::Name::SelectAll), QStringLiteral("Select All"));
        selectAllAction->setShortcut(QKeySequence::SelectAll);
        connect(selectAllAction, &QAction::triggered, this, &FileBrowser::selectAll);

        if (!m_viewModeActions.isEmpty() || m_showHiddenAction != nullptr) {
            QMenu* viewMenu = menu->addMenu(Icons::icon(Icons::Name::Grid), QStringLiteral("View"));
            ThemeManager::prepareMenu(viewMenu);
            viewMenu->addActions(m_viewModeActions);
            if (m_showHiddenAction != nullptr) {
                viewMenu->addSeparator();
                viewMenu->addAction(m_showHiddenAction);
            }
        }
        menu->addSeparator();
        menu->addAction(m_terminalAction);
        QAction* refreshAction =
            menu->addAction(Icons::icon(Icons::Name::Refresh), QStringLiteral("Refresh"));
        refreshAction->setShortcut(QKeySequence(Qt::Key_F5));
        connect(refreshAction, &QAction::triggered, this, &FileBrowser::refresh);

        menu->addSeparator();
        // With nothing selected, Properties describes the folder itself.
        menu->addAction(m_propertiesAction);
        return;
    }

    // --- selected items ---
    const QStringList selected = selectedPaths();
    const qsizetype count = selected.size();
    bool allFolders = count > 0;
    bool anyFolder = false;
    bool allArchives = count > 0;
    bool canExtractAll = count > 0;
    for (const QString& path : selected) {
        const QFileInfo info(path);
        const bool isFolder = info.isDir();
        allFolders = allFolders && isFolder;
        anyFolder = anyFolder || isFolder;
        const bool archive = !isFolder && Archive::isArchive(path);
        allArchives = allArchives && archive;
        canExtractAll = canExtractAll && archive && !Archive::extractorFor(path).isEmpty();
    }
    const bool singleFolder = count == 1 && allFolders;
    const bool parentWritable = canWriteHere;

    // Open / Open with <default>.
    if (allFolders) {
        QAction* open = menu->addAction(Icons::icon(Icons::Name::Open), QStringLiteral("Open"));
        connect(open, &QAction::triggered, this, &FileBrowser::openSelected);
        QAction* newTab = menu->addAction(Icons::icon(Icons::Name::NewTab),
                                          count == 1 ? QStringLiteral("Open in New Tab")
                                                     : QStringLiteral("Open in New Tabs"));
        connect(newTab, &QAction::triggered, this, [this, selected]() {
            for (const QString& path : selected) {
                emit openInNewTabRequested(path);
            }
        });
    } else if (!anyFolder) {
        if (const DesktopApps::RunKind kind = DesktopApps::runKindOf(selected.constFirst());
            count == 1 && kind != DesktopApps::RunKind::None) {
            QAction* run =
                menu->addAction(Icons::icon(Icons::Name::Run), DesktopApps::runLabel(kind));
            run->setObjectName(QStringLiteral("runAction"));
            const QString path = selected.constFirst();
            connect(run, &QAction::triggered, this, [this, path]() { runFile(path); });
        }
        const DesktopApp preferred =
            DesktopApps::defaultFor(DesktopApps::mimeTypeOf(selected.constFirst()));
        if (preferred.isValid()) {
            QAction* open = menu->addAction(preferred.icon(),
                                            QStringLiteral("Open with %1").arg(preferred.name));
            connect(open, &QAction::triggered, this, &FileBrowser::openSelected);
        } else {
            QAction* open = menu->addAction(Icons::icon(Icons::Name::Open), QStringLiteral("Open"));
            connect(open, &QAction::triggered, this, &FileBrowser::openSelected);
        }
    }

    // Open With: for files, and for folders (editors such as VS Code open
    // folders too). Fylix itself is left out of the folder list.
    if (allFolders || !anyFolder) {
        QList<DesktopApp> apps = DesktopApps::forFiles(selected);
        apps.erase(std::remove_if(apps.begin(),
                                  apps.end(),
                                  [](const DesktopApp& app) {
                                      return app.id.startsWith(QLatin1String("fylix"));
                                  }),
                   apps.end());
        QMenu* openWith =
            menu->addMenu(Icons::icon(Icons::Name::Apps), QStringLiteral("Open With"));
        openWith->setObjectName(QStringLiteral("openWithMenu"));
        ThemeManager::prepareMenu(openWith);
        for (const DesktopApp& app : apps) {
            QAction* action = openWith->addAction(app.icon(), app.name);
            action->setData(app.id);
            connect(action, &QAction::triggered, this, [this, app]() { openSelectedWith(app); });
        }
        if (!apps.isEmpty()) {
            openWith->addSeparator();
        }
        QAction* other = openWith->addAction(QStringLiteral("Other Application…"));
        connect(other, &QAction::triggered, this, &FileBrowser::openSelectedWithOther);
    }
    menu->addSeparator();

    // Clipboard and editing.
    menu->addAction(m_cutAction);
    m_cutAction->setEnabled(parentWritable);
    menu->addAction(m_copyAction);
    menu->addAction(m_copyLocationAction);
    if (singleFolder && clipboardHasFiles) {
        QAction* pasteIntoAction =
            menu->addAction(Icons::icon(Icons::Name::Paste), QStringLiteral("Paste Into Folder"));
        pasteIntoAction->setEnabled(QFileInfo(selected.constFirst()).isWritable());
        const QString folder = selected.constFirst();
        connect(
            pasteIntoAction, &QAction::triggered, this, [this, folder]() { pasteInto(folder); });
    }
    menu->addAction(m_duplicateAction);
    m_duplicateAction->setEnabled(parentWritable);
    const QString otherPane = m_otherPane ? m_otherPane() : QString();
    if (!otherPane.isEmpty() && otherPane != m_currentPath) {
        QAction* copyOther =
            menu->addAction(Icons::icon(Icons::Name::Copy), QStringLiteral("Copy to Other Pane"));
        connect(copyOther, &QAction::triggered, this, &FileBrowser::copyToOtherPane);
        QAction* moveOther =
            menu->addAction(Icons::icon(Icons::Name::MoveTo), QStringLiteral("Move to Other Pane"));
        moveOther->setEnabled(parentWritable);
        connect(moveOther, &QAction::triggered, this, &FileBrowser::moveToOtherPane);
    }
    menu->addAction(m_renameAction);
    m_renameAction->setEnabled(count == 1 && parentWritable);
    menu->addSeparator();

    if (isInTrash()) {
        // Items already in the Trash can only be restored or deleted.
        QAction* restore =
            menu->addAction(Icons::icon(Icons::Name::Undo), QStringLiteral("Restore"));
        connect(restore, &QAction::triggered, this, &FileBrowser::restoreSelected);
        menu->addAction(m_deleteAction);
        m_deleteAction->setEnabled(parentWritable);
        menu->addSeparator();
        menu->addAction(m_propertiesAction);
        return;
    }
    menu->addAction(m_trashAction);
    m_trashAction->setEnabled(parentWritable);
    // As in Dolphin, holding Shift while opening the menu offers deleting
    // without the Trash (Shift+Delete always works).
    if (QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ShiftModifier)) {
        menu->addAction(m_deleteAction);
        m_deleteAction->setEnabled(parentWritable);
    }
    menu->addSeparator();

    QAction* moveToFolder =
        menu->addAction(Icons::icon(Icons::Name::MoveTo), QStringLiteral("Move to New Folder…"));
    moveToFolder->setEnabled(parentWritable);
    connect(moveToFolder, &QAction::triggered, this, &FileBrowser::moveSelectedToNewFolder);

    // Compress.
    const QList<Archive::Format> formats = Archive::availableFormats();
    QMenu* compress = menu->addMenu(Icons::icon(Icons::Name::Compress), QStringLiteral("Compress"));
    compress->setObjectName(QStringLiteral("compressMenu"));
    ThemeManager::prepareMenu(compress);
    const QString base = suggestedArchiveName(selected);
    for (const Archive::Format format : formats) {
        if (format == Archive::Format::TarXz) {
            continue; // offered in "Compress to…"
        }
        QAction* action = compress->addAction(
            QStringLiteral("Here as \"%1%2\"").arg(base, Archive::extension(format)));
        action->setEnabled(parentWritable);
        connect(action, &QAction::triggered, this, [this, format]() { compressSelected(format); });
    }
    compress->addSeparator();
    QAction* compressTo = compress->addAction(QStringLiteral("Compress to…"));
    connect(compressTo, &QAction::triggered, this, &FileBrowser::compressSelectedTo);
    compress->setEnabled(!formats.isEmpty());

    // Extract.
    if (allArchives) {
        QMenu* extract =
            menu->addMenu(Icons::icon(Icons::Name::Extract), QStringLiteral("Extract"));
        extract->setObjectName(QStringLiteral("extractMenu"));
        ThemeManager::prepareMenu(extract);
        if (canExtractAll) {
            QAction* here = extract->addAction(QStringLiteral("Extract Here"));
            here->setEnabled(parentWritable);
            connect(here, &QAction::triggered, this, [this]() { extractSelected(false); });
            QAction* ownFolder =
                extract->addAction(count == 1 ? QStringLiteral("Extract to \"%1/\"")
                                                    .arg(Archive::baseName(selected.constFirst()))
                                              : QStringLiteral("Extract Each to Its Own Folder"));
            ownFolder->setEnabled(parentWritable);
            connect(ownFolder, &QAction::triggered, this, [this]() { extractSelected(true); });
            extract->addSeparator();
            QAction* to = extract->addAction(QStringLiteral("Extract to…"));
            connect(to, &QAction::triggered, this, &FileBrowser::extractSelectedTo);
        } else {
            QAction* missing = extract->addAction(Archive::missingToolHint(selected.constFirst()));
            missing->setEnabled(false);
        }
    }
    menu->addSeparator();

    if (singleFolder) {
        menu->addAction(m_terminalAction);
    }
    menu->addAction(m_propertiesAction);
}

// --- clipboard and transfers -------------------------------------------------

void FileBrowser::cutSelected() {
    const QStringList paths = selectedPaths();
    if (!paths.isEmpty()) {
        FileClipboard::put(paths, true);
    }
}

void FileBrowser::copySelected() {
    const QStringList paths = selectedPaths();
    if (!paths.isEmpty()) {
        FileClipboard::put(paths, false);
    }
}

void FileBrowser::copyLocation() {
    const QStringList paths = selectedPaths();
    QGuiApplication::clipboard()->setText(paths.isEmpty() ? m_currentPath
                                                          : paths.join(QLatin1Char('\n')));
}

void FileBrowser::paste() {
    pasteInto(m_currentPath);
}

void FileBrowser::pasteInto(const QString& directory) {
    const FileClipboard::Contents contents = FileClipboard::current();
    if (contents.paths.isEmpty()) {
        return;
    }
    if (transfer(
            contents.paths, directory, contents.cut ? FileOps::Mode::Move : FileOps::Mode::Copy) &&
        contents.cut) {
        // Cut files can only be pasted once.
        FileClipboard::clear();
    }
}

void FileBrowser::duplicateSelected() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    QList<FileOps::Item> items;
    for (const QString& path : paths) {
        const QFileInfo info(path);
        FileOps::Item item;
        item.source = info.absoluteFilePath();
        item.target = info.absolutePath() + QLatin1Char('/') +
                      FileOps::duplicateName(info.absolutePath(), info.fileName());
        item.conflict = FileOps::Conflict::KeepBoth;
        items.append(item);
    }
    auto* job = new TransferJob(items, FileOps::Mode::Copy);
    job->setTitle(QStringLiteral("Duplicating %1").arg(itemsText(items.size())));
    watchJob(job, m_currentPath, QStringLiteral("Duplicate"));
    JobManager::instance().start(job);
}

bool FileBrowser::transfer(const QStringList& sources,
                           const QString& directory,
                           FileOps::Mode mode) {
    QStringList existing;
    for (const QString& source : sources) {
        if (QFileInfo::exists(source) || QFileInfo(source).isSymLink()) {
            existing.append(source);
        }
    }
    if (existing.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Nothing to Paste"), QStringLiteral("The files no longer exist."));
        return false;
    }

    QList<FileOps::Item> items = FileOps::planTransfer(existing, directory);
    if (mode == FileOps::Mode::Move) {
        // Moving an item into the folder it is already in does nothing.
        items.erase(std::remove_if(items.begin(),
                                   items.end(),
                                   [](const FileOps::Item& item) {
                                       return QFileInfo(item.source).absolutePath() ==
                                              QFileInfo(item.target).absolutePath();
                                   }),
                    items.end());
        if (items.isEmpty()) {
            return false;
        }
    }

    const QString problem = FileOps::validate(items, mode);
    if (!problem.isEmpty()) {
        QMessageBox::warning(this,
                             mode == FileOps::Mode::Copy ? QStringLiteral("Cannot Copy")
                                                         : QStringLiteral("Cannot Move"),
                             problem);
        return false;
    }

    if (!ConflictDialog::resolveAll(items, window())) {
        return false;
    }

    auto* job = new TransferJob(items, mode);
    job->setTitle(
        QStringLiteral("%1 %2 to \"%3\"")
            .arg(mode == FileOps::Mode::Copy ? QStringLiteral("Copying") : QStringLiteral("Moving"),
                 itemsText(items.size()),
                 folderLabel(directory)));
    watchJob(job, directory, mode == FileOps::Mode::Copy ? QStringLiteral("Copy") : QString());
    if (mode == FileOps::Mode::Move) {
        connect(job, &Job::finished, job, [items]() {
            QList<QPair<QString, QString>> moves;
            for (const FileOps::Item& item : items) {
                if (item.conflict != FileOps::Conflict::Skip &&
                    item.conflict != FileOps::Conflict::Ask &&
                    item.conflict != FileOps::Conflict::Replace && QFileInfo::exists(item.target) &&
                    !QFileInfo::exists(item.source)) {
                    moves.append({item.source, item.target});
                }
            }
            UndoManager::instance().recordMove(QStringLiteral("Move"), moves);
        });
    }
    JobManager::instance().start(job);
    return true;
}

void FileBrowser::linkInto(const QStringList& sources, const QString& directory) {
    QStringList created;
    QStringList failed;
    for (const QString& source : sources) {
        const QString name = FileOps::uniqueName(directory, QFileInfo(source).fileName());
        const QString target = QDir(directory).filePath(name);
        if (::symlink(QFile::encodeName(source).constData(),
                      QFile::encodeName(target).constData()) == 0) {
            created.append(target);
        } else {
            failed.append(QFileInfo(source).fileName());
        }
    }
    if (!failed.isEmpty()) {
        QMessageBox::warning(this,
                             QStringLiteral("Unable to Create Links"),
                             QStringLiteral("These links could not be created:\n\n%1")
                                 .arg(failed.join(QLatin1Char('\n'))));
    }
    UndoManager::instance().recordCreate(QStringLiteral("Create Link"), created);
    if (QDir::cleanPath(directory) == m_currentPath) {
        selectPaths(created);
    }
}

void FileBrowser::watchJob(Job* job, const QString& directory, const QString& undoText) {
    if (!undoText.isEmpty()) {
        // Recorded even if this tab is closed before the job ends.
        connect(job, &Job::finished, job, [job, undoText]() {
            UndoManager::instance().recordCreate(undoText, job->results());
        });
    }
    QPointer<FileBrowser> self(this);
    const QString target = QDir::cleanPath(directory);
    connect(job, &Job::finished, this, [self, job, target]() {
        if (self != nullptr && job->succeeded() && self->m_currentPath == target) {
            self->selectPaths(job->results());
        }
    });
}

void FileBrowser::moveSelectedToNewFolder() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    const QString name =
        promptForNewName(QStringLiteral("Move to New Folder"),
                         QStringLiteral("Folder name:"),
                         FileOps::uniqueName(m_currentPath, QStringLiteral("New Folder")));
    if (name.isEmpty()) {
        return;
    }
    if (QFileInfo::exists(QDir(m_currentPath).filePath(name))) {
        QMessageBox::warning(this,
                             QStringLiteral("Unable to Create Folder"),
                             QStringLiteral("An item named \"%1\" already exists.").arg(name));
        return;
    }
    if (!QDir(m_currentPath).mkdir(name)) {
        QMessageBox::warning(this,
                             QStringLiteral("Unable to Create Folder"),
                             QStringLiteral("The folder could not be created. Check permissions."));
        return;
    }
    const QString folder = QDir(m_currentPath).filePath(name);
    transfer(paths, folder, FileOps::Mode::Move);
    selectPaths({folder});
}

// --- archives ----------------------------------------------------------------

QString FileBrowser::suggestedArchiveName(const QStringList& paths) const {
    if (paths.size() == 1) {
        const QFileInfo info(paths.constFirst());
        return info.isDir() ? info.fileName() : FileOps::splitName(info.fileName()).first;
    }
    return QStringLiteral("Archive");
}

void FileBrowser::compressSelected(Archive::Format format) {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    startCompression(
        paths,
        QDir(m_currentPath).filePath(suggestedArchiveName(paths) + Archive::extension(format)),
        format,
        QString());
}

void FileBrowser::compressSelectedTo() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    CompressDialog dialog(suggestedArchiveName(paths), m_currentPath, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    startCompression(paths, dialog.archivePath(), dialog.format(), dialog.password());
}

void FileBrowser::startCompression(const QStringList& paths,
                                   const QString& archive,
                                   Archive::Format format,
                                   const QString& password) {
    ArchiveJob* job = ArchiveJob::compress(paths, archive, format, password);
    watchJob(job, QFileInfo(archive).absolutePath(), QStringLiteral("Compress"));
    JobManager::instance().start(job);
}

void FileBrowser::extractSelected(bool ownFolder) {
    QStringList archives;
    for (const QString& path : selectedPaths()) {
        if (Archive::isArchive(path)) {
            archives.append(path);
        }
    }
    startExtraction(archives, m_currentPath, ownFolder);
}

void FileBrowser::extractSelectedTo() {
    QStringList archives;
    for (const QString& path : selectedPaths()) {
        if (Archive::isArchive(path)) {
            archives.append(path);
        }
    }
    if (archives.isEmpty()) {
        return;
    }
    const QString destination =
        QFileDialog::getExistingDirectory(this, QStringLiteral("Extract To"), m_currentPath);
    if (!destination.isEmpty()) {
        startExtraction(archives, destination, false);
    }
}

void FileBrowser::startExtraction(const QStringList& archives,
                                  const QString& destination,
                                  bool ownFolder) {
    QPointer<QWidget> dialogParent(window());
    for (const QString& archive : archives) {
        ArchiveJob* job =
            ArchiveJob::extract(archive,
                                destination,
                                ownFolder ? ArchiveJob::Layout::Folder : ArchiveJob::Layout::Smart);
        job->setPasswordProvider([dialogParent](const QString& name, bool wrong) {
            return FileDialogs::askPassword(dialogParent, name, wrong);
        });
        watchJob(job, destination, QStringLiteral("Extract"));
        JobManager::instance().start(job);
    }
}

// --- drag and drop -----------------------------------------------------------

QString FileBrowser::dropTargetAt(QAbstractItemView* view, const QPoint& position) const {
    const QModelIndex index = view->indexAt(position);
    if (index.isValid()) {
        const QFileInfo info(m_model->filePath(index.siblingAtColumn(0)));
        if (info.isDir()) {
            return info.absoluteFilePath();
        }
    }
    return m_currentPath;
}

bool FileBrowser::handleDragEvent(QAbstractItemView* view, QEvent* event) {
    switch (event->type()) {
    case QEvent::DragEnter: {
        auto* drag = static_cast<QDragEnterEvent*>(event);
        if (isArkDrag(drag->mimeData())) {
            drag->setDropAction(Qt::CopyAction);
            drag->accept();
        } else if (localPaths(drag->mimeData()).isEmpty()) {
            drag->ignore();
        } else {
            drag->acceptProposedAction();
        }
        return true;
    }
    case QEvent::DragMove: {
        auto* drag = static_cast<QDragMoveEvent*>(event);
        const QString target = dropTargetAt(view, drag->position().toPoint());
        if (isArkDrag(drag->mimeData())) {
            drag->setDropAction(Qt::CopyAction);
            drag->setAccepted(QFileInfo(target).isWritable());
            return true;
        }
        const QStringList sources = localPaths(drag->mimeData());
        // Never onto one of the dragged folders, nor into a read-only folder.
        if (sources.isEmpty() || sources.contains(target) || !QFileInfo(target).isWritable()) {
            drag->ignore();
        } else {
            drag->acceptProposedAction();
        }
        return true;
    }
    case QEvent::Drop: {
        auto* drop = static_cast<QDropEvent*>(event);
        const QString target = dropTargetAt(view, drop->position().toPoint());
        if (isArkDrag(drop->mimeData())) {
            if (!QFileInfo(target).isWritable()) {
                drop->ignore();
                return true;
            }
            drop->setDropAction(Qt::CopyAction);
            drop->accept();
            extractArkDrag(drop->mimeData(), target, this);
            return true;
        }
        const QStringList sources = localPaths(drop->mimeData());
        if (sources.isEmpty() || sources.contains(target)) {
            drop->ignore();
            return true;
        }
        const Qt::KeyboardModifiers modifiers = drop->modifiers();
        bool sameFolder = true;
        for (const QString& source : sources) {
            sameFolder = sameFolder && QFileInfo(source).absolutePath() == QDir::cleanPath(target);
        }
        if (sameFolder && !modifiers.testFlag(Qt::ControlModifier)) {
            // Dropped back where it came from (a short accidental drag).
            drop->ignore();
            return true;
        }
        Qt::DropAction action = Qt::IgnoreAction;
        if (modifiers.testFlag(Qt::ControlModifier) && modifiers.testFlag(Qt::ShiftModifier)) {
            action = Qt::LinkAction;
        } else if (modifiers.testFlag(Qt::ControlModifier)) {
            action = Qt::CopyAction;
        } else if (modifiers.testFlag(Qt::ShiftModifier)) {
            action = Qt::MoveAction;
        }
        // Report "copy" to the source so it never deletes anything itself.
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        // Act after the drag has fully ended (the menu needs its own loop).
        QPointer<FileBrowser> self(this);
        QTimer::singleShot(0, this, [self, sources, target, action]() {
            if (self != nullptr) {
                self->dropUrls(sources, target, action);
            }
        });
        return true;
    }
    default:
        return false;
    }
}

void FileBrowser::dropUrls(const QStringList& sources,
                           const QString& directory,
                           Qt::DropAction action) {
    if (action == Qt::IgnoreAction) {
        // No modifier: ask, like Dolphin.
        QMenu menu(this);
        ThemeManager::prepareMenu(&menu);
        menu.setObjectName(QStringLiteral("dropMenu"));
        bool sameFolder = true;
        for (const QString& source : sources) {
            sameFolder =
                sameFolder && QFileInfo(source).absolutePath() == QDir::cleanPath(directory);
        }
        QAction* move =
            menu.addAction(Icons::icon(Icons::Name::MoveTo), QStringLiteral("Move Here"));
        move->setEnabled(!sameFolder);
        QAction* copy = menu.addAction(Icons::icon(Icons::Name::Copy), QStringLiteral("Copy Here"));
        QAction* link = menu.addAction(Icons::icon(Icons::Name::Link), QStringLiteral("Link Here"));
        menu.addSeparator();
        menu.addAction(Icons::icon(Icons::Name::Close), QStringLiteral("Cancel"));
        QAction* chosen = menu.exec(QCursor::pos());
        if (chosen == move) {
            action = Qt::MoveAction;
        } else if (chosen == copy) {
            action = Qt::CopyAction;
        } else if (chosen == link) {
            action = Qt::LinkAction;
        } else {
            return;
        }
    }

    switch (action) {
    case Qt::MoveAction:
        transfer(sources, directory, FileOps::Mode::Move);
        break;
    case Qt::CopyAction:
        transfer(sources, directory, FileOps::Mode::Copy);
        break;
    case Qt::LinkAction:
        linkInto(sources, directory);
        break;
    default:
        break;
    }
}

// --- delete and properties ---------------------------------------------------

void FileBrowser::moveSelectedToTrash() {
    if (isInTrash() && !isShowingList()) {
        deleteSelectedPermanently(); // already in the Trash
        return;
    }
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }

    QStringList failed;
    QStringList trashed;
    for (const QString& path : paths) {
        QString location;
        if (QFile::moveToTrash(path, &location)) {
            trashed.append(location);
        } else {
            failed.append(QFileInfo(path).fileName());
        }
    }
    UndoManager::instance().recordTrash(QStringLiteral("Move to Trash"), trashed);
    if (isShowingList()) {
        m_listModel->removeMissing();
    }

    if (!failed.isEmpty()) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this,
            QStringLiteral("Unable to Move to Trash"),
            QStringLiteral(
                "These items could not be moved to Trash (this drive may have no Trash):\n\n%1\n\n"
                "Delete them permanently instead? This cannot be undone.")
                .arg(failed.join(QLatin1Char('\n'))),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (answer == QMessageBox::Yes) {
            QStringList remaining;
            for (const QString& path : paths) {
                if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) {
                    remaining.append(path);
                }
            }
            auto* job = new DeleteJob(remaining);
            job->setTitle(QStringLiteral("Deleting %1").arg(itemsText(remaining.size())));
            JobManager::instance().start(job);
        }
    }
}

void FileBrowser::deleteSelectedPermanently() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    const QString question = paths.size() == 1
                                 ? QStringLiteral("Permanently delete \"%1\"?")
                                       .arg(QFileInfo(paths.constFirst()).fileName())
                                 : QStringLiteral("Permanently delete %1 items?").arg(paths.size());
    QMessageBox box(QMessageBox::Warning,
                    QStringLiteral("Delete Permanently"),
                    question,
                    QMessageBox::Cancel,
                    this);
    box.setInformativeText(
        QStringLiteral("This cannot be undone. The items will not go to the Trash."));
    QPushButton* deleteButton =
        box.addButton(QStringLiteral("Delete"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != deleteButton) {
        return;
    }
    auto* job = new DeleteJob(paths);
    job->setTitle(QStringLiteral("Deleting %1").arg(itemsText(paths.size())));
    JobManager::instance().start(job);
}

void FileBrowser::showProperties() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        showFolderProperties();
        return;
    }
    auto* dialog = new PropertiesDialog(paths, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

void FileBrowser::showFolderProperties() {
    auto* dialog = new PropertiesDialog({m_currentPath}, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

// --- selection ---------------------------------------------------------------

void FileBrowser::selectPaths(const QStringList& paths) {
    m_pendingSelection.clear();
    for (const QString& path : paths) {
        m_pendingSelection.append(QDir::cleanPath(path));
    }
    m_pendingSince.start();
    if (QAbstractItemView* view = activeView()) {
        view->clearSelection();
    }
    applyPendingSelection();
}

void FileBrowser::applyPendingSelection() {
    QAbstractItemView* view = activeView();
    // model->index() may insert rows synchronously, which calls back into
    // this function: ignore nested calls.
    if (view == nullptr || m_pendingSelection.isEmpty() || m_applyingSelection) {
        return;
    }
    // The model can briefly drop and re-add a file that was just renamed into
    // place, so the wish stays active for a moment, unless the user has
    // selected something else in the meantime.
    if (m_pendingSince.hasExpired(3000)) {
        m_pendingSelection.clear();
        return;
    }
    const QStringList current = selectedPaths();
    for (const QString& path : current) {
        if (!m_pendingSelection.contains(path)) {
            m_pendingSelection.clear();
            return;
        }
    }

    m_applyingSelection = true;
    const QStringList pending = m_pendingSelection;
    const QModelIndex root = m_model->index(m_currentPath);
    for (const QString& path : pending) {
        if (QFileInfo(path).absolutePath() != m_currentPath || current.contains(path)) {
            continue;
        }
        const QModelIndex index = m_model->index(path);
        if (!index.isValid() || index.parent() != root) {
            continue;
        }
        view->selectionModel()->select(index,
                                       QItemSelectionModel::Select | QItemSelectionModel::Rows);
        if (!view->currentIndex().isValid() ||
            !view->selectionModel()->isSelected(view->currentIndex())) {
            view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
            view->scrollTo(index);
        }
    }
    m_applyingSelection = false;
}

// --- creating and renaming ----------------------------------------------------

QString FileBrowser::promptForNewName(const QString& title,
                                      const QString& label,
                                      const QString& initialText) {
    bool accepted = false;
    const QString name =
        QInputDialog::getText(this, title, label, QLineEdit::Normal, initialText, &accepted)
            .trimmed();

    if (!accepted || name.isEmpty()) {
        return {};
    }

    if (!PathUtils::isValidEntryName(name)) {
        QMessageBox::warning(this,
                             QStringLiteral("Invalid Name"),
                             QStringLiteral("Enter a single file or folder name, not a path."));
        return {};
    }

    return name;
}

QString FileBrowser::createUniqueItem(const QString& title,
                                      const QString& label,
                                      const QString& suggestedName,
                                      const std::function<bool(const QString& path)>& create) {
    const QString name = promptForNewName(title, label, suggestedName);
    if (name.isEmpty()) {
        return {};
    }

    const QString path = QDir(m_currentPath).filePath(name);
    if (QFileInfo::exists(path) || QFileInfo(path).isSymLink()) {
        QMessageBox::warning(this,
                             QStringLiteral("Unable to Create"),
                             QStringLiteral("An item named \"%1\" already exists.").arg(name));
        return {};
    }

    if (!create(path)) {
        QMessageBox::warning(
            this,
            QStringLiteral("Unable to Create"),
            QStringLiteral("\"%1\" could not be created. Check its name and permissions.")
                .arg(name));
        return {};
    }

    UndoManager::instance().recordCreate(title, {path});
    refresh();
    selectPaths({path});
    return path;
}

void FileBrowser::createFolder() {
    createUniqueItem(QStringLiteral("Create Folder"),
                     QStringLiteral("Folder name:"),
                     QString(),
                     [](const QString& path) { return QDir().mkdir(path); });
}

namespace {
bool createEmptyFileAt(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
}
} // namespace

void FileBrowser::createEmptyFile() {
    createUniqueItem(QStringLiteral("Create Empty File"),
                     QStringLiteral("File name:"),
                     QString(),
                     createEmptyFileAt);
}

void FileBrowser::renameSelected() {
    const QStringList paths = selectedPaths();
    if (paths.size() != 1) {
        return;
    }

    const QFileInfo sourceInfo(paths.constFirst());
    const QString newName = promptForNewName(
        QStringLiteral("Rename"), QStringLiteral("New name:"), sourceInfo.fileName());

    if (newName.isEmpty() || newName == sourceInfo.fileName()) {
        return;
    }

    QDir parentDirectory(sourceInfo.absolutePath());

    // QDir::rename overwrites existing files on some platforms; refuse explicitly.
    // A case-only rename on a case-insensitive filesystem is still allowed.
    if (parentDirectory.exists(newName) &&
        newName.compare(sourceInfo.fileName(), Qt::CaseInsensitive) != 0) {
        QMessageBox::warning(this,
                             QStringLiteral("Rename Failed"),
                             QStringLiteral("An item named \"%1\" already exists.").arg(newName));
        return;
    }

    if (!parentDirectory.rename(sourceInfo.fileName(), newName)) {
        QMessageBox::warning(
            this,
            QStringLiteral("Rename Failed"),
            QStringLiteral(
                "Fylix could not rename this item. Check permissions and available space."));
        return;
    }

    const QString newPath = parentDirectory.filePath(newName);
    UndoManager::instance().recordMove(QStringLiteral("Rename"),
                                       {{sourceInfo.absoluteFilePath(), newPath}});
    if (isShowingList()) {
        m_listModel->removeMissing();
        return;
    }
    refresh();
    selectPaths({newPath});
}

// --- queries -----------------------------------------------------------------

QAbstractItemView* FileBrowser::activeView() const {
    return qobject_cast<QAbstractItemView*>(m_viewStack->currentWidget());
}

QStringList FileBrowser::selectedPaths() const {
    QAbstractItemView* view = activeView();
    if (view == nullptr || view->selectionModel() == nullptr) {
        return {};
    }
    if (view == m_listView) {
        QStringList paths;
        const QModelIndexList rows = view->selectionModel()->selectedRows();
        for (const QModelIndex& row : rows) {
            paths.append(m_listModel->pathAt(row.row()));
        }
        return paths;
    }

    // Walks the selection ranges instead of selectedIndexes() (which would
    // materialise one index per cell) and joins names onto the folder path
    // instead of asking the model for every full path: right-clicking 20,000
    // selected files stays fast. Only column 0 counts, so a details-view row
    // is listed once; list views only ever select column 0.
    const QModelIndex root = view->rootIndex();
    const QString prefix =
        m_currentPath.endsWith(QLatin1Char('/')) ? m_currentPath : m_currentPath + QLatin1Char('/');
    QStringList paths;
    QSet<int> seenRows;
    const QItemSelection selection = view->selectionModel()->selection();
    for (const QItemSelectionRange& range : selection) {
        if (range.parent() != root || range.left() != 0) {
            continue;
        }
        for (int row = range.top(); row <= range.bottom(); ++row) {
            if (seenRows.contains(row)) {
                continue;
            }
            seenRows.insert(row);
            const QString name = m_model->fileName(m_model->index(row, 0, root));
            if (!name.isEmpty()) {
                paths.append(prefix + name);
            }
        }
    }

    return paths;
}

qsizetype FileBrowser::selectedItemCount() const {
    // Counts selected rows from the selection ranges instead of materialising
    // every index: selecting 20,000 files stays instant. Ranges produced by
    // the views do not overlap, and list views only select column 0.
    QAbstractItemView* view = activeView();
    if (view == nullptr || view->selectionModel() == nullptr) {
        return 0;
    }

    qsizetype count = 0;
    const QItemSelection selection = view->selectionModel()->selection();
    for (const QItemSelectionRange& range : selection) {
        if (range.parent() == view->rootIndex() && range.left() == 0) {
            count += range.height();
        }
    }
    return count;
}

QString FileBrowser::selectedPath() const {
    const QStringList paths = selectedPaths();
    return paths.size() == 1 ? paths.constFirst() : QString();
}

QString FileBrowser::freeSpaceText() const {
    if (m_currentPath.isEmpty()) {
        return {};
    }
    const QStorageInfo storage(m_currentPath);
    if (!storage.isValid() || !storage.isReady() || storage.bytesTotal() <= 0) {
        return {};
    }
    const QLocale locale;
    return QStringLiteral("%1 free of %2")
        .arg(locale.formattedDataSize(storage.bytesAvailable(), 1),
             locale.formattedDataSize(storage.bytesTotal(), 1));
}

bool FileBrowser::eventFilter(QObject* watched, QEvent* event) {
    if ((watched == m_searchField || watched == m_filterField) &&
        event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        if (watched == m_searchField) {
            closeList();
        } else {
            m_filterField->clear();
            m_filterBar->hide();
        }
        if (QAbstractItemView* view = activeView()) {
            view->setFocus();
        }
        return true;
    }
    QAbstractItemView* view = activeView();
    if (view == nullptr || watched != view->viewport()) {
        return QWidget::eventFilter(watched, event);
    }

    if (handleDragEvent(view, event)) {
        return true;
    }

    // Middle-click on a folder opens it in a new tab.
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::MiddleButton) {
            const QModelIndex index = view->indexAt(mouseEvent->position().toPoint());
            if (index.isValid()) {
                const QFileInfo info(m_model->filePath(index.siblingAtColumn(0)));
                if (info.isDir()) {
                    emit openInNewTabRequested(info.absoluteFilePath());
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}
