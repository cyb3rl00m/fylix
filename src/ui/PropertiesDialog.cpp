#include "PropertiesDialog.h"

#include "platform/DesktopApps.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QStorageInfo>
#include <QThread>
#include <QVBoxLayout>
#include <cstring>
#include <dirent.h>
#include <grp.h>
#include <memory>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct Totals {
    qint64 bytes = 0;
    qint64 files = 0;
    qint64 folders = 0;
};

void count(const QByteArray& path, Totals& totals, const std::atomic_bool& cancel, bool top) {
    if (cancel.load(std::memory_order_relaxed)) {
        return;
    }
    struct stat status {};
    if (::lstat(path.constData(), &status) != 0) {
        return;
    }
    if (!S_ISDIR(status.st_mode)) {
        totals.bytes += S_ISREG(status.st_mode) ? status.st_size : 0;
        ++totals.files;
        return;
    }
    if (!top) {
        ++totals.folders;
    }
    DIR* dir = ::opendir(path.constData());
    if (dir == nullptr) {
        return;
    }
    while (const dirent* entry = ::readdir(dir)) {
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        count(path + '/' + entry->d_name, totals, cancel, false);
    }
    ::closedir(dir);
}

QString userName(uid_t uid) {
    const passwd* entry = ::getpwuid(uid);
    return entry != nullptr ? QString::fromLocal8Bit(entry->pw_name) : QString::number(uid);
}

QString groupName(gid_t gid) {
    const group* entry = ::getgrgid(gid);
    return entry != nullptr ? QString::fromLocal8Bit(entry->gr_name) : QString::number(gid);
}

QLabel* valueLabel(const QString& text, QWidget* parent, bool wrap = false) {
    auto* label = new QLabel(text, parent);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // Only long values (paths) wrap; wrapping labels report tall size hints
    // that would leave gaps in the dialog.
    label->setWordWrap(wrap);
    if (wrap) {
        label->setMinimumWidth(260);
    }
    return label;
}

QString sizeWithBytes(qint64 bytes) {
    const QLocale locale;
    if (bytes < 1024) {
        return bytes == 1 ? QStringLiteral("1 byte")
                          : QStringLiteral("%1 bytes").arg(locale.toString(bytes));
    }
    return QStringLiteral("%1 (%2 bytes)")
        .arg(locale.formattedDataSize(bytes, 1), locale.toString(bytes));
}

} // namespace

