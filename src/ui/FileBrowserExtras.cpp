// FileBrowser features beyond plain folder browsing: search results and
// recent items (shown as a flat list), the filter bar, the Trash bar, zoom
// and sorting, split-pane transfers and the "Create New" menu.

#include "FileBrowser.h"
#include "filesystem/DirectoryModel.h"
#include "filesystem/FileOperations.h"
#include "filesystem/RecentItems.h"
#include "filesystem/Search.h"
#include "filesystem/Trash.h"
#include "filesystem/UndoManager.h"
#include "themes/ThemeManager.h"
#include "ui/FileDialogs.h"
#include "ui/Icons.h"
#include "ui/ItemDelegates.h"
#include "ui/PathListModel.h"

#include <QAction>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <unistd.h>

namespace {

// Icon size, grid item size and row height for each zoom level.
struct ZoomStep {
    int icon;
    int rowIcon;
    int rowHeight;
};
constexpr ZoomStep zoomSteps[] = {
    {32, 16, 26}, {48, 20, 32}, {64, 24, 36}, {96, 28, 42}, {128, 32, 48}};

QToolButton* smallButton(Icons::Name icon, const QString& tip, QWidget* parent) {
    auto* button = new QToolButton(parent);
    button->setIcon(Icons::icon(icon));
    button->setIconSize(QSize(16, 16));
    button->setAutoRaise(true);
    button->setToolTip(tip);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

QWidget* barWidget(const QString& name, QWidget* parent) {
    auto* bar = new QWidget(parent);
    bar->setObjectName(name);
    bar->setAttribute(Qt::WA_StyledBackground);
    return bar;
}

// Turns "rep" into "*[rR][eE][pP]*": QFileSystemModel name filters are
// case-sensitive on Linux.
QString caseInsensitivePattern(const QString& text) {
    QString pattern = QStringLiteral("*");
    for (const QChar c : text) {
        if (c.isLetter() && c.toLower() != c.toUpper()) {
            pattern += QLatin1Char('[') + c.toLower() + c.toUpper() + QLatin1Char(']');
        } else if (c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('[') ||
                   c == QLatin1Char(']')) {
            pattern += QLatin1Char('[') + c + QLatin1Char(']');
        } else {
            pattern += c;
        }
    }
    return pattern + QLatin1Char('*');
}

} // namespace

FileBrowser::~FileBrowser() {
    if (m_searchCancel) {
        *m_searchCancel = true;
    }
    for (QThread* thread : std::as_const(m_searchThreads)) {
        thread->wait();
        delete thread;
    }
}

// --- lists -------------------------------------------------------------------

FileBrowser::ListKind FileBrowser::listKind() const noexcept {
    return m_listKind;
}

bool FileBrowser::isShowingList() const noexcept {
    return m_listKind != ListKind::None;
}

bool FileBrowser::isSearchRunning() const noexcept {
    return m_searchRunning;
}

PathListModel* FileBrowser::listModel() const noexcept {
    return m_listModel;
}

QLineEdit* FileBrowser::searchField() const noexcept {
    return m_searchField;
}

void FileBrowser::ensureListView() {
    if (m_listView != nullptr) {
        return;
    }
    m_listModel = new PathListModel(this);
    m_listView = new QTreeView(m_viewStack);
    m_listView->setObjectName(QStringLiteral("resultsView"));
    m_listView->setModel(m_listModel);
    m_listView->setRootIsDecorated(false);
    m_listView->setItemsExpandable(false);
    m_listView->setUniformRowHeights(true);
    m_listView->setIndentation(0);
    m_listView->setAllColumnsShowFocus(true);
    m_listView->setIconSize(QSize(20, 20));
    m_listView->setItemDelegate(new RowItemDelegate(32, m_listView));
    m_listView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_listView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_listView->setDragEnabled(true);
    m_listView->setDragDropMode(QAbstractItemView::DragOnly);
    m_listView->setFrameShape(QFrame::NoFrame);
    m_listView->setMouseTracking(true);
    m_listView->viewport()->setAutoFillBackground(false);
    m_listView->setSortingEnabled(true);
    m_listView->sortByColumn(-1, Qt::AscendingOrder); // keep the order results arrive in
    QHeaderView* header = m_listView->header();
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    header->setHighlightSections(false);
    header->setStretchLastSection(false);
    header->setSectionResizeMode(PathListModel::NameColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(PathListModel::LocationColumn, QHeaderView::Interactive);
    header->setSectionResizeMode(PathListModel::SizeColumn, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(PathListModel::ModifiedColumn, QHeaderView::ResizeToContents);
    m_listView->setColumnWidth(PathListModel::LocationColumn, 150);
    m_viewStack->addWidget(m_listView);

    connect(m_listView, &QAbstractItemView::activated, this, &FileBrowser::handleListActivation);
    m_listView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_listView, &QWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        showContextMenu(m_listView, position);
    });
    connect(m_listView->selectionModel(),
            &QItemSelectionModel::selectionChanged,
            this,
            &FileBrowser::selectionChanged);
}

void FileBrowser::showList(ListKind kind, const QString& title) {
    ensureListView();
    m_listKind = kind;
    m_listTitle = title;
    m_viewStack->setCurrentWidget(m_listView);
    updateInfoBar();
    emit listChanged();
    emit contentsChanged();
}

void FileBrowser::closeList() {
    if (m_searchCancel) {
        *m_searchCancel = true;
    }
    m_searchRunning = false;
    if (m_searchBar != nullptr) {
        m_searchBar->hide();
    }
    if (!isShowingList()) {
        return;
    }
    m_listKind = ListKind::None;
    m_listModel->clear();
    setViewMode(m_viewMode); // back to the folder view
    updateInfoBar();
    emit listChanged();
    emit contentsChanged();
}

void FileBrowser::showRecentFiles() {
    ensureListView();
    m_listModel->setPaths(RecentItems::files());
    showList(ListKind::RecentFiles, QStringLiteral("Recent Files"));
}

void FileBrowser::showRecentLocations() {
    ensureListView();
    m_listModel->setPaths(RecentItems::locations());
    showList(ListKind::RecentLocations, QStringLiteral("Recent Locations"));
}

void FileBrowser::handleListActivation(const QModelIndex& index) {
    if (index.isValid()) {
        openPath(m_listModel->pathAt(index.row()));
    }
}

void FileBrowser::populateListMenu(QMenu* menu) {
    const QStringList selected = selectedPaths();
    if (selected.isEmpty()) {
        return;
    }
    QAction* open = menu->addAction(Icons::icon(Icons::Name::Open), QStringLiteral("Open"));
    connect(open, &QAction::triggered, this, &FileBrowser::openSelected);
    if (selected.size() == 1) {
        const QString path = selected.constFirst();
        QAction* containing = menu->addAction(Icons::icon(Icons::Name::Folder),
                                              QStringLiteral("Open Containing Folder"));
        connect(containing, &QAction::triggered, this, [this, path]() {
            emit directoryActivated(QFileInfo(path).absolutePath());
            selectPaths({path});
        });
    }
    QAction* other = menu->addAction(Icons::icon(Icons::Name::Apps), QStringLiteral("Open With…"));
    connect(other, &QAction::triggered, this, &FileBrowser::openSelectedWithOther);
    menu->addSeparator();
    menu->addAction(m_cutAction);
    menu->addAction(m_copyAction);
    menu->addAction(m_copyLocationAction);
    menu->addAction(m_renameAction);
    m_renameAction->setEnabled(selected.size() == 1);
    menu->addSeparator();
    menu->addAction(m_trashAction);
    menu->addAction(m_deleteAction);
    menu->addSeparator();
    menu->addAction(m_propertiesAction);
}

// --- search ------------------------------------------------------------------

void FileBrowser::ensureSearchBar() {
    if (m_searchBar != nullptr) {
        return;
    }
    m_searchBar = barWidget(QStringLiteral("searchBar"), this);
    auto* outer = new QVBoxLayout(m_searchBar);
    outer->setContentsMargins(12, 8, 12, 8);
    outer->setSpacing(6);

    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    m_searchField = new QLineEdit(m_searchBar);
    m_searchField->setObjectName(QStringLiteral("searchField"));
    m_searchField->setPlaceholderText(QStringLiteral("Search for files and folders…"));
    m_searchField->setClearButtonEnabled(true);
    m_searchField->addAction(Icons::icon(Icons::Name::Search), QLineEdit::LeadingPosition);
    m_searchField->installEventFilter(this);
    row->addWidget(m_searchField, 1);

    m_searchScope = new QComboBox(m_searchBar);
    m_searchScope->setObjectName(QStringLiteral("searchScope"));
    m_searchScope->addItem(QStringLiteral("In This Folder"));
    m_searchScope->addItem(QStringLiteral("In Home"));
    m_searchScope->addItem(QStringLiteral("Everywhere"));
    m_searchScope->setCurrentIndex(QSettings().value(QStringLiteral("search/scope"), 0).toInt());
    row->addWidget(m_searchScope);

    m_searchFiltersButton =
        smallButton(Icons::Name::Filter, QStringLiteral("Filters"), m_searchBar);
    m_searchFiltersButton->setObjectName(QStringLiteral("searchFiltersButton"));
    m_searchFiltersButton->setCheckable(true);
    row->addWidget(m_searchFiltersButton);
    QToolButton* close =
        smallButton(Icons::Name::Close, QStringLiteral("Close search (Esc)"), m_searchBar);
    row->addWidget(close);
    outer->addLayout(row);

    m_searchFilters = new QWidget(m_searchBar);
    m_searchFilters->setObjectName(QStringLiteral("searchFilters"));
    auto* filters = new QHBoxLayout(m_searchFilters);
    filters->setContentsMargins(0, 0, 0, 0);
    filters->setSpacing(6);
    const auto combo = [this, filters](const QString& name, const QStringList& items) {
        auto* box = new QComboBox(m_searchFilters);
        box->setObjectName(name);
        box->addItems(items);
        filters->addWidget(box);
        return box;
    };
    m_searchType = combo(QStringLiteral("searchType"),
                         {QStringLiteral("Any type"),
                          QStringLiteral("Files"),
                          QStringLiteral("Folders"),
                          QStringLiteral("Documents"),
                          QStringLiteral("Images"),
                          QStringLiteral("Audio"),
                          QStringLiteral("Video"),
                          QStringLiteral("Archives")});
    m_searchModified = combo(QStringLiteral("searchModified"),
                             {QStringLiteral("Any time"),
                              QStringLiteral("Today"),
                              QStringLiteral("Past week"),
                              QStringLiteral("Past month"),
                              QStringLiteral("Past year")});
    m_searchSize = combo(QStringLiteral("searchSize"),
                         {QStringLiteral("Any size"),
                          QStringLiteral("Under 1 MB"),
                          QStringLiteral("1–100 MB"),
                          QStringLiteral("100 MB–1 GB"),
                          QStringLiteral("Over 1 GB")});
    m_searchHidden = new QCheckBox(QStringLiteral("Hidden files"), m_searchFilters);
    m_searchHidden->setObjectName(QStringLiteral("searchHidden"));
    filters->addWidget(m_searchHidden);
    filters->addStretch(1);
    m_searchFilters->hide();
    outer->addWidget(m_searchFilters);

    static_cast<QBoxLayout*>(layout())->insertWidget(0, m_searchBar);

    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(250);
    connect(m_searchTimer, &QTimer::timeout, this, &FileBrowser::startSearchFromBar);

    connect(m_searchField, &QLineEdit::textChanged, this, &FileBrowser::scheduleSearch);
    connect(m_searchField, &QLineEdit::returnPressed, this, [this]() {
        m_searchTimer->stop();
        startSearchFromBar();
    });
    for (QComboBox* box : {m_searchScope, m_searchType, m_searchModified, m_searchSize}) {
        connect(box, &QComboBox::currentIndexChanged, this, &FileBrowser::scheduleSearch);
    }
    connect(m_searchScope, &QComboBox::currentIndexChanged, this, [](int index) {
        QSettings().setValue(QStringLiteral("search/scope"), index);
    });
    connect(m_searchHidden, &QCheckBox::toggled, this, &FileBrowser::scheduleSearch);
    connect(m_searchFiltersButton, &QToolButton::toggled, m_searchFilters, &QWidget::setVisible);
    connect(close, &QToolButton::clicked, this, &FileBrowser::closeList);
}

void FileBrowser::startSearchFromBar() {
    const QString text = m_searchField->text().trimmed();
    const bool anyFilter = m_searchType->currentIndex() > 0 ||
                           m_searchModified->currentIndex() > 0 || m_searchSize->currentIndex() > 0;
    if (text.isEmpty() && !anyFilter) {
        if (m_searchCancel) {
            *m_searchCancel = true;
        }
        m_searchRunning = false;
        if (isShowingList()) {
            m_listModel->clear();
            emit contentsChanged();
        }
        return;
    }
    Search::Query query;
    query.text = text;
    const int scope = m_searchScope->currentIndex();
    query.roots = {scope == 0   ? m_currentPath
                   : scope == 1 ? QDir::homePath()
                                : QStringLiteral("/")};
    query.type = static_cast<Search::Type>(m_searchType->currentIndex());
    query.modified = static_cast<Search::Modified>(m_searchModified->currentIndex());
    query.size = static_cast<Search::Size>(m_searchSize->currentIndex());
    query.includeHidden = m_searchHidden->isChecked();
    query.allowLocate = true;
    runSearch(query);
}

void FileBrowser::scheduleSearch() {
    m_searchTimer->start();
}

void FileBrowser::openSearch() {
    ensureSearchBar();
    m_searchBar->show();
    m_searchField->setFocus();
    m_searchField->selectAll();
}

void FileBrowser::runSearch(const Search::Query& query) {
    if (m_searchCancel) {
        *m_searchCancel = true;
    }
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_searchCancel = cancel;
    const quint64 generation = ++m_searchGeneration;

    ensureListView();
    m_listModel->clear();
    m_searchRunning = true;
    const QString where = query.roots.value(0) == QDir::homePath() ? QStringLiteral("Home")
                          : query.roots.value(0) == QLatin1String("/")
                              ? QStringLiteral("everywhere")
                              : QFileInfo(query.roots.value(0)).fileName();
    showList(ListKind::Search, QStringLiteral("Search results in %1").arg(where));

    // The thread posts results to this object; ~FileBrowser waits for it.
    QThread* thread = QThread::create([this, query, cancel, generation]() {
        const QString method =
            Search::run(query, *cancel, [this, generation](const QList<Search::Result>& batch) {
                QMetaObject::invokeMethod(
                    this,
                    [this, generation, batch]() {
                        if (generation == m_searchGeneration && m_listKind == ListKind::Search) {
                            m_listModel->append(batch);
                            emit contentsChanged();
                        }
                    },
                    Qt::QueuedConnection);
            });
        QMetaObject::invokeMethod(
            this,
            [this, generation, method]() {
                if (generation == m_searchGeneration) {
                    m_searchRunning = false;
                    m_searchMethod = method;
                    emit contentsChanged();
                    emit listChanged();
                }
            },
            Qt::QueuedConnection);
    });
    m_searchThreads.append(thread);
    connect(thread, &QThread::finished, this, [this, thread]() {
        m_searchThreads.removeAll(thread);
        thread->deleteLater();
    });
    thread->start(QThread::LowPriority);
}

// --- info bar (Trash and recent lists) ---------------------------------------

void FileBrowser::ensureInfoBar() {
    if (m_infoBar != nullptr) {
        return;
    }
    m_infoBar = barWidget(QStringLiteral("infoBar"), this);
    auto* row = new QHBoxLayout(m_infoBar);
    row->setContentsMargins(14, 6, 10, 6);
    row->setSpacing(8);
    m_infoLabel = new QLabel(m_infoBar);
    m_infoLabel->setObjectName(QStringLiteral("infoLabel"));
    row->addWidget(m_infoLabel, 1);
    m_infoSecondary = new QPushButton(m_infoBar);
    m_infoSecondary->setObjectName(QStringLiteral("infoSecondary"));
    m_infoPrimary = new QPushButton(m_infoBar);
    m_infoPrimary->setObjectName(QStringLiteral("infoPrimary"));
    m_infoClose = smallButton(Icons::Name::Close, QStringLiteral("Close"), m_infoBar);
    row->addWidget(m_infoSecondary);
    row->addWidget(m_infoPrimary);
    row->addWidget(m_infoClose);
    const int index = m_searchBar != nullptr ? 1 : 0;
    static_cast<QBoxLayout*>(layout())->insertWidget(index, m_infoBar);

    connect(m_infoClose, &QToolButton::clicked, this, &FileBrowser::closeList);
    connect(m_infoPrimary, &QPushButton::clicked, this, &FileBrowser::emptyTrash);
    connect(m_infoSecondary, &QPushButton::clicked, this, &FileBrowser::restoreSelected);
    connect(this, &FileBrowser::selectionChanged, this, [this]() {
        if (m_infoSecondary->isVisible()) {
            m_infoSecondary->setEnabled(selectedItemCount() > 0);
        }
    });
}

void FileBrowser::updateInfoBar() {
    const bool trash = isInTrash() && !isShowingList();
    const bool recent =
        m_listKind == ListKind::RecentFiles || m_listKind == ListKind::RecentLocations;
    if (!trash && !recent) {
        if (m_infoBar != nullptr) {
            m_infoBar->hide();
        }
        return;
    }
    ensureInfoBar();
    m_infoLabel->setText(trash ? QStringLiteral("<b>Trash</b>")
                               : QStringLiteral("<b>%1</b>").arg(m_listTitle));
    m_infoPrimary->setVisible(trash);
    m_infoPrimary->setText(QStringLiteral("Empty Trash"));
    m_infoSecondary->setVisible(trash);
    m_infoSecondary->setText(QStringLiteral("Restore"));
    m_infoSecondary->setEnabled(selectedItemCount() > 0);
    m_infoClose->setVisible(recent);
    m_infoBar->show();
}

// --- filter bar --------------------------------------------------------------

void FileBrowser::showFilterBar() {
    if (m_filterBar == nullptr) {
        m_filterBar = barWidget(QStringLiteral("filterBar"), this);
        auto* row = new QHBoxLayout(m_filterBar);
        row->setContentsMargins(12, 6, 10, 6);
        row->setSpacing(6);
        m_filterField = new QLineEdit(m_filterBar);
        m_filterField->setObjectName(QStringLiteral("filterField"));
        m_filterField->setPlaceholderText(QStringLiteral("Filter by name…"));
        m_filterField->setClearButtonEnabled(true);
        m_filterField->addAction(Icons::icon(Icons::Name::Filter), QLineEdit::LeadingPosition);
        m_filterField->installEventFilter(this);
        QToolButton* close =
            smallButton(Icons::Name::Close, QStringLiteral("Close filter (Esc)"), m_filterBar);
        row->addWidget(m_filterField, 1);
        row->addWidget(close);
        layout()->addWidget(m_filterBar);
        connect(m_filterField, &QLineEdit::textChanged, this, &FileBrowser::setNameFilter);
        connect(close, &QToolButton::clicked, this, [this]() {
            m_filterField->clear();
            m_filterBar->hide();
            if (QAbstractItemView* view = activeView()) {
                view->setFocus();
            }
        });
    }
    m_filterBar->show();
    m_filterField->setFocus();
    m_filterField->selectAll();
}

void FileBrowser::setNameFilter(const QString& text) {
    const QString trimmed = text.trimmed();
    m_model->setNameFilterDisables(false);
    m_model->setNameFilters(trimmed.isEmpty() ? QStringList()
                                              : QStringList{caseInsensitivePattern(trimmed)});
    if (m_filterField != nullptr && m_filterField->text() != text) {
        m_filterField->setText(text);
    }
    emit contentsChanged();
}

QString FileBrowser::nameFilter() const {
    return m_filterField != nullptr ? m_filterField->text().trimmed() : QString();
}

// --- view options ------------------------------------------------------------

void FileBrowser::setZoomLevel(int level) {
    level = qBound(MinimumZoom, level, MaximumZoom);
    m_zoomLevel = level;
    const ZoomStep& step = zoomSteps[level];

    const QSize item(qMax(92, step.icon + 60), step.icon + 52);
    m_iconView->setIconSize(QSize(step.icon, step.icon));
    m_iconView->setGridSize(item + QSize(4, 4));
    if (auto* grid = qobject_cast<GridItemDelegate*>(m_iconView->itemDelegate())) {
        grid->setItemSize(item, step.icon);
    }

    for (QAbstractItemView* view : {static_cast<QAbstractItemView*>(m_detailsView),
                                    static_cast<QAbstractItemView*>(m_compactView)}) {
        const bool compact = view == m_compactView;
        QAbstractItemDelegate* old = view->itemDelegate();
        view->setItemDelegate(
            new RowItemDelegate(compact ? step.rowHeight - 4 : step.rowHeight, view));
        view->setIconSize(QSize(compact ? step.rowIcon - 2 : step.rowIcon,
                                compact ? step.rowIcon - 2 : step.rowIcon));
        delete old;
    }
    m_iconView->doItemsLayout();
}

int FileBrowser::zoomLevel() const noexcept {
    return m_zoomLevel;
}

void FileBrowser::setSort(int column, Qt::SortOrder order) {
    // The views share one model, so sorting it sorts all of them.
    m_detailsView->sortByColumn(qBound(0, column, 3), order);
}

int FileBrowser::sortColumn() const {
    return m_detailsView->header()->sortIndicatorSection();
}

Qt::SortOrder FileBrowser::sortOrder() const {
    return m_detailsView->header()->sortIndicatorOrder();
}

void FileBrowser::setSelectionModeEnabled(bool enabled) {
    const auto mode =
        enabled ? QAbstractItemView::MultiSelection : QAbstractItemView::ExtendedSelection;
    for (QAbstractItemView* view : {static_cast<QAbstractItemView*>(m_iconView),
                                    static_cast<QAbstractItemView*>(m_detailsView),
                                    static_cast<QAbstractItemView*>(m_compactView)}) {
        view->setSelectionMode(mode);
    }
    if (m_listView != nullptr) {
        m_listView->setSelectionMode(mode);
    }
}

// --- split panes -------------------------------------------------------------

void FileBrowser::setOtherPaneProvider(std::function<QString()> provider) {
    m_otherPane = std::move(provider);
}

void FileBrowser::copyToOtherPane() {
    const QString target = m_otherPane ? m_otherPane() : QString();
    if (!target.isEmpty()) {
        transfer(selectedPaths(), target, FileOps::Mode::Copy);
    }
}

void FileBrowser::moveToOtherPane() {
    const QString target = m_otherPane ? m_otherPane() : QString();
    if (!target.isEmpty()) {
        transfer(selectedPaths(), target, FileOps::Mode::Move);
    }
}

// --- Trash -------------------------------------------------------------------

bool FileBrowser::isInTrash() const {
    return Trash::isTrashFolder(m_currentPath);
}

void FileBrowser::emptyTrash() {
    FileDialogs::emptyTrash(window());
}

void FileBrowser::restoreSelected() {
    const QStringList paths = selectedPaths();
    if (paths.isEmpty()) {
        return;
    }
    QStringList restored;
    const QStringList errors = Trash::restore(paths, &restored);
    UndoManager::instance().recordCreate(QStringLiteral("Restore"), restored);
    if (!errors.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("Unable to Restore"), errors.join(QLatin1Char('\n')));
    }
    refresh();
}

