#include "FileOperations.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRandomGenerator>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FileOps {
namespace {

QByteArray encode(const QString& path) {
    return QFile::encodeName(path);
}

QString decode(const char* name) {
    return QFile::decodeName(QByteArray(name));
}

QString errorText(int error) {
    return QString::fromLocal8Bit(std::strerror(error));
}

QString displayName(const QString& path) {
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

bool lstatPath(const QString& path, struct stat& status) {
    return ::lstat(encode(path).constData(), &status) == 0;
}

QStringList childNames(const QString& directory, int& error) {
    QStringList names;
    error = 0;
    DIR* dir = ::opendir(encode(directory).constData());
    if (dir == nullptr) {
        error = errno;
        return names;
    }
    while (const dirent* entry = ::readdir(dir)) {
        if (std::strcmp(entry->d_name, ".") == 0 || std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        names.append(decode(entry->d_name));
    }
    ::closedir(dir);
    return names;
}

class Context {
  public:
    Context(const std::atomic_bool& cancel, const ProgressCallback& callback, QStringList& errors)
        : m_cancel(cancel), m_callback(callback), m_errors(errors) {
        m_timer.start();
    }

    [[nodiscard]] bool cancelled() const {
        return m_cancel.load(std::memory_order_relaxed);
    }

    void fail(const QString& path, const QString& reason) {
        m_errors.append(QStringLiteral("%1: %2").arg(displayName(path), reason));
    }

    void setTotal(qint64 total) {
        m_progress.totalBytes = total;
    }

    void advance(qint64 bytes, const QString& name) {
        m_progress.doneBytes += bytes;
        m_progress.currentName = name;
        if (m_callback && m_timer.elapsed() >= 50) {
            m_timer.restart();
            m_callback(m_progress);
        }
    }

    void finish() {
        if (m_callback) {
            m_progress.doneBytes = qMax(m_progress.doneBytes, m_progress.totalBytes);
            m_callback(m_progress);
        }
    }

    [[nodiscard]] int errorCount() const {
        return static_cast<int>(m_errors.size());
    }

  private:
    const std::atomic_bool& m_cancel;
    const ProgressCallback& m_callback;
    QStringList& m_errors;
    Progress m_progress;
    QElapsedTimer m_timer;
};

void applyTimes(int fd, const struct stat& status) {
    const struct timespec times[2] = {status.st_atim, status.st_mtim};
    ::futimens(fd, times);
}

bool removeTree(const QString& path, QStringList& errors) {
    struct stat status {};
    if (!lstatPath(path, status)) {
        if (errno == ENOENT) {
            return true;
        }
        errors.append(QStringLiteral("%1: %2").arg(displayName(path), errorText(errno)));
        return false;
    }

    if (S_ISDIR(status.st_mode)) {
        int error = 0;
        const QStringList names = childNames(path, error);
        if (error != 0) {
            errors.append(QStringLiteral("%1: %2").arg(displayName(path), errorText(error)));
            return false;
        }
        bool ok = true;
        for (const QString& name : names) {
            ok = removeTree(path + QLatin1Char('/') + name, errors) && ok;
        }
        if (ok && ::rmdir(encode(path).constData()) != 0) {
            errors.append(QStringLiteral("%1: %2").arg(displayName(path), errorText(errno)));
            return false;
        }
        return ok;
    }

    if (::unlink(encode(path).constData()) != 0) {
        errors.append(QStringLiteral("%1: %2").arg(displayName(path), errorText(errno)));
        return false;
    }
    return true;
}

// Copies one regular file into a temporary sibling of target and renames it
// into place, so an existing target is only replaced by a complete copy and a
// cancelled copy never leaves half a file behind.
bool copyRegularFile(const QString& source,
                     const QString& target,
                     const struct stat& status,
                     Context& context) {
    const int in = ::open(encode(source).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (in < 0) {
        context.fail(source, errorText(errno));
        return false;
    }

    const QFileInfo targetInfo(target);
    const QString temporary =
        targetInfo.absolutePath() +
        QStringLiteral("/.%1.fylix-part-%2")
            .arg(targetInfo.fileName())
            .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));

    const int out = ::open(encode(temporary).constData(),
                           O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                           S_IRUSR | S_IWUSR);
    if (out < 0) {
        context.fail(target, errorText(errno));
        ::close(in);
        return false;
    }

    const QString name = displayName(source);
    bool ok = true;
    bool useCopyRange = true;
    QByteArray buffer;

    for (;;) {
        if (context.cancelled()) {
            ok = false;
            break;
        }

        ssize_t copied = -1;
        if (useCopyRange) {
            // In-kernel copy; on btrfs and XFS this becomes an instant reflink.
            copied = ::copy_file_range(in, nullptr, out, nullptr, 8 * 1024 * 1024, 0);
            if (copied < 0 && (errno == EXDEV || errno == ENOSYS || errno == EINVAL ||
                               errno == EOPNOTSUPP || errno == EPERM || errno == ETXTBSY)) {
                useCopyRange = false;
                continue;
            }
        } else {
            if (buffer.isEmpty()) {
                buffer.resize(1024 * 1024);
            }
            copied = ::read(in, buffer.data(), static_cast<size_t>(buffer.size()));
            if (copied > 0) {
                ssize_t written = 0;
                while (written < copied) {
                    const ssize_t n = ::write(
                        out, buffer.constData() + written, static_cast<size_t>(copied - written));
                    if (n < 0) {
                        if (errno == EINTR) {
                            continue;
                        }
                        copied = -1;
                        break;
                    }
                    written += n;
                }
            }
        }

        if (copied < 0) {
            if (errno == EINTR) {
                continue;
            }
            context.fail(source, errorText(errno));
            ok = false;
            break;
        }
        if (copied == 0) {
            break;
        }
        context.advance(copied, name);
    }

    if (ok) {
        ::fchmod(out, status.st_mode & 07777);
        applyTimes(out, status);
    }
    if (::close(out) != 0 && ok) {
        context.fail(target, errorText(errno));
        ok = false;
    }
    ::close(in);

    if (ok && ::rename(encode(temporary).constData(), encode(target).constData()) != 0) {
        context.fail(target, errorText(errno));
        ok = false;
    }
    if (!ok) {
        ::unlink(encode(temporary).constData());
    }
    return ok;
}

// replace: an existing file at target is overwritten and an existing folder
// is merged into.
bool copyEntry(const QString& source, const QString& target, bool replace, Context& context) {
    if (context.cancelled()) {
        return false;
    }

    struct stat status {};
    if (!lstatPath(source, status)) {
        context.fail(source, errorText(errno));
        return false;
    }

    struct stat existing {};
    const bool targetExists = lstatPath(target, existing);
    if (targetExists && !replace) {
        context.fail(target, QStringLiteral("already exists"));
        return false;
    }

    if (S_ISDIR(status.st_mode)) {
        if (targetExists && !S_ISDIR(existing.st_mode)) {
            context.fail(target, QStringLiteral("a file with this name is in the way"));
            return false;
        }
        if (!targetExists && ::mkdir(encode(target).constData(), S_IRWXU) != 0) {
            context.fail(target, errorText(errno));
            return false;
        }

        int error = 0;
        const QStringList names = childNames(source, error);
        if (error != 0) {
            context.fail(source, errorText(error));
            return false;
        }

        bool ok = true;
        for (const QString& name : names) {
            if (context.cancelled()) {
                return false;
            }
            ok = copyEntry(source + QLatin1Char('/') + name,
                           target + QLatin1Char('/') + name,
                           replace,
                           context) &&
                 ok;
        }

        ::chmod(encode(target).constData(), status.st_mode & 07777);
        const struct timespec times[2] = {status.st_atim, status.st_mtim};
        ::utimensat(AT_FDCWD, encode(target).constData(), times, AT_SYMLINK_NOFOLLOW);
        context.advance(0, displayName(source));
        return ok;
    }

    if (targetExists && S_ISDIR(existing.st_mode)) {
        context.fail(target, QStringLiteral("a folder with this name is in the way"));
        return false;
    }

    if (S_ISLNK(status.st_mode)) {
        QByteArray linkTarget(static_cast<int>(qMax<off_t>(status.st_size, 255) + 1), '\0');
        const ssize_t length = ::readlink(
            encode(source).constData(), linkTarget.data(), static_cast<size_t>(linkTarget.size()));
        if (length < 0) {
            context.fail(source, errorText(errno));
            return false;
        }
        linkTarget.truncate(static_cast<int>(length));
        if (targetExists) {
            ::unlink(encode(target).constData());
        }
        if (::symlink(linkTarget.constData(), encode(target).constData()) != 0) {
            context.fail(target, errorText(errno));
            return false;
        }
        return true;
    }

    if (S_ISREG(status.st_mode)) {
        return copyRegularFile(source, target, status, context);
    }

    if (S_ISFIFO(status.st_mode)) {
        if (targetExists) {
            ::unlink(encode(target).constData());
        }
        if (::mkfifo(encode(target).constData(), status.st_mode & 07777) != 0) {
            context.fail(target, errorText(errno));
            return false;
        }
        return true;
    }

    context.fail(source, QStringLiteral("special files (devices, sockets) are not copied"));
    return false;
}

bool moveEntry(const QString& source, const QString& target, bool replace, Context& context);

// Merges the contents of source into the existing folder target, then removes
// source if it ended up empty.
bool mergeFolder(const QString& source, const QString& target, Context& context) {
    int error = 0;
    const QStringList names = childNames(source, error);
    if (error != 0) {
        context.fail(source, errorText(error));
        return false;
    }
    bool ok = true;
    for (const QString& name : names) {
        if (context.cancelled()) {
            return false;
        }
        ok = moveEntry(source + QLatin1Char('/') + name,
                       target + QLatin1Char('/') + name,
                       true,
                       context) &&
             ok;
    }
    if (ok) {
        ::rmdir(encode(source).constData());
    }
    return ok;
}

bool moveEntry(const QString& source, const QString& target, bool replace, Context& context) {
    struct stat status {};
    if (!lstatPath(source, status)) {
        context.fail(source, errorText(errno));
        return false;
    }

    struct stat existing {};
    const bool targetExists = lstatPath(target, existing);
    if (targetExists) {
        if (!replace) {
            context.fail(target, QStringLiteral("already exists"));
            return false;
        }
        if (S_ISDIR(status.st_mode) != S_ISDIR(existing.st_mode)) {
            context.fail(target,
                         S_ISDIR(existing.st_mode)
                             ? QStringLiteral("a folder with this name is in the way")
                             : QStringLiteral("a file with this name is in the way"));
            return false;
        }
        if (S_ISDIR(status.st_mode)) {
            if (status.st_dev == existing.st_dev) {
                return mergeFolder(source, target, context);
            }
            // Different filesystem: copy (merging), then delete the source.
            const int before = context.errorCount();
            if (copyEntry(source, target, true, context) && context.errorCount() == before &&
                !context.cancelled()) {
                QStringList errors;
                removeTree(source, errors);
                for (const QString& line : errors) {
                    context.fail(source, line);
                }
                return errors.isEmpty();
            }
            return false;
        }
    }

    // A plain rename is instant and atomic; rename() replaces files.
    const int result = targetExists
                           ? ::rename(encode(source).constData(), encode(target).constData())
                           : ::renameat2(AT_FDCWD,
                                         encode(source).constData(),
                                         AT_FDCWD,
                                         encode(target).constData(),
                                         RENAME_NOREPLACE);
    if (result == 0) {
        context.advance(0, displayName(source));
        return true;
    }

    int error = errno;
    if (!targetExists && (error == EINVAL || error == ENOSYS)) {
        // Filesystem without RENAME_NOREPLACE support.
        if (::rename(encode(source).constData(), encode(target).constData()) == 0) {
            context.advance(0, displayName(source));
            return true;
        }
        error = errno;
    }

    if (error != EXDEV) {
        context.fail(source, errorText(error));
        return false;
    }

    const int before = context.errorCount();
    if (!copyEntry(source, target, replace, context) || context.errorCount() != before ||
        context.cancelled()) {
        return false;
    }
    QStringList errors;
    removeTree(source, errors);
    for (const QString& line : errors) {
        context.fail(source, line);
    }
    return errors.isEmpty();
}

qint64 sizeOf(const QString& path, const std::atomic_bool* cancel) {
    if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
        return 0;
    }
    struct stat status {};
    if (!lstatPath(path, status)) {
        return 0;
    }
    if (S_ISREG(status.st_mode)) {
        return status.st_size;
    }
    if (!S_ISDIR(status.st_mode)) {
        return 0;
    }
    int error = 0;
    qint64 total = 0;
    for (const QString& name : childNames(path, error)) {
        total += sizeOf(path + QLatin1Char('/') + name, cancel);
    }
    return total;
}

} // namespace