PropertiesDialog::PropertiesDialog(const QStringList& paths, QWidget* parent)
    : QDialog(parent), m_paths(paths) {
    setObjectName(QStringLiteral("propertiesDialog"));
    setMinimumWidth(420);

    const bool single = paths.size() == 1;
    const QFileInfo info(single ? paths.constFirst() : QString());
    const QLocale locale;
    static const QMimeDatabase database;

    setWindowTitle(
        single ? QStringLiteral("%1 — Properties")
                     .arg(info.fileName().isEmpty() ? info.absoluteFilePath() : info.fileName())
               : QStringLiteral("%1 Items — Properties").arg(paths.size()));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 20, 22, 16);
    layout->setSpacing(14);

    // Header: icon and name.
    auto* header = new QHBoxLayout;
    header->setSpacing(14);
    auto* iconLabel = new QLabel(this);
    QIcon icon;
    if (single) {
        static QFileIconProvider provider;
        const QString mime = DesktopApps::mimeTypeOf(info.absoluteFilePath());
        icon = info.isDir() ? QIcon::fromTheme(QStringLiteral("folder"),
                                               provider.icon(QFileIconProvider::Folder))
                            : QIcon::fromTheme(
                                  database.mimeTypeForName(mime).iconName(),
                                  QIcon::fromTheme(database.mimeTypeForName(mime).genericIconName(),
                                                   provider.icon(QFileIconProvider::File)));
    } else {
        icon = QIcon::fromTheme(QStringLiteral("document-multiple"),
                                QFileIconProvider().icon(QFileIconProvider::File));
    }
    iconLabel->setPixmap(icon.pixmap(48, 48));
    header->addWidget(iconLabel);
    auto* nameLabel =
        new QLabel(single ? (info.fileName().isEmpty() ? info.absoluteFilePath() : info.fileName())
                          : QStringLiteral("%1 items").arg(paths.size()),
                   this);
    nameLabel->setObjectName(QStringLiteral("propertiesName"));
    nameLabel->setWordWrap(true);
    nameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont nameFont = nameLabel->font();
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.25);
    nameFont.setWeight(QFont::DemiBold);
    nameLabel->setFont(nameFont);
    header->addWidget(nameLabel, 1);
    layout->addLayout(header);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(8);
    form->setLabelAlignment(Qt::AlignRight);

    struct stat status {};
    const bool haveStatus =
        single && ::lstat(QFile::encodeName(info.absoluteFilePath()).constData(), &status) == 0;

    if (single) {
        QString type;
        if (info.isSymLink()) {
            type = QStringLiteral("Link");
        } else if (info.isDir()) {
            type = QStringLiteral("Folder");
        } else {
            const QMimeType mime =
                database.mimeTypeForName(DesktopApps::mimeTypeOf(info.absoluteFilePath()));
            type = QStringLiteral("%1 (%2)").arg(mime.comment(), mime.name());
        }
        form->addRow(QStringLiteral("Type:"), valueLabel(type, this));
        if (info.isSymLink()) {
            form->addRow(QStringLiteral("Points to:"),
                         valueLabel(info.symLinkTarget(), this, true));
        }
        form->addRow(QStringLiteral("Location:"),
                     valueLabel(QDir::toNativeSeparators(info.absolutePath()), this, true));
        if (!info.isDir()) {
            const DesktopApp app =
                DesktopApps::defaultFor(DesktopApps::mimeTypeOf(info.absoluteFilePath()));
            if (app.isValid()) {
                form->addRow(QStringLiteral("Opens with:"), valueLabel(app.name, this));
            }
        }
    } else {
        form->addRow(
            QStringLiteral("Location:"),
            valueLabel(QDir::toNativeSeparators(QFileInfo(paths.constFirst()).absolutePath()),
                       this,
                       true));
    }

    m_sizeLabel = valueLabel(QString(), this);
    m_sizeLabel->setObjectName(QStringLiteral("propertiesSize"));
    form->addRow(QStringLiteral("Size:"), m_sizeLabel);
    m_containsLabel = valueLabel(QString(), this);
    const bool needsCount = !single || (info.isDir() && !info.isSymLink());
    if (needsCount) {
        form->addRow(QStringLiteral("Contains:"), m_containsLabel);
    } else {
        m_containsLabel->hide();
    }

    if (haveStatus) {
        const auto when = [&locale](const struct timespec& time) {
            return locale.toString(QDateTime::fromSecsSinceEpoch(time.tv_sec), QLocale::LongFormat);
        };
        const QDateTime birth = info.birthTime();
        if (birth.isValid()) {
            form->addRow(QStringLiteral("Created:"),
                         valueLabel(locale.toString(birth, QLocale::LongFormat), this));
        }
        form->addRow(QStringLiteral("Modified:"), valueLabel(when(status.st_mtim), this));
        form->addRow(QStringLiteral("Accessed:"), valueLabel(when(status.st_atim), this));
        form->addRow(QStringLiteral("Owner:"),
                     valueLabel(QStringLiteral("%1 (group %2)")
                                    .arg(userName(status.st_uid), groupName(status.st_gid)),
                                this));
    }

    if (single && info.isDir()) {
        const QStorageInfo storage(info.absoluteFilePath());
        if (storage.isValid() && storage.bytesTotal() > 0) {
            form->addRow(QStringLiteral("Free space:"),
                         valueLabel(QStringLiteral("%1 of %2 on %3")
                                        .arg(locale.formattedDataSize(storage.bytesAvailable(), 1),
                                             locale.formattedDataSize(storage.bytesTotal(), 1),
                                             storage.rootPath()),
                                    this));
        }
    }
    layout->addLayout(form);

    // Permissions (single items that are not symbolic links).
    if (haveStatus && !S_ISLNK(status.st_mode)) {
        m_originalMode = status.st_mode & 07777;
        m_permissionsEditable = ::geteuid() == 0 || ::geteuid() == status.st_uid;

        auto* title = new QLabel(QStringLiteral("Permissions"), this);
        title->setObjectName(QStringLiteral("sectionTitle"));
        layout->addWidget(title);

        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(18);
        grid->setVerticalSpacing(6);
        const QStringList columns = {QStringLiteral("Read"),
                                     QStringLiteral("Write"),
                                     S_ISDIR(status.st_mode) ? QStringLiteral("Open")
                                                             : QStringLiteral("Run")};
        const QStringList rows = {
            QStringLiteral("Owner"), QStringLiteral("Group"), QStringLiteral("Others")};
        for (int c = 0; c < 3; ++c) {
            auto* label = new QLabel(columns.at(c), this);
            label->setObjectName(QStringLiteral("hint"));
            grid->addWidget(label, 0, c + 1, Qt::AlignCenter);
        }
        for (int r = 0; r < 3; ++r) {
            grid->addWidget(new QLabel(rows.at(r), this), r + 1, 0);
            for (int c = 0; c < 3; ++c) {
                auto* box = new QCheckBox(this);
                const unsigned bit = 1U << ((2 - r) * 3 + (2 - c));
                box->setChecked((m_originalMode & bit) != 0);
                box->setEnabled(m_permissionsEditable);
                box->setObjectName(QStringLiteral("perm%1%2").arg(r).arg(c));
                m_permissions[r][c] = box;
                grid->addWidget(box, r + 1, c + 1, Qt::AlignCenter);
            }
        }
        grid->setColumnStretch(4, 1);
        layout->addLayout(grid);
        if (!m_permissionsEditable) {
            auto* note = new QLabel(QStringLiteral("Only %1 can change these permissions.")
                                        .arg(userName(status.st_uid)),
                                    this);
            note->setObjectName(QStringLiteral("hint"));
            layout->addWidget(note);
        }
    }

    layout->addStretch(1);
    auto* buttons =
        new QDialogButtonBox(m_permissionsEditable ? QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                                   : QDialogButtonBox::Close,
                             this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    if (needsCount) {
        startCounting();
    } else if (haveStatus) {
        m_sizeLabel->setText(S_ISREG(status.st_mode) ? sizeWithBytes(status.st_size)
                                                     : QStringLiteral("—"));
    }
}

