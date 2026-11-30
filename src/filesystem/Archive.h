#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Archive support through the command-line tools already present on most
// Linux systems: unrar, 7-Zip, bsdtar (libarchive), GNU tar, unzip and the
// single-file compressors. Fylix links against none of them; it picks the
// best installed tool for each format and runs it in the background.
namespace Archive {

enum class Kind {
    None,
    Tar,        // .tar, .tar.gz, .tgz, .tar.xz, .tar.zst, ...
    Zip,        // .zip, .jar, .apk, .cbz, ...
    Rar,        // .rar, .cbr
    SevenZip,   // .7z, .cb7
    Other,      // .iso, .cab, .deb, .rpm, .cpio, .lzh, .arj, ...
    Compressed, // a single compressed file: .gz, .bz2, .xz, .zst, .lz4, ...
};

enum class Format { Zip, TarGz, TarXz, TarZst, SevenZip };

struct Command {
    QString program;
    QStringList arguments;
    QString workingDirectory;
    QString standardOutputFile; // set for decompressors that write to stdout
    // Exit codes that still mean success (7-Zip and unrar use 1 for warnings).
    QList<int> successCodes = {0};

    [[nodiscard]] bool isValid() const {
        return !program.isEmpty();
    }
};

[[nodiscard]] Kind kindOf(const QString& path);
[[nodiscard]] bool isArchive(const QString& path);

// The archive name without its archive extension: "photos.tar.gz" -> "photos",
// "game.part1.rar" -> "game".
[[nodiscard]] QString baseName(const QString& path);

// Name of the tool that would be used, or empty when none is installed.
[[nodiscard]] QString extractorFor(const QString& path);
// "Install unrar or 7zip to open RAR archives." style hint.
[[nodiscard]] QString missingToolHint(const QString& path);

[[nodiscard]] Command
extractCommand(const QString& archive, const QString& destination, const QString& password = {});

[[nodiscard]] QString extension(Format format);
[[nodiscard]] QString label(Format format);
[[nodiscard]] QList<Format> availableFormats();
[[nodiscard]] bool supportsPassword(Format format);

// Creates archive from names (entries of workingDirectory).
[[nodiscard]] Command compressCommand(const QString& workingDirectory,
                                      const QStringList& names,
                                      const QString& archive,
                                      Format format,
                                      const QString& password = {});

// True when a tool's output says the archive is encrypted or the password
// was wrong.
[[nodiscard]] bool outputAsksForPassword(const QString& output);

// Tools are looked up in PATH once and cached; tests reset the cache after
// changing PATH.
void resetToolCache();

} // namespace Archive
