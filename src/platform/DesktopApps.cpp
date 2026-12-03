#include "DesktopApps.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMimeDatabase>
#include <QMimeType>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>
#include <sys/stat.h>

QIcon DesktopApp::icon() const {
    if (iconName.isEmpty()) {
        return QIcon::fromTheme(QStringLiteral("application-x-executable"));
    }
    if (QFileInfo(iconName).isAbsolute()) {
        return QIcon(iconName);
    }
    return QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("application-x-executable")));
}

namespace DesktopApps {
namespace {

QStringList envList(const char* name, const QString& fallback) {
    QString value = qEnvironmentVariable(name);
    if (value.isEmpty()) {
        value = fallback;
    }
    QStringList list;
    for (const QString& entry : value.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        list.append(QDir::cleanPath(entry));
    }
    return list;
}

QString configHome() {
    const QString value = qEnvironmentVariable("XDG_CONFIG_HOME");
    return value.isEmpty() ? QDir::homePath() + QStringLiteral("/.config") : value;
}

QString dataHome() {
    const QString value = qEnvironmentVariable("XDG_DATA_HOME");
    return value.isEmpty() ? QDir::homePath() + QStringLiteral("/.local/share") : value;
}

// Highest priority first.
QStringList applicationDirs() {
    QStringList dirs{dataHome() + QStringLiteral("/applications")};
    for (const QString& dir :
         envList("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"))) {
        dirs.append(dir + QStringLiteral("/applications"));
    }
    dirs.removeDuplicates();
    return dirs;
}

QStringList desktopNames() {
    QStringList names;
    for (const QString& name :
         qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
        names.append(name.toLower());
    }
    return names;
}

QStringList mimeappsFiles() {
    QStringList dirs{configHome()};
    dirs += envList("XDG_CONFIG_DIRS", QStringLiteral("/etc/xdg"));
    dirs.append(dataHome() + QStringLiteral("/applications"));
    for (const QString& dir :
         envList("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"))) {
        dirs.append(dir + QStringLiteral("/applications"));
    }

    QStringList files;
    const QStringList desktops = desktopNames();
    for (const QString& dir : dirs) {
        for (const QString& desktop : desktops) {
            files.append(dir + QLatin1Char('/') + desktop + QStringLiteral("-mimeapps.list"));
        }
        files.append(dir + QStringLiteral("/mimeapps.list"));
    }
    for (const QString& dir :
         envList("XDG_DATA_DIRS", QStringLiteral("/usr/local/share:/usr/share"))) {
        files.append(dir + QStringLiteral("/applications/defaults.list"));
    }
    files.removeDuplicates();
    return files;
}

QString unescapeValue(const QString& value) {
    QString result;
    result.reserve(value.size());
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (c == QLatin1Char('\\') && i + 1 < value.size()) {
            const QChar next = value.at(++i);
            switch (next.unicode()) {
            case 's':
                result += QLatin1Char(' ');
                break;
            case 'n':
                result += QLatin1Char('\n');
                break;
            case 't':
                result += QLatin1Char('\t');
                break;
            case 'r':
                result += QLatin1Char('\r');
                break;
            case '\\':
                result += QLatin1Char('\\');
                break;
            default:
                result += QLatin1Char('\\');
                result += next;
            }
        } else {
            result += c;
        }
    }
    return result;
}

QStringList splitList(const QString& value) {
    QStringList list;
    for (const QString& entry : value.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString trimmed = entry.trimmed();
        if (!trimmed.isEmpty()) {
            list.append(trimmed);
        }
    }
    return list;
}

struct Parsed {
    DesktopApp app;
    bool hidden = false; // "deleted": hides the same id in lower-priority dirs
    bool usable = false;
    QStringList onlyShowIn;
    QStringList notShowIn;
};

