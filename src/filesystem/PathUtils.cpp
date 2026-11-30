#include "PathUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QUrl>

namespace PathUtils {

QString resolveLocation(const QString& input, const QString& basePath) {
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    QString path = trimmed;

    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        const QUrl url(path);
        if (!url.isValid() || !url.isLocalFile()) {
            return {};
        }
        path = url.toLocalFile();
    } else if (path.contains(QStringLiteral("://"))) {
        // Remote URLs (sftp://, smb://, ...) are not supported.
        return {};
    }

    if (path == QStringLiteral("~")) {
        path = QDir::homePath();
    } else if (path.startsWith(QStringLiteral("~/"))) {
        path = QDir::home().filePath(path.mid(2));
    }

    if (QDir::isRelativePath(path)) {
        const QString base = basePath.isEmpty() ? QDir::currentPath() : basePath;
        path = QDir(base).filePath(path);
    }

    return QDir::cleanPath(path);
}

QString directoryForArgument(const QString& argument, const QString& basePath) {
    const QString resolved = resolveLocation(argument, basePath);
    if (resolved.isEmpty()) {
        return {};
    }

    const QFileInfo info(resolved);
    if (info.isDir()) {
        return info.absoluteFilePath();
    }

    if (info.exists()) {
        return info.absolutePath();
    }

    return {};
}

bool isValidEntryName(const QString& name) {
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")) {
        return false;
    }

    return !name.contains(QLatin1Char('/')) && !name.contains(QChar(u'\0'));
}

} // namespace PathUtils
