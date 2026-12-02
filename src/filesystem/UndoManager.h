#pragma once

#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

// Undo and redo for file operations, shared by every window and tab (like
// Dolphin's). Three kinds of steps cover everything Fylix does:
//   Move    - renames and moves: undone by moving back
//   Create  - new, copied, duplicated, extracted, compressed items: undone by
//             moving them to the Trash (never deleted)
//   Trash   - items moved to the Trash: undone by restoring them
// Undoing a step records its opposite for Redo.
class UndoManager final : public QObject {
    Q_OBJECT

  public:
    enum class Kind { Move, Create, Trash };

    struct Step {
        Kind kind = Kind::Create;
        QString text;                         // "Rename", "Copy", ...
        QList<QPair<QString, QString>> moves; // Move: from -> to
        QStringList paths;                    // Create: created; Trash: trashed locations
    };

    static UndoManager& instance();

    void recordMove(const QString& text, const QList<QPair<QString, QString>>& moves);
    void recordCreate(const QString& text, const QStringList& paths);
    void recordTrash(const QString& text, const QStringList& trashedPaths);

    [[nodiscard]] bool canUndo() const noexcept;
    [[nodiscard]] bool canRedo() const noexcept;
    [[nodiscard]] QString undoText() const;
    [[nodiscard]] QString redoText() const;

    // Return error lines (empty on success).
    QStringList undo();
    QStringList redo();
    void clear();

  signals:
    void changed();

  private:
    UndoManager() = default;
    void push(Step step);
    // Runs step and returns its opposite (or an empty optional text on failure).
    Step apply(const Step& step, QStringList& errors);

    QList<Step> m_undo;
    QList<Step> m_redo;
};