Parsed parseDesktopFile(const QString& path, const QString& id) {
    Parsed parsed;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return parsed;
    }

    const QLocale locale;
    const QString language = locale.name().section(QLatin1Char('_'), 0, 0);
    const QString fullLocale = locale.name();

    QHash<QString, QString> values;
    bool inEntry = false;
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('['))) {
            if (inEntry) {
                break; // only [Desktop Entry] matters
            }
            inEntry = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        if (!inEntry) {
            continue;
        }
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0) {
            continue;
        }
        const QString key = line.left(equals).trimmed();
        if (!values.contains(key)) {
            values.insert(key, line.mid(equals + 1).trimmed());
        }
    }

    const auto localized = [&](const QString& key) {
        for (const QString& candidate : {key + QLatin1Char('[') + fullLocale + QLatin1Char(']'),
                                         key + QLatin1Char('[') + language + QLatin1Char(']'),
                                         key}) {
            if (values.contains(candidate)) {
                return unescapeValue(values.value(candidate));
            }
        }
        return QString();
    };
    const auto boolean = [&](const QString& key) {
        return values.value(key) == QLatin1String("true");
    };

    parsed.hidden = boolean(QStringLiteral("Hidden"));
    if (values.value(QStringLiteral("Type")) != QLatin1String("Application")) {
        return parsed;
    }

    const QString tryExec = unescapeValue(values.value(QStringLiteral("TryExec")));
    if (!tryExec.isEmpty() &&
        (QFileInfo(tryExec).isAbsolute() ? !QFileInfo(tryExec).isExecutable()
                                         : QStandardPaths::findExecutable(tryExec).isEmpty())) {
        return parsed;
    }

    DesktopApp& app = parsed.app;
    app.id = id;
    app.filePath = path;
    app.name = localized(QStringLiteral("Name"));
    app.iconName = unescapeValue(values.value(QStringLiteral("Icon")));
    app.exec = unescapeValue(values.value(QStringLiteral("Exec")));
    app.terminal = boolean(QStringLiteral("Terminal"));
    app.noDisplay = boolean(QStringLiteral("NoDisplay"));

    static const QMimeDatabase database;
    for (const QString& mime : splitList(values.value(QStringLiteral("MimeType")))) {
        const QMimeType type = database.mimeTypeForName(mime);
        app.mimeTypes.append(type.isValid() ? type.name() : mime);
    }
    parsed.onlyShowIn = splitList(values.value(QStringLiteral("OnlyShowIn")));
    parsed.notShowIn = splitList(values.value(QStringLiteral("NotShowIn")));
    parsed.usable = app.isValid() && !app.name.isEmpty();
    return parsed;
}

bool shownHere(const Parsed& parsed) {
    const QStringList desktops = desktopNames();
    const auto matches = [&desktops](const QStringList& list) {
        for (const QString& entry : list) {
            if (desktops.contains(entry.toLower())) {
                return true;
            }
        }
        return false;
    };
    if (!parsed.onlyShowIn.isEmpty() && !matches(parsed.onlyShowIn)) {
        return false;
    }
    return !matches(parsed.notShowIn);
}

struct Associations {
    QHash<QString, QStringList> defaults; // mime -> ids in priority order
    QHash<QString, QStringList> added;
    QHash<QString, QSet<QString>> removed;
};

struct Cache {
    bool loaded = false;
    QHash<QString, qint64> stamps;   // watched path -> mtime
    QHash<QString, DesktopApp> apps; // by id; includes NoDisplay apps
    QList<DesktopApp> visible;
    Associations associations;
};

Cache& cache() {
    static Cache instance;
    return instance;
}

qint64 stampOf(const QString& path) {
    struct stat status {};
    if (::stat(QFile::encodeName(path).constData(), &status) != 0) {
        return -1;
    }
    return static_cast<qint64>(status.st_mtim.tv_sec) * 1000000000LL + status.st_mtim.tv_nsec;
}

QStringList watchedPaths() {
    QStringList paths = applicationDirs();
    paths += mimeappsFiles();
    return paths;
}

void loadAssociations(Associations& associations, const QHash<QString, DesktopApp>& apps) {
    static const QMimeDatabase database;
    const auto canonical = [](const QString& mime) {
        const QMimeType type = database.mimeTypeForName(mime);
        return type.isValid() ? type.name() : mime;
    };

    for (const QString& path : mimeappsFiles()) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }
        QString group;
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine().trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            if (line.startsWith(QLatin1Char('['))) {
                group = line;
                continue;
            }
            const qsizetype equals = line.indexOf(QLatin1Char('='));
            if (equals <= 0) {
                continue;
            }
            const QString mime = canonical(line.left(equals).trimmed());
            const QStringList ids = splitList(line.mid(equals + 1));
            if (group == QLatin1String("[Default Applications]")) {
                for (const QString& id : ids) {
                    if (apps.contains(id)) {
                        associations.defaults[mime].append(id);
                    }
                }
            } else if (group == QLatin1String("[Added Associations]")) {
                for (const QString& id : ids) {
                    if (apps.contains(id) && !associations.added[mime].contains(id)) {
                        associations.added[mime].append(id);
                    }
                }
            } else if (group == QLatin1String("[Removed Associations]")) {
                for (const QString& id : ids) {
                    associations.removed[mime].insert(id);
                }
            }
        }
    }
}

