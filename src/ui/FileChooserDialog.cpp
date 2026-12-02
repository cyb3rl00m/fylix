#include "FileChooserDialog.h"

#include "BrowserTab.h"
#include "FileBrowser.h"
#include "Icons.h"
#include "PathBar.h"
#include "Sidebar.h"
#include "filesystem/DirectoryModel.h"
#include "filesystem/FileOperations.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QToolButton* headerButton(QWidget* parent, Icons::Name icon, const QString& tip) {
    auto* button = new QToolButton(parent);
    button->setIcon(Icons::icon(icon));
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

// "*.jpg" -> "jpg"; empty for patterns that are not a plain extension.
QString extensionOf(const QString& glob) {
    static const QRegularExpression plain(
        QStringLiteral("^\\*\\.([A-Za-z0-9_+-]+(?:\\.[A-Za-z0-9_+-]+)?)$"));
    const QRegularExpressionMatch match = plain.match(glob);
    return match.hasMatch() ? match.captured(1).toLower() : QString();
}

// Names typed into the name field: "a.jpg" or "\"a.jpg\" \"b.jpg\"".
QStringList namesIn(const QString& text) {
    static const QRegularExpression quoted(QStringLiteral("\"([^\"]+)\""));
    QStringList names;
    for (auto it = quoted.globalMatch(text); it.hasNext();) {
        names.append(it.next().captured(1));
    }
    if (names.isEmpty() && !text.trimmed().isEmpty()) {
        names.append(text.trimmed());
    }
    return names;
}

} // namespace

