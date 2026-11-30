#pragma once

#include <QStringList>

class QMimeData;

// Cut/copy/paste of files through the system clipboard, in the formats Dolphin,
// Nautilus, Thunar and Nemo understand, so files can be copied between Fylix
// and other file managers in both directions.
namespace FileClipboard {

struct Contents {
    QStringList paths;
    bool cut = false;
};

// Builds clipboard data: text/uri-list, the KDE cut marker, the GNOME
// "x-special/gnome-copied-files" list and plain-text paths.
[[nodiscard]] QMimeData* createMimeData(const QStringList& paths, bool cut);

// Reads local file paths and the cut flag from any of those formats.
[[nodiscard]] Contents parse(const QMimeData* data);

void put(const QStringList& paths, bool cut);
[[nodiscard]] Contents current();
[[nodiscard]] bool hasFiles();

// After a cut-and-paste the clipboard is cleared, as in other file managers.
void clear();

} // namespace FileClipboard