void ensureLoaded() {
    Cache& data = cache();

    if (data.loaded) {
        bool stale = false;
        for (auto it = data.stamps.cbegin(); it != data.stamps.cend(); ++it) {
            if (stampOf(it.key()) != it.value()) {
                stale = true;
                break;
            }
        }
        if (!stale) {
            return;
        }
    }

    data = Cache();
    data.loaded = true;
    for (const QString& path : watchedPaths()) {
        data.stamps.insert(path, stampOf(path));
    }

    QSet<QString> seen;
    for (const QString& dir : applicationDirs()) {
        QDirIterator it(
            dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            // Files in subdirectories get ids like "kde-foo.desktop".
            const QString id =
                QDir(dir).relativeFilePath(path).replace(QLatin1Char('/'), QLatin1Char('-'));
            if (seen.contains(id)) {
                continue;
            }
            seen.insert(id);
            const Parsed parsed = parseDesktopFile(path, id);
            if (parsed.hidden || !parsed.usable || !shownHere(parsed)) {
                continue;
            }
            data.apps.insert(id, parsed.app);
            if (!parsed.app.noDisplay) {
                data.visible.append(parsed.app);
            }
        }
    }

    std::sort(
        data.visible.begin(), data.visible.end(), [](const DesktopApp& a, const DesktopApp& b) {
            return a.name.localeAwareCompare(b.name) < 0;
        });

    loadAssociations(data.associations, data.apps);
}

QStringList mimeChain(const QString& mimeType) {
    static const QMimeDatabase database;
    const QMimeType type = database.mimeTypeForName(mimeType);
    if (!type.isValid()) {
        return {mimeType};
    }
    QStringList chain{type.name()};
    chain += type.allAncestors();
    return chain;
}

QString shellQuote(const QString& value) {
    QString quoted = value;
    quoted.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

struct TerminalInfo {
    const char* program;
    const char* workdirFlag; // "--working-directory=" style when it ends with '='
    const char* execFlag;    // empty: the command follows directly
};

const TerminalInfo terminals[] = {
    {"konsole", "--workdir", "-e"},
    {"ptyxis", "--working-directory=", "--"},
    {"kgx", "--working-directory=", "--"},
    {"gnome-terminal", "--working-directory=", "--"},
    {"kitty", "--directory", ""},
    {"alacritty", "--working-directory", "-e"},
    {"foot", "--working-directory=", ""},
    {"wezterm", "", "start --"},
    {"ghostty", "--working-directory=", "-e"},
    {"xfce4-terminal", "--working-directory=", "-x"},
    {"tilix", "--working-directory=", "-e"},
    {"terminator", "--working-directory=", "-x"},
    {"lxterminal", "--working-directory=", "-e"},
    {"mate-terminal", "--working-directory=", "-x"},
    {"xterm", "", "-e"},
};

const TerminalInfo* preferredTerminal() {
    QStringList order;
    const QString fromEnvironment = qEnvironmentVariable("TERMINAL");
    if (!fromEnvironment.isEmpty()) {
        order.append(QFileInfo(fromEnvironment).fileName());
    }
    const QStringList desktops = desktopNames();
    if (desktops.contains(QStringLiteral("kde"))) {
        order.append(QStringLiteral("konsole"));
    } else if (desktops.contains(QStringLiteral("gnome"))) {
        order << QStringLiteral("ptyxis") << QStringLiteral("kgx")
              << QStringLiteral("gnome-terminal");
    } else if (desktops.contains(QStringLiteral("xfce"))) {
        order.append(QStringLiteral("xfce4-terminal"));
    }
    for (const TerminalInfo& info : terminals) {
        order.append(QString::fromLatin1(info.program));
    }
    for (const QString& name : order) {
        for (const TerminalInfo& info : terminals) {
            if (name == QLatin1String(info.program) &&
                !QStandardPaths::findExecutable(name).isEmpty()) {
                return &info;
            }
        }
    }
    return nullptr;
}

bool startDetached(const QStringList& command, const QString& workingDirectory, QString* error) {
    if (command.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("The application has no command to run.");
        }
        return false;
    }
    QString program = command.constFirst();
    if (!QFileInfo(program).isAbsolute()) {
        const QString found = QStandardPaths::findExecutable(program);
        if (found.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("\"%1\" is not installed.").arg(program);
            }
            return false;
        }
        program = found;
    }
    if (!QProcess::startDetached(program, command.mid(1), workingDirectory)) {
        if (error != nullptr) {
            *error =
                QStringLiteral("\"%1\" could not be started.").arg(QFileInfo(program).fileName());
        }
        return false;
    }
    return true;
}