QPair<QString, QString> splitName(const QString& fileName) {
    static const QMimeDatabase database;
    QString suffix = database.suffixForFileName(fileName);
    if (suffix.isEmpty()) {
        const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && dot < fileName.size() - 1) {
            const QString candidate = fileName.mid(dot + 1);
            if (candidate.size() <= 8 && !candidate.contains(QLatin1Char(' '))) {
                suffix = candidate;
            }
        }
    }
    if (suffix.isEmpty() || suffix.size() + 1 >= fileName.size() ||
        !fileName.endsWith(suffix, Qt::CaseInsensitive)) {
        return {fileName, QString()};
    }
    const qsizetype baseLength = fileName.size() - suffix.size() - 1;
    return {fileName.left(baseLength), fileName.mid(baseLength)};
}

QString uniqueName(const QString& directory, const QString& fileName) {
    const QDir dir(directory);
    struct stat status {};
    if (!lstatPath(dir.filePath(fileName), status)) {
        return fileName;
    }
    const auto [base, extension] = splitName(fileName);
    for (int n = 2;; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(extension);
        if (!lstatPath(dir.filePath(candidate), status)) {
            return candidate;
        }
    }
}

QString duplicateName(const QString& directory, const QString& fileName) {
    const QDir dir(directory);
    const auto [base, extension] = splitName(fileName);
    struct stat status {};
    for (int n = 1;; ++n) {
        const QString candidate =
            n == 1 ? QStringLiteral("%1 (copy)%2").arg(base, extension)
                   : QStringLiteral("%1 (copy %2)%3").arg(base).arg(n).arg(extension);
        if (!lstatPath(dir.filePath(candidate), status)) {
            return candidate;
        }
    }
}

