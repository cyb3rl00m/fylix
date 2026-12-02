#include "Search.h"

#include "Archive.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

namespace Search {
namespace {

const QSet<QString>& extensions(Type type) {
    static const QSet<QString> documents = {
        "pdf", "doc", "docx", "odt", "ods",  "odp", "xls",  "xlsx", "ppt",  "pptx", "txt", "md",
        "rtf", "csv", "epub", "tex", "html", "htm", "json", "xml",  "yaml", "yml",  "log"};
    static const QSet<QString> images = {"png",
                                         "jpg",
                                         "jpeg",
                                         "gif",
                                         "webp",
                                         "svg",
                                         "bmp",
                                         "tif",
                                         "tiff",
                                         "heic",
                                         "heif",
                                         "avif",
                                         "ico",
                                         "raw",
                                         "cr2",
                                         "nef",
                                         "arw",
                                         "dng",
                                         "jxl"};
    static const QSet<QString> audio = {
        "mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "wma", "aiff", "alac"};
    static const QSet<QString> video = {
        "mp4", "mkv", "webm", "avi", "mov", "wmv", "m4v", "mpg", "mpeg", "flv", "ts"};
    static const QSet<QString> none;
    switch (type) {
    case Type::Documents:
        return documents;
    case Type::Images:
        return images;
    case Type::Audio:
        return audio;
    case Type::Video:
        return video;
    default:
        return none;
    }
}

qint64 megabytes(qint64 n) {
    return n * 1024 * 1024;
}

} // namespace

Matcher::Matcher(const Query& query) : m_query(query) {
    const QString text = query.text.trimmed();
    m_wildcard = text.contains(QLatin1Char('*')) || text.contains(QLatin1Char('?'));
    m_words = m_wildcard ? QStringList{text} : text.split(QLatin1Char(' '), Qt::SkipEmptyParts);

    const QDateTime now = QDateTime::currentDateTime();
    switch (query.modified) {
    case Modified::Today:
        m_since = QDateTime(now.date(), QTime(0, 0));
        break;
    case Modified::Week:
        m_since = now.addDays(-7);
        break;
    case Modified::Month:
        m_since = now.addMonths(-1);
        break;
    case Modified::Year:
        m_since = now.addYears(-1);
        break;
    case Modified::Any:
        break;
    }
}

bool Matcher::nameMatches(const QString& name) const {
    if (m_words.isEmpty()) {
        return true;
    }
    if (m_wildcard) {
        static thread_local QString cachedPattern;
        static thread_local QRegularExpression expression;
        if (cachedPattern != m_words.constFirst()) {
            cachedPattern = m_words.constFirst();
            expression =
                QRegularExpression(QRegularExpression::wildcardToRegularExpression(cachedPattern),
                                   QRegularExpression::CaseInsensitiveOption);
        }
        return expression.match(name).hasMatch();
    }
    for (const QString& word : m_words) {
        if (!name.contains(word, Qt::CaseInsensitive)) {
            return false;
        }
    }
    return true;
}

bool Matcher::wantsFolders() const {
    return m_query.type == Type::Any || m_query.type == Type::Folders;
}

bool Matcher::matches(const QString& name,
                      bool isDir,
                      qint64 size,
                      const QDateTime& modified) const {
    if (!nameMatches(name)) {
        return false;
    }
    switch (m_query.type) {
    case Type::Any:
        break;
    case Type::Files:
        if (isDir) {
            return false;
        }
        break;
    case Type::Folders:
        if (!isDir) {
            return false;
        }
        break;
    case Type::Archives:
        if (isDir || !Archive::isArchive(name)) {
            return false;
        }
        break;
    default:
        if (isDir || !extensions(m_query.type).contains(QFileInfo(name).suffix().toLower())) {
            return false;
        }
    }
    if (m_since.isValid() && modified < m_since) {
        return false;
    }
    if (m_query.size != Size::Any) {
        if (isDir) {
            return false;
        }
        switch (m_query.size) {
        case Size::Small:
            return size < megabytes(1);
        case Size::Medium:
            return size >= megabytes(1) && size < megabytes(100);
        case Size::Large:
            return size >= megabytes(100) && size < megabytes(1024);
        case Size::Huge:
            return size >= megabytes(1024);
        case Size::Any:
            break;
        }
    }
    return true;
}

bool isSkippedFolder(const QString& path) {
    static const QSet<QString> skipped = {QStringLiteral("/proc"),
                                          QStringLiteral("/sys"),
                                          QStringLiteral("/dev"),
                                          QStringLiteral("/run"),
                                          QStringLiteral("/snap"),
                                          QStringLiteral("/var/lib/snapd"),
                                          QStringLiteral("/var/lib/docker"),
                                          QStringLiteral("/var/lib/containers"),
                                          QStringLiteral("/lost+found")};
    if (skipped.contains(path)) {
        return true;
    }
    // btrfs/snapper snapshots duplicate the whole system many times over.
    const QString name = QFileInfo(path).fileName();
    return name == QLatin1String(".snapshots") || name == QLatin1String("timeshift-btrfs");
}

namespace {

class Batcher {
  public:
    Batcher(const BatchCallback& callback, int limit) : m_callback(callback), m_limit(limit) {
        m_timer.start();
    }
    // Returns false once the result limit is reached.
    bool add(Result result) {
        m_batch.append(std::move(result));
        ++m_count;
        if (m_batch.size() >= 200 || m_timer.elapsed() > 100) {
            flush();
        }
        return m_count < m_limit;
    }
    void flush() {
        if (!m_batch.isEmpty() && m_callback) {
            m_callback(m_batch);
        }
        m_batch.clear();
        m_timer.restart();
    }

