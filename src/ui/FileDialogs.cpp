#include "FileDialogs.h"

#include "filesystem/Jobs.h"
#include "filesystem/Trash.h"
#include "platform/Network.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPointer>
#include <QPushButton>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QVBoxLayout>

namespace {
QString describe(const QString& path) {
    const QFileInfo info(path);
    const QLocale locale;
    const QString when = locale.toString(info.lastModified(), QLocale::ShortFormat);
    if (info.isDir() && !info.isSymLink()) {
        return QStringLiteral("Folder, modified %1").arg(when);
    }
    return QStringLiteral("%1, modified %2").arg(locale.formattedDataSize(info.size(), 1), when);
}

QLabel* mutedLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("hint"));
    label->setWordWrap(true);
    return label;
}
} // namespace

// --- ConflictDialog ----------------------------------------------------------

ConflictDialog::ConflictDialog(const FileOps::Item& item, int remainingConflicts, QWidget* parent)
    : QDialog(parent) {
    setObjectName(QStringLiteral("conflictDialog"));
    setWindowTitle(QStringLiteral("Item Already Exists"));

    const QFileInfo target(item.target);
    const bool folders = QFileInfo(item.source).isDir() && target.isDir();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);

    auto* title = new QLabel(QStringLiteral("<b>\"%1\" already exists in \"%2\".</b>")
                                 .arg(target.fileName().toHtmlEscaped(),
                                      QFileInfo(target.absolutePath()).fileName().toHtmlEscaped()),
                             this);
    title->setWordWrap(true);
    layout->addWidget(title);

    auto* form = new QFormLayout;
    form->addRow(QStringLiteral("Existing:"), mutedLabel(describe(item.target), this));
    form->addRow(QStringLiteral("New:"), mutedLabel(describe(item.source), this));
    layout->addLayout(form);

    if (folders) {
        layout->addWidget(mutedLabel(
            QStringLiteral("Merging copies the new folder's contents into the existing folder, "
                           "replacing files that have the same name."),
            this));
    }

    m_applyToAll = new QCheckBox(
        QStringLiteral("Do this for the other %1 conflicts").arg(remainingConflicts), this);
    m_applyToAll->setVisible(remainingConflicts > 0);
    layout->addWidget(m_applyToAll);

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* replace =
        buttons->addButton(folders ? QStringLiteral("Merge") : QStringLiteral("Replace"),
                           QDialogButtonBox::AcceptRole);
    QPushButton* keepBoth =
        buttons->addButton(QStringLiteral("Keep Both"), QDialogButtonBox::AcceptRole);
    QPushButton* skip = buttons->addButton(QStringLiteral("Skip"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    keepBoth->setDefault(true);
    layout->addWidget(buttons);

    connect(replace, &QPushButton::clicked, this, [this]() {
        m_decision = FileOps::Conflict::Replace;
        accept();
    });
    connect(keepBoth, &QPushButton::clicked, this, [this]() {
        m_decision = FileOps::Conflict::KeepBoth;
        accept();
    });
    connect(skip, &QPushButton::clicked, this, [this]() {
        m_decision = FileOps::Conflict::Skip;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

FileOps::Conflict ConflictDialog::decision() const noexcept {
    return m_decision;
}

bool ConflictDialog::applyToAll() const {
    // isHidden(): the dialog itself is already closed when this is asked.
    return !m_applyToAll->isHidden() && m_applyToAll->isChecked();
}

bool ConflictDialog::resolveAll(QList<FileOps::Item>& items, QWidget* parent) {
    int remaining = 0;
    for (const FileOps::Item& item : items) {
        if (item.conflict == FileOps::Conflict::Ask) {
            ++remaining;
        }
    }

    std::optional<FileOps::Conflict> forAll;
    for (FileOps::Item& item : items) {
        if (item.conflict != FileOps::Conflict::Ask) {
            continue;
        }
        --remaining;
        if (forAll.has_value()) {
            FileOps::resolve(item, *forAll);
            continue;
        }
        ConflictDialog dialog(item, remaining, parent);
        if (dialog.exec() != QDialog::Accepted) {
            return false;
        }
        FileOps::resolve(item, dialog.decision());
        if (dialog.applyToAll()) {
            forAll = dialog.decision();
        }
    }
    return true;
}

// --- CompressDialog ----------------------------------------------------------

CompressDialog::CompressDialog(const QString& suggestedName,
                               const QString& directory,
                               QWidget* parent)
    : QDialog(parent), m_directory(directory) {
    setObjectName(QStringLiteral("compressDialog"));
    setWindowTitle(QStringLiteral("Compress"));
    setMinimumWidth(420);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(12);

    auto* form = new QFormLayout;
    form->setSpacing(10);

    m_name = new QLineEdit(suggestedName, this);
    m_name->setObjectName(QStringLiteral("archiveName"));
    form->addRow(QStringLiteral("Name:"), m_name);

    m_format = new QComboBox(this);
    m_format->setObjectName(QStringLiteral("archiveFormat"));
    for (const Archive::Format format : Archive::availableFormats()) {
        m_format->addItem(Archive::label(format), static_cast<int>(format));
    }
    form->addRow(QStringLiteral("Format:"), m_format);

    m_password = new QLineEdit(this);
    m_password->setObjectName(QStringLiteral("archivePassword"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("Optional"));
    form->addRow(QStringLiteral("Password:"), m_password);

    auto* where = new QWidget(this);
    auto* whereLayout = new QHBoxLayout(where);
    whereLayout->setContentsMargins(0, 0, 0, 0);
    m_directoryLabel = new QLabel(where);
    m_directoryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* browse = new QPushButton(QStringLiteral("Change…"), where);
    whereLayout->addWidget(m_directoryLabel, 1);
    whereLayout->addWidget(browse);
    form->addRow(QStringLiteral("Save in:"), where);
    layout->addLayout(form);

    m_hint = mutedLabel(QString(), this);
    layout->addWidget(m_hint);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Compress"));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString chosen =
            QFileDialog::getExistingDirectory(this, QStringLiteral("Save Archive In"), m_directory);
        if (!chosen.isEmpty()) {
            m_directory = chosen;
            updateState();
        }
    });
    connect(m_format, &QComboBox::currentIndexChanged, this, [this]() { updateState(); });
    connect(m_name, &QLineEdit::textChanged, this, [this, buttons]() {
        buttons->button(QDialogButtonBox::Ok)
            ->setEnabled(!m_name->text().trimmed().isEmpty() &&
                         !m_name->text().contains(QLatin1Char('/')));
    });
    m_name->selectAll();
    updateState();
}

void CompressDialog::updateState() {
    m_directoryLabel->setText(QDir::toNativeSeparators(m_directory));
    const bool passwordAllowed = m_format->count() > 0 && Archive::supportsPassword(format());
    m_password->setEnabled(passwordAllowed);
    if (!passwordAllowed) {
        m_password->clear();
    }
    m_hint->setText(
        m_format->count() == 0
            ? QStringLiteral("No archive tool is installed. Install libarchive (bsdtar) or 7zip.")
        : passwordAllowed
            ? QStringLiteral("With a password, the contents are encrypted with AES-256.")
            : QStringLiteral("Passwords need ZIP or 7Z and the 7zip package."));
}

QString CompressDialog::archivePath() const {
    QString name = m_name->text().trimmed();
    const QString extension = Archive::extension(format());
    if (!name.endsWith(extension, Qt::CaseInsensitive)) {
        name += extension;
    }
    return QDir(m_directory).filePath(name);
}

Archive::Format CompressDialog::format() const {
    return static_cast<Archive::Format>(m_format->currentData().toInt());
}

QString CompressDialog::password() const {
    return m_password->isEnabled() ? m_password->text() : QString();
}

// --- OpenWithDialog ----------------------------------------------------------

OpenWithDialog::OpenWithDialog(const QStringList& paths, QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("openWithDialog"));
    setWindowTitle(QStringLiteral("Open With"));
    resize(440, 520);

    m_mimeType = paths.isEmpty() ? QString() : DesktopApps::mimeTypeOf(paths.constFirst());
    static const QMimeDatabase database;
    const QString typeName = database.mimeTypeForName(m_mimeType).comment();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);

    const QString subject =
        paths.size() == 1 ? QStringLiteral("\"%1\"").arg(QFileInfo(paths.constFirst()).fileName())
                          : QStringLiteral("%1 files").arg(paths.size());
    auto* title = new QLabel(
        QStringLiteral("Choose an application to open %1").arg(subject.toHtmlEscaped()), this);
    title->setWordWrap(true);
    layout->addWidget(title);

    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("appSearch"));
    m_search->setPlaceholderText(QStringLiteral("Search applications"));
    m_search->setClearButtonEnabled(true);
    layout->addWidget(m_search);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("appList"));
    m_list->setIconSize(QSize(24, 24));
    m_list->setUniformItemSizes(true);
    layout->addWidget(m_list, 1);

    // Suitable apps first, then everything else.
    QStringList listed;
    for (const DesktopApp& app : DesktopApps::forFiles(paths)) {
        auto* item = new QListWidgetItem(app.icon(), app.name, m_list);
        item->setData(Qt::UserRole, app.id);
        QFont font = item->font();
        font.setBold(true);
        item->setFont(font);
        listed.append(app.id);
    }
    for (const DesktopApp& app : DesktopApps::all()) {
        if (!listed.contains(app.id)) {
            auto* item = new QListWidgetItem(app.icon(), app.name, m_list);
            item->setData(Qt::UserRole, app.id);
        }
    }
    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
    }

    m_command = new QLineEdit(this);
    m_command->setObjectName(QStringLiteral("customCommand"));
    m_command->setPlaceholderText(QStringLiteral("Or type a command, e.g. gimp"));
    layout->addWidget(m_command);

    m_remember = new QCheckBox(
        typeName.isEmpty() ? QStringLiteral("Always use this application")
                           : QStringLiteral("Always use this application for %1").arg(typeName),
        this);
    m_remember->setObjectName(QStringLiteral("rememberChoice"));
    m_remember->setEnabled(!m_mimeType.isEmpty());
    layout->addWidget(m_remember);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(m_search, &QLineEdit::textChanged, this, &OpenWithDialog::filter);
    connect(m_command, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_remember->setEnabled(text.trimmed().isEmpty() && !m_mimeType.isEmpty());
    });
    m_search->setFocus();
}