bool isSameOrInside(const QString& path, const QString& ancestor) {
    const QString cleanPath = QDir::cleanPath(path);
    const QString cleanAncestor = QDir::cleanPath(ancestor);
    if (cleanPath == cleanAncestor) {
        return true;
    }
    const QString prefix =
        cleanAncestor.endsWith(QLatin1Char('/')) ? cleanAncestor : cleanAncestor + QLatin1Char('/');
    return cleanPath.startsWith(prefix);
}

bool sameDevice(const QString& a, const QString& b) {
    struct stat first {};
    struct stat second {};
    return ::stat(encode(a).constData(), &first) == 0 &&
           ::stat(encode(b).constData(), &second) == 0 && first.st_dev == second.st_dev;
}

QList<Item> planTransfer(const QStringList& sources, const QString& targetDirectory) {
    QList<Item> items;
    const QString directory = QDir::cleanPath(targetDirectory);
    for (const QString& rawSource : sources) {
        const QString source = QDir::cleanPath(rawSource);
        const QString name = QFileInfo(source).fileName();
        if (name.isEmpty()) {
            continue;
        }
        Item item;
        item.source = source;
        item.target = directory +
                      (directory.endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) +
                      name;
        struct stat status {};
        if (lstatPath(item.target, status)) {
            if (item.target == item.source) {
                item.target = directory + QLatin1Char('/') + duplicateName(directory, name);
                item.conflict = Conflict::KeepBoth;
            } else {
                item.conflict = Conflict::Ask;
            }
        }
        items.append(item);
    }
    return items;
}

