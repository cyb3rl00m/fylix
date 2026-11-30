#pragma once

#include <QString>

namespace PathUtils {

// Turns text typed into the location bar (or passed on the command line) into an
// absolute, cleaned path. Supports "~", "~/sub", file:// URLs and paths relative to
// basePath. The result is not checked for existence. Returns an empty string for
// empty input or non-local URLs.
[[nodiscard]] QString resolveLocation(const QString& input, const QString& basePath);

// Resolves a command-line argument to a directory that Fylix can open. If the
// argument names a file, its parent directory is returned. Returns an empty string
// when nothing usable exists.
[[nodiscard]] QString directoryForArgument(const QString& argument, const QString& basePath);

// True when name is a single, non-empty file name component (no separators,
// not "." or "..", no NUL characters).
[[nodiscard]] bool isValidEntryName(const QString& name);

} // namespace PathUtils
