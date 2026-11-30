# Changelog

All notable changes to Fylix File Manager are documented here.

This project follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/)
and uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Fixed

- Build failures on Qt 6: `Qt::DefaultLocaleLongDate` no longer exists and
  `QApplication::setStyleSheet` was called as if it were static.
- Opening `/proc` while running as root froze the window: icons and the Type
  column were found by reading file contents on the GUI thread. They now come
  from the file name and metadata only.
- Folders dragged onto the sidebar were rejected, so drag-to-bookmark never worked.
- Sidebar drag and drop could move built-in locations such as Home into
  Bookmarks, or nest bookmarks so they disappeared from the saved list.
- Bookmarks to folders that were temporarily missing (for example an unmounted
  drive) were deleted from the configuration on the next start.
- Move to Trash only trashed one item when several were selected.
- Double-clicking an item started an inline rename, and dropping items onto a
  view could move files without confirmation.
- Ctrl+A in the location bar selected every file instead of the text.
- Relative paths typed into the location bar were resolved against the
  directory Fylix was launched from instead of the folder being shown.
- Folders passed on the command line or by other applications (`Exec=fylix %U`)
  were ignored.
- Back and Forward got out of step with the view after a folder in the history
  was deleted.
- Renaming onto an existing name was not refused explicitly.
- The status bar item count went stale after files changed or hidden files were
  toggled.
- Snap, boot and other system mounts filled the Devices list; devices mounted
  while Fylix was running never appeared.
- Icon view truncated names that fit, hiding file extensions.
- Debian packaging failed because `debian/rules` mixed the Make and Ninja
  generators.
- CI failed the formatting check: sources were not clang-formatted.

### Added

- F2 renames and Delete moves the selection to Trash; Enter opens items.
- Hidden-file visibility and the view mode are remembered between sessions.
- Escape in the location bar restores the current path; `file://` URLs are accepted.
- Folders, files (open their folder) and `file://` URLs can be passed on the
  command line, one tab each; `--help` and `--version` options.
- Status bar shows the number of selected items.
- Test suites for path handling, tab history, the file browser, the sidebar and
  the main window, plus a randomised stress test; CI runs them under
  AddressSanitizer and UBSan.

## [0.1.0] - 2026-11-30

### Added

- Initial C++20 and Qt 6 application structure.
- CMake build system with Ninja-compatible configuration.
- Modular filesystem, browsing, navigation, and theme components.
- Linux desktop packaging foundations for Arch and Debian families.
- Automated test and continuous-integration foundations.
- Freedesktop desktop-entry and icon integration.
