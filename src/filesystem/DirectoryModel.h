#pragma once

#include <QFileSystemModel>
#include <QString>

class DirectoryModel final : public QFileSystemModel {
    Q_OBJECT

  public:
    explicit DirectoryModel(QObject* parent = nullptr);

    [[nodiscard]] bool showHidden() const noexcept;

    void setShowHidden(bool enabled);
    void refreshDirectory(const QString& path);

    [[nodiscard]] QString pathForIndex(const QModelIndex& index) const;
    [[nodiscard]] bool isDirectory(const QModelIndex& index) const;

  private:
    bool m_showHidden = false;

    void updateFilters();
};
