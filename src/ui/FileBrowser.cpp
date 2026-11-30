#include "FileBrowser.h"

#include "filesystem/DirectoryModel.h"
#include "filesystem/PathUtils.h"
#include "themes/ThemeManager.h"
#include "ui/Icons.h"
#include "ui/ItemDelegates.h"

#include <QAbstractItemView>
#include <QAction>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSet>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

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
    layout->addWidget(m_viewStack);

    // Keyboard actions scoped to this browser so they never fire while the user
    // is typing in the location bar or another widget.
    m_renameAction = new QAction(Icons::icon(Icons::Name::Rename), QStringLiteral("Rename"), this);
    m_renameAction->setShortcut(QKeySequence(Qt::Key_F2));
    m_renameAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(m_renameAction, &QAction::triggered, this, &FileBrowser::renameSelected);
    addAction(m_renameAction);

    m_trashAction =
        new QAction(Icons::icon(Icons::Name::Trash), QStringLiteral("Move to Trash"), this);
    m_trashAction->setShortcut(QKeySequence::Delete);
    m_trashAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(m_trashAction, &QAction::triggered, this, &FileBrowser::moveSelectedToTrash);
    addAction(m_trashAction);

    const QList<QAbstractItemView*> views = {m_iconView, m_detailsView, m_compactView};

    for (QAbstractItemView* view : views) {
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
        // Renaming goes through the validated dialog; inline editing and dropping
        // onto the view (which would silently move files) are disabled. Dragging
        // out stays enabled so folders can be dropped onto the sidebar.
        view->setEditTriggers(QAbstractItemView::NoEditTriggers);
        view->setDragEnabled(true);
        view->setDragDropMode(QAbstractItemView::DragOnly);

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
            emit contentsChanged();
        }
    });

    const auto notifyIfRoot = [this](const QModelIndex& parentIndex) {
        if (parentIndex == m_model->index(m_currentPath)) {
            emit contentsChanged();
        }
    };
    connect(m_model, &QAbstractItemModel::rowsInserted, this, notifyIfRoot);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, notifyIfRoot);
    connect(m_model, &QAbstractItemModel::modelReset, this, &FileBrowser::contentsChanged);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &FileBrowser::contentsChanged);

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
    if (resolvedPath == m_currentPath) {
        return true;
    }

    m_currentPath = resolvedPath;
    m_model->setRootPath(m_currentPath);
    applyRootIndex();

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

void FileBrowser::handleActivation(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }

    const QFileInfo info(m_model->filePath(index.siblingAtColumn(0)));

    if (info.isDir()) {
        emit directoryActivated(info.absoluteFilePath());
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()))) {
        QMessageBox::warning(
            this,
            QStringLiteral("Unable to Open File"),
            QStringLiteral("The default desktop application could not open this file."));
    }
}

void FileBrowser::showContextMenu(QAbstractItemView* view, const QPoint& position) {
    const QModelIndex clickedIndex = view->indexAt(position);
    if (clickedIndex.isValid() && !view->selectionModel()->isSelected(clickedIndex)) {
        view->selectionModel()->select(
            clickedIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        view->setCurrentIndex(clickedIndex);
    }

    QMenu menu(this);
    ThemeManager::prepareMenu(&menu);

    if (clickedIndex.isValid()) {
        const QStringList selected = selectedPaths();
        const qsizetype selectedCount = selected.size();
        const bool singleFolder = selectedCount == 1 && QFileInfo(selected.constFirst()).isDir();

        QAction* openAction =
            menu.addAction(Icons::icon(Icons::Name::Open), QStringLiteral("Open"));
        QAction* newTabAction = nullptr;
        if (singleFolder) {
            newTabAction =
                menu.addAction(Icons::icon(Icons::Name::NewTab), QStringLiteral("Open in New Tab"));
        }
        menu.addSeparator();
        menu.addAction(m_renameAction);
        m_renameAction->setEnabled(selectedCount == 1);
        menu.addAction(m_trashAction);
        m_trashAction->setEnabled(selectedCount > 0);

        menu.addSeparator();

        QAction* copyPathAction = menu.addAction(Icons::icon(Icons::Name::Copy),
                                                 selectedCount > 1 ? QStringLiteral("Copy Paths")
                                                                   : QStringLiteral("Copy Path"));
        QAction* propertiesAction =
            menu.addAction(Icons::icon(Icons::Name::Info), QStringLiteral("Properties"));
        propertiesAction->setEnabled(selectedCount == 1);

        QAction* chosenAction = menu.exec(view->viewport()->mapToGlobal(position));

        m_renameAction->setEnabled(true);
        m_trashAction->setEnabled(true);

        if (chosenAction == openAction) {
            handleActivation(clickedIndex);
        } else if (newTabAction != nullptr && chosenAction == newTabAction) {
            emit openInNewTabRequested(selected.constFirst());
        } else if (chosenAction == copyPathAction) {
            copySelectedPaths();
        } else if (chosenAction == propertiesAction) {
            showProperties();
        }
        return;
    }

    QAction* newFolderAction =
        menu.addAction(Icons::icon(Icons::Name::NewFolder), QStringLiteral("New Folder"));
    QAction* newFileAction =
        menu.addAction(Icons::icon(Icons::Name::NewFile), QStringLiteral("New Empty File"));
    QAction* refreshAction =
        menu.addAction(Icons::icon(Icons::Name::Refresh), QStringLiteral("Refresh"));

    QAction* chosenAction = menu.exec(view->viewport()->mapToGlobal(position));

    if (chosenAction == newFolderAction) {
        createFolder();
    } else if (chosenAction == newFileAction) {
        createEmptyFile();
    } else if (chosenAction == refreshAction) {
        refresh();
    }
}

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

void FileBrowser::createFolder() {
    const QString name =
        promptForNewName(QStringLiteral("Create Folder"), QStringLiteral("Folder name:"));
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
        QMessageBox::warning(
            this,
            QStringLiteral("Unable to Create Folder"),
            QStringLiteral("The folder could not be created. Check its name and permissions."));
        return;
    }

    refresh();
}