QStringList wrapInTerminal(const QStringList& command) {
    const TerminalInfo* info = preferredTerminal();
    if (info == nullptr) {
        return command;
    }
    QStringList wrapped{QString::fromLatin1(info->program)};
    const QString execFlag = QString::fromLatin1(info->execFlag);
    if (!execFlag.isEmpty()) {
        wrapped += execFlag.split(QLatin1Char(' '));
    }
    if (QLatin1String(info->program) == QLatin1String("tilix")) {
        // tilix -e takes the whole command as one string.
        QStringList quoted;
        for (const QString& part : command) {
            quoted.append(shellQuote(part));
        }
        wrapped.append(quoted.join(QLatin1Char(' ')));
        return wrapped;
    }
    wrapped += command;
    return wrapped;
}

} // namespace

QList<DesktopApp> all() {
    ensureLoaded();
    return cache().visible;
}

DesktopApp byId(const QString& id) {
    ensureLoaded();
    return cache().apps.value(id);
}

QList<DesktopApp> forMimeType(const QString& mimeType) {
    ensureLoaded();
    const Cache& data = cache();
    const QStringList chain = mimeChain(mimeType);

    QStringList ids;
    const DesktopApp preferred = defaultFor(mimeType);
    if (preferred.isValid()) {
        ids.append(preferred.id);
    }

    // Exact type first, then apps for parent types (text/plain for source code).
    for (const QString& mime : chain) {
        const QSet<QString> removed = data.associations.removed.value(mime);
        for (const QString& id : data.associations.added.value(mime)) {
            if (!ids.contains(id) && !removed.contains(id)) {
                ids.append(id);
            }
        }
        QList<DesktopApp> declared;
        for (const DesktopApp& app : data.apps) {
            if (app.mimeTypes.contains(mime) && !ids.contains(app.id) &&
                !removed.contains(app.id)) {
                declared.append(app);
            }
        }
        std::sort(declared.begin(), declared.end(), [](const DesktopApp& a, const DesktopApp& b) {
            return a.name.localeAwareCompare(b.name) < 0;
        });
        for (const DesktopApp& app : declared) {
            ids.append(app.id);
        }
    }

    QList<DesktopApp> apps;
    for (const QString& id : ids) {
        apps.append(data.apps.value(id));
    }
    return apps;
}

DesktopApp defaultFor(const QString& mimeType) {
    ensureLoaded();
    const Cache& data = cache();
    const QStringList chain = mimeChain(mimeType);
    for (const QString& mime : chain) {
        const QStringList ids = data.associations.defaults.value(mime);
        if (!ids.isEmpty()) {
            return data.apps.value(ids.constFirst());
        }
    }
    // No explicit default: the first app that declares the exact type.
    for (const QString& mime : chain) {
        const QSet<QString> removed = data.associations.removed.value(mime);
        for (const QString& id : data.associations.added.value(mime)) {
            if (!removed.contains(id)) {
                return data.apps.value(id);
            }
        }
        QList<DesktopApp> candidates;
        for (const DesktopApp& app : data.apps) {
            if (app.mimeTypes.contains(mime) && !removed.contains(app.id)) {
                candidates.append(app);
            }
        }
        if (!candidates.isEmpty()) {
            std::sort(
                candidates.begin(), candidates.end(), [](const DesktopApp& a, const DesktopApp& b) {
                    return a.name.localeAwareCompare(b.name) < 0;
                });
            return candidates.constFirst();
        }
    }
    return {};
}

QString mimeTypeOf(const QString& path) {
    static const QMimeDatabase database;
    const QFileInfo info(path);
    if (info.isDir()) {
        return QStringLiteral("inode/directory");
    }
    struct stat status {};
    const bool regular =
        ::stat(QFile::encodeName(path).constData(), &status) == 0 && S_ISREG(status.st_mode);
    return database
        .mimeTypeForFile(info,
                         regular ? QMimeDatabase::MatchDefault : QMimeDatabase::MatchExtension)
        .name();
}

