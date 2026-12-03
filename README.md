<div align="center">

<img src="resources/icons/fylix.svg" width="128" height="128" alt="Fylix icon">

# Fylix

**A fast, lightweight file manager for Linux, with themes, transparency and blur.**

![Version 0.6.0](https://img.shields.io/badge/version-0.6.0-6e9bff)
[![License: MIT](https://img.shields.io/badge/license-MIT-3584e4)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Linux-555555?logo=linux&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt%206-C%2B%2B20-41cd52?logo=qt&logoColor=white)
[![Made with Claude](https://img.shields.io/badge/made%20with-Claude-d97757)](#credits)

[Install](#install) · [Split view and search](#split-view-and-search) · [Sidebar](#sidebar-drives-phones-network-and-recent) · [Menus](#right-click-menu) · [Archives](#archives) · [Themes](#themes) · [Transparency and blur](#transparency-and-blur) · [Shortcuts](#keyboard-shortcuts) · [FAQ](#faq) · [Credits](#credits) · [Contributing](CONTRIBUTING.md)

<br>

<img src="docs/screenshot.png" width="860" alt="Fylix showing a home folder in the icon view with the Fylix Dark theme">

</div>

<br>

Most file managers are either heavy and full of features you never touch, or light and dated.
**Fylix is small and quick, and it still looks good.** It opens in well under a tenth of a second, uses
around 45 MB of memory, and is a single native Qt 6 program: no Electron, no web engine, no
background services.

It looks the same on KDE Plasma, GNOME and tiling window managers like Hyprland. You get twelve
built-in themes, and if your desktop supports it, the window can be translucent and blur the
wallpaper behind it.

## Highlights

- **Split view (F3).** Two folders side by side, each with its own history. Drag files across, or
  right-click and choose *Copy to Other Pane* or *Move to Other Pane*.
- **Search anywhere (Ctrl+F).** Find files and folders by name in the current folder, your home
  folder or the whole computer, as you type. Filter by type (documents, images, audio, video,
  archives, folders), date and size. Results stream in, and searching never freezes the window.
- **Every drive, phone and network share in the sidebar.** All partitions show up, even unmounted
  ones (click to mount), with a usage bar and an eject button for USB drives. Phones connected with
  KDE Connect or over USB appear too. Open Windows/Samba shares, SFTP, FTP and WebDAV servers.
- **Recent files and locations** in the sidebar, shared with your other apps.
- **Dolphin's main menu.** Create New (with your templates), Undo and Redo, a name filter, new
  windows, zoom, sorting, panels and more, all behind one ☰ button.
- **A complete right-click menu.** Open with your default app or any other, cut, copy, paste,
  duplicate, rename, move to a new folder, compress, extract, open a terminal and see properties,
  with the shortcuts shown next to each entry.
- **Archives built in.** Extract RAR, ZIP, 7z, TAR (gz, xz, zst, bz2), ISO and more, including
  password-protected ones. Compress to ZIP, TAR.GZ, TAR.XZ, TAR.ZST or 7z, with an optional password.
- **Copy and move in the background.** Big copies show a progress bar and can be cancelled. On
  btrfs and XFS copies are instant. Fylix asks before replacing anything, and you can paste files
  copied in Dolphin, Nautilus or Thunar, and the other way round.
- **Mouse back and forward buttons** work anywhere in the window, like in a web browser.
- **Fast in big folders.** 20,000 files load in about a third of a second. Scrolling and selecting
  stay smooth, because Fylix paints its file views itself instead of using slow style rules.
- **Clean interface.** A full-height sidebar, a breadcrumb path bar, a one-row header and icons
  drawn to match every theme. The tab bar only appears once you open a second tab.
- **Twelve themes.** Fylix Dark and Light, Midnight (pure black for OLED screens), Graphite,
  Nord, Dracula, Catppuccin Mocha and Latte, Gruvbox, Tokyo Night, Rosé Pine and Everforest.
  Every theme passes a readability check (WCAG 4.5:1 text contrast).
- **Translucent window, with blur.** Choose any opacity from 30 to 100 %. On KDE Plasma Fylix asks
  KWin to blur what is behind it. Other compositors that blur windows, like Hyprland, do it too.
- **Tabs that behave like a browser's.** Middle-click a folder to open it in a new tab,
  middle-click a tab to close it. Each tab keeps its own back and forward history.
- **Careful with your files.** Nothing is ever overwritten without asking. Deleting goes to the
  Trash (Shift+Delete deletes for good, after a confirmation). Dropping files without a modifier key
  asks whether to move, copy or link them, and extracting never spills files into a folder or
  replaces existing ones.
- **Works without a desktop environment.** On bare window managers where Qt finds no icon theme,
  Fylix picks an installed one (Breeze, Papirus or Adwaita) or falls back to its own icons.

## Split view and search

<img src="docs/split-search.png" width="860" alt="Fylix split in two panes; the right pane shows search results for 'notes' with the type, date and size filters open">

- Press **F3** or click **Split** to show a second pane. The pane you clicked last is the active
  one: the path bar, Back/Forward and the toolbar follow it, and a thin line marks it. Press **F3**
  again (the button now says **Close**) to close the other pane.
- Press **Ctrl+F** or click the 🔍 button to search. Choose **In This Folder**, **In Home** or
  **Everywhere**. Several words must all appear in the name; `*` and `?` work as wildcards
  (`*.pdf`, `IMG_????.jpg`). The filter button adds type, date and size filters and an option to
  include hidden files.
- Results show the name, folder, size and date, and work like files anywhere else: open them, drag
  them, right-click for **Open Containing Folder**, copy, rename, trash or Properties.
- Searching **Everywhere** uses `plocate` when it is installed, which is instant. Otherwise Fylix
  walks the folders itself and skips system folders (`/proc`, `/sys`, btrfs snapshots, ...).
- **Ctrl+I** opens a filter bar that hides files whose names don't contain what you type.

## Sidebar: drives, phones, network and recent

<img src="docs/screenshot.png" width="860" alt="The Fylix sidebar with Places, Remote, Recent and Devices: root with a usage bar, an unmounted Windows partition, a USB stick with an eject button and a Galaxy phone">

- **Devices** lists every partition that UDisks2 knows about, like Dolphin: your system disk
  (`root`), other internal drives and USB sticks, mounted or not. Click an unmounted one to mount
  it (your system may ask for your password). Mounted drives show a usage bar; USB drives have an
  eject button that unmounts and powers them off safely. Right-click for Unmount or Safely Remove.
- **Phones:** phones paired with **KDE Connect** appear by name. Click one and Fylix opens its
  storage (allow *Filesystem expose* in the KDE Connect app on the phone). Phones and cameras
  connected by USB through gvfs (MTP) show up too.
- **Remote → Network** opens *Connect to Server*. Type `smb://nas/share`, `\\pc\share`,
  `sftp://user@host`, `ftp://…` or `davs://…`, or pick a server that announced itself on your
  network. Connections can stay in the sidebar; passwords are never saved by Fylix. Fylix uses
  **kio-fuse** on KDE (KDE remembers passwords in KWallet), **gvfs** on GNOME and other desktops,
  or **sshfs** for SFTP. Mounted shares appear under Remote, with Disconnect in their menu.
- **Recent → Recent Files** shows the files your apps opened recently (the standard
  `recently-used.xbel` list that KDE and GNOME apps write). **Recent Locations** shows the folders
  you visited.
- **Trash:** right-click it for **Empty Trash**. Inside the Trash a bar offers **Restore** and
  **Empty Trash**, and restored files go back to where they came from.

## Save and open dialogs for other apps

<img src="docs/file-dialog.png" width="760" alt="Fylix's save dialog opened by Firefox's Save Image As, with Places, Remote, Recent and Devices, a Name field and a file type list">

Turn on **☰ → Configure → Use Fylix for File Dialogs**. Two things change:

- **Save and open dialogs** of Firefox, Chromium, GTK apps and Flatpak apps (everything that asks
  the desktop portal for a file dialog) become Fylix's own: the same sidebar, breadcrumbs and
  views, a **Name** field, a **File type** list that hides other files and switches the extension
  as you change it, **Create Folder**, hidden files, and a warning before replacing a file.
- **"Show in Folder"** (for example in Firefox's downloads list) opens Fylix with the file
  selected, instead of Dolphin.

Restart apps that were already open. KDE's own apps (Kate, Okular, …) keep KDE's built-in dialog,
because they don't go through the portal. Turn the option off to get KDE's dialogs back.

Under the hood: Fylix ships an `xdg-desktop-portal` backend, and the option writes
`org.freedesktop.impl.portal.FileChooser=fylix;kde` into
`~/.config/xdg-desktop-portal/kde-portals.conf` (if Fylix is ever uninstalled, KDE's dialog is used
again), plus a `~/.local/share/dbus-1/services/org.freedesktop.FileManager1.service` file for Show
in Folder. A small background process (`fylix --service`) starts when a dialog is needed and
exits a minute after the last one closes.

## Right-click menu

<img src="docs/context-menu.png" width="860" alt="The Fylix right-click menu for a text file, with the Open With submenu listing Kate, LibreOffice Writer, Vim and Visual Studio Code">

Right-click files for **Open with** your default app, **Open With** any other installed app (or
**Other Application…** to pick one and make it the default), **Cut**, **Copy**, **Copy Location**,
**Duplicate Here**, **Rename**, **Move to Trash**, **Move to New Folder**, **Compress**,
**Extract** and **Properties**. Folders also get **Open in New Tab** and **Open Terminal Here**.
Hold **Shift** while opening the menu to also see **Delete Permanently**.

Programs get a **Run** entry at the top:

| File | Menu entry | What runs |
|---|---|---|
| AppImages, Linux programs | **Run** (also on double-click) | the file itself |
| `.jar` | **Run with Java** | `java -jar file.jar` (needs a Java runtime, e.g. `jre-openjdk`) |
| Shell, Python, Perl, Ruby scripts | **Run in Terminal** | the script in a terminal that stays open until you press Enter |
| `.exe`, `.msi` | **Run with Wine** | `wine file.exe` / `wine msiexec /i file.msi` |

Everything runs in the file's own folder. A downloaded AppImage or program is not executable yet:
Fylix asks once and marks it executable (like `chmod +x`) before running it. Only run programs you
trust.

Right-click empty space for **Create New** (folder, text file, empty file, anything in your
Templates folder, or a link), **Paste**, **Select All**, **View**, **Open Terminal Here**,
**Refresh** and the folder's **Properties**.

### The main menu (☰)

<img src="docs/main-menu.png" width="860" alt="The Fylix main menu with Create New open: Folder, Text File, Empty File, a template, and links">

Like Dolphin's: **Create New**, **Select Files and Folders** (clicks select instead of opening),
**Actions for** the selected items, **Undo** / **Redo** (Ctrl+Z / Ctrl+Shift+Z), **Filter**,
**Search**, **New Window**, **New Tab**, **Open Terminal**, **Split View**, **Show Panels** (sidebar
with F9, status bar), **View** (view mode, sort by name/size/type/date, hidden files, zoom with
Ctrl + / Ctrl − / Ctrl 0), **Go**, **Configure** (appearance, keyboard shortcuts), **Help** and
**Quit**.

**Undo** covers renames, moves, copies, new files and folders, duplicates, extracted and compressed
archives, links, Move to Trash and Restore. Undoing something Fylix created moves it to the Trash,
so nothing is ever deleted by Undo.

Fylix reads the same app list and file associations as your desktop (the `.desktop` files and
`mimeapps.list`), so the apps you see are the ones you have installed, and a default you choose in
Fylix is also used by other programs.

## Archives

Fylix uses the archive tools that are already on your system and picks the best one for each
format. It does not bundle its own.

Archives open in **Ark** work too: drag files or folders out of Ark onto a Fylix folder (or onto a
folder inside it) and Ark extracts them there.

| Format | Extract | Compress | Tools used (in order of preference) |
|---|:-:|:-:|---|
| **RAR** (`.rar`, `.cbr`, multi-part `.part1.rar`) | Yes | — | `unrar`, `7z`, `bsdtar` |
| **ZIP** (`.zip`, `.jar`, `.apk`, `.cbz`) | Yes | Yes | `7z`, `bsdtar`, `unzip` / `zip` |
| **7z** | Yes | Yes | `7z`, `bsdtar` |
| **TAR** (`.tar`, `.tar.gz`, `.tgz`, `.tar.xz`, `.tar.zst`, `.tar.bz2`) | Yes | Yes | `bsdtar`, GNU `tar` |
| **Single files** (`.gz`, `.xz`, `.zst`, `.bz2`, `.lz4`) | Yes | — | `gzip`, `xz`, `zstd`, `bzip2`, `lz4` |
| **Others** (`.iso`, `.cab`, `.deb`, `.rpm`, `.cpio`, `.lzh`, `.arj`) | Yes | — | `7z`, `bsdtar` |

- **Extract Here** is smart: an archive with one top folder (`game/`) gives you that folder; an
  archive with loose files gets its own folder named after the archive, so it never scatters files.
  If the name is taken, Fylix uses `game (2)` instead of overwriting.
- **Passwords:** Fylix asks for the password when an archive needs one, and asks again if it was
  wrong.
- **Compress** offers ZIP, TAR.GZ and 7z right in the menu. **Compress to…** lets you pick the name,
  format, folder and a password (ZIP and 7z, encrypted with AES-256, needs `7zip`).
- **Double-click** an archive to open it in your archive app (such as Ark). If none is installed,
  Fylix extracts it instead.
- Extraction runs in the background with a progress bar in the status line, and you can cancel it.

## Themes

<img src="docs/themes.png" width="860" alt="Fylix in six themes: Fylix Light, Nord, Dracula, Gruvbox, Tokyo Night and Rosé Pine">

Open **Appearance** with the sliders button at the top of the sidebar, or press **Ctrl+,**. Click a
theme and it applies instantly. Fylix remembers your choice.

The Nord, Dracula, Catppuccin, Gruvbox, Tokyo Night, Rosé Pine and Everforest themes use the
colours of those popular open-source palettes.

## Transparency and blur

<img src="docs/transparency.png" width="860" alt="Fylix with the Catppuccin Mocha theme at 70 percent opacity, the blurred wallpaper showing through">

In **Appearance**, lower **Opacity** to make the window translucent. Turn on **Blur what is behind
the window** to blur the wallpaper and windows underneath, as in the screenshot.

| Desktop | Transparency | Blur |
|---|:-:|---|
| **KDE Plasma** (X11 and Wayland) | Yes | Automatic, through KWin. Needs the *Blur* desktop effect, which is on by default |
| **Hyprland** | Yes | Automatic when `decoration:blur:enabled` is on in your config (the default) |
| **Wayfire, SwayFX** | Yes | Turn on blur in the compositor's settings |
| **X11 with picom** | Yes | Run picom with blur, for example `picom --blur-method dual_kawase` |
| **GNOME** | Yes | GNOME doesn't blur app windows. The *Blur my Shell* extension can |
| **X11 without a compositor** | No | — |

At 100 % opacity Fylix paints the window fully opaque, so it looks normal everywhere.

## Install

### Arch Linux, CachyOS, EndeavourOS, Manjaro

```bash
sudo pacman -S --needed base-devel git
git clone https://github.com/cyb3rl00m/fylix.git
cd fylix/packaging/arch
makepkg -si
```

`makepkg` builds a normal pacman package and installs it along with its dependencies: `qt6-base`,
`qt6-svg`, `kwindowsystem` for KDE blur and `libarchive` for archives. Open **Fylix** from your app
menu, or run `fylix`.

Optional extras: 7-Zip and unrar for the best archive support, kio-fuse for network shares on KDE
(sshfs for SFTP without it), plocate for instant searches everywhere, and avahi to find servers on
your network. KDE Plasma usually has udisks2 and kdeconnect already.

```bash
sudo pacman -S --needed 7zip unrar kio-fuse sshfs plocate avahi
```

**Updating:** `cd fylix && git pull && cd packaging/arch && makepkg -si`

### Ubuntu, Debian, Linux Mint, Pop!_OS

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev libqt6svg6 dpkg-dev debhelper git
git clone https://github.com/cyb3rl00m/fylix.git
cd fylix
bash packaging/debian/build.sh
sudo apt install ./dist/fylix_0.6.0-1_*.deb
sudo apt install 7zip unrar plocate avahi-utils   # optional (unrar is in "multiverse"/"non-free")
```

Or download the ready-made `.deb` from the [latest release](https://github.com/cyb3rl00m/fylix/releases/latest)
(built on Ubuntu 24.04) and install it with `sudo apt install ./fylix_0.6.0-1_amd64.deb`.

GNOME and most other desktops already have gvfs for network shares; on KDE, install `kio-fuse`.

On Ubuntu 25.04+ and Debian 13, also install `libkf6windowsystem-dev` before building to get KDE
blur. Older releases don't ship it, and Fylix builds without it. Only the blur option is missing then.

### Any distribution, from source

You need CMake 3.21+, a C++20 compiler (GCC 11+ or Clang 14+), Qt 6.4+ with Widgets and SVG and,
optionally, KF6 WindowSystem for KDE blur.

```bash
git clone https://github.com/cyb3rl00m/fylix.git
cd fylix
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/fylix                    # try it without installing
sudo cmake --install build       # installs to /usr/local
```

### Uninstall

```bash
sudo pacman -R fylix             # Arch-based, if you used makepkg
sudo apt remove fylix            # Debian-based, if you installed the .deb
rm -rf ~/.config/Fylix           # optional: remove your settings
```

## How to use it

- **Open** a file or folder with a double-click or **Enter**. Use the sidebar to jump to your places,
  bookmarks and drives.
- **Go somewhere by typing:** click empty space in the path bar or press **Ctrl+L**. Then type an
  absolute path, `~/Downloads`, a `file://` link, or a path relative to the folder you're in.
- **Bookmark a folder:** drag it onto the sidebar. Right-click a bookmark to rename or remove it.
- **Split** with **F3**, **search** with **Ctrl+F**, **filter** the folder with **Ctrl+I**.
- **Right-click** anything for the [full menu](#right-click-menu).
- **Copy and move:** Ctrl+C / Ctrl+X, then Ctrl+V in another folder or tab. Or drag files onto a
  folder or into the view: hold **Ctrl** to copy, **Shift** to move, **Ctrl+Shift** to make a link,
  or no key to choose from a menu. Progress shows in the status line.
- **Back and forward** with the side buttons of your mouse, anywhere in the window.
- **Open folders from the terminal:** `fylix ~/Projects ~/Downloads` opens one tab per folder.
  Passing a file opens the folder that contains it.

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Enter` / double-click | Open |
| `Alt + Left` / `Backspace` | Back |
| `Alt + Right` | Forward |
| `Alt + Up` | Parent folder |
| `Ctrl + L` | Type a location |
| `F5` | Refresh |
| Mouse back / forward buttons | Back / Forward |
| `Ctrl + C` / `Ctrl + X` / `Ctrl + V` | Copy / cut / paste files |
| `Ctrl + D` | Duplicate here |
| `Ctrl + Alt + C` | Copy location (the path) |
| `F2` | Rename |
| `Delete` | Move to Trash |
| `Shift + Delete` | Delete permanently (asks first) |
| `Alt + Enter` | Properties |
| `Shift + F4` | Open a terminal here |
| `Ctrl + Shift + N` | New folder |
| `Ctrl + A` | Select all |
| `Ctrl + H` | Show or hide hidden files |
| `Ctrl + 1` / `2` / `3` | Icons, details or compact view |
| `Ctrl + T` / `Ctrl + W` | New tab / close tab |
| `Ctrl + Tab` / `Ctrl + Shift + Tab` | Next / previous tab |
| Middle-click a folder | Open it in a new tab |
| Middle-click a tab | Close it |
| `Ctrl + ,` | Appearance |
| `F3` | Split view / close the other pane |
| `Ctrl + F` | Search |
| `Ctrl + I` | Filter the folder by name |
| `Ctrl + Z` / `Ctrl + Shift + Z` | Undo / redo |
| `Ctrl + N` | New window |
| `Ctrl + +` / `Ctrl + −` / `Ctrl + 0` | Zoom in / out / reset |
| `F9` | Show or hide the sidebar |
| `Alt + Home` | Home folder |
| `Ctrl + Q` | Quit |

## Configuration

All settings are stored in `~/.config/Fylix/Fylix.conf`: theme, opacity, blur, view mode, hidden
files, window size, sidebar width, the last folder you visited and your bookmarks.

Fylix needs no network access, collects no telemetry and has no account.

## FAQ

<details>
<summary><b>How lightweight is it, really?</b></summary>

Measured with a Release build on a virtual X11 display: about **0.1 s** from launch to a visible
window, about **45 MB** of memory with the home folder open, and a **0.9 MB** binary. In a folder
with 20,000 files, loading takes about 0.3 s and painting a full screen of items takes a few
milliseconds. The stress test checks the large-folder painting speed, so it can't quietly get worse.
</details>

<details>
<summary><b>Blur is greyed out in Appearance. Why?</b></summary>

Blur only makes sense below 100 % opacity, so lower that first. Fylix can only ask KDE Plasma for
blur. If the option is still greyed out, either you are not on KDE, or Fylix was built without
KWindowSystem. On other compositors, turn blur on in the compositor itself
(see the [table above](#transparency-and-blur)). It then works on Fylix automatically.
</details>

<details>
<summary><b>The window turned black when I lowered the opacity.</b></summary>

You are on X11 without a compositor, so transparency can't work. Set opacity back to 100 %, or
start a compositor such as picom.
</details>

<details>
<summary><b>Extracting a RAR file says to install "unrar" or "7zip".</b></summary>

Fylix needs one of those tools to read RAR archives (`bsdtar` from libarchive reads most RAR files
too, but not all). On Arch and CachyOS: `sudo pacman -S unrar 7zip`. On Ubuntu and Debian:
`sudo apt install unrar 7zip`.
</details>

<details>
<summary><b>"Open Terminal Here" says no terminal was found.</b></summary>

Fylix looks for Konsole on KDE, Ptyxis, Console or GNOME Terminal on GNOME, and then kitty,
Alacritty, foot, WezTerm, Ghostty, xfce4-terminal, Tilix, Terminator and xterm. To use another one,
set the `TERMINAL` environment variable, for example `TERMINAL=kitty`.
</details>

<details>
<summary><b>A network share won't open.</b></summary>

Fylix needs a helper to mount it: **kio-fuse** on KDE (`sudo pacman -S kio-fuse`), **gvfs** with
its SMB backend on other desktops (`gvfs-smb` on Arch, `gvfs-backends` on Ubuntu), or **sshfs**
for `sftp://`. The error message says which helpers Fylix found. For Windows shares, check the
share name and try your user name in the dialog.
</details>

<details>
<summary><b>My phone shows up but won't open.</b></summary>

For KDE Connect, unlock the phone and allow *Filesystem expose* (sometimes called *Share files*)
in the KDE Connect app. For USB, set the phone's USB mode to *File transfer*; on KDE this needs
`kio-extras`, on other desktops `gvfs-mtp`.
</details>

<details>
<summary><b>Searching "Everywhere" finds files that were deleted, or misses new ones.</b></summary>

With `plocate` installed, "Everywhere" uses its database, which is refreshed once a day. Fylix
hides results that no longer exist. Run `sudo updatedb` to refresh it now. "In Home" and "In This
Folder" always look at the disk directly.
</details>

<details>
<summary><b>Why are some drives missing from Devices?</b></summary>

Fylix lists your system disk once (as `root`) and hides what is only part of it: the btrfs
subvolumes Arch and CachyOS mount at `/home`, `/var/log` and so on, `/boot`, the EFI and recovery
partitions, swap and Snap images. Encrypted partitions that are still locked are not listed yet;
unlock them in your desktop first. New drives appear within a few seconds.
</details>

## Development

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

There is no hosted CI. Instead, `scripts/check.sh` runs everything locally: the formatting check,
a build that treats warnings as errors, and all tests. Add `--sanitize` to also run the tests under
AddressSanitizer and UBSan:

```bash
bash scripts/check.sh --sanitize
```

The tests cover path handling, tab history, file operations, the sidebar, the main window, every
theme and the appearance settings. `tst_stress` also clicks through thousands of random actions
while it creates and deletes folders underneath the window, and checks the 20,000-file painting
speed.

```text
src/filesystem/   Directory model, file operations and jobs, archives, search, Trash, undo, recent items
src/ui/           File views, search results, path bar, sidebar, dialogs (incl. the save/open dialog), icons
src/mainwindow/   Window layout, split panes, main menu, actions and painting
src/themes/       Built-in themes, palette and stylesheet
src/platform/     Desktop apps, devices (UDisks2, KDE Connect), network shares, portal / FileManager1, blur
tests/data/       Test fixtures, including fake UDisks2 / KDE Connect D-Bus services
packaging/        Arch PKGBUILD, Debian packaging, desktop entry, portal files
scripts/check.sh  Local checks (replaces CI)
```

## Credits

Fylix is a collaboration between a human developer and AI assistants.

| | |
|---|---|
| **[cyb3rl00m](https://github.com/cyb3rl00m)** — creator & maintainer | Came up with the idea: a file manager that is genuinely fast and light *and* looks great, with real themes and transparency. Decides what Fylix does and how it looks and feels, tests it on his own CachyOS KDE PC, reports what's broken or ugly, and handles releases and the community. |
| **[Claude](https://claude.ai)** by Anthropic — AI pair programmer | Fixed the prototype's bugs, designed and built the current interface, themes, icons and blur support, the right-click and main menus, file operations, archives, split view, search, devices, network shares and undo, and wrote the test suite, following cyb3rl00m's direction and feedback. |
| **ChatGPT** by OpenAI | Wrote the first prototype. |

Being upfront about how Fylix is made matters to us. If you have questions about the code, open an
issue.

## Contributing

Bug reports, ideas and pull requests are very welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).
Found a security problem? Please see [SECURITY.md](SECURITY.md).

## More apps by cyb3rl00m

- [**Safe Disk Cleaner**](https://github.com/cyb3rl00m/safe-disk-cleaner): see where your disk
  space went, and what is safe to delete
- [**Crash Inspector**](https://github.com/cyb3rl00m/crash-inspector): every crash and error on
  your system in one window
- [**Uninstaller**](https://github.com/cyb3rl00m/uninstaller): completely remove APT, Snap and
  Flatpak apps

## License

[MIT](LICENSE) © 2026 cyb3rl00m
