#include "FileClipboard.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

namespace FileClipboard {
namespace {
const QString kdeCutMime = QStringLiteral("application/x-kde-cutselection");
const QString gnomeMime = QStringLiteral("x-special/gnome-copied-files");
} // namespace

QMimeData* createMimeData(const QStringList& paths, bool cut) {
    auto* data = new QMimeData;
    QList<QUrl> urls;
    QByteArray gnome = cut ? QByteArrayLiteral("cut") : QByteArrayLiteral("copy");
    for (const QString& path : paths) {
        const QUrl url = QUrl::fromLocalFile(path);
        urls.append(url);
        gnome += '\n' + url.toEncoded();
    }
    data->setUrls(urls);
    data->setData(kdeCutMime, cut ? QByteArrayLiteral("1") : QByteArrayLiteral("0"));
    data->setData(gnomeMime, gnome);
    data->setText(paths.join(QLatin1Char('\n')));
    return data;
}

Contents parse(const QMimeData* data) {
    Contents contents;
    if (data == nullptr) {
        return contents;
    }

    if (data->hasFormat(gnomeMime)) {
        const QList<QByteArray> lines = data->data(gnomeMime).split('\n');
        if (!lines.isEmpty()) {
            contents.cut = lines.constFirst().trimmed() == "cut";
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const QUrl url = QUrl::fromEncoded(lines.at(i).trimmed());
                if (url.isLocalFile()) {
                    contents.paths.append(url.toLocalFile());
                }
            }
        }
    }

    if (contents.paths.isEmpty() && data->hasUrls()) {
        const QList<QUrl> urls = data->urls();
        for (const QUrl& url : urls) {
            if (url.isLocalFile()) {
                contents.paths.append(url.toLocalFile());
            }
        }
        contents.cut = data->data(kdeCutMime).startsWith('1');
    } else if (data->hasFormat(kdeCutMime)) {
        contents.cut = contents.cut || data->data(kdeCutMime).startsWith('1');
    }

    return contents;
}

void put(const QStringList& paths, bool cut) {
    QGuiApplication::clipboard()->setMimeData(createMimeData(paths, cut));
}

Contents current() {
    return parse(QGuiApplication::clipboard()->mimeData());
}

bool hasFiles() {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    return data != nullptr && (data->hasUrls() || data->hasFormat(gnomeMime)) &&
           !parse(data).paths.isEmpty();
}

void clear() {
    QGuiApplication::clipboard()->clear();
}

} // namespace FileClipboard
