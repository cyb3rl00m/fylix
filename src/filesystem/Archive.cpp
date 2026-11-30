#include "Archive.h"

#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStandardPaths>

namespace Archive {
namespace {

struct SuffixKind {
    const char* suffix;
    Kind kind;
};

// Longest suffixes first so ".tar.gz" wins over ".gz".
const SuffixKind suffixes[] = {
    {".tar.gz", Kind::Tar},      {".tar.bz2", Kind::Tar},    {".tar.xz", Kind::Tar},
    {".tar.zst", Kind::Tar},     {".tar.lz4", Kind::Tar},    {".tar.lzma", Kind::Tar},
    {".tar.lz", Kind::Tar},      {".tar.z", Kind::Tar},      {".tgz", Kind::Tar},
    {".tbz2", Kind::Tar},        {".tbz", Kind::Tar},        {".txz", Kind::Tar},
    {".tzst", Kind::Tar},        {".tlz", Kind::Tar},        {".tar", Kind::Tar},
    {".zip", Kind::Zip},         {".jar", Kind::Zip},        {".apk", Kind::Zip},
    {".xpi", Kind::Zip},         {".cbz", Kind::Zip},        {".rar", Kind::Rar},
    {".cbr", Kind::Rar},         {".7z", Kind::SevenZip},    {".cb7", Kind::SevenZip},
    {".iso", Kind::Other},       {".cab", Kind::Other},      {".deb", Kind::Other},
    {".rpm", Kind::Other},       {".cpio", Kind::Other},     {".xar", Kind::Other},
    {".lzh", Kind::Other},       {".lha", Kind::Other},      {".arj", Kind::Other},
    {".wim", Kind::Other},       {".gz", Kind::Compressed},  {".bz2", Kind::Compressed},
    {".xz", Kind::Compressed},   {".zst", Kind::Compressed}, {".lz4", Kind::Compressed},
    {".lzma", Kind::Compressed}, {".z", Kind::Compressed},
};

// Placeholder passed when the user gave no password, so tools never stop to
// ask on a terminal (bsdtar would otherwise ask forever). For an encrypted
// archive it simply counts as a wrong password.
const QString noPassword = QStringLiteral("fylix-no-password");

QHash<QString, QString>& toolCache() {
    static QHash<QString, QString> cache;
    return cache;
}

QString tool(const QString& name) {
    QHash<QString, QString>& cache = toolCache();
    if (const auto it = cache.constFind(name); it != cache.constEnd()) {
        return *it;
    }
    const QString path = QStandardPaths::findExecutable(name);
    cache.insert(name, path);
    return path;
}

QString firstTool(std::initializer_list<const char*> names) {
    for (const char* name : names) {
        const QString path = tool(QString::fromLatin1(name));
        if (!path.isEmpty()) {
            return path;
        }
    }
    return {};
}

// 7z/7zz are full 7-Zip builds; 7za lacks RAR and some other formats.
QString sevenZip(bool needFull) {
    return needFull ? firstTool({"7z", "7zz"}) : firstTool({"7z", "7zz", "7za"});
}

QString matchedSuffix(const QString& path) {
    static const QStringList known = []() {
        QStringList list;
        for (const SuffixKind& entry : suffixes) {
            list.append(QString::fromLatin1(entry.suffix));
        }
        return list;
    }();
    // Cheap enough to run for every item of a 20,000-file selection.
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    const QStringView name = QStringView(path).mid(slash + 1);
    if (!name.contains(QLatin1Char('.'))) {
        return {};
    }
    for (const QString& suffix : known) {
        if (name.size() > suffix.size() && name.endsWith(suffix, Qt::CaseInsensitive)) {
            return suffix;
        }
    }
    return {};
}

// Decompressor for a single compressed file, as {program, arguments}.
QStringList decompressor(const QString& suffix) {
    const auto pick = [](std::initializer_list<const char*> names) -> QString {
        return firstTool(names);
    };
    QString program;
    if (suffix == QLatin1String(".gz") || suffix == QLatin1String(".z")) {
        program = pick({"pigz", "gzip"});
    } else if (suffix == QLatin1String(".bz2")) {
        program = pick({"lbzip2", "pbzip2", "bzip2"});
    } else if (suffix == QLatin1String(".xz") || suffix == QLatin1String(".lzma")) {
        program = pick({"xz"});
    } else if (suffix == QLatin1String(".zst")) {
        program = pick({"zstd"});
    } else if (suffix == QLatin1String(".lz4")) {
        program = pick({"lz4"});
    }
    if (program.isEmpty()) {
        return {};
    }
    return {program, QStringLiteral("-d"), QStringLiteral("-c")};
}

// A name that can never be mistaken for an option.
QString safeName(const QString& name) {
    return name.startsWith(QLatin1Char('-')) ? QStringLiteral("./") + name : name;
}

} // namespace

Kind kindOf(const QString& path) {
    const QString suffix = matchedSuffix(path);
    if (suffix.isEmpty()) {
        return Kind::None;
    }
    for (const SuffixKind& entry : suffixes) {
        if (suffix == QLatin1String(entry.suffix)) {
            return entry.kind;
        }
    }
    return Kind::None;
}

bool isArchive(const QString& path) {
    return kindOf(path) != Kind::None;
}

QString baseName(const QString& path) {
    const QString name = QFileInfo(path).fileName();
    const QString suffix = matchedSuffix(path);
    QString base = suffix.isEmpty() ? name : name.left(name.size() - suffix.size());
    // Multi-volume RAR: "game.part1.rar" / "game.part01.rar".
    static const QRegularExpression partPattern(QStringLiteral("\\.part0*1$"),
                                                QRegularExpression::CaseInsensitiveOption);
    base.remove(partPattern);
    return base.isEmpty() ? name : base;
}

QString extractorFor(const QString& path) {
    return QFileInfo(extractCommand(path, QStringLiteral("/tmp")).program).fileName();
}

QString missingToolHint(const QString& path) {
    switch (kindOf(path)) {
    case Kind::Rar:
        return QStringLiteral("Install \"unrar\" or \"7zip\" to open RAR archives.");
    case Kind::SevenZip:
        return QStringLiteral("Install \"7zip\" or \"libarchive\" (bsdtar) to open 7z archives.");
    case Kind::Compressed:
        return QStringLiteral(
            "Install the matching tool (gzip, bzip2, xz, zstd or lz4) or \"7zip\".");
    case Kind::None:
        return QStringLiteral("This file is not an archive Fylix knows.");
    default:
        return QStringLiteral("Install \"libarchive\" (bsdtar) or \"7zip\" to open this archive.");
    }
}

Command
extractCommand(const QString& archive, const QString& destination, const QString& password) {
    Command command;
    const QString suffix = matchedSuffix(archive);
    const Kind kind = kindOf(archive);
    const QString pass = password.isEmpty() ? noPassword : password;
    const QString dest =
        destination.endsWith(QLatin1Char('/')) ? destination : destination + QLatin1Char('/');

    const auto useSevenZip = [&](const QString& program) {
        command.program = program;
        command.arguments = {QStringLiteral("x"),
                             QStringLiteral("-y"),
                             QStringLiteral("-bd"),
                             QStringLiteral("-bsp1"),
                             QStringLiteral("-p") + pass,
                             QStringLiteral("-o") + destination,
                             QStringLiteral("--"),
                             archive};
        command.successCodes = {0, 1};
    };
    const auto useBsdtar = [&](const QString& program) {
        command.program = program;
        command.arguments = {QStringLiteral("-x"),
                             QStringLiteral("-f"),
                             archive,
                             QStringLiteral("-C"),
                             destination,
                             QStringLiteral("--passphrase"),
                             pass};
    };

    switch (kind) {
    case Kind::None:
        return command;

    case Kind::Rar:
        if (const QString unrar = tool(QStringLiteral("unrar")); !unrar.isEmpty()) {
            command.program = unrar;
            command.arguments = {QStringLiteral("x"),
                                 QStringLiteral("-y"),
                                 QStringLiteral("-o+"),
                                 password.isEmpty() ? QStringLiteral("-p-")
                                                    : QStringLiteral("-p") + password,
                                 QStringLiteral("--"),
                                 archive,
                                 dest};
            command.successCodes = {0, 1};
        } else if (const QString full = sevenZip(true); !full.isEmpty()) {
            useSevenZip(full);
        } else if (const QString bsdtar = tool(QStringLiteral("bsdtar")); !bsdtar.isEmpty()) {
            useBsdtar(bsdtar);
        }
        return command;

    case Kind::SevenZip:
    case Kind::Zip:
    case Kind::Other:
        // 7-Zip handles every variant (AES, LZMA, Deflate64, encrypted headers)
        // and reports progress; bsdtar is the near-universal fallback.
        if (const QString seven = sevenZip(kind != Kind::SevenZip && kind != Kind::Zip);
            !seven.isEmpty()) {
            useSevenZip(seven);
        } else if (const QString bsdtar = tool(QStringLiteral("bsdtar")); !bsdtar.isEmpty()) {
            useBsdtar(bsdtar);
        } else if (kind == Kind::Zip) {
            if (const QString unzip = tool(QStringLiteral("unzip")); !unzip.isEmpty()) {
                command.program = unzip;
                command.arguments = {QStringLiteral("-o"),
                                     QStringLiteral("-P"),
                                     pass,
                                     archive,
                                     QStringLiteral("-d"),
                                     destination};
                command.successCodes = {0, 1};
            }
        }
        return command;

    case Kind::Tar:
        if (const QString bsdtar = tool(QStringLiteral("bsdtar")); !bsdtar.isEmpty()) {
            command.program = bsdtar;
            command.arguments = {QStringLiteral("-x"),
                                 QStringLiteral("-f"),
                                 archive,
                                 QStringLiteral("-C"),
                                 destination};
        } else if (const QString tar = tool(QStringLiteral("tar")); !tar.isEmpty()) {
            command.program = tar;
            command.arguments = {QStringLiteral("-x"),
                                 QStringLiteral("-f"),
                                 archive,
                                 QStringLiteral("-C"),
                                 destination};
        }
        return command;

    case Kind::Compressed: {
        const QString output = dest + baseName(archive);
        if (const QStringList program = decompressor(suffix); !program.isEmpty()) {
            command.program = program.constFirst();
            command.arguments = program.mid(1);
            command.arguments << QStringLiteral("--") << archive;
            command.standardOutputFile = output;
        } else if (const QString seven = sevenZip(false); !seven.isEmpty() &&
                                                          suffix != QLatin1String(".zst") &&
                                                          suffix != QLatin1String(".lz4")) {
            useSevenZip(seven);
        }
        return command;
    }
    }
    return command;
}

QString extension(Format format) {
    switch (format) {
    case Format::Zip:
        return QStringLiteral(".zip");
    case Format::TarGz:
        return QStringLiteral(".tar.gz");
    case Format::TarXz:
        return QStringLiteral(".tar.xz");
    case Format::TarZst:
        return QStringLiteral(".tar.zst");
    case Format::SevenZip:
        return QStringLiteral(".7z");
    }
    return {};
}

QString label(Format format) {
    return extension(format).mid(1).toUpper();
}

QList<Format> availableFormats() {
    QList<Format> formats;
    const QString bsdtar = tool(QStringLiteral("bsdtar"));
    const QString tar = tool(QStringLiteral("tar"));
    const QString seven = sevenZip(false);

    if (!bsdtar.isEmpty() || !seven.isEmpty() || !tool(QStringLiteral("zip")).isEmpty()) {
        formats.append(Format::Zip);
    }
    if (!bsdtar.isEmpty() || (!tar.isEmpty() && !tool(QStringLiteral("gzip")).isEmpty())) {
        formats.append(Format::TarGz);
    }
    if (!bsdtar.isEmpty() || (!tar.isEmpty() && !tool(QStringLiteral("xz")).isEmpty())) {
        formats.append(Format::TarXz);
    }
    if (!tar.isEmpty() && !tool(QStringLiteral("zstd")).isEmpty()) {
        formats.append(Format::TarZst);
    }
    if (!seven.isEmpty()) {
        formats.append(Format::SevenZip);
    }
    return formats;
}

bool supportsPassword(Format format) {
    return (format == Format::Zip || format == Format::SevenZip) && !sevenZip(false).isEmpty();
}

Command compressCommand(const QString& workingDirectory,
                        const QStringList& names,
                        const QString& archive,
                        Format format,
                        const QString& password) {
    Command command;
    command.workingDirectory = workingDirectory;
    QStringList entries;
    for (const QString& name : names) {
        entries.append(safeName(name));
    }

    const QString seven = sevenZip(false);
    const QString bsdtar = tool(QStringLiteral("bsdtar"));
    const QString tar = tool(QStringLiteral("tar"));

    const auto useSevenZip = [&](const QString& type) {
        command.program = seven;
        command.arguments = {QStringLiteral("a"),
                             QStringLiteral("-t") + type,
                             QStringLiteral("-y"),
                             QStringLiteral("-bd"),
                             QStringLiteral("-bsp1")};
        if (!password.isEmpty()) {
            command.arguments << QStringLiteral("-p") + password;
            if (type == QLatin1String("7z")) {
                command.arguments << QStringLiteral("-mhe=on"); // hide file names too
            }
        }
        command.arguments << QStringLiteral("--") << archive << entries;
    };

    switch (format) {
    case Format::SevenZip:
        if (!seven.isEmpty()) {
            useSevenZip(QStringLiteral("7z"));
        }
        break;
    case Format::Zip:
        if (!password.isEmpty() && !seven.isEmpty()) {
            useSevenZip(QStringLiteral("zip"));
        } else if (!bsdtar.isEmpty()) {
            command.program = bsdtar;
            command.arguments =
                QStringList{
                    QStringLiteral("-a"), QStringLiteral("-c"), QStringLiteral("-f"), archive} +
                entries;
        } else if (!seven.isEmpty()) {
            useSevenZip(QStringLiteral("zip"));
        } else if (const QString zip = tool(QStringLiteral("zip")); !zip.isEmpty()) {
            command.program = zip;
            command.arguments =
                QStringList{
                    QStringLiteral("-r"), QStringLiteral("-y"), QStringLiteral("-q"), archive} +
                entries;
        }
        break;
    case Format::TarGz:
    case Format::TarXz:
    case Format::TarZst:
        // GNU tar picks the compressor from the suffix (-a) and uses the
        // fast multi-threaded zstd/xz binaries; bsdtar works everywhere.
        if (format == Format::TarZst && !tar.isEmpty() && !tool(QStringLiteral("zstd")).isEmpty()) {
            command.program = tar;
        } else if (!bsdtar.isEmpty()) {
            command.program = bsdtar;
        } else if (!tar.isEmpty()) {
            command.program = tar;
        }
        if (!command.program.isEmpty()) {
            command.arguments =
                QStringList{
                    QStringLiteral("-a"), QStringLiteral("-c"), QStringLiteral("-f"), archive} +
                entries;
        }
        break;
    }
    return command;
}

bool outputAsksForPassword(const QString& output) {
    if (output.contains(QLatin1String("not supported"), Qt::CaseInsensitive)) {
        return false;
    }
    static const QRegularExpression pattern(QStringLiteral("password|passphrase|encrypted"),
                                            QRegularExpression::CaseInsensitiveOption);
    return pattern.match(output).hasMatch();
}

void resetToolCache() {
    toolCache().clear();
}

} // namespace Archive