// --- Create New --------------------------------------------------------------

QString FileBrowser::templatesFolder() {
    // XDG_TEMPLATES_DIR from user-dirs.dirs, as set up by xdg-user-dirs.
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
               QStringLiteral("/user-dirs.dirs"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine().trimmed();
            if (line.startsWith(QLatin1String("XDG_TEMPLATES_DIR="))) {
                QString value = line.mid(18);
                value.remove(QLatin1Char('"'));
                value.replace(QStringLiteral("$HOME"), QDir::homePath());
                return QDir::cleanPath(value);
            }
        }
    }
    return QDir::homePath() + QStringLiteral("/Templates");
}

void FileBrowser::populateCreateMenu(QMenu* menu) {
    QAction* folder =
        menu->addAction(Icons::icon(Icons::Name::NewFolder), QStringLiteral("Folder…"));
    folder->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    connect(folder, &QAction::triggered, this, &FileBrowser::createFolder);
    QAction* text =
        menu->addAction(Icons::icon(Icons::Name::NewFile), QStringLiteral("Text File…"));
    connect(text, &QAction::triggered, this, &FileBrowser::createTextFile);
    QAction* empty = menu->addAction(Icons::icon(Icons::Name::File), QStringLiteral("Empty File…"));
    connect(empty, &QAction::triggered, this, &FileBrowser::createEmptyFile);

    // Files in the Templates folder become "New ..." entries, as in Dolphin.
    const QString templates = templatesFolder();
    const QFileInfoList entries = QDir(templates).entryInfoList(QDir::Files | QDir::NoDotAndDotDot,
                                                                QDir::Name | QDir::IgnoreCase);
    if (!entries.isEmpty() && QDir::cleanPath(templates) != QDir::homePath()) {
        menu->addSeparator();
        for (const QFileInfo& entry : entries.mid(0, 30)) {
            QAction* action = menu->addAction(Icons::icon(Icons::Name::File),
                                              entry.completeBaseName() + QStringLiteral("…"));
            const QString path = entry.absoluteFilePath();
            connect(
                action, &QAction::triggered, this, [this, path]() { createFromTemplate(path); });
        }
    }

    menu->addSeparator();
    QAction* linkFile =
        menu->addAction(Icons::icon(Icons::Name::Link), QStringLiteral("Link to File or Folder…"));
    connect(linkFile, &QAction::triggered, this, &FileBrowser::createLinkToFile);
    QAction* linkUrl = menu->addAction(Icons::icon(Icons::Name::Network),
                                       QStringLiteral("Link to Location (URL)…"));
    connect(linkUrl, &QAction::triggered, this, &FileBrowser::createLinkToLocation);
}

