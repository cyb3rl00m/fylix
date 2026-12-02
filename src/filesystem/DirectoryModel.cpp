#include "DirectoryModel.h"

#include "ui/Icons.h"

#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QIcon>
#include <QMimeDatabase>
#include <QMimeType>
#include <sys/stat.h>

namespace {
// Qt's default provider determines icons and the "Type" column by reading the
// start of each file. Opening a FIFO, a character device or many /proc files
// for reading blocks indefinitely, which froze the directory loader (and, in
// /proc, the GUI thread). This provider looks only at the file name and
// metadata, never at the contents.
class MetadataOnlyIconProvider final : public QFileIconProvider {
  public:
    QIcon icon(IconType type) const override {
        return QFileIconProvider::icon(type);
    }

    QIcon icon(const QFileInfo& info) const override {
        // Without an icon theme (common on minimal window-manager setups) use
        // Fylix's own line icons instead of Qt's dated built-in pixmaps.
        static const bool haveTheme = QIcon::hasThemeIcon(QStringLiteral("folder"));
        static const QIcon folderIcon = haveTheme ? QIcon::fromTheme(QStringLiteral("folder"))
                                                  : Icons::icon(Icons::Name::Folder);
        static const QIcon fileIcon = haveTheme ? QIcon::fromTheme(QStringLiteral("text-x-generic"),
                                                                   Icons::icon(Icons::Name::File))
                                                : Icons::icon(Icons::Name::File);

        if (info.isDir()) {
            return folderIcon;
        }
        if (!haveTheme || !isRegularFile(info)) {
            return fileIcon;
        }

        const QMimeType mimeType = mimeTypeFor(info);
        return QIcon::fromTheme(mimeType.iconName(),
                                QIcon::fromTheme(mimeType.genericIconName(), fileIcon));
    }

    QString type(const QFileInfo& info) const override {
        if (info.isDir()) {
            return QStringLiteral("Folder");
        }

        if (!isRegularFile(info)) {
            return QStringLiteral("Special file");
        }

        return mimeTypeFor(info).comment();
    }

  private:
    static bool isRegularFile(const QFileInfo& info) {
        // QFileInfo does not distinguish FIFOs, sockets and device nodes from
        // regular files, so check the type bits directly. stat() never opens
        // the file, so it cannot block on a pipe.
        struct stat status {};
        if (::stat(QFile::encodeName(info.absoluteFilePath()).constData(), &status) != 0) {
            return false;
        }
        return S_ISREG(status.st_mode);
    }

    static QMimeType mimeTypeFor(const QFileInfo& info) {
        static const QMimeDatabase database;
        return database.mimeTypeForFile(info.fileName(), QMimeDatabase::MatchExtension);
    }
};

QFileIconProvider* sharedIconProvider() {
    // Deliberately never destroyed: the model's gatherer thread may still use
    // it while a DirectoryModel is being torn down.
    static auto* provider = new MetadataOnlyIconProvider;
    return provider;
}
} // namespace

DirectoryModel::DirectoryModel(QObject* parent) : QFileSystemModel(parent) {
    // File operations go through FileBrowser, which validates names and asks for
    // confirmation. A writable QFileSystemModel would additionally allow inline
    // renames and silent drag-and-drop moves that bypass those checks.
    setReadOnly(true);
    setIconProvider(sharedIconProvider());
    setNameFilterDisables(true);
    updateFilters();
}

bool DirectoryModel::showHidden() const noexcept {
    return m_showHidden;
}

void DirectoryModel::setShowHidden(bool enabled) {
    if (m_showHidden == enabled) {
        return;
    }

    m_showHidden = enabled;
    updateFilters();
}

void DirectoryModel::refreshDirectory(const QString& path) {
    const QModelIndex currentIndex = index(path);
    if (currentIndex.isValid()) {
        const QString currentPath = filePath(currentIndex);
        setRootPath(QString());
        setRootPath(currentPath);
        return;
    }

    setRootPath(path);
}

QString DirectoryModel::pathForIndex(const QModelIndex& modelIndex) const {
    if (!modelIndex.isValid()) {
        return {};
    }

    return filePath(modelIndex);
}

bool DirectoryModel::isDirectory(const QModelIndex& modelIndex) const {
    if (!modelIndex.isValid()) {
        return false;
    }

    return fileInfo(modelIndex).isDir();
}

void DirectoryModel::setBaseFilters(QDir::Filters filters) {
    m_baseFilters = filters;
    updateFilters();
}

void DirectoryModel::updateFilters() {
    QDir::Filters filters = m_baseFilters | QDir::NoDotAndDotDot;

    if (m_showHidden) {
        filters |= QDir::Hidden | QDir::System;
    }

    setFilter(filters);
}
