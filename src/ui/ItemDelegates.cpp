#include "ItemDelegates.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QHeaderView>
#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QToolTip>
#include <QTreeView>

namespace {

struct WrappedText {
    QStringList lines;
    bool elided = false;
};

// Wraps text into at most maxLines lines that fit width, eliding the last one.
WrappedText wrapText(const QString& text, const QFont& font, int width, int maxLines) {
    WrappedText result;
    const QFontMetrics metrics(font);
    QTextLayout layout(text, font);
    QTextOption textOption(Qt::AlignHCenter);
    textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(textOption);

    layout.beginLayout();
    for (int lineNumber = 0; lineNumber < maxLines; ++lineNumber) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) {
            break;
        }
        line.setLineWidth(width);

        const bool lastAllowed = lineNumber == maxLines - 1;
        const QString remaining = text.mid(line.textStart());
        if (lastAllowed && line.textStart() + line.textLength() < text.size()) {
            result.lines.append(metrics.elidedText(remaining, Qt::ElideMiddle, width));
            result.elided = true;
            break;
        }
        result.lines.append(text.mid(line.textStart(), line.textLength()).trimmed());
    }
    layout.endLayout();
    return result;
}

} // namespace

void paintItemBackground(QPainter* painter,
                         const QRectF& rect,
                         const QStyleOptionViewItem& option,
                         qreal radius,
                         bool roundLeft,
                         bool roundRight) {
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    if (!selected && !hovered) {
        return;
    }

    QColor fill;
    if (selected) {
        // The application palette, not option.palette: stylesheets can
        // override a view's highlight colour.
        fill = QApplication::palette().color(QPalette::Highlight);
        fill.setAlpha(qRound(255.0 * (option.state.testFlag(QStyle::State_Active) ? 0.26 : 0.20)));
    } else {
        fill = option.palette.color(QPalette::WindowText);
        fill.setAlpha(qRound(255.0 * (0.06)));
    }

    QPainterPath path;
    if (roundLeft && roundRight) {
        path.addRoundedRect(rect, radius, radius);
    } else {
        // Round only the requested ends so adjacent cells join into one shape.
        const QRectF r = rect;
        const qreal left = roundLeft ? radius : 0;
        const qreal right = roundRight ? radius : 0;
        path.moveTo(r.left() + left, r.top());
        path.lineTo(r.right() - right, r.top());
        if (right > 0) {
            path.quadTo(r.right(), r.top(), r.right(), r.top() + right);
            path.lineTo(r.right(), r.bottom() - right);
            path.quadTo(r.right(), r.bottom(), r.right() - right, r.bottom());
        } else {
            path.lineTo(r.right(), r.bottom());
        }
        path.lineTo(r.left() + left, r.bottom());
        if (left > 0) {
            path.quadTo(r.left(), r.bottom(), r.left(), r.bottom() - left);
            path.lineTo(r.left(), r.top() + left);
            path.quadTo(r.left(), r.top(), r.left() + left, r.top());
        } else {
            path.lineTo(r.left(), r.top());
        }
        path.closeSubpath();
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawPath(path);
    painter->restore();
}

// --- GridItemDelegate -------------------------------------------------------

GridItemDelegate::GridItemDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void GridItemDelegate::setItemSize(const QSize& size, int iconSize) {
    m_itemSize = size;
    m_iconSize = iconSize;
}

QSize GridItemDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const {
    // A fixed size lets the view use uniform item sizes: no per-item text
    // measurement during layout, which keeps huge folders fast.
    return m_itemSize;
}

void GridItemDelegate::paint(QPainter* painter,
                             const QStyleOptionViewItem& styleOption,
                             const QModelIndex& index) const {
    QStyleOptionViewItem option(styleOption);
    initStyleOption(&option, index);

    const QRectF cell = QRectF(option.rect).adjusted(2, 2, -2, -2);
    paintItemBackground(painter, cell, option, 10);

    const QRect iconRect(option.rect.x() + (option.rect.width() - m_iconSize) / 2,
                         option.rect.y() + 8,
                         m_iconSize,
                         m_iconSize);
    const QIcon::Mode mode =
        option.state.testFlag(QStyle::State_Enabled) ? QIcon::Normal : QIcon::Disabled;
    option.icon.paint(painter, iconRect, Qt::AlignCenter, mode, QIcon::Off);

    const QFontMetrics metrics(option.font);
    const int textWidth = option.rect.width() - 12;
    const WrappedText wrapped = wrapText(option.text, option.font, textWidth, 2);

    painter->save();
    painter->setPen(option.palette.color(QPalette::Text));
    int y = iconRect.bottom() + 7;
    for (const QString& line : wrapped.lines) {
        const QRect lineRect(option.rect.x() + 6, y, textWidth, metrics.height());
        painter->drawText(lineRect, Qt::AlignHCenter | Qt::AlignTop, line);
        y += metrics.height();
    }
    painter->restore();
}

bool GridItemDelegate::helpEvent(QHelpEvent* event,
                                 QAbstractItemView* view,
                                 const QStyleOptionViewItem& option,
                                 const QModelIndex& index) {
    if (event == nullptr || view == nullptr || event->type() != QEvent::ToolTip) {
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }

    // Show the full name only when it had to be shortened.
    const QString text = index.data(Qt::DisplayRole).toString();
    if (wrapText(text, option.font, option.rect.width() - 12, 2).elided) {
        QToolTip::showText(event->globalPos(), text, view);
    } else {
        QToolTip::hideText();
    }
    return true;
}

// --- RowItemDelegate --------------------------------------------------------

RowItemDelegate::RowItemDelegate(int rowHeight, QObject* parent)
    : QStyledItemDelegate(parent), m_rowHeight(rowHeight) {}

QSize RowItemDelegate::sizeHint(const QStyleOptionViewItem& option,
                                const QModelIndex& index) const {
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(qMax(size.height(), m_rowHeight));
    return size;
}

void RowItemDelegate::paint(QPainter* painter,
                            const QStyleOptionViewItem& styleOption,
                            const QModelIndex& index) const {
    QStyleOptionViewItem option(styleOption);

    bool roundLeft = true;
    bool roundRight = true;
    qreal leftInset = 4;
    qreal rightInset = 4;

    if (const auto* tree = qobject_cast<const QTreeView*>(option.widget)) {
        const QHeaderView* header = tree->header();
        const int visual = header->visualIndex(index.column());
        int lastVisual = header->count() - 1;
        while (lastVisual > 0 && header->isSectionHidden(header->logicalIndex(lastVisual))) {
            --lastVisual;
        }
        roundLeft = visual == 0;
        roundRight = visual == lastVisual;
        leftInset = roundLeft ? 4 : 0;
        rightInset = roundRight ? 4 : 0;
    }

    const QRectF background = QRectF(option.rect).adjusted(leftInset, 1, -rightInset, -1);
    paintItemBackground(painter, background, option, 7, roundLeft, roundRight);

    // Let the base delegate draw icon and text, but without its own
    // selection, hover and focus decorations.
    option.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
    if (index.column() > 0) {
        option.palette.setColor(QPalette::Text, option.palette.color(QPalette::PlaceholderText));
    }
    option.rect.adjust(roundLeft ? 8 : 4, 0, 0, 0);
    QStyledItemDelegate::paint(painter, option, index);
}
