# Fylix File Manager

Fylix is a modern, lightweight Linux file manager built with C++20 and Qt 6 Widgets.

## Features

The initial development release provides a native desktop application with the following functionality:

- Native Qt Widgets interface without Electron.
- Filesystem browsing through `QFileSystemModel`.
- Home, Desktop, Documents, Downloads, Pictures, Music, Videos and root locations, using XDG paths where available.
- Sidebar storage-volume listing through `QStorageInfo`.
- Persistent folder bookmarks with rename, removal and drag-and-drop support.
- Multiple tabs with independent navigation histories.
- Back, forward, parent-directory and refresh navigation.
- Three browsing modes: icon grid, detailed list and compact list.
- Hidden-file visibility control.
- Folder creation and empty-file creation.
- File and folder renaming.
- Move-to-Trash operation for one or more selected items using Qt's desktop integration.
- Opening files through the desktop's default application.
- Context menus and basic file properties.
- Ten built-in color themes with a theme selector in Settings.
- Persistent application settings using `QSettings`.
- Keyboard shortcuts for common navigation and browsing tasks.
- Freedesktop desktop-entry and icon integration.
- Arch and Debian packaging foundations.

The following advanced features are not yet implemented: queued asynchronous copy and move operations, recursive search, split view, custom theme editing, archive creation and extraction, full permission editing, detailed device management, and rich media previews. The current interface does not claim these features are available.

## Requirements

- Linux.
- C++20 compiler: GCC 11 or newer, or Clang 14 or newer.
- CMake 3.21 or newer.
- Qt 6.4 or newer, with the Widgets development component.
- Ninja (optional, recommended).
- A desktop file association handler for opening files through `QDesktopServices`.

On Debian or Ubuntu:

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev
```

On Arch Linux and compatible distributions:

```bash
sudo pacman -S --needed base-devel cmake ninja qt6-base
```

## Installation

### Build from source

From the repository root, configure and build:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Run directly from the build directory:

```bash
./build/fylix
```

Install system-wide:

```bash
sudo cmake --install build
```

The default installation prefix is `/usr/local`. To install under `/usr`, configure with:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
sudo cmake --install build
```

### Arch-based distributions

The `PKGBUILD` in `packaging/arch/` builds directly from the checked-out repository.

From the repository root:

```bash
cd packaging/arch
makepkg -si
```

The repository root must remain available while `makepkg` runs because the PKGBUILD uses the source tree two directories above its location.

### Debian-based distributions

Install the Debian packaging tools:

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev dpkg-dev debhelper
```

Build the package from the repository root:

```bash
bash packaging/debian/build.sh
```

The generated `.deb` package is copied to the repository's `dist/` directory.

## Usage

Launch Fylix from the desktop application menu after installation, or run:

```bash
fylix
```

When running from a source build:

```bash
./build/fylix
```

Folders, files and `file://` URLs can be passed as arguments; each opens in its own
tab, and a file opens its containing folder:

```bash
fylix ~/Downloads /etc/fstab
```

Paths typed into the location field may be absolute, start with `~`, be `file://`
URLs, or be relative to the folder currently shown.

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl + T` | New tab |
| `Ctrl + W` | Close tab |
| `Ctrl + Tab` | Next tab |
| `Ctrl + Shift + Tab` | Previous tab |
| `Ctrl + L` | Focus the location field |
| `Ctrl + H` | Toggle hidden files |
| `Ctrl + A` | Select all items (select all text when the location field has focus) |
| `Enter` | Open the selected item |
| `F2` | Rename the selected item |
| `Delete` | Move the selection to Trash |
| `Escape` | Discard the edit in the location field |
| `Ctrl + Shift + N` | Create a folder |
| `Alt + Left` | Back |
| `Alt + Right` | Forward |
| `Alt + Up` | Parent directory |
| `F5` | Refresh |

## Configuration

Fylix uses Qt `QSettings` and the standard Linux configuration location. With the current application and organization names, the configuration is normally stored at:

```text
~/.config/Fylix/Fylix.conf
```

Settings currently include window geometry, the last visited directory, the selected appearance theme, sidebar bookmarks, hidden-file visibility and the view mode.

Fylix does not require environment variables, network access, telemetry or an account.

## Project structure

```text
src/main.cpp                 Application entry point
src/mainwindow/              Main window and navigation actions
src/filesystem/              Filesystem model and path helpers
src/ui/                      File browser, tabs and sidebar
src/themes/                  Built-in theme management
resources/                   Qt resources and application icon
packaging/arch/              Arch Linux package recipe
packaging/debian/            Debian package metadata and build script
tests/                       Automated tests
.github/                     CI and contribution templates
```

## Development

Configure a test-enabled build:

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON
cmake --build build --parallel
```

Run the test suite:

```bash
ctest --test-dir build --output-on-failure
```

The suite contains unit and GUI tests (run headless with `QT_QPA_PLATFORM=offscreen`,
which CTest sets automatically) and `tst_stress`, a randomised soak test that
drives the main window while creating and deleting folders underneath it. Tune it
with `FYLIX_STRESS_STEPS` and `FYLIX_STRESS_SEED`:

```bash
FYLIX_STRESS_STEPS=6000 FYLIX_STRESS_SEED=42 ./build/tst_stress
```

To build and test with AddressSanitizer and UndefinedBehaviorSanitizer:

```bash
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

Check C++ formatting:

```bash
find src tests -type f \( -name '*.cpp' -o -name '*.h' \) \
  -print0 | xargs -0 clang-format --dry-run --Werror
```

Build with another compiler by setting `CXX` before configuring a fresh build directory. For example:

```bash
CXX=clang++ cmake -S . -B build-clang -G Ninja
cmake --build build-clang
```

The CI workflow builds the application, checks formatting and runs the automated test suite on Ubuntu, once normally and once under AddressSanitizer and UBSan.

## Contributing

Please read [CONTRIBUTING.md](CONTRIBUTING.md) before submitting changes.

## Security

Please read [SECURITY.md](SECURITY.md) for private vulnerability reporting.

## License

Fylix is distributed under the [MIT License](LICENSE).