QList<DesktopApp> forFiles(const QStringList& paths) {
    if (paths.isEmpty()) {
        return {};
    }
    // For big selections, look at names only (reading thousands of file
    // headers would make the right-click menu slow), once per extension.
    static const QMimeDatabase database;
    const bool byName = paths.size() > 64;
    QStringList mimes;
    QSet<QString> seenSuffixes;
    for (const QString& path : paths) {
        QString mime;
        if (byName) {
            const QString suffix = QFileInfo(path).suffix();
            if (seenSuffixes.contains(suffix)) {
                continue;
            }
            seenSuffixes.insert(suffix);
            mime = database.mimeTypeForFile(path, QMimeDatabase::MatchExtension).name();
        } else {
            mime = mimeTypeOf(path);
        }
        if (!mimes.contains(mime)) {
            mimes.append(mime);
        }
    }

    QList<DesktopApp> apps = forMimeType(mimes.constFirst());
    for (qsizetype i = 1; i < mimes.size(); ++i) {
        QSet<QString> supported;
        for (const DesktopApp& app : forMimeType(mimes.at(i))) {
            supported.insert(app.id);
        }
        apps.erase(std::remove_if(
                       apps.begin(),
                       apps.end(),
                       [&supported](const DesktopApp& app) { return !supported.contains(app.id); }),
                   apps.end());
    }
    return apps;
}

bool setDefault(const QString& mimeType, const QString& appId) {
    const QString path = configHome() + QStringLiteral("/mimeapps.list");
    QStringList lines;
    {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream stream(&file);
            while (!stream.atEnd()) {
                lines.append(stream.readLine());
            }
        }
    }

    const QString section = QStringLiteral("[Default Applications]");
    const QString entry = mimeType + QLatin1Char('=') + appId + QLatin1Char(';');
    qsizetype sectionStart = lines.indexOf(section);
    if (sectionStart < 0) {
        if (!lines.isEmpty() && !lines.constLast().isEmpty()) {
            lines.append(QString());
        }
        lines.append(section);
        lines.append(entry);
    } else {
        bool replaced = false;
        qsizetype end = sectionStart + 1;
        for (; end < lines.size() && !lines.at(end).startsWith(QLatin1Char('[')); ++end) {
            if (lines.at(end).startsWith(mimeType + QLatin1Char('='))) {
                lines[end] = entry;
                replaced = true;
            }
        }
        if (!replaced) {
            lines.insert(sectionStart + 1, entry);
        }
    }

    QDir().mkpath(configHome());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    file.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
    const bool ok = file.commit();
    reload();
    return ok;
}

QStringList splitExec(const QString& exec) {
    QStringList arguments;
    QString current;
    bool inQuotes = false;
    bool hasToken = false;
    for (qsizetype i = 0; i < exec.size(); ++i) {
        const QChar c = exec.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('\\') && i + 1 < exec.size()) {
                const QChar next = exec.at(i + 1);
                if (next == QLatin1Char('"') || next == QLatin1Char('`') ||
                    next == QLatin1Char('$') || next == QLatin1Char('\\')) {
                    current += next;
                    ++i;
                    continue;
                }
            }
            if (c == QLatin1Char('"')) {
                inQuotes = false;
                continue;
            }
            current += c;
        } else if (c == QLatin1Char('"')) {
            inQuotes = true;
            hasToken = true;
        } else if (c.isSpace()) {
            if (hasToken || !current.isEmpty()) {
                arguments.append(current);
                current.clear();
                hasToken = false;
            }
        } else {
            current += c;
        }
    }
    if (hasToken || !current.isEmpty()) {
        arguments.append(current);
    }
    return arguments;
}

