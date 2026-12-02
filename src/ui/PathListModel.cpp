#include "PathListModel.h"

#include "ui/Icons.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QSet>
#include <QUrl>
#include <sys/stat.h>

void PathListModel::clear() {
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

void PathListModel::append(const QList<Search::Result>& results) {
    if (results.isEmpty()) {
        return;
    }
    beginInsertRows(
        {}, static_cast<int>(m_rows.size()), static_cast<int>(m_rows.size() + results.size() - 1));
    m_rows += results;
    endInsertRows();
}

void PathListModel::setPaths(const QStringList& paths) {
    QList<Search::Result> rows;
    for (const QString& path : paths) {
        struct stat status {};
        if (::stat(QFile::encodeName(path).constData(), &status) != 0) {
            continue;
        }
        Search::Result result;
        result.path = path;
        result.isDir = S_ISDIR(status.st_mode);
        result.size = S_ISREG(status.st_mode) ? status.st_size : 0;
        result.modified = QDateTime::fromSecsSinceEpoch(status.st_mtim.tv_sec);
        rows.append(result);
    }
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void PathListModel::removeMissing() {
    for (int row = static_cast<int>(m_rows.size()) - 1; row >= 0; --row) {
        const QFileInfo info(m_rows.at(row).path);
        if (!info.exists() && !info.isSymLink()) {
            beginRemoveRows({}, row, row);
            m_rows.removeAt(row);
            endRemoveRows();
        }
    }
}

QString PathListModel::pathAt(int row) const {
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).path : QString();
}

bool PathListModel::isDirAt(int row) const {
    return row >= 0 && row < m_rows.size() && m_rows.at(row).isDir;
}

int PathListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int PathListModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QIcon PathListModel::iconFor(const Search::Result& result) const {
    static const QMimeDatabase database;
    if (result.isDir) {
        static const QIcon folder =
            QIcon::fromTheme(QStringLiteral("folder"), Icons::icon(Icons::Name::Folder));
        return folder;
    }
    // By name only: reading file contents for icons would make lists slow.
    const QMimeType mime = database.mimeTypeForFile(result.path, QMimeDatabase::MatchExtension);
    auto it = m_iconCache.constFind(mime.name());
    if (it == m_iconCache.constEnd()) {
        it = m_iconCache.insert(mime.name(),
                                QIcon::fromTheme(mime.iconName(),
                                                 QIcon::fromTheme(mime.genericIconName(),
                                                                  Icons::icon(Icons::Name::File))));
    }
    return *it;
}

QVariant PathListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size()) {
        return {};
    }
    const Search::Result& row = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case NameColumn:
            return QFileInfo(row.path).fileName().isEmpty() ? row.path
                                                            : QFileInfo(row.path).fileName();
        case LocationColumn: {
            const QString folder = QFileInfo(row.path).absolutePath();
            const QString home = QDir::homePath();
            return folder.startsWith(home) ? QStringLiteral("~") + folder.mid(home.size()) : folder;
        }
        case SizeColumn:
            return row.isDir ? QString() : QLocale().formattedDataSize(row.size, 1);
        case ModifiedColumn:
            return QLocale().toString(row.modified, QStringLiteral("d MMM yyyy, HH:mm"));
        }
        break;
    case Qt::DecorationRole:
        if (index.column() == NameColumn) {
            return iconFor(row);
        }
        break;
    case Qt::ToolTipRole:
        return row.path;
    case Qt::TextAlignmentRole:
        if (index.column() == SizeColumn) {
            return int(Qt::AlignRight | Qt::AlignVCenter);
        }
        break;
    default:
        break;
    }
    return {};
}

QVariant PathListModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case NameColumn:
        return QStringLiteral("Name");
    case LocationColumn:
        return QStringLiteral("Location");
    case SizeColumn:
        return QStringLiteral("Size");
    case ModifiedColumn:
        return QStringLiteral("Modified");
    }
    return {};
}

void PathListModel::sort(int column, Qt::SortOrder order) {
    emit layoutAboutToBeChanged();
    const auto lessThan = [column](const Search::Result& a, const Search::Result& b) {
        switch (column) {
        case LocationColumn:
            return QFileInfo(a.path).absolutePath().localeAwareCompare(
                       QFileInfo(b.path).absolutePath()) < 0;
        case SizeColumn:
            return a.size < b.size;
        case ModifiedColumn:
            return a.modified < b.modified;
        default:
            return QFileInfo(a.path).fileName().localeAwareCompare(QFileInfo(b.path).fileName()) <
                   0;
        }
    };
    std::stable_sort(m_rows.begin(),
                     m_rows.end(),
                     [&lessThan, order](const Search::Result& a, const Search::Result& b) {
                         return order == Qt::AscendingOrder ? lessThan(a, b) : lessThan(b, a);
                     });
    emit layoutChanged();
}

Qt::ItemFlags PathListModel::flags(const QModelIndex& index) const {
    return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled
                           : Qt::NoItemFlags;
}

QStringList PathListModel::mimeTypes() const {
    return {QStringLiteral("text/uri-list")};
}

QMimeData* PathListModel::mimeData(const QModelIndexList& indexes) const {
    QList<QUrl> urls;
    QSet<int> rows;
    for (const QModelIndex& index : indexes) {
        if (!rows.contains(index.row())) {
            rows.insert(index.row());
            urls.append(QUrl::fromLocalFile(pathAt(index.row())));
        }
    }
    auto* data = new QMimeData;
    data->setUrls(urls);
    return data;
}
