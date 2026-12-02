#pragma once

#include <QDir>
#include <QFileSystemModel>
#include <QString>

class DirectoryModel final : public QFileSystemModel {
    Q_OBJECT

  public:
    explicit DirectoryModel(QObject* parent = nullptr);

    [[nodiscard]] bool showHidden() const noexcept;

    void setShowHidden(bool enabled);
    // What is listed apart from hidden files: QDir::AllEntries by default. A
    // file dialog adds QDir::AllDirs (folders ignore name filters) or lists
    // folders only.
    void setBaseFilters(QDir::Filters filters);
    void refreshDirectory(const QString& path);

    [[nodiscard]] QString pathForIndex(const QModelIndex& index) const;
    [[nodiscard]] bool isDirectory(const QModelIndex& index) const;

  private:
    bool m_showHidden = false;
    QDir::Filters m_baseFilters = QDir::AllEntries;

    void updateFilters();
};