FileChooserDialog::FileChooserDialog(Mode mode, QWidget* parent) : QDialog(parent), m_mode(mode) {
    setObjectName(QStringLiteral("fileChooser"));
    setAttribute(Qt::WA_StyledBackground, true);
    QSettings settings;

    auto* splitter = new QSplitter(this);
    splitter->setObjectName(QStringLiteral("mainSplitter"));
    splitter->setChildrenCollapsible(false);

    auto* sidebarPanel = new QWidget(splitter);
    sidebarPanel->setObjectName(QStringLiteral("sidebarPanel"));
    sidebarPanel->setAttribute(Qt::WA_StyledBackground, true);
    sidebarPanel->setMinimumWidth(160);
    auto* sidebarLayout = new QVBoxLayout(sidebarPanel);
    sidebarLayout->setContentsMargins(6, 8, 6, 8);
    m_sidebar = new Sidebar(sidebarPanel);
    sidebarLayout->addWidget(m_sidebar);

    auto* content = new QWidget(splitter);
    content->setObjectName(QStringLiteral("contentPanel"));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    auto* header = new QWidget(content);
    header->setObjectName(QStringLiteral("headerBar"));
    header->setAttribute(Qt::WA_StyledBackground, true);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 6, 8, 6);
    headerLayout->setSpacing(4);
    m_back = headerButton(header, Icons::Name::Back, QStringLiteral("Back (Alt+Left)"));
    m_back->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    m_forward = headerButton(header, Icons::Name::Forward, QStringLiteral("Forward (Alt+Right)"));
    m_forward->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
    m_up = headerButton(header, Icons::Name::Up, QStringLiteral("Up (Alt+Up)"));
    m_up->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
    m_pathBar = new PathBar(header);
    QToolButton* newFolder =
        headerButton(header, Icons::Name::NewFolder, QStringLiteral("Create Folder…"));
    QToolButton* hidden =
        headerButton(header, Icons::Name::Eye, QStringLiteral("Show Hidden Files (Ctrl+H)"));
    hidden->setCheckable(true);
    hidden->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
    QToolButton* details = headerButton(header, Icons::Name::List, QStringLiteral("Details View"));
    QToolButton* icons = headerButton(header, Icons::Name::Grid, QStringLiteral("Icons View"));
    for (QWidget* widget : {static_cast<QWidget*>(m_back),
                            static_cast<QWidget*>(m_forward),
                            static_cast<QWidget*>(m_up)}) {
        headerLayout->addWidget(widget);
    }
    headerLayout->addWidget(m_pathBar, 1);
    for (QWidget* widget : {static_cast<QWidget*>(icons),
                            static_cast<QWidget*>(details),
                            static_cast<QWidget*>(hidden),
                            static_cast<QWidget*>(newFolder)}) {
        headerLayout->addWidget(widget);
    }
    contentLayout->addWidget(header);

    QString start = settings.value(QStringLiteral("chooser/lastFolder")).toString();
    if (start.isEmpty() || !QFileInfo(start).isDir()) {
        start = QDir::homePath();
    }
    m_tab = new BrowserTab(start, content);
    contentLayout->addWidget(m_tab, 1);
    FileBrowser* files = m_tab->browser();
    files->setViewMode(settings.value(QStringLiteral("chooser/icons"), false).toBool()
                           ? FileBrowser::ViewMode::Icons
                           : FileBrowser::ViewMode::Details);
    const bool showHidden = settings.value(QStringLiteral("view/showHidden"), false).toBool();
    hidden->setChecked(showHidden);
    files->model()->setShowHidden(showHidden);
    // Folders stay visible whatever the file type filter says.
    files->model()->setBaseFilters(QDir::AllDirs | QDir::Files | QDir::Drives);

    // The bottom part: name, file type, choices and the buttons.
    auto* form = new QWidget(content);
    form->setObjectName(QStringLiteral("chooserForm"));
    auto* grid = new QGridLayout(form);
    grid->setContentsMargins(12, 10, 12, 12);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    m_name = new QLineEdit(form);
    m_name->setObjectName(QStringLiteral("chooserName"));
    m_name->setClearButtonEnabled(true);
    grid->addWidget(
        new QLabel(mode == Mode::Open ? QStringLiteral("Location:") : QStringLiteral("Name:"),
                   form),
        0,
        0);
    grid->addWidget(m_name, 0, 1);
    m_filterBox = new QComboBox(form);
    m_filterBox->setObjectName(QStringLiteral("chooserFilter"));
    auto* typeLabel = new QLabel(QStringLiteral("File type:"), form);
    grid->addWidget(typeLabel, 1, 0);
    grid->addWidget(m_filterBox, 1, 1);
    m_autoExtension =
        new QCheckBox(QStringLiteral("Automatically select file name extension"), form);
    m_autoExtension->setChecked(true);
    m_autoExtension->setVisible(mode == Mode::Save);
    grid->addWidget(m_autoExtension, 2, 1);
    m_choiceRow = new QWidget(form);
    auto* choiceLayout = new QHBoxLayout(m_choiceRow);
    choiceLayout->setContentsMargins(0, 0, 0, 0);
    m_choiceRow->hide();
    grid->addWidget(m_choiceRow, 3, 1);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_accept =
        new QPushButton(mode == Mode::Open ? QStringLiteral("Open") : QStringLiteral("Save"), form);
    m_accept->setObjectName(QStringLiteral("chooserAccept"));
    m_accept->setDefault(true);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"), form);
    cancel->setObjectName(QStringLiteral("chooserCancel"));
    buttons->addWidget(m_accept);
    buttons->addWidget(cancel);
    grid->addLayout(buttons, 4, 0, 1, 2);
    grid->setColumnStretch(1, 1);
    contentLayout->addWidget(form);
    typeLabel->setVisible(false);
    m_filterBox->setVisible(false);
    // The type row label follows the combo box.
    m_filterBox->setProperty("label", QVariant::fromValue<QObject*>(typeLabel));

    splitter->addWidget(sidebarPanel);
    splitter->addWidget(content);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({190, 700});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    resize(settings.value(QStringLiteral("chooser/size"), QSize(920, 580)).toSize());

    connect(m_back, &QToolButton::clicked, m_tab, &BrowserTab::goBack);
    connect(m_forward, &QToolButton::clicked, m_tab, &BrowserTab::goForward);
    connect(m_up, &QToolButton::clicked, m_tab, &BrowserTab::goUp);
    connect(newFolder, &QToolButton::clicked, files, &FileBrowser::createFolder);
    connect(hidden, &QToolButton::toggled, files->model(), &DirectoryModel::setShowHidden);
    connect(details, &QToolButton::clicked, this, [files]() {
        files->setViewMode(FileBrowser::ViewMode::Details);
        QSettings().setValue(QStringLiteral("chooser/icons"), false);
    });
    connect(icons, &QToolButton::clicked, this, [files]() {
        files->setViewMode(FileBrowser::ViewMode::Icons);
        QSettings().setValue(QStringLiteral("chooser/icons"), true);
    });
    connect(m_tab, &BrowserTab::locationChanged, this, &FileChooserDialog::updateNavigation);
    connect(m_tab, &BrowserTab::navigationStateChanged, this, &FileChooserDialog::updateNavigation);
    connect(m_pathBar, &PathBar::crumbActivated, this, &FileChooserDialog::navigate);
    connect(m_pathBar, &PathBar::editSubmitted, this, [this](const QString& text) {
        const QString path = resolve(text);
        if (QFileInfo(path).isDir()) {
            navigate(path);
            m_pathBar->finishEditing();
        }
    });
    connect(m_sidebar, &Sidebar::locationActivated, this, &FileChooserDialog::navigate);
    connect(m_sidebar, &Sidebar::openInNewTabRequested, this, &FileChooserDialog::navigate);
    connect(m_sidebar, &Sidebar::recentRequested, this, [files](bool recentFiles) {
        recentFiles ? files->showRecentFiles() : files->showRecentLocations();
    });
    connect(
        files, &FileBrowser::selectionChanged, this, &FileChooserDialog::updateNameFromSelection);
    files->setFileActivationHandler([this](const QString& path) {
        if (m_mode == Mode::Save) {
            m_name->setText(QFileInfo(path).fileName());
        } else {
            m_tab->browser()->selectPaths({path});
            m_name->setText(QFileInfo(path).fileName());
        }
        tryAccept();
    });
    connect(m_filterBox, &QComboBox::currentIndexChanged, this, &FileChooserDialog::applyFilter);
    connect(m_name, &QLineEdit::returnPressed, this, &FileChooserDialog::tryAccept);
    connect(m_accept, &QPushButton::clicked, this, &FileChooserDialog::tryAccept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this]() {
        QSettings stored;
        stored.setValue(QStringLiteral("chooser/size"), size());
        if (result() == QDialog::Accepted) {
            stored.setValue(QStringLiteral("chooser/lastFolder"), m_tab->currentPath());
        }
    });

    // Gaming-mouse side buttons, as in the main window.
    qApp->installEventFilter(this);
    updateNavigation();
    if (mode != Mode::Open) {
        m_name->setFocus();
    } else if (files->activeView() != nullptr) {
        files->activeView()->setFocus();
    }
    if (mode == Mode::SaveFiles) {
        m_name->setVisible(false);
        grid->itemAtPosition(0, 0)->widget()->setVisible(false);
    }
}

