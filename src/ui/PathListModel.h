#pragma once

#include "filesystem/Search.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QIcon>

// A flat list of files and folders from anywhere: search results, Recent
// Files and Recent Locations. Columns: Name, Location, Size, Modified.
class PathListModel final : public QAbstractTableModel {
    Q_OBJECT

  public:
    enum Column { NameColumn, LocationColumn, SizeColumn, ModifiedColumn, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    void clear();
    void append(const QList<Search::Result>& results);
    // Fills the list from paths (stat()ing each), keeping their order.
    void setPaths(const QStringList& paths);
    void removeMissing();

    [[nodiscard]] QString pathAt(int row) const;
    [[nodiscard]] bool isDirAt(int row) const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    void sort(int column, Qt::SortOrder order) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

  private:
    QIcon iconFor(const Search::Result& result) const;

    QList<Search::Result> m_rows;
    mutable QHash<QString, QIcon> m_iconCache; // by MIME type
};
