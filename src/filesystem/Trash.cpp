#include "Trash.h"

#include "FileOperations.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTextStream>
#include <QUrl>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace Trash {
namespace {

QString homeTrash() {
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                           QStringLiteral("/Trash"));
}

// The Trash folder (with files/ and info/) that contains a trashed item.
QString trashRootOf(const QString& trashedPath) {
    return QFileInfo(QFileInfo(trashedPath).absolutePath()).absolutePath();
}

QString infoFileOf(const QString& trashedPath) {
    return trashRootOf(trashedPath) + QStringLiteral("/info/") + QFileInfo(trashedPath).fileName() +
           QStringLiteral(".trashinfo");
}

} // namespace

QString filesPath() {
    return homeTrash() + QStringLiteral("/files");
}

QStringList trashDirectories() {
    QStringList directories{homeTrash()};
    const QString uid = QString::number(::getuid());
    for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
        const QString root = storage.rootPath();
        for (const QString& candidate :
             {root + QStringLiteral("/.Trash/") + uid, root + QStringLiteral("/.Trash-") + uid}) {
            const QString clean = QDir::cleanPath(candidate);
            if (QFileInfo(clean + QStringLiteral("/files")).isDir() &&
                !directories.contains(clean)) {
                directories.append(clean);
            }
        }
    }
    return directories;
}

QStringList itemsToEmpty() {
    QStringList items;
    for (const QString& directory : trashDirectories()) {
        for (const char* sub : {"/files", "/info", "/expunged"}) {
            const QDir dir(directory + QLatin1String(sub));
            for (const QString& name : dir.entryList(QDir::AllEntries | QDir::Hidden |
                                                     QDir::System | QDir::NoDotAndDotDot)) {
                items.append(dir.filePath(name));
            }
        }
        // Dolphin's cached sizes are now wrong.
        QFile::remove(directory + QStringLiteral("/directorysizes"));
    }
    return items;
}

bool isTrashFolder(const QString& path) {
    // Decided from the path alone, so it is cheap enough for every menu.
    const QString clean = QDir::cleanPath(path);
    if (clean == filesPath()) {
        return true;
    }
    if (!clean.endsWith(QLatin1String("/files"))) {
        return false;
    }
    const QString root = QFileInfo(clean).absolutePath();
    const QString name = QFileInfo(root).fileName();
    const QString uid = QString::number(::getuid());
    return name == QStringLiteral(".Trash-") + uid ||
           (name == uid &&
            QFileInfo(QFileInfo(root).absolutePath()).fileName() == QLatin1String(".Trash"));
}

bool isTrashedItem(const QString& path) {
    return isTrashFolder(QFileInfo(path).absolutePath());
}

bool isEmpty() {
    for (const QString& directory : trashDirectories()) {
        if (!QDir(directory + QStringLiteral("/files"))
                 .isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            return false;
        }
    }
    return true;
}

QString originalPath(const QString& trashedPath) {
    QFile file(infoFileOf(trashedPath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (!line.startsWith(QLatin1String("Path="))) {
            continue;
        }
        // Percent-encoded; relative paths are relative to the drive's top folder.
        const QString path = QUrl::fromPercentEncoding(line.mid(5).toUtf8());
        if (QFileInfo(path).isAbsolute()) {
            return QDir::cleanPath(path);
        }
        const QString root = trashRootOf(trashedPath);
        // root is <topdir>/.Trash-UID or <topdir>/.Trash/UID.
        QString topDirectory = QFileInfo(root).absolutePath();
        if (QFileInfo(topDirectory).fileName() == QLatin1String(".Trash")) {
            topDirectory = QFileInfo(topDirectory).absolutePath();
        }
        return QDir::cleanPath(topDirectory + QLatin1Char('/') + path);
    }
    return {};
}

QStringList restore(const QStringList& trashedPaths, QStringList* restored) {
    QStringList errors;
    for (const QString& trashed : trashedPaths) {
        const QString name = QFileInfo(trashed).fileName();
        const QString original = originalPath(trashed);
        if (original.isEmpty()) {
            errors.append(QStringLiteral("%1: the original location is unknown").arg(name));
            continue;
        }
        const QFileInfo target(original);
        if (!QDir().mkpath(target.absolutePath())) {
            errors.append(
                QStringLiteral("%1: cannot recreate %2").arg(name, target.absolutePath()));
            continue;
        }
        const QString destination = target.absolutePath() + QLatin1Char('/') +
                                    FileOps::uniqueName(target.absolutePath(), target.fileName());
        if (::rename(QFile::encodeName(trashed).constData(),
                     QFile::encodeName(destination).constData()) != 0) {
            if (errno != EXDEV) {
                errors.append(QStringLiteral("%1: %2").arg(
                    name, QString::fromLocal8Bit(std::strerror(errno))));
                continue;
            }
            // Trash on another drive than the original folder: copy back.
            const std::atomic_bool cancel{false};
            const FileOps::Result result =
                FileOps::transfer({FileOps::Item{trashed, destination, FileOps::Conflict::None}},
                                  FileOps::Mode::Move,
                                  cancel);
            if (!result.errors.isEmpty()) {
                errors += result.errors;
                continue;
            }
        }
        QFile::remove(infoFileOf(trashed));
        if (restored != nullptr) {
            restored->append(destination);
        }
    }
    return errors;
}

} // namespace Trash