PropertiesDialog::~PropertiesDialog() {
    if (m_counter != nullptr) {
        m_cancel = true;
        m_counter->wait();
        delete m_counter;
    }
}

QString PropertiesDialog::sizeText() const {
    return m_sizeLabel->text();
}

bool PropertiesDialog::isCounting() const noexcept {
    return m_counter != nullptr;
}

void PropertiesDialog::startCounting() {
    m_sizeLabel->setText(QStringLiteral("Calculating…"));
    auto totals = std::make_shared<Totals>();
    QList<QByteArray> encoded;
    for (const QString& path : m_paths) {
        encoded.append(QFile::encodeName(QDir::cleanPath(path)));
    }
    const bool multiple = m_paths.size() > 1;

    m_counter = QThread::create([this, totals, encoded, multiple]() {
        for (const QByteArray& path : encoded) {
            // For several items, a selected folder counts as one folder.
            struct stat status {};
            if (multiple && ::lstat(path.constData(), &status) == 0 && S_ISDIR(status.st_mode)) {
                ++totals->folders;
            }
            count(path, *totals, m_cancel, true);
        }
    });
    connect(m_counter, &QThread::finished, this, [this, totals]() {
        m_counter->wait();
        delete m_counter;
        m_counter = nullptr;
        m_sizeLabel->setText(sizeWithBytes(totals->bytes));
        const auto plural = [](qint64 n, const char* one, const char* many) {
            return n == 1 ? QStringLiteral("1 %1").arg(QLatin1String(one))
                          : QStringLiteral("%1 %2").arg(QLocale().toString(n), QLatin1String(many));
        };
        m_containsLabel->setText(QStringLiteral("%1, %2").arg(
            plural(totals->files, "file", "files"), plural(totals->folders, "folder", "folders")));
    });
    m_counter->start();
}

void PropertiesDialog::applyPermissions() {
    if (!m_permissionsEditable || m_paths.size() != 1 || m_permissions[0][0] == nullptr) {
        return;
    }
    unsigned mode = m_originalMode & ~0777U;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (m_permissions[r][c]->isChecked()) {
                mode |= 1U << ((2 - r) * 3 + (2 - c));
            }
        }
    }
    if (mode == m_originalMode) {
        return;
    }
    if (::chmod(QFile::encodeName(m_paths.constFirst()).constData(), static_cast<mode_t>(mode)) !=
        0) {
        QMessageBox::warning(this,
                             QStringLiteral("Permissions Not Changed"),
                             QString::fromLocal8Bit(std::strerror(errno)));
    }
}

void PropertiesDialog::done(int result) {
    if (result == QDialog::Accepted) {
        applyPermissions();
    }
    QDialog::done(result);
}
