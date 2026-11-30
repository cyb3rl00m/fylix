#pragma once

#include "filesystem/Archive.h"
#include "filesystem/FileOperations.h"
#include "platform/DesktopApps.h"

#include <QDialog>
#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

// Asked when a pasted or dropped item already exists in the target folder.
class ConflictDialog final : public QDialog {
    Q_OBJECT

  public:
    ConflictDialog(const FileOps::Item& item, int remainingConflicts, QWidget* parent = nullptr);

    [[nodiscard]] FileOps::Conflict decision() const noexcept;
    [[nodiscard]] bool applyToAll() const;

    // Resolves every Ask item; returns false when the user cancelled.
    static bool resolveAll(QList<FileOps::Item>& items, QWidget* parent);

  private:
    FileOps::Conflict m_decision = FileOps::Conflict::Skip;
    QCheckBox* m_applyToAll = nullptr;
};

// "Compress to..." options.
class CompressDialog final : public QDialog {
    Q_OBJECT

  public:
    CompressDialog(const QString& suggestedName,
                   const QString& directory,
                   QWidget* parent = nullptr);

    [[nodiscard]] QString archivePath() const;
    [[nodiscard]] Archive::Format format() const;
    [[nodiscard]] QString password() const;

  private:
    void updateState();

    QLineEdit* m_name = nullptr;
    QComboBox* m_format = nullptr;
    QLineEdit* m_password = nullptr;
    QLabel* m_directoryLabel = nullptr;
    QLabel* m_hint = nullptr;
    QString m_directory;
};

// "Open With > Other Application..." picker.
class OpenWithDialog final : public QDialog {
    Q_OBJECT

  public:
    OpenWithDialog(const QStringList& paths, QWidget* parent = nullptr);

    [[nodiscard]] DesktopApp selectedApp() const;
    [[nodiscard]] QString customCommand() const;
    [[nodiscard]] bool rememberChoice() const;
    [[nodiscard]] QString mimeType() const;

  private:
    void filter(const QString& text);

    QString m_mimeType;
    QLineEdit* m_search = nullptr;
    QListWidget* m_list = nullptr;
    QLineEdit* m_command = nullptr;
    QCheckBox* m_remember = nullptr;
};

namespace FileDialogs {
// Asks for an archive password; empty when cancelled.
[[nodiscard]] QString askPassword(QWidget* parent, const QString& archiveName, bool wrongPassword);
} // namespace FileDialogs
