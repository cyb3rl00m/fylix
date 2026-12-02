#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

// File name search: walks folders on a worker thread (or asks plocate when
// searching everywhere and it is installed) and reports matches in batches.
namespace Search {

enum class Type { Any, Files, Folders, Documents, Images, Audio, Video, Archives };
enum class Modified { Any, Today, Week, Month, Year };
enum class Size { Any, Small, Medium, Large, Huge }; // <1 MB, 1-100 MB, 100 MB-1 GB, >1 GB

struct Query {
    QString text;      // words must all appear in the name (any case); * and ? are wildcards
    QStringList roots; // folders to search
    Type type = Type::Any;
    Modified modified = Modified::Any;
    Size size = Size::Any;
    bool includeHidden = false;
    int maxResults = 5000;
    bool allowLocate = false; // use plocate/locate when searching from "/"
};

struct Result {
    QString path;
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
};

// Name/type/date/size test for one entry (used by the walker; public for tests).
class Matcher {
  public:
    explicit Matcher(const Query& query);
    [[nodiscard]] bool nameMatches(const QString& name) const;
    [[nodiscard]] bool
    matches(const QString& name, bool isDir, qint64 size, const QDateTime& modified) const;
    // False when the type filter alone already rules out folders/files.
    [[nodiscard]] bool wantsFolders() const;

  private:
    Query m_query;
    QStringList m_words;
    bool m_wildcard = false;
    QDateTime m_since;
};

// Folders never worth walking (/proc, btrfs snapshots, ...).
[[nodiscard]] bool isSkippedFolder(const QString& path);

using BatchCallback = std::function<void(const QList<Result>&)>;

// Runs the search on the calling thread; batches arrive through onBatch.
// Returns "locate" when the plocate database was used, otherwise "walk".
QString run(const Query& query, const std::atomic_bool& cancel, const BatchCallback& onBatch);

} // namespace Search
