#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

// Low-level, synchronous file operations. They never follow symbolic links,
// never overwrite anything they were not told to replace, and report errors
// instead of stopping at the first one. FileJob runs them on a worker thread.
namespace FileOps {

enum class Mode { Copy, Move };

// What to do when the target of a top-level item already exists.
enum class Conflict {
    None,     // target does not exist
    Ask,      // target exists and nobody has decided yet (treated as Skip)
    Replace,  // files: overwrite; folders: merge (files inside are replaced)
    Skip,     // leave both untouched
    KeepBoth, // use a free name such as "report (2).pdf"
};

struct Item {
    QString source; // absolute path
    QString target; // absolute path of the new entry
    Conflict conflict = Conflict::None;
};

struct Progress {
    qint64 doneBytes = 0;
    qint64 totalBytes = 0;
    QString currentName;
};

using ProgressCallback = std::function<void(const Progress&)>;

// Splits "archive.tar.gz" into ("archive", ".tar.gz") and ".bashrc" into
// (".bashrc", ""), so new names keep the full extension.
[[nodiscard]] QPair<QString, QString> splitName(const QString& fileName);

// A name in directory that does not exist yet: fileName itself when free,
// otherwise "base (2).ext", "base (3).ext", ...
[[nodiscard]] QString uniqueName(const QString& directory, const QString& fileName);

// "base (copy).ext", then "base (copy 2).ext", ... for Duplicate Here.
[[nodiscard]] QString duplicateName(const QString& directory, const QString& fileName);

// True when path is ancestor itself or lies somewhere below it.
[[nodiscard]] bool isSameOrInside(const QString& path, const QString& ancestor);

// True when both paths live on the same filesystem (a rename can move them).
[[nodiscard]] bool sameDevice(const QString& a, const QString& b);

// Builds the plan for copying or moving sources into targetDirectory. Free
// targets get Conflict::None. Pasting an item into its own folder gets
// KeepBoth (a copy with a new name). Every other existing target gets Ask:
// the caller decides between Replace, Skip and KeepBoth (see resolve()).
[[nodiscard]] QList<Item> planTransfer(const QStringList& sources, const QString& targetDirectory);

// Applies a decision to an item planned with Ask; KeepBoth picks a free name.
void resolve(Item& item, Conflict decision);

// Error text for a plan that can never work (moving a folder into itself),
// or an empty string.
[[nodiscard]] QString validate(const QList<Item>& items, Mode mode);

// Total size of regular files below the given paths (symlinks are not
// followed).
[[nodiscard]] qint64 totalSize(const QStringList& paths, const std::atomic_bool* cancel = nullptr);

struct Result {
    QStringList errors;  // "name: reason" lines
    QStringList created; // top-level targets that now exist
    bool cancelled = false;
};

[[nodiscard]] Result transfer(const QList<Item>& items,
                              Mode mode,
                              const std::atomic_bool& cancel,
                              const ProgressCallback& progress = {});

// Permanently deletes paths (no Trash). Returns "name: reason" lines.
[[nodiscard]] QStringList removePermanently(const QStringList& paths);

} // namespace FileOps