QList<QStringList> commandsFor(const DesktopApp& app, const QStringList& paths) {
    const QStringList tokens = splitExec(app.exec);
    if (tokens.isEmpty()) {
        return {};
    }

    bool takesList = false;
    bool takesSingle = false;
    for (const QString& token : tokens) {
        if (token == QLatin1String("%F") || token == QLatin1String("%U")) {
            takesList = true;
        }
        if (token.contains(QLatin1String("%f")) || token.contains(QLatin1String("%u"))) {
            takesSingle = true;
        }
    }

    const auto urlOf = [](const QString& path) {
        return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
    };

    const auto build = [&](const QStringList& files) {
        QStringList command;
        for (const QString& token : tokens) {
            if (token == QLatin1String("%F")) {
                command += files;
                continue;
            }
            if (token == QLatin1String("%U")) {
                for (const QString& file : files) {
                    command.append(urlOf(file));
                }
                continue;
            }
            if (token == QLatin1String("%i")) {
                if (!app.iconName.isEmpty()) {
                    command << QStringLiteral("--icon") << app.iconName;
                }
                continue;
            }
            // Expand inline codes; drop deprecated ones.
            QString expanded;
            bool dropToken = false;
            for (qsizetype i = 0; i < token.size(); ++i) {
                const QChar c = token.at(i);
                if (c != QLatin1Char('%') || i + 1 >= token.size()) {
                    expanded += c;
                    continue;
                }
                const QChar code = token.at(++i);
                switch (code.unicode()) {
                case '%':
                    expanded += QLatin1Char('%');
                    break;
                case 'f':
                    if (files.isEmpty()) {
                        dropToken = true;
                    } else {
                        expanded += files.constFirst();
                    }
                    break;
                case 'u':
                    if (files.isEmpty()) {
                        dropToken = true;
                    } else {
                        expanded += urlOf(files.constFirst());
                    }
                    break;
                case 'c':
                    expanded += app.name;
                    break;
                case 'k':
                    expanded += app.filePath;
                    break;
                case 'F':
                case 'U':
                case 'i':
                    break; // only valid as whole arguments
                default:
                    break; // %d %D %n %N %v %m: deprecated, removed
                }
            }
            if (!dropToken && !(expanded.isEmpty() && token.startsWith(QLatin1Char('%')))) {
                command.append(expanded);
            }
        }
        if (!takesList && !takesSingle) {
            command += files; // most launchers append files for such apps
        }
        return app.terminal ? wrapInTerminal(command) : command;
    };

    QList<QStringList> commands;
    if (takesSingle && !takesList && paths.size() > 1) {
        for (const QString& path : paths) {
            commands.append(build({path}));
        }
    } else {
        commands.append(build(paths));
    }
    return commands;
}

bool launch(const DesktopApp& app, const QStringList& paths, QString* error) {
    if (!app.isValid()) {
        if (error != nullptr) {
            *error = QStringLiteral("No application selected.");
        }
        return false;
    }
    const QString workingDirectory =
        paths.isEmpty() ? QDir::homePath() : QFileInfo(paths.constFirst()).absolutePath();
    bool ok = true;
    for (const QStringList& command : commandsFor(app, paths)) {
        ok = startDetached(command, workingDirectory, error) && ok;
    }
    return ok;
}

bool launchCommand(const QString& commandLine, const QStringList& paths, QString* error) {
    DesktopApp app;
    app.id = QStringLiteral("fylix-custom-command");
    app.name = commandLine;
    app.exec = commandLine;
    return launch(app, paths, error);
}

QString terminal() {
    const TerminalInfo* info = preferredTerminal();
    return info != nullptr ? QString::fromLatin1(info->program) : QString();
}

bool openTerminal(const QString& directory, QString* error) {
    const TerminalInfo* info = preferredTerminal();
    if (info == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral(
                "No terminal emulator was found. Install Konsole or another terminal.");
        }
        return false;
    }
    QStringList command{QString::fromLatin1(info->program)};
    const QString flag = QString::fromLatin1(info->workdirFlag);
    if (QLatin1String(info->program) == QLatin1String("wezterm")) {
        command << QStringLiteral("start") << QStringLiteral("--cwd") << directory;
    } else if (flag.endsWith(QLatin1Char('='))) {
        command.append(flag + directory);
    } else if (!flag.isEmpty()) {
        command << flag << directory;
    }
    return startDetached(command, directory, error);
}