void OpenWithDialog::filter(const QString& text) {
    QListWidgetItem* firstVisible = nullptr;
    for (int row = 0; row < m_list->count(); ++row) {
        QListWidgetItem* item = m_list->item(row);
        const bool visible =
            text.isEmpty() || item->text().contains(text, Qt::CaseInsensitive) ||
            item->data(Qt::UserRole).toString().contains(text, Qt::CaseInsensitive);
        item->setHidden(!visible);
        if (visible && firstVisible == nullptr) {
            firstVisible = item;
        }
    }
    if (m_list->currentItem() == nullptr || m_list->currentItem()->isHidden()) {
        m_list->setCurrentItem(firstVisible);
    }
}

DesktopApp OpenWithDialog::selectedApp() const {
    const QListWidgetItem* item = m_list->currentItem();
    if (item == nullptr || item->isHidden()) {
        return {};
    }
    return DesktopApps::byId(item->data(Qt::UserRole).toString());
}

QString OpenWithDialog::customCommand() const {
    return m_command->text().trimmed();
}

bool OpenWithDialog::rememberChoice() const {
    return m_remember->isEnabled() && m_remember->isChecked();
}

QString OpenWithDialog::mimeType() const {
    return m_mimeType;
}

// --- NetworkDialog -----------------------------------------------------------

