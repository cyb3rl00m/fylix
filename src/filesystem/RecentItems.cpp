#include "RecentItems.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QPair>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>

namespace RecentItems {
namespace {

QString dataHome() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

using Entry = QPair<QDateTime, QString>;

void readXbel(QList<Entry>& entries) {
    QFile file(dataHome() + QStringLiteral("/recently-used.xbel"));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement ||
            xml.name() != QLatin1String("bookmark")) {
            continue;
        }
        const QXmlStreamAttributes attributes = xml.attributes();
        const QUrl url(attributes.value(QLatin1String("href")).toString());
        if (!url.isLocalFile()) {
            continue;
        }
        QDateTime when = QDateTime::fromString(
            attributes.value(QLatin1String("visited")).toString(), Qt::ISODate);
        const QDateTime modified = QDateTime::fromString(
            attributes.value(QLatin1String("modified")).toString(), Qt::ISODate);
        if (!when.isValid() || (modified.isValid() && modified > when)) {
            when = modified;
        }
        entries.append({when, url.toLocalFile()});
    }
}

void readKdeRecentDocuments(QList<Entry>& entries) {
    const QDir dir(dataHome() + QStringLiteral("/RecentDocuments"));
    for (const QFileInfo& info : dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files)) {
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }
        QTextStream stream(&file);
        while (!stream.atEnd()) {
            const QString line = stream.readLine();
            if (line.startsWith(QLatin1String("URL="))) {
                const QUrl url = QUrl::fromUserInput(
                    line.mid(4).replace(QStringLiteral("$HOME"), QDir::homePath()));
                if (url.isLocalFile()) {
                    entries.append({info.lastModified(), url.toLocalFile()});
                }
                break;
            }
        }
    }
}

// Kept in memory and written once when Fylix quits, so browsing never
// touches the settings file.
QStringList& visitedLocations() {
    static QStringList* visited = []() {
        auto* list =
            new QStringList(QSettings().value(QStringLiteral("recent/locations")).toStringList());
        if (QCoreApplication* app = QCoreApplication::instance()) {
            QObject::connect(app, &QCoreApplication::aboutToQuit, app, [list]() {
                QSettings().setValue(QStringLiteral("recent/locations"), *list);
            });
        }
        return list;
    }();
    return *visited;
}

} // namespace

QStringList files(int limit) {
    QList<Entry> entries;
    readXbel(entries);
    readKdeRecentDocuments(entries);
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.first > b.first;
    });

    QStringList paths;
    for (const Entry& entry : std::as_const(entries)) {
        const QString path = QDir::cleanPath(entry.second);
        if (paths.size() >= limit) {
            break;
        }
        if (!paths.contains(path) && QFileInfo(path).isFile()) {
            paths.append(path);
        }
    }
    return paths;
}

QStringList locations(int limit) {
    QStringList paths;
    for (const QString& path : std::as_const(visitedLocations())) {
        if (paths.size() < limit && !paths.contains(path) && QFileInfo(path).isDir()) {
            paths.append(path);
        }
    }
    for (const QString& file : files(limit)) {
        const QString folder = QFileInfo(file).absolutePath();
        if (paths.size() < limit && !paths.contains(folder)) {
            paths.append(folder);
        }
    }
    return paths;
}

void addLocation(const QString& path) {
    const QString clean = QDir::cleanPath(path);
    QStringList& visited = visitedLocations();
    if (!visited.isEmpty() && visited.constFirst() == clean) {
        return;
    }
    visited.removeAll(clean);
    visited.prepend(clean);
    while (visited.size() > 30) {
        visited.removeLast();
    }
}

} // namespace RecentItems
