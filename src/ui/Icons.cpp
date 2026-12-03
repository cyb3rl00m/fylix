#include "Icons.h"

#include <QGuiApplication>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>

namespace Icons {
namespace {

// All icons are designed on a 24 x 24 grid, Lucide-style: 1.8 px strokes,
// round caps and joins.
void drawGlyph(QPainter& p, Name name) {
    QPainterPath path;

    const auto line = [&path](qreal x1, qreal y1, qreal x2, qreal y2) {
        path.moveTo(x1, y1);
        path.lineTo(x2, y2);
    };
    const auto poly = [&path](std::initializer_list<QPointF> points, bool closed = false) {
        auto it = points.begin();
        path.moveTo(*it);
        for (++it; it != points.end(); ++it) {
            path.lineTo(*it);
        }
        if (closed) {
            path.closeSubpath();
        }
    };
    const auto roundRect = [&path](qreal x, qreal y, qreal w, qreal h, qreal r) {
        path.addRoundedRect(QRectF(x, y, w, h), r, r);
    };
    const auto circle = [&path](qreal cx, qreal cy, qreal r) {
        path.addEllipse(QPointF(cx, cy), r, r);
    };
    const auto folder = [&poly]() {
        poly({{3, 18.5},
              {3, 6.5},
              {3.5, 5.5},
              {9, 5.5},
              {11, 7.8},
              {20.5, 7.8},
              {21, 8.8},
              {21, 18.5},
              {20, 19.5},
              {4, 19.5}},
             true);
    };
    const auto page = [&poly]() {
        poly({{6, 3}, {14, 3}, {19, 8}, {19, 21}, {6, 21}}, true);
        poly({{14, 3}, {14, 8}, {19, 8}});
    };

    switch (name) {
    case Name::Back:
        line(19, 12, 5, 12);
        poly({{11, 6}, {5, 12}, {11, 18}});
        break;
    case Name::Forward:
        line(5, 12, 19, 12);
        poly({{13, 6}, {19, 12}, {13, 18}});
        break;
    case Name::Up:
        line(12, 19, 12, 5);
        poly({{6, 11}, {12, 5}, {18, 11}});
        break;
    case Name::Refresh:
        path.arcMoveTo(QRectF(4.5, 4.5, 15, 15), 60);
        path.arcTo(QRectF(4.5, 4.5, 15, 15), 60, 290);
        poly({{19.6, 3.6}, {16.0, 6.0}, {19.8, 8.2}});
        break;
    case Name::NewFolder:
        folder();
        line(12, 10.5, 12, 16.5);
        line(9, 13.5, 15, 13.5);
        break;
    case Name::NewFile:
        page();
        line(12.5, 11.5, 12.5, 17.5);
        line(9.5, 14.5, 15.5, 14.5);
        break;
    case Name::NewTab:
        line(12, 5, 12, 19);
        line(5, 12, 19, 12);
        break;
    case Name::Grid:
        roundRect(4, 4, 6.5, 6.5, 1.6);
        roundRect(13.5, 4, 6.5, 6.5, 1.6);
        roundRect(4, 13.5, 6.5, 6.5, 1.6);
        roundRect(13.5, 13.5, 6.5, 6.5, 1.6);
        break;
    case Name::List:
        for (const qreal y : {6.5, 12.0, 17.5}) {
            line(9, y, 20, y);
            line(4.5, y, 5, y);
        }
        break;
    case Name::Compact:
        for (const qreal y : {5.5, 9.8, 14.1, 18.4}) {
            line(4.5, y, 19.5, y);
        }
        break;
    case Name::Eye:
        path.moveTo(2.5, 12);
        path.cubicTo(5.5, 6.5, 8.5, 5, 12, 5);
        path.cubicTo(15.5, 5, 18.5, 6.5, 21.5, 12);
        path.cubicTo(18.5, 17.5, 15.5, 19, 12, 19);
        path.cubicTo(8.5, 19, 5.5, 17.5, 2.5, 12);
        circle(12, 12, 3);
        break;
    case Name::Settings:
        // "Tune" sliders: two tracks with knobs.
        line(4, 7, 7, 7);
        line(11, 7, 20, 7);
        circle(9, 7, 2.2);
        line(4, 17, 13, 17);
        line(17, 17, 20, 17);
        circle(15, 17, 2.2);
        break;
    case Name::Close:
        line(7, 7, 17, 17);
        line(17, 7, 7, 17);
        break;
    case Name::ChevronRight:
        poly({{10, 6.5}, {15.5, 12}, {10, 17.5}});
        break;
    case Name::Home:
        poly({{3.5, 11}, {12, 4}, {20.5, 11}});
        poly({{6, 9.5}, {6, 20}, {18, 20}, {18, 9.5}});
        poly({{10, 20}, {10, 14.5}, {14, 14.5}, {14, 20}});
        break;
    case Name::Desktop:
        roundRect(3, 4, 18, 12.5, 2);
        line(12, 16.5, 12, 20);
        line(8, 20, 16, 20);
        break;
    case Name::Documents:
        page();
        line(9, 13, 16, 13);
        line(9, 17, 14, 17);
        break;
    case Name::Downloads:
        line(12, 4, 12, 15);
        poly({{7.5, 10.5}, {12, 15}, {16.5, 10.5}});
        poly({{4, 15}, {4, 20}, {20, 20}, {20, 15}});
        break;
    case Name::Pictures:
        roundRect(3, 4.5, 18, 15, 2.5);
        poly({{3.5, 17.5}, {9, 12}, {13.5, 16.5}, {16, 14}, {20.5, 18}});
        circle(15.5, 9, 1.6);
        break;
    case Name::Music:
        poly({{9, 17.5}, {9, 5.5}, {19, 3.5}, {19, 15.5}});
        circle(6.8, 17.5, 2.2);
        circle(16.8, 15.5, 2.2);
        break;
    case Name::Videos:
        roundRect(3, 5, 18, 14, 2.5);
        poly({{10, 9}, {15, 12}, {10, 15}}, true);
        break;
    case Name::Trash:
        line(4, 6.5, 20, 6.5);
        poly({{9, 6.5}, {9, 4}, {15, 4}, {15, 6.5}});
        poly({{6, 6.5}, {7, 20}, {17, 20}, {18, 6.5}});
        line(10, 10.5, 10, 16);
        line(14, 10.5, 14, 16);
        break;
    case Name::Drive:
        roundRect(3, 7, 18, 10, 2.5);
        line(6.5, 12, 12, 12);
        circle(17, 12, 0.6);
        break;
    case Name::Removable:
        roundRect(7, 9, 10, 12, 2);
        poly({{9, 9}, {9, 3.5}, {15, 3.5}, {15, 9}});
        line(11, 6, 11, 6.5);
        line(13, 6, 13, 6.5);
        break;
    case Name::Bookmark:
        poly({{6.5, 3.5}, {17.5, 3.5}, {17.5, 20.5}, {12, 16.5}, {6.5, 20.5}}, true);
        break;
    case Name::Folder:
        folder();
        break;
    case Name::File:
        page();
        break;
    case Name::Open:
        poly({{14, 4}, {20, 4}, {20, 10}});
        line(20, 4, 11, 13);
        poly({{17, 14}, {17, 19}, {16, 20}, {5, 20}, {4, 19}, {4, 8}, {5, 7}, {10, 7}});
        break;
    case Name::Rename:
        poly({{15, 5}, {19, 9}, {9, 19}, {5, 19}, {5, 15}}, true);
        line(13, 7, 17, 11);
        break;
    case Name::Copy:
        roundRect(8, 8, 12, 12, 2);
        poly({{16, 8}, {16, 5}, {15, 4}, {5, 4}, {4, 5}, {4, 15}, {5, 16}, {8, 16}});
        break;
    case Name::Info:
        circle(12, 12, 9);
        line(12, 11, 12, 16.5);
        line(12, 7.6, 12, 7.8);
        break;
    case Name::Cut:
        circle(6, 6, 2.8);
        circle(6, 18, 2.8);
        line(20, 4, 8.1, 15.9);
        line(14.5, 14.5, 20, 20);
        line(8.1, 8.1, 12, 12);
        break;
    case Name::Paste:
        roundRect(5, 4.5, 14, 16.5, 2);
        roundRect(8.5, 2.5, 7, 4, 1.2);
        break;
    case Name::Duplicate:
        roundRect(8, 8, 12, 12, 2);
        poly({{16, 8}, {16, 5}, {15, 4}, {5, 4}, {4, 5}, {4, 15}, {5, 16}, {8, 16}});
        line(14, 11, 14, 17);
        line(11, 14, 17, 14);
        break;
    case Name::Compress:
        poly({{5, 11}, {5, 19}, {6, 20}, {18, 20}, {19, 19}, {19, 11}});
        line(3.5, 11, 20.5, 11);
        line(12, 3, 12, 15.5);
        poly({{8.5, 12}, {12, 15.5}, {15.5, 12}});
        break;
    case Name::Extract:
        poly({{5, 11}, {5, 19}, {6, 20}, {18, 20}, {19, 19}, {19, 11}});
        line(3.5, 11, 8.5, 11);
        line(15.5, 11, 20.5, 11);
        line(12, 16, 12, 3.5);
        poly({{8.5, 7}, {12, 3.5}, {15.5, 7}});
        break;
    case Name::Terminal:
        roundRect(3, 4.5, 18, 15, 2.5);
        poly({{7, 9.5}, {10, 12}, {7, 14.5}});
        line(12.5, 15, 16.5, 15);
        break;
    case Name::Apps:
        roundRect(4, 4, 6.5, 6.5, 3.25);
        roundRect(13.5, 4, 6.5, 6.5, 3.25);
        roundRect(4, 13.5, 6.5, 6.5, 3.25);
        roundRect(13.5, 13.5, 6.5, 6.5, 3.25);
        break;
    case Name::Delete:
        line(4, 6.5, 20, 6.5);
        poly({{9, 6.5}, {9, 4}, {15, 4}, {15, 6.5}});
        poly({{6, 6.5}, {7, 20}, {17, 20}, {18, 6.5}});
        line(9.8, 10.8, 14.2, 15.2);
        line(14.2, 10.8, 9.8, 15.2);
        break;
    case Name::Link:
        roundRect(2.5, 8.5, 11, 7, 3.5);
        roundRect(10.5, 8.5, 11, 7, 3.5);
        break;
    case Name::MoveTo:
        folder();
        line(8, 13.5, 15.5, 13.5);
        poly({{12.5, 10.5}, {15.5, 13.5}, {12.5, 16.5}});
        break;
    case Name::Search:
        circle(10.5, 10.5, 6.5);
        line(15.3, 15.3, 20.5, 20.5);
        break;
    case Name::Split:
        roundRect(3, 4.5, 18, 15, 2.5);
        line(12, 4.5, 12, 19.5);
        break;
    case Name::Menu:
        line(4, 6.5, 20, 6.5);
        line(4, 12, 20, 12);
        line(4, 17.5, 20, 17.5);
        break;
    case Name::Network:
        roundRect(8.5, 3, 7, 5.5, 1.5);
        roundRect(2.5, 15.5, 7, 5.5, 1.5);
        roundRect(14.5, 15.5, 7, 5.5, 1.5);
        line(12, 8.5, 12, 12);
        poly({{6, 15.5}, {6, 12}, {18, 12}, {18, 15.5}});
        break;
    case Name::Recent:
        circle(12, 12, 8.5);
        poly({{12, 7}, {12, 12}, {15.5, 14}});
        break;
    case Name::Phone:
        roundRect(6.5, 2.5, 11, 19, 2.5);
        line(10.5, 18.5, 13.5, 18.5);
        break;
    case Name::Filter:
        poly({{3.5, 5}, {20.5, 5}, {14, 12.5}, {14, 19}, {10, 20.5}, {10, 12.5}}, true);
        break;
    case Name::Undo:
        poly({{8, 5}, {4, 9}, {8, 13}});
        path.moveTo(4, 9);
        path.lineTo(14.5, 9);
        path.cubicTo(18.5, 9, 20.5, 11.5, 20.5, 14.5);
        path.cubicTo(20.5, 17.5, 18.5, 19.5, 14.5, 19.5);
        path.lineTo(9, 19.5);
        break;
    case Name::Redo:
        poly({{16, 5}, {20, 9}, {16, 13}});
        path.moveTo(20, 9);
        path.lineTo(9.5, 9);
        path.cubicTo(5.5, 9, 3.5, 11.5, 3.5, 14.5);
        path.cubicTo(3.5, 17.5, 5.5, 19.5, 9.5, 19.5);
        path.lineTo(15, 19.5);
        break;
    case Name::Eject:
        poly({{12, 4.5}, {19.5, 13.5}, {4.5, 13.5}}, true);
        line(4.5, 18.5, 19.5, 18.5);
        break;
    case Name::Run:
        poly({{7, 4.5}, {19, 12}, {7, 19.5}}, true);
        break;
    case Name::Window:
        roundRect(3, 4.5, 18, 15, 2.5);
        line(3, 9, 21, 9);
        break;
    case Name::SelectAll:
        roundRect(4, 4, 16, 16, 3);
        poly({{8, 12}, {11, 15}, {16, 9}});
        break;
    }

    p.drawPath(path);
}

class LineIconEngine final : public QIconEngine {
  public:
    explicit LineIconEngine(Name name) : m_name(name) {}