FileChooserDialog::~FileChooserDialog() = default;

void FileChooserDialog::setAcceptLabel(const QString& label) {
    if (!label.isEmpty()) {
        m_accept->setText(label);
    }
}

void FileChooserDialog::setMultiple(bool multiple) {
    m_multiple = multiple;
}

void FileChooserDialog::setDirectoryMode(bool directories) {
    m_directories = directories && m_mode == Mode::Open;
    if (m_directories) {
        m_tab->browser()->model()->setBaseFilters(QDir::AllDirs | QDir::Drives);
    }
}

void FileChooserDialog::setFilters(const QList<Portal::Filter>& filters, int current) {
    m_filters = filters;
    const QSignalBlocker blocker(m_filterBox);
    m_filterBox->clear();
    for (const Portal::Filter& filter : filters) {
        m_filterBox->addItem(filter.name);
    }
    const bool show = !filters.isEmpty() && !m_directories;
    m_filterBox->setVisible(show);
    if (auto* label = qobject_cast<QWidget*>(m_filterBox->property("label").value<QObject*>())) {
        label->setVisible(show);
    }
    m_autoExtension->setVisible(show && m_mode == Mode::Save);
    m_filterBox->setCurrentIndex(qBound(0, current, qMax(0, int(filters.size()) - 1)));
    applyFilter();
}

void FileChooserDialog::setChoices(const QList<Portal::Choice>& choices) {
    m_choices = choices;
    auto* layout = static_cast<QHBoxLayout*>(m_choiceRow->layout());
    for (const Portal::Choice& choice : choices) {
        if (choice.options.isEmpty()) {
            auto* box = new QCheckBox(choice.label, m_choiceRow);
            box->setChecked(choice.value == QLatin1String("true"));
            layout->addWidget(box);
            m_choiceWidgets.append(box);
            continue;
        }
        layout->addWidget(new QLabel(choice.label, m_choiceRow));
        auto* box = new QComboBox(m_choiceRow);
        for (const Portal::ChoiceOption& option : choice.options) {
            box->addItem(option.label, option.id);
        }
        const int index = box->findData(choice.value);
        box->setCurrentIndex(index >= 0 ? index : 0);
        layout->addWidget(box);
        m_choiceWidgets.append(box);
    }
    layout->addStretch(1);
    m_choiceRow->setVisible(!choices.isEmpty());
}

void FileChooserDialog::setCurrentFolder(const QString& path) {
    if (QFileInfo(path).isDir()) {
        navigate(path);
    }
}

void FileChooserDialog::setCurrentName(const QString& name) {
    m_name->setText(name);
    const QString base = FileOps::splitName(name).first;
    m_name->setSelection(0, base.isEmpty() ? int(name.size()) : int(base.size()));
}