void resolve(Item& item, Conflict decision) {
    item.conflict = decision;
    if (decision == Conflict::KeepBoth) {
        const QFileInfo info(item.target);
        item.target = info.absolutePath() + QLatin1Char('/') +
                      uniqueName(info.absolutePath(), info.fileName());
    }
}

QString validate(const QList<Item>& items, Mode mode) {
    for (const Item& item : items) {
        struct stat status {};
        if (!lstatPath(item.source, status)) {
            return QStringLiteral("\"%1\" no longer exists.").arg(displayName(item.source));
        }
        if (S_ISDIR(status.st_mode) && item.target != item.source &&
            isSameOrInside(QFileInfo(item.target).absolutePath(), item.source)) {
            return QStringLiteral("A folder cannot be %1 into itself.")
                .arg(mode == Mode::Copy ? QStringLiteral("copied") : QStringLiteral("moved"));
        }
        if (mode == Mode::Move && item.target == item.source) {
            return QStringLiteral("\"%1\" is already in this folder.")
                .arg(displayName(item.source));
        }
    }
    return {};
}

qint64 totalSize(const QStringList& paths, const std::atomic_bool* cancel) {
    qint64 total = 0;
    for (const QString& path : paths) {
        total += sizeOf(path, cancel);
    }
    return total;
}

