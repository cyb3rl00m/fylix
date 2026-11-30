#pragma once

#include <QStyledItemDelegate>

// Lightweight delegates that paint hover and selection as soft rounded shapes
// in the accent colour, instead of relying on stylesheet item rules (which are
// noticeably slower in large folders). Colours come from the view's palette.

// Icon grid: icon on top, name below on up to two lines.
class GridItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT

  public:
    explicit GridItemDelegate(QObject* parent = nullptr);

    void setItemSize(const QSize& size, int iconSize);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    bool helpEvent(QHelpEvent* event,
                   QAbstractItemView* view,
                   const QStyleOptionViewItem& option,
                   const QModelIndex& index) override;

  private:
    QSize m_itemSize{104, 96};
    int m_iconSize = 48;
};

// Rows for the details and compact views. In the details view the highlight
// spans the whole row, rounded only at its outer ends.
class RowItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT

  public:
    explicit RowItemDelegate(int rowHeight, QObject* parent = nullptr);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

  private:
    int m_rowHeight;
};

// Shared helper: soft rounded hover / selection background.
void paintItemBackground(QPainter* painter,
                         const QRectF& rect,
                         const QStyleOptionViewItem& option,
                         qreal radius,
                         bool roundLeft = true,
                         bool roundRight = true);
