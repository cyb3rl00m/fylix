# Changelog

All notable changes to Fylix are documented here.

This project follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/)
and uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.6.0] - 2026-12-03

### Added

- **Run** in the right-click menu: AppImages and Linux programs (**Run**, also on double-click),
  `.jar` files (**Run with Java**), shell/Python/Perl/Ruby scripts (**Run in Terminal**, which
  stays open to show the output) and `.exe`/`.msi` files (**Run with Wine**). Files that are not
  executable yet are made executable after asking. A missing Java, Wine or terminal is named.

## [0.5.1] - 2026-12-03

### Fixed

- Dragging files out of Ark (zip, tar, rar and other archives) into a Fylix folder now extracts
  them there. Ark's drag carries no file paths; Fylix now asks Ark to extract into the folder
  under the pointer, as Dolphin does.

## [0.5.0] - 2026-12-02

### Added

- Fylix as the save and open dialog of other apps (Firefox, Chromium, GTK and Flatpak apps)
  through an xdg-desktop-portal FileChooser backend: sidebar, breadcrumbs, details and icons
  views, Name field, file type filters (globs and MIME types) that switch the extension, choices,
  folder picking, multiple selection, Create Folder, hidden files, overwrite warning, and cancel
  from the app. Saving several files never replaces existing ones.
- "Show in Folder" opens Fylix with the item selected (org.freedesktop.FileManager1:
  ShowFolders, ShowItems, ShowItemProperties).
- Configure → Use Fylix for File Dialogs turns both on and off for the current user.
- `fylix --service`: the background process D-Bus starts for these; it exits when idle.

## [0.4.0] - 2026-12-02

### Added

- Split view (F3, or the Split button): two panes per tab, each with its own history. The active
  pane is marked and drives the path bar; right-click offers Copy/Move to Other Pane.
- Search (Ctrl+F, or the search button): by name in this folder, in Home or everywhere, as you
  type, on a background thread. Words, `*` and `?` wildcards, filters for type, date and size, and
  hidden files. "Everywhere" uses plocate when installed. Results open, drag and have a menu with
  Open Containing Folder.
- Devices from UDisks2: every partition, mounted or not (click to mount), with usage bars, Unmount,
  and an eject button / Safely Remove for USB drives. Phones from KDE Connect (opened through its
  SFTP mount) and gvfs MTP/PTP devices.
- Remote section: Connect to Server for SMB, SFTP, FTP, WebDAV and NFS through kio-fuse, gvfs or
  sshfs, with servers found by Avahi; saved connections; mounted shares with Disconnect.
- Recent section: Recent Files (from recently-used.xbel and KDE's RecentDocuments) and Recent
  Locations.
- Trash: Empty Trash (sidebar, background menu, Trash bar), Restore to the original location, and
  Delete instead of Move to Trash inside the Trash.
- Main menu (☰) modelled on Dolphin's: Create New (text file, templates from ~/Templates, links to
  files and URLs), Select Files and Folders mode, Actions for the selection, Undo/Redo, Filter bar
  (Ctrl+I), New Window (Ctrl+N), Open Terminal, Show Panels (Places F9, Status Bar), View (sort
  by, zoom), Go, Configure (Keyboard Shortcuts list), Help (handbook, bug report, About), Quit.
- Undo and redo for renames, moves, copies, created items, duplicates, archives, links, Move to
  Trash and Restore. Undoing a creation moves it to the Trash.
- Zoom levels (Ctrl +/−/0) and sort order, remembered between sessions.
- Fake UDisks2/KDE Connect D-Bus services for the tests (tests/data/fake-desktop-services.py).

### Changed

- The header bar now has Split, Search and the main menu; New Folder and Hidden Files moved into
  the menus (their shortcuts are unchanged).
- New folders and files are selected after creation.

## [0.3.0] - 2026-11-30

### Added

- A full right-click menu: Open with the default app, Open With (all installed apps that handle
  the file, plus "Other Application…" which can set a new default), Cut, Copy, Copy Location,
  Paste, Paste Into Folder, Duplicate Here, Rename, Move to Trash, Delete Permanently (with Shift),
  Move to New Folder, Compress, Extract, Open Terminal Here and Properties. The background menu has
  Create New, Paste, Select All, View, Open Terminal Here, Refresh and Properties.
- Archive extraction for RAR, ZIP, 7z, TAR (gz/xz/zst/bz2/lz4), single compressed files, ISO, CAB,
  DEB, RPM and more, through unrar, 7-Zip, bsdtar, GNU tar, unzip and the usual compressors.
  "Extract Here" never scatters files or overwrites anything; password-protected archives ask for
  the password.
- Compression to ZIP, TAR.GZ, TAR.XZ, TAR.ZST and 7z, with optional AES-256 password for ZIP and 7z.
- Copy, cut and paste of files, compatible with Dolphin, Nautilus, Thunar and Nemo. Copies and moves
  run in the background with a progress bar and a cancel button; copies use the kernel's
  copy_file_range (instant reflinks on btrfs and XFS) and keep permissions, times and symlinks.
- A dialog for existing names: Replace (or Merge for folders), Skip or Keep Both, optionally for all.
- Drag and drop into folders and views: Ctrl copies, Shift moves, Ctrl+Shift links, no key asks.
- Mouse back and forward buttons navigate, anywhere in the window.
- A Properties dialog with type, location, default app, size counted in the background, dates,
  owner, free space and editable permissions.
- Shortcuts: Ctrl+C/X/V, Ctrl+D, Ctrl+Alt+C, Shift+Delete, Alt+Enter, Shift+F4.
- New test suites for file operations, archives, desktop applications and the file actions.

### Changed

- Move to Trash no longer asks for confirmation (the Trash can be undone); if a drive has no Trash,
  Fylix offers to delete permanently instead.
- Dialog buttons no longer show icons.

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