RunKind runKindOf(const QString& path) {
    const QFileInfo info(path);
    if (!info.isFile()) {
        return RunKind::None;
    }
    static const QMimeDatabase database;
    const QMimeType type = database.mimeTypeForName(mimeTypeOf(path));
    const auto is = [&type](const char* name) { return type.inherits(QString::fromLatin1(name)); };
    if (is("application/vnd.appimage") || is("application/x-iso9660-appimage") ||
        info.suffix().compare(QLatin1String("appimage"), Qt::CaseInsensitive) == 0) {
        return RunKind::AppImage;
    }
    if (is("application/x-java-archive")) {
        return RunKind::Java;
    }
    if (is("application/x-ms-dos-executable") || is("application/x-msdownload") ||
        is("application/x-msi") || is("application/x-ms-ne-executable")) {
        return RunKind::Windows;
    }
    // Scripts first: shared-mime-info makes shell scripts a kind of executable.
    if (is("application/x-shellscript") || is("text/x-python") || is("text/x-python3") ||
        is("application/x-perl") || is("application/x-ruby")) {
        return RunKind::Script;
    }
    if (is("application/x-executable") || is("application/x-pie-executable") ||
        // PIE programs are often detected as shared libraries; real libraries
        // are named *.so*.
        (is("application/x-sharedlib") && !info.fileName().contains(QLatin1String(".so")))) {
        return RunKind::Program;
    }
    // Any other executable text file with a "#!" line.
    if (info.isExecutable() && is("text/plain")) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly) && file.read(2) == "#!") {
            return RunKind::Script;
        }
    }
    return RunKind::None;
}

QString runLabel(RunKind kind) {
    switch (kind) {
    case RunKind::Java:
        return QStringLiteral("Run with Java");
    case RunKind::Script:
        return QStringLiteral("Run in Terminal");
    case RunKind::Windows:
        return QStringLiteral("Run with Wine");
    case RunKind::Program:
    case RunKind::AppImage:
        return QStringLiteral("Run");
    case RunKind::None:
        break;
    }
    return {};
}

bool runNeedsExecutable(const QString& path) {
    const RunKind kind = runKindOf(path);
    return (kind == RunKind::Program || kind == RunKind::AppImage) &&
           !QFileInfo(path).isExecutable();
}

QStringList runCommand(const QString& path, QString* error) {
    const auto missing = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return QStringList();
    };
    const QString file = QFileInfo(path).absoluteFilePath();
    switch (runKindOf(path)) {
    case RunKind::Program:
    case RunKind::AppImage:
        return {file};
    case RunKind::Java:
        if (QStandardPaths::findExecutable(QStringLiteral("java")).isEmpty()) {
            return missing(QStringLiteral("Running .jar files needs Java. Install a Java runtime "
                                          "(the jre-openjdk package on Arch and CachyOS)."));
        }
        return {QStringLiteral("java"), QStringLiteral("-jar"), file};
    case RunKind::Windows:
        if (QStandardPaths::findExecutable(QStringLiteral("wine")).isEmpty()) {
            return missing(
                QStringLiteral("Running Windows programs needs Wine. Install the wine package."));
        }
        if (QFileInfo(path).suffix().compare(QLatin1String("msi"), Qt::CaseInsensitive) == 0) {
            return {QStringLiteral("wine"), QStringLiteral("msiexec"), QStringLiteral("/i"), file};
        }
        return {QStringLiteral("wine"), file};
    case RunKind::Script: {
        if (preferredTerminal() == nullptr) {
            return missing(QStringLiteral(
                "No terminal emulator was found. Install Konsole or another terminal."));
        }
        QStringList script{file};
        if (!QFileInfo(path).isExecutable()) {
            // Not executable: run it through its interpreter instead.
            static const QMimeDatabase database;
            const QMimeType type = database.mimeTypeForName(mimeTypeOf(path));
            const QString interpreter =
                type.inherits(QStringLiteral("text/x-python"))        ? QStringLiteral("python3")
                : type.inherits(QStringLiteral("application/x-perl")) ? QStringLiteral("perl")
                : type.inherits(QStringLiteral("application/x-ruby")) ? QStringLiteral("ruby")
                                                                      : QStringLiteral("bash");
            script.prepend(interpreter);
        }
        // Keep the terminal open after the script ends so its output can be read.
        return wrapInTerminal(
            QStringList{QStringLiteral("sh"),
                        QStringLiteral("-c"),
                        QStringLiteral("\"$@\"; status=$?; echo; printf 'Finished (exit code %s). "
                                       "Press Enter to close.' \"$status\"; read _"),
                        QStringLiteral("fylix-run")} +
            script);
    }
    case RunKind::None:
        break;
    }
    return missing(
        QStringLiteral("\"%1\" is not a program Fylix can run.").arg(QFileInfo(path).fileName()));
}

bool run(const QString& path, QString* error) {
    const QStringList command = runCommand(path, error);
    return !command.isEmpty() && startDetached(command, QFileInfo(path).absolutePath(), error);
}

void reload() {
    cache() = Cache();
}

} // namespace DesktopApps
