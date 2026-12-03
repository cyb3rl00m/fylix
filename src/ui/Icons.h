#pragma once

#include <QIcon>

// Fylix's own line icons, drawn with QPainter so they are crisp at any size,
// need no icon theme or SVG module, and take their colour from the current
// application palette: normal icons use the text colour, disabled ones the
// muted colour, and checked or selected ones the accent colour. They therefore
// follow theme changes automatically.
namespace Icons {

enum class Name {
    Back,
    Forward,
    Up,
    Refresh,
    NewFolder,
    NewFile,
    NewTab,
    Grid,
    List,
    Compact,
    Eye,
    Settings,
    Close,
    ChevronRight,
    Home,
    Desktop,
    Documents,
    Downloads,
    Pictures,
    Music,
    Videos,
    Trash,
    Drive,
    Removable,
    Bookmark,
    Folder,
    File,
    Open,
    Rename,
    Copy,
    Info,
    Cut,
    Paste,
    Duplicate,
    Compress,
    Extract,
    Terminal,
    Apps,
    Delete,
    Link,
    MoveTo,
    SelectAll,
    Search,
    Split,
    Menu,
    Network,
    Recent,
    Phone,
    Filter,
    Undo,
    Redo,
    Eject,
    Window,
    Run,
};

[[nodiscard]] QIcon icon(Name name);

} // namespace Icons
