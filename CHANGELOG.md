# Changelog

All notable changes to Fylix are documented here.

This project follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/)
and uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.2.0] - 2026-11-30

### Changed

- New interface: a full-height sidebar with an app header, a one-row header bar with a
  breadcrumb path bar, a status line with free disk space, and Fylix's own line icons that
  follow the theme colours.
- Rounded hover and selection highlights in every view, painted by lightweight delegates.
- The tab bar is hidden while only one tab is open; tabs have their own small close buttons.
- Twelve built-in themes: Fylix Dark, Fylix Light, Midnight, Graphite, Nord, Dracula,
  Catppuccin Mocha, Catppuccin Latte, Gruvbox, Tokyo Night, Rosé Pine and Everforest.
- New app icon.
- The Settings button opens an Appearance dialog with theme previews instead of a plain list.

### Added

- Adjustable window opacity (30–100 %) and background blur on KDE Plasma through
  KWindowSystem (an optional build dependency).
- "Open in New Tab" in the folder context menu; middle-click a folder to open it in a new tab,
  middle-click a tab to close it.
- Shortcuts: Ctrl+1/2/3 for the view modes, Ctrl+, for Appearance, Backspace for Back.
- The sidebar highlights the place you are in.
- Automatic icon theme selection on window-manager sessions without a Qt platform theme.
- `scripts/check.sh` runs the formatting check, a warning-free build, all tests and optionally
  a sanitizer run locally.
- Tests for themes, icons, opacity, the Appearance dialog, the path bar and large-folder speed.

### Fixed

- btrfs subvolumes (`/root`, `/srv`, `/var/log`, `/var/cache`, …) and `/home` were listed under
  Devices.
- Counting the selection for the status line was slow in very large folders (selecting 20,000
  files: 367 ms → 9 ms).

### Removed

- GitHub Actions workflows and the Dependabot configuration.
- The disabled "Split View" button.

## [0.1.0] - 2026-11-30

First version, based on a prototype written with ChatGPT and fixed before release.

### Added

- Native C++20 / Qt 6 Widgets file manager with tabs, icon/details/compact views, sidebar
  places, bookmarks and devices, hidden-file toggle, Move to Trash, rename, new folder and file,
  properties, and command-line / `file://` locations.
- Unit, GUI and randomised stress tests; Arch and Debian packaging.

### Fixed (in the prototype)

- Build failures on Qt 6.
- A freeze when opening `/proc` as root (icons were found by reading file contents).
- Drag-to-bookmark never worked; sidebar drag and drop could damage the bookmark list.
- Move to Trash only trashed one of several selected items.
- Double-click started an inline rename; Ctrl+A in the location bar selected files.
- Relative paths, command-line folders and back/forward after deleting folders.