  private:
    const BatchCallback& m_callback;
    int m_limit;
    int m_count = 0;
    QList<Result> m_batch;
    QElapsedTimer m_timer;
};

Result makeResult(const QString& path, const struct stat& status) {
    Result result;
    result.path = path;
    result.isDir = S_ISDIR(status.st_mode);
    result.size = S_ISREG(status.st_mode) ? status.st_size : 0;
    result.modified = QDateTime::fromSecsSinceEpoch(status.st_mtim.tv_sec);
    return result;
}

bool walk(const Query& query,
          const Matcher& matcher,
          const std::atomic_bool& cancel,
          Batcher& batcher) {
    QList<QByteArray> stack;
    QSet<QByteArray> seen;
    for (const QString& root : query.roots) {
        stack.append(QFile::encodeName(QDir::cleanPath(root)));
    }

    while (!stack.isEmpty()) {
        if (cancel.load(std::memory_order_relaxed)) {
            return false;
        }
        const QByteArray directory = stack.takeLast();
        if (seen.contains(directory)) {
            continue;
        }
        seen.insert(directory);

        DIR* dir = ::opendir(directory.constData());
        if (dir == nullptr) {
            continue;
        }
        const QByteArray prefix = directory == "/" ? QByteArray("/") : directory + '/';
        while (const dirent* entry = ::readdir(dir)) {
            const char* raw = entry->d_name;
            if (std::strcmp(raw, ".") == 0 || std::strcmp(raw, "..") == 0) {
                continue;
            }
            const bool hidden = raw[0] == '.';
            if (hidden && !query.includeHidden) {
                continue;
            }
            const QByteArray full = prefix + raw;
            bool isDir = entry->d_type == DT_DIR;
            const bool unknown = entry->d_type == DT_UNKNOWN;
            const QString name = QFile::decodeName(QByteArray(raw));

            // Most names fail the name test; only matches are stat()ed.
            const bool nameOk = matcher.nameMatches(name);
            struct stat status {};
            if ((nameOk || unknown) && ::lstat(full.constData(), &status) == 0) {
                isDir = S_ISDIR(status.st_mode);
                if (nameOk &&
                    matcher.matches(name,
                                    isDir,
                                    S_ISREG(status.st_mode) ? status.st_size : 0,
                                    QDateTime::fromSecsSinceEpoch(status.st_mtim.tv_sec))) {
                    if (!batcher.add(makeResult(QFile::decodeName(full), status))) {
                        ::closedir(dir);
                        return true;
                    }
                }
            }
            if (isDir && !isSkippedFolder(QFile::decodeName(full))) {
                stack.append(full);
            }
        }
        ::closedir(dir);
    }
    return true;
}

bool locate(const Query& query,
            const Matcher& matcher,
            const std::atomic_bool& cancel,
            Batcher& batcher) {
    const QString program = QStandardPaths::findExecutable(QStringLiteral("plocate"));
    const QStringList words = query.text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (program.isEmpty() || words.isEmpty() || query.text.contains(QLatin1Char('*')) ||
        query.text.contains(QLatin1Char('?'))) {
        return false;
    }
    QProcess process;
    // plocate matches the whole path; Fylix then checks the name itself.
    process.start(program, QStringList{QStringLiteral("-i"), QStringLiteral("--basename")} + words);
    if (!process.waitForStarted(2000)) {
        return false;
    }
    QByteArray pending;
    bool any = false;
    while (process.state() != QProcess::NotRunning || process.bytesAvailable() > 0) {
        if (cancel.load(std::memory_order_relaxed)) {
            process.kill();
            process.waitForFinished(1000);
            return true;
        }
        process.waitForReadyRead(100);
        pending += process.readAllStandardOutput();
        qsizetype newline = 0;
        while ((newline = pending.indexOf('\n')) >= 0) {
            const QByteArray line = pending.left(newline);
            pending.remove(0, newline + 1);
            any = true;
            const QString path = QFile::decodeName(line);
            const QString name = QFileInfo(path).fileName();
            if ((!query.includeHidden && path.contains(QLatin1String("/."))) ||
                isSkippedFolder(QFileInfo(path).path())) {
                continue;
            }
            struct stat status {};
            if (::lstat(line.constData(), &status) != 0) {
                continue; // the database is older than the disk
            }
            if (matcher.matches(name,
                                S_ISDIR(status.st_mode),
                                S_ISREG(status.st_mode) ? status.st_size : 0,
                                QDateTime::fromSecsSinceEpoch(status.st_mtim.tv_sec)) &&
                !batcher.add(makeResult(path, status))) {
                process.kill();
                process.waitForFinished(1000);
                return true;
            }
        }
    }
    // Exit code 1 with no output means "nothing found", a failure means no database.
    return any || process.exitCode() == 1;
}

} // namespace

QString run(const Query& query, const std::atomic_bool& cancel, const BatchCallback& onBatch) {
    const Matcher matcher(query);
    Batcher batcher(onBatch, query.maxResults);
    QString method = QStringLiteral("walk");
    const bool everywhere = query.roots == QStringList{QStringLiteral("/")};
    if (query.allowLocate && everywhere && locate(query, matcher, cancel, batcher)) {
        method = QStringLiteral("locate");
    } else {
        walk(query, matcher, cancel, batcher);
    }
    batcher.flush();
    return method;
}

} // namespace Search