void FileBrowser::createTextFile() {
    createUniqueItem(QStringLiteral("Create Text File"),
                     QStringLiteral("File name:"),
                     FileOps::uniqueName(m_currentPath, QStringLiteral("New Text File.txt")),
                     [](const QString& path) {
                         QFile file(path);
                         return file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
                     });
}

void FileBrowser::createFromTemplate(const QString& templatePath) {
    createUniqueItem(
        QStringLiteral("Create New"),
        QStringLiteral("File name:"),
        FileOps::uniqueName(m_currentPath, QFileInfo(templatePath).fileName()),
        [templatePath](const QString& path) { return QFile::copy(templatePath, path); });
}

void FileBrowser::createLinkToFile() {
    const QStringList selected = selectedPaths();
    bool accepted = false;
    const QString target =
        QInputDialog::getText(this,
                              QStringLiteral("Link to File or Folder"),
                              QStringLiteral("Link to (full path):"),
                              QLineEdit::Normal,
                              selected.isEmpty() ? m_currentPath : selected.constFirst(),
                              &accepted)
            .trimmed();
    if (!accepted || target.isEmpty()) {
        return;
    }
    const QString resolved = QDir::cleanPath(
        QDir(m_currentPath)
            .absoluteFilePath(target.startsWith(QLatin1Char('~')) ? QDir::homePath() + target.mid(1)
                                                                  : target));
    if (!QFileInfo::exists(resolved)) {
        QMessageBox::warning(this,
                             QStringLiteral("Link Not Created"),
                             QStringLiteral("\"%1\" does not exist.").arg(resolved));
        return;
    }
    createUniqueItem(QStringLiteral("Create Link"),
                     QStringLiteral("Link name:"),
                     FileOps::uniqueName(m_currentPath,
                                         QFileInfo(resolved).fileName().isEmpty()
                                             ? QStringLiteral("Link")
                                             : QFileInfo(resolved).fileName()),
                     [resolved](const QString& path) { return QFile::link(resolved, path); });
}

void FileBrowser::createLinkToLocation() {
    bool accepted = false;
    const QString address = QInputDialog::getText(this,
                                                  QStringLiteral("Link to Location"),
                                                  QStringLiteral("Address (URL):"),
                                                  QLineEdit::Normal,
                                                  QStringLiteral("https://"),
                                                  &accepted)
                                .trimmed();
    const QUrl url = QUrl::fromUserInput(address);
    if (!accepted || !url.isValid() || url.host().isEmpty()) {
        return;
    }
    const QString suggested = url.host() + QStringLiteral(".desktop");
    createUniqueItem(QStringLiteral("Create Link"),
                     QStringLiteral("Link name:"),
                     FileOps::uniqueName(m_currentPath, suggested),
                     [url](const QString& path) {
                         QFile file(path);
                         if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                             return false;
                         }
                         // A freedesktop "Link" entry: desktops open it in the browser.
                         QTextStream stream(&file);
                         stream << "[Desktop Entry]\nType=Link\nName="
                                << QFileInfo(path).completeBaseName()
                                << "\nIcon=text-html\nURL=" << url.toString() << '\n';
                         return true;
                     });
}