void FileBrowser::createEmptyFile() {
    const QString name =
        promptForNewName(QStringLiteral("Create Empty File"), QStringLiteral("File name:"));
    if (name.isEmpty()) {
        return;
    }

    QFile file(QDir(m_currentPath).filePath(name));
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        QMessageBox::warning(this, QStringLiteral("Unable to Create File"), file.errorString());
        return;
    }

    file.close();
    refresh();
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

    refresh();
}

void FileBrowser::moveSelectedToTrash() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }

    const QString question =
        paths.size() == 1
            ? QStringLiteral("Move \"%1\" to Trash?").arg(QFileInfo(paths.constFirst()).fileName())
            : QStringLiteral("Move %1 items to Trash?").arg(paths.size());

    const QMessageBox::StandardButton answer =
        QMessageBox::question(this,
                              QStringLiteral("Move to Trash"),
                              question,
                              QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Cancel);

    if (answer != QMessageBox::Yes) {
        return;
    }

    QStringList failed;
    for (const QString& path : paths) {
        if (!QFile::moveToTrash(path)) {
            failed.append(QFileInfo(path).fileName());
        }
    }

    if (!failed.isEmpty()) {
        QMessageBox::warning(
            this,
            QStringLiteral("Unable to Move to Trash"),
            QStringLiteral("These items could not be moved to Trash. Check permissions or the "
                           "availability of a Trash location:\n\n%1")
                .arg(failed.join(QLatin1Char('\n'))));
    }

    refresh();
}

void FileBrowser::showProperties() {
    const QString path = selectedPath();
    if (path.isEmpty()) {
        return;
    }

    const QFileInfo info(path);
    const QLocale locale;

    QString type;
    if (info.isSymLink()) {
        type = QStringLiteral("Link to %1").arg(info.symLinkTarget());
    } else if (info.isDir()) {
        type = QStringLiteral("Folder");
    } else {
        type = info.suffix().isEmpty() ? QStringLiteral("File") : info.suffix().toUpper();
    }

    const QString sizeText = info.isDir() ? QStringLiteral("Directory")
                                          : QStringLiteral("%1 (%2 bytes)")
                                                .arg(locale.formattedDataSize(info.size()),
                                                     locale.toString(info.size()));

    const QString details =
        QStringLiteral("Name: %1\n"
                       "Path: %2\n"
                       "Type: %3\n"
                       "Size: %4\n"
                       "Modified: %5\n"
                       "Readable: %6\n"
                       "Writable: %7\n"
                       "Executable: %8")
            .arg(info.fileName(),
                 info.absoluteFilePath(),
                 type,
                 sizeText,
                 locale.toString(info.lastModified(), QLocale::LongFormat),
                 info.isReadable() ? QStringLiteral("Yes") : QStringLiteral("No"),
                 info.isWritable() ? QStringLiteral("Yes") : QStringLiteral("No"),
                 info.isExecutable() ? QStringLiteral("Yes") : QStringLiteral("No"));

    QMessageBox::information(this, QStringLiteral("Properties"), details);
}

void FileBrowser::copySelectedPaths() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }

    QGuiApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
}

QAbstractItemView* FileBrowser::activeView() const {
    return qobject_cast<QAbstractItemView*>(m_viewStack->currentWidget());
}

QStringList FileBrowser::selectedPaths() const {
    QAbstractItemView* view = activeView();
    if (view == nullptr || view->selectionModel() == nullptr) {
        return {};
    }

    QStringList paths;
    QSet<QString> seen;

    // selectedIndexes() is used instead of selectedRows(): list views only ever
    // select column 0, so selectedRows() would report nothing for them.
    const QModelIndexList indexes = view->selectionModel()->selectedIndexes();
    for (const QModelIndex& index : indexes) {
        if (index.parent() != view->rootIndex()) {
            continue;
        }

        const QString path = m_model->filePath(index.siblingAtColumn(0));
        if (!path.isEmpty() && !seen.contains(path)) {
            seen.insert(path);
            paths.append(path);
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
    // Middle-click on a folder opens it in a new tab.
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto* mouseEvent = static_cast<QMouseEvent*>(event);
        QAbstractItemView* view = activeView();
        if (mouseEvent->button() == Qt::MiddleButton && view != nullptr &&
            watched == view->viewport()) {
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
