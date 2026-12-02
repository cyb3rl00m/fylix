#pragma once

#include <QString>
#include <QStringList>

// The freedesktop.org Trash (~/.local/share/Trash, plus .Trash-$UID folders
// on other drives), which Dolphin, Nautilus and QFile::moveToTrash share.
namespace Trash {

// ~/.local/share/Trash/files
[[nodiscard]] QString filesPath();
// True for the Trash's files folder (where Fylix shows the trashed items).
[[nodiscard]] bool isTrashFolder(const QString& path);
// True when path is a trashed item (directly inside a Trash files folder).
[[nodiscard]] bool isTrashedItem(const QString& path);
[[nodiscard]] bool isEmpty();

// Where a trashed item came from (empty when unknown).
[[nodiscard]] QString originalPath(const QString& trashedPath);

// Moves trashed items back where they came from (to a free name if that is
// taken). Returns "name: reason" lines; restored paths go to restored.
QStringList restore(const QStringList& trashedPaths, QStringList* restored = nullptr);

// Everything "Empty Trash" deletes: the contents of files/, info/ and
// expunged/ of every Trash folder (see trashDirectories()).
[[nodiscard]] QStringList itemsToEmpty();

// Every Trash folder on this computer that belongs to the user.
[[nodiscard]] QStringList trashDirectories();

} // namespace Trash