void FileChooserDialog::setFileNames(const QStringList& names) {
    m_fileNames = names;
}

QStringList FileChooserDialog::selectedFiles() const {
    return m_result;
}

int FileChooserDialog::currentFilter() const {
    return m_filters.isEmpty() ? -1 : m_filterBox->currentIndex();
}

QList<Portal::ChoiceOption> FileChooserDialog::choiceValues() const {
    QList<Portal::ChoiceOption> values;
    for (qsizetype i = 0; i < m_choices.size(); ++i) {
        QString value;
        if (auto* check = qobject_cast<QCheckBox*>(m_choiceWidgets.value(i))) {
            value = check->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
        } else if (auto* combo = qobject_cast<QComboBox*>(m_choiceWidgets.value(i))) {
            value = combo->currentData().toString();
        }
        values.append({m_choices.at(i).id, value});
    }
    return values;
}

FileBrowser* FileChooserDialog::browser() const {
    return m_tab->browser();
}

QLineEdit* FileChooserDialog::nameField() const noexcept {
    return m_name;
}

QComboBox* FileChooserDialog::filterBox() const noexcept {
    return m_filterBox;
}

QPushButton* FileChooserDialog::acceptButton() const noexcept {
    return m_accept;
}

QString FileChooserDialog::resolve(const QString& text) const {
    QString path = text.trimmed();
    if (path.startsWith(QLatin1String("file://"))) {
        path = QUrl(path).toLocalFile();
    } else if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/"))) {
        path = QDir::homePath() + path.mid(1);
    }
    return QDir::cleanPath(QDir(m_tab->currentPath()).absoluteFilePath(path));
}

void FileChooserDialog::navigate(const QString& path) {
    m_tab->navigateTo(path);
}

void FileChooserDialog::updateNavigation() {
    const QString path = m_tab->currentPath();
    m_pathBar->setPath(path);
    m_sidebar->setCurrentLocation(path);
    m_back->setEnabled(m_tab->canGoBack());
    m_forward->setEnabled(m_tab->canGoForward());
    m_up->setEnabled(path != QLatin1String("/"));
}

void FileChooserDialog::applyFilter() {
    DirectoryModel* model = m_tab->browser()->model();
    const int index = m_filterBox->currentIndex();
    QStringList globs;
    if (!m_directories && index >= 0 && index < m_filters.size()) {
        globs = Portal::globsFor(m_filters.at(index));
    }
    if (globs.contains(QStringLiteral("*"))) {
        globs.clear();
    }
    model->setNameFilterDisables(false);
    model->setNameFilters(globs);

    // Saving: switch the extension of the typed name to the new type.
    if (m_mode != Mode::Save || !m_autoExtension->isChecked() || globs.isEmpty()) {
        return;
    }
    const QString extension = extensionOf(globs.constFirst());
    const QString name = m_name->text();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (extension.isEmpty() || dot <= 0) {
        return;
    }
    for (const QString& glob : globs) {
        if (extensionOf(glob) == name.mid(dot + 1).toLower()) {
            return; // already one of this type's extensions
        }
    }
    m_name->setText(name.left(dot + 1) + extension);
}

void FileChooserDialog::updateNameFromSelection() {
    const QStringList paths = m_tab->browser()->selectedPaths();
    QStringList names;
    for (const QString& path : paths) {
        const bool isDir = QFileInfo(path).isDir();
        if (m_mode == Mode::Open ? isDir != m_directories : isDir) {
            continue;
        }
        names.append(QFileInfo(path).fileName());
    }
    if (m_mode == Mode::SaveFiles || names.isEmpty()) {
        return;
    }
    if (m_mode == Mode::Save) {
        m_name->setText(names.constFirst());
        return;
    }
    if (names.size() == 1) {
        m_name->setText(names.constFirst());
        return;
    }
    QStringList quoted;
    for (const QString& name : names) {
        quoted.append(QLatin1Char('"') + name + QLatin1Char('"'));
    }
    m_name->setText(quoted.join(QLatin1Char(' ')));
}

