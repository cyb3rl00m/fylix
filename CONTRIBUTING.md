# Contributing to Fylix

Thank you for helping improve Fylix File Manager.

## Development environment

Fylix is a C++20 and Qt 6 Widgets application built with CMake.

Install the build tools and Qt development packages for your distribution.

Debian and Ubuntu:

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-base-dev-tools libqt6svg6 clang-format
```

Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-svg kwindowsystem clang
```

Clone the repository and configure a development build:

```bash
git clone https://github.com/cyb3rl00m/fylix.git
cd fylix
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build
```

## Coding style

- Use C++20 and Qt 6 APIs.
- Follow the repository's `.clang-format` configuration.
- Use four spaces for indentation.
- Prefer clear names and small, focused classes.
- Keep filesystem logic separate from widgets.
- Use Qt parent ownership for QObject-based objects where appropriate.
- Avoid blocking the GUI thread during potentially long filesystem operations.
- Handle filesystem errors explicitly.
- Never assume that user directories have fixed English-language paths.
- Do not follow symbolic links recursively unless the operation explicitly requires it and handles cycles safely.
- Do not add a mandatory dependency for an optional integration.

Format changed C++ files with:

```bash
clang-format -i path/to/file.cpp path/to/file.h
```

## Tests

Tests must use temporary directories and files. Do not create, modify, or delete data in a developer's personal directories.

Build and run all tests:

```bash
cmake -S . -B build -G Ninja -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

There is no hosted CI. Before opening a pull request, run the same checks locally:

```bash
bash scripts/check.sh             # formatting, warning-free build, all tests
bash scripts/check.sh --sanitize  # additionally under AddressSanitizer + UBSan
```

Add regression tests for filesystem edge cases, including spaces, Unicode names, symbolic links, missing paths, and permission failures where the test environment permits them.

## Commit messages

Use the Conventional Commits format:

```text
type(scope): concise description
```

Common types include `feat`, `fix`, `perf`, `refactor`, `test`, `docs`, and `build`.

Example:

```text
feat(navigation): preserve history when changing tabs
```

## Pull requests

Before opening a pull request:

- [ ] The project builds successfully.
- [ ] `bash scripts/check.sh` passes.
- [ ] Changed C++ files follow the formatting configuration.
- [ ] Filesystem errors are handled.
- [ ] No destructive test touches personal data.
- [ ] Documentation reflects the actual behavior.
- [ ] The changelog is updated.
- [ ] No credentials, personal data, or generated build artifacts are committed.
