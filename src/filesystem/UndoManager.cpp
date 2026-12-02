#include "UndoManager.h"

#include "FileOperations.h"
#include "Trash.h"

#include <QFile>
#include <QFileInfo>

namespace {
constexpr qsizetype MaximumSteps = 50;

bool exists(const QString& path) {
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}
} // namespace

UndoManager& UndoManager::instance() {
    static auto* manager = new UndoManager;
    return *manager;
}

void UndoManager::push(Step step) {
    m_undo.append(std::move(step));
    if (m_undo.size() > MaximumSteps) {
        m_undo.removeFirst();
    }
    m_redo.clear();
    emit changed();
}

void UndoManager::recordMove(const QString& text, const QList<QPair<QString, QString>>& moves) {
    if (!moves.isEmpty()) {
        push({Kind::Move, text, moves, {}});
    }
}

void UndoManager::recordCreate(const QString& text, const QStringList& paths) {
    if (!paths.isEmpty()) {
        push({Kind::Create, text, {}, paths});
    }
}

void UndoManager::recordTrash(const QString& text, const QStringList& trashedPaths) {
    if (!trashedPaths.isEmpty()) {
        push({Kind::Trash, text, {}, trashedPaths});
    }
}

bool UndoManager::canUndo() const noexcept {
    return !m_undo.isEmpty();
}

bool UndoManager::canRedo() const noexcept {
    return !m_redo.isEmpty();
}

QString UndoManager::undoText() const {
    return m_undo.isEmpty() ? QStringLiteral("Undo")
                            : QStringLiteral("Undo: %1").arg(m_undo.constLast().text);
}

QString UndoManager::redoText() const {
    return m_redo.isEmpty() ? QStringLiteral("Redo")
                            : QStringLiteral("Redo: %1").arg(m_redo.constLast().text);
}

UndoManager::Step UndoManager::apply(const Step& step, QStringList& errors) {
    Step opposite;
    opposite.text = step.text;

    switch (step.kind) {
    case Kind::Move: {
        opposite.kind = Kind::Move;
        // Undo moves in reverse order so nested renames unwind correctly.
        for (qsizetype i = step.moves.size() - 1; i >= 0; --i) {
            const QString& from = step.moves.at(i).first;
            const QString& to = step.moves.at(i).second;
            if (!exists(to)) {
                errors.append(QStringLiteral("%1: no longer exists").arg(QFileInfo(to).fileName()));
                continue;
            }
            if (exists(from)) {
                errors.append(QStringLiteral("%1: something else is there now")
                                  .arg(QFileInfo(from).fileName()));
                continue;
            }
            // shortcut: runs on the GUI thread; undoing a large cross-drive move
            // blocks the window until done. Move to a TransferJob if that matters.
            const std::atomic_bool cancel{false};
            const FileOps::Result result = FileOps::transfer(
                {FileOps::Item{to, from, FileOps::Conflict::None}}, FileOps::Mode::Move, cancel);
            if (result.errors.isEmpty()) {
                opposite.moves.prepend({to, from});
            } else {
                errors += result.errors;
            }
        }
        break;
    }
    case Kind::Create:
        // Created items go to the Trash, so undo never destroys anything.
        opposite.kind = Kind::Trash;
        for (const QString& path : step.paths) {
            if (!exists(path)) {
                continue;
            }
            QString trashed;
            if (QFile::moveToTrash(path, &trashed)) {
                opposite.paths.append(trashed);
            } else {
                errors.append(QStringLiteral("%1: could not be moved to Trash")
                                  .arg(QFileInfo(path).fileName()));
            }
        }
        break;
    case Kind::Trash: {
        opposite.kind = Kind::Create;
        QStringList restored;
        errors += Trash::restore(step.paths, &restored);
        opposite.paths = restored;
        break;
    }
    }
    return opposite;
}

QStringList UndoManager::undo() {
    if (m_undo.isEmpty()) {
        return {};
    }
    QStringList errors;
    const Step step = m_undo.takeLast();
    const Step opposite = apply(step, errors);
    if (!opposite.moves.isEmpty() || !opposite.paths.isEmpty()) {
        m_redo.append(opposite);
    }
    emit changed();
    return errors;
}

QStringList UndoManager::redo() {
    if (m_redo.isEmpty()) {
        return {};
    }
    QStringList errors;
    const Step step = m_redo.takeLast();
    const Step opposite = apply(step, errors);
    if (!opposite.moves.isEmpty() || !opposite.paths.isEmpty()) {
        m_undo.append(opposite);
    }
    emit changed();
    return errors;
}

void UndoManager::clear() {
    m_undo.clear();
    m_redo.clear();
    emit changed();
}