void FileChooserDialog::tryAccept() {
    const QString folder = m_tab->currentPath();
    FileBrowser* files = m_tab->browser();
    QStringList picked;

    if (m_mode == Mode::Open) {
        QStringList paths;
        for (const QString& name : namesIn(m_name->text())) {
            paths.append(resolve(name));
        }
        // Typed text that does not match the selection wins only when it exists.
        if (paths.isEmpty() || !QFileInfo::exists(paths.constFirst())) {
            const QStringList selected = files->selectedPaths();
            if (!selected.isEmpty()) {
                paths = selected;
            }
        }
        if (m_directories) {
            for (const QString& path : paths) {
                if (QFileInfo(path).isDir()) {
                    picked.append(path);
                }
            }
            if (picked.isEmpty()) {
                picked.append(folder);
            }
        } else {
            if (paths.size() == 1 && QFileInfo(paths.constFirst()).isDir()) {
                navigate(paths.constFirst());
                m_name->clear();
                return;
            }
            for (const QString& path : paths) {
                const QFileInfo info(path);
                if (!info.exists()) {
                    QMessageBox::warning(
                        this,
                        QStringLiteral("File Not Found"),
                        QStringLiteral("\"%1\" does not exist.").arg(info.fileName()));
                    return;
                }
                if (!info.isDir()) {
                    picked.append(info.absoluteFilePath());
                }
            }
            if (picked.isEmpty()) {
                return;
            }
        }
        if (!m_multiple) {
            picked = picked.mid(0, 1);
        }
    } else if (m_mode == Mode::Save) {
        const QString text = m_name->text().trimmed();
        if (text.isEmpty()) {
            m_name->setFocus();
            return;
        }
        QString path = resolve(text);
        if (QFileInfo(path).isDir()) {
            navigate(path);
            m_name->clear();
            return;
        }
        const int index = m_filterBox->currentIndex();
        if (m_autoExtension->isChecked() && index >= 0 && index < m_filters.size() &&
            QFileInfo(path).suffix().isEmpty()) {
            const QStringList globs = Portal::globsFor(m_filters.at(index));
            const QString extension = globs.isEmpty() ? QString() : extensionOf(globs.constFirst());
            if (!extension.isEmpty()) {
                path += QLatin1Char('.') + extension;
            }
        }
        const QFileInfo info(path);
        const QFileInfo parent(info.absolutePath());
        if (!parent.isDir()) {
            QMessageBox::warning(
                this,
                QStringLiteral("Folder Not Found"),
                QStringLiteral("The folder \"%1\" does not exist.").arg(parent.absoluteFilePath()));
            return;
        }
        if (!parent.isWritable()) {
            QMessageBox::warning(
                this,
                QStringLiteral("Cannot Save Here"),
                QStringLiteral("You do not have permission to save files in \"%1\".")
                    .arg(parent.absoluteFilePath()));
            return;
        }
        if (info.exists()) {
            QMessageBox box(
                QMessageBox::Warning,
                QStringLiteral("Replace File?"),
                QStringLiteral("A file named \"%1\" already exists. Do you want to replace it?")
                    .arg(info.fileName()),
                QMessageBox::Cancel,
                this);
            QPushButton* replace =
                box.addButton(QStringLiteral("Replace"), QMessageBox::AcceptRole);
            box.setDefaultButton(QMessageBox::Cancel);
            box.exec();
            if (box.clickedButton() != replace) {
                return;
            }
        }
        picked.append(info.absoluteFilePath());
    } else {
        QString target = folder;
        const QStringList selected = files->selectedPaths();
        if (selected.size() == 1 && QFileInfo(selected.constFirst()).isDir()) {
            target = selected.constFirst();
        }
        if (!QFileInfo(target).isWritable()) {
            QMessageBox::warning(
                this,
                QStringLiteral("Cannot Save Here"),
                QStringLiteral("You do not have permission to save files in \"%1\".").arg(target));
            return;
        }
        // Existing files are never replaced: the new copies get "name (2).ext".
        QStringList taken;
        for (const QString& name : m_fileNames) {
            QString free = FileOps::uniqueName(target, QFileInfo(name).fileName());
            const auto [base, extension] = FileOps::splitName(free);
            for (int n = 2; taken.contains(free); ++n) {
                free = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(extension);
            }
            taken.append(free);
            picked.append(QDir(target).filePath(free));
        }
    }

    m_result = picked;
    accept();
}

bool FileChooserDialog::eventFilter(QObject* watched, QEvent* event) {
    const QEvent::Type type = event->type();
    if ((type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease ||
         type == QEvent::MouseButtonDblClick) &&
        watched->isWidgetType() && static_cast<QWidget*>(watched)->window() == this) {
        const Qt::MouseButton button = static_cast<QMouseEvent*>(event)->button();
        if (button == Qt::BackButton || button == Qt::ForwardButton) {
            if (type == QEvent::MouseButtonPress) {
                button == Qt::BackButton ? m_tab->goBack() : m_tab->goForward();
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}
