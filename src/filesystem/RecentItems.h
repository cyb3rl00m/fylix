#pragma once

#include <QStringList>

// Recently used files and folders.
namespace RecentItems {

// Files other applications recorded as recently used, newest first:
// ~/.local/share/recently-used.xbel (freedesktop) and KDE's
// ~/.local/share/RecentDocuments. Only existing local files are returned.
[[nodiscard]] QStringList files(int limit = 100);

// Folders recently opened in Fylix, newest first, then the folders of
// recent files.
[[nodiscard]] QStringList locations(int limit = 50);

// Remembers a folder visited in Fylix.
void addLocation(const QString& path);

} // namespace RecentItems