    QIconEngine* clone() const override {
        return new LineIconEngine(m_name);
    }

    QString key() const override {
        return QStringLiteral("FylixLineIcon");
    }

    void
    paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        const QColor color = colorFor(mode, state);
        const qreal side = qMin(rect.width(), rect.height());
        const qreal scale = side / 24.0;

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->translate(rect.x() + (rect.width() - side) / 2.0,
                           rect.y() + (rect.height() - side) / 2.0);
        painter->scale(scale, scale);

        // Slightly heavier strokes at small sizes keep 16 px icons legible.
        const qreal width = side <= 18 ? 2.0 : 1.8;
        QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        drawGlyph(*painter, m_name);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap
    scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        const QColor color = colorFor(mode, state);
        const QSize deviceSize = size * scale;
        const QString cacheKey = QStringLiteral("%1-%2x%3-%4")
                                     .arg(static_cast<int>(m_name))
                                     .arg(deviceSize.width())
                                     .arg(deviceSize.height())
                                     .arg(color.rgba(), 0, 16);

        static QHash<QString, QPixmap> cache;
        if (const auto it = cache.constFind(cacheKey); it != cache.constEnd()) {
            return *it;
        }

        QPixmap result(deviceSize);
        result.fill(Qt::transparent);
        {
            QPainter painter(&result);
            paint(&painter, QRect(QPoint(0, 0), deviceSize), mode, state);
        }
        result.setDevicePixelRatio(scale);

        if (cache.size() > 512) {
            cache.clear();
        }
        cache.insert(cacheKey, result);
        return result;
    }

    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override {
        return size;
    }

  private:
    static QColor colorFor(QIcon::Mode mode, QIcon::State state) {
        const QPalette palette = QGuiApplication::palette();
        if (mode == QIcon::Disabled) {
            QColor muted = palette.color(QPalette::PlaceholderText);
            muted.setAlpha(qRound(255.0 * (0.6)));
            return muted;
        }
        if (state == QIcon::On || mode == QIcon::Selected) {
            return palette.color(QPalette::Highlight);
        }
        return palette.color(QPalette::WindowText);
    }

    Name m_name;
};

} // namespace

QIcon icon(Name name) {
    return QIcon(new LineIconEngine(name));
}

} // namespace Icons