NetworkDialog::NetworkDialog(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("networkDialog"));
    setWindowTitle(QStringLiteral("Connect to Server"));
    setMinimumWidth(460);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(12);

    auto* intro = new QLabel(
        QStringLiteral("Open a Windows/Samba share, an SFTP server, FTP, WebDAV or NFS."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* form = new QFormLayout;
    form->setSpacing(10);
    m_address = new QComboBox(this);
    m_address->setObjectName(QStringLiteral("serverAddress"));
    m_address->setEditable(true);
    m_address->lineEdit()->setPlaceholderText(
        QStringLiteral("smb://nas/share  ·  sftp://user@host  ·  \\\\pc\\share"));
    for (const Network::Place& place : Network::savedPlaces()) {
        m_address->addItem(place.label, place.url);
    }
    m_address->setCurrentIndex(-1);
    form->addRow(QStringLiteral("Address:"), m_address);
    m_user = new QLineEdit(this);
    m_user->setObjectName(QStringLiteral("serverUser"));
    m_user->setPlaceholderText(QStringLiteral("Optional"));
    form->addRow(QStringLiteral("User name:"), m_user);
    m_password = new QLineEdit(this);
    m_password->setObjectName(QStringLiteral("serverPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("Optional, never saved"));
    form->addRow(QStringLiteral("Password:"), m_password);
    layout->addLayout(form);

    m_save = new QCheckBox(QStringLiteral("Add to the sidebar"), this);
    m_save->setObjectName(QStringLiteral("serverSave"));
    m_save->setChecked(true);
    layout->addWidget(m_save);

    const QStringList helpers = Network::availableHelpers();
    m_status = mutedLabel(
        helpers.isEmpty()
            ? QStringLiteral("No network helper found. Install kio-fuse (KDE), gvfs (GNOME) or "
                             "sshfs (SFTP only).")
            : QStringLiteral("Looking for servers on your network…"),
        this);
    layout->addWidget(m_status);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Connect"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Choosing a found server fills in its address.
    connect(m_address, &QComboBox::activated, this, [this](int index) {
        const QString url = m_address->itemData(index).toString();
        if (!url.isEmpty()) {
            m_address->setEditText(url);
        }
    });

    QPointer<NetworkDialog> self(this);
    QThreadPool::globalInstance()->start([self]() {
        const QList<Network::Place> found = Network::discoverServers();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, found]() {
            if (self == nullptr) {
                return;
            }
            for (const Network::Place& place : found) {
                if (self->m_address->findData(place.url) < 0) {
                    self->m_address->addItem(place.label, place.url);
                }
            }
            if (QStandardPaths::findExecutable(QStringLiteral("avahi-browse")).isEmpty()) {
                self->m_status->setText(QStringLiteral(
                    "Type an address. (Install avahi to find servers automatically.)"));
            } else if (!Network::availableHelpers().isEmpty()) {
                self->m_status->setText(
                    found.isEmpty()
                        ? QStringLiteral("No servers announced themselves on your network.")
                        : QStringLiteral("Found %1 on your network: pick from the list.")
                              .arg(found.size() == 1
                                       ? QStringLiteral("1 server")
                                       : QStringLiteral("%1 servers").arg(found.size())));
            }
        });
    });
}

QString NetworkDialog::url() const {
    const QString text = m_address->currentText().trimmed();
    const int index = m_address->findText(text);
    const QString stored = index >= 0 ? m_address->itemData(index).toString() : QString();
    return Network::normalizeUrl(stored.isEmpty() ? text : stored);
}

QString NetworkDialog::label() const {
    const QUrl parsed(url());
    const QString path = parsed.path(QUrl::FullyDecoded).section(QLatin1Char('/'), 1, 1);
    return path.isEmpty() ? parsed.host() : QStringLiteral("%1 on %2").arg(path, parsed.host());
}

QString NetworkDialog::user() const {
    return m_user->text().trimmed();
}

QString NetworkDialog::password() const {
    return m_password->text();
}

bool NetworkDialog::saveToSidebar() const {
    return m_save->isChecked();
}

void NetworkDialog::done(int result) {
    if (result == QDialog::Accepted && url().isEmpty()) {
        m_status->setText(
            QStringLiteral("Enter an address such as smb://server/share or sftp://user@host."));
        m_address->setFocus();
        return;
    }
    QDialog::done(result);
}

// --- helpers -----------------------------------------------------------------

namespace FileDialogs {

QString askPassword(QWidget* parent, const QString& archiveName, bool wrongPassword) {
    bool accepted = false;
    const QString label =
        wrongPassword ? QStringLiteral("The password was wrong. Enter the password for \"%1\":")
                            .arg(archiveName)
                      : QStringLiteral("\"%1\" is protected. Enter its password:").arg(archiveName);
    const QString password = QInputDialog::getText(parent,
                                                   QStringLiteral("Password Required"),
                                                   label,
                                                   QLineEdit::Password,
                                                   QString(),
                                                   &accepted);
    return accepted ? password : QString();
}

bool emptyTrash(QWidget* parent) {
    const QStringList items = Trash::itemsToEmpty();
    qsizetype count = 0;
    for (const QString& item : items) {
        count += item.contains(QLatin1String("/files/")) ? 1 : 0;
    }
    if (count == 0) {
        QMessageBox::information(
            parent, QStringLiteral("Empty Trash"), QStringLiteral("The Trash is already empty."));
        return false;
    }
    QMessageBox box(
        QMessageBox::Warning,
        QStringLiteral("Empty Trash"),
        count == 1 ? QStringLiteral("Permanently delete the item in the Trash?")
                   : QStringLiteral("Permanently delete all %1 items in the Trash?").arg(count),
        QMessageBox::Cancel,
        parent);
    box.setInformativeText(QStringLiteral("This cannot be undone."));
    QPushButton* empty = box.addButton(QStringLiteral("Empty Trash"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != empty) {
        return false;
    }
    auto* job = new DeleteJob(items);
    job->setTitle(QStringLiteral("Emptying the Trash"));
    JobManager::instance().start(job);
    return true;
}

} // namespace FileDialogs