Result transfer(const QList<Item>& items,
                Mode mode,
                const std::atomic_bool& cancel,
                const ProgressCallback& progress) {
    Result result;
    Context context(cancel, progress, result.errors);

    // Only bytes that are really copied count towards progress: moves within
    // one filesystem are renames.
    QStringList copiedSources;
    for (const Item& item : items) {
        if (item.conflict == Conflict::Skip || item.conflict == Conflict::Ask) {
            continue;
        }
        if (mode == Mode::Copy || !sameDevice(item.source, QFileInfo(item.target).absolutePath())) {
            copiedSources.append(item.source);
        }
    }
    context.setTotal(totalSize(copiedSources, &cancel));

    for (const Item& item : items) {
        if (context.cancelled()) {
            break;
        }
        if (item.conflict == Conflict::Skip || item.conflict == Conflict::Ask) {
            continue;
        }
        if (item.source == item.target) {
            continue;
        }
        const bool replace = item.conflict == Conflict::Replace;
        struct stat status {};
        const bool existedBefore = lstatPath(item.target, status);
        const bool ok = mode == Mode::Copy ? copyEntry(item.source, item.target, replace, context)
                                           : moveEntry(item.source, item.target, replace, context);
        if (context.cancelled() && mode == Mode::Copy && !existedBefore) {
            // Do not leave half a folder behind.
            QStringList ignored;
            removeTree(item.target, ignored);
            break;
        }
        if (lstatPath(item.target, status) && (ok || !existedBefore)) {
            result.created.append(item.target);
        }
    }

    result.cancelled = context.cancelled();
    context.finish();
    return result;
}

QStringList removePermanently(const QStringList& paths) {
    QStringList errors;
    for (const QString& path : paths) {
        removeTree(QDir::cleanPath(path), errors);
    }
    return errors;
}

} // namespace FileOps
