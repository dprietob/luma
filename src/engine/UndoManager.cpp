// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "UndoManager.h"

#include <QScopedValueRollback>
#include <QUndoCommand>
#include <QUndoStack>

class UndoManager::Command final : public QUndoCommand
{
public:
    Command(UndoManager* owner, const QString& text, Action undo, Action redo,
            const QString& mergeKey, qint64 stamp, bool alreadyApplied)
        : QUndoCommand(text)
        , m_owner(owner)
        , m_undo(std::move(undo))
        , m_redo(std::move(redo))
        , m_mergeKey(mergeKey)
        , m_stamp(stamp)
        , m_skipFirstRedo(alreadyApplied)
    {}

    void undo() override
    {
        const QScopedValueRollback<bool> guard(m_owner->m_replaying, true);
        if (m_undo) m_undo();
    }

    void redo() override
    {
        // QUndoStack::push() llama a redo(): si el cambio ya está hecho, se omite.
        if (m_skipFirstRedo) {
            m_skipFirstRedo = false;
            return;
        }
        const QScopedValueRollback<bool> guard(m_owner->m_replaying, true);
        if (m_redo) m_redo();
    }

    int id() const override { return m_mergeKey.isEmpty() ? -1 : 1; }

    bool mergeWith(const QUndoCommand* other) override
    {
        const auto* o = static_cast<const Command*>(other);
        if (o->m_mergeKey != m_mergeKey || o->m_stamp - m_stamp > k_MergeWindowMs) return false;
        // Se conserva el deshacer original (estado de antes de empezar a
        // arrastrar) y se toma el rehacer más reciente.
        m_redo = o->m_redo;
        m_stamp = o->m_stamp;
        return true;
    }

private:
    UndoManager* m_owner;
    Action m_undo;
    Action m_redo;
    QString m_mergeKey;
    qint64 m_stamp;
    bool m_skipFirstRedo;
};

UndoManager::UndoManager(QObject* parent)
    : QObject(parent)
    , m_stack(new QUndoStack(this))
{
    m_stack->setUndoLimit(200);
    m_clock.start();
    connect(m_stack, &QUndoStack::indexChanged, this, &UndoManager::changed);
    connect(m_stack, &QUndoStack::cleanChanged, this, &UndoManager::changed);
}

UndoManager::~UndoManager() = default;

void UndoManager::push(const QString& text, Action undo, Action redo, const QString& mergeKey)
{
    if (m_replaying) return;
    m_stack->push(new Command(this, text, std::move(undo), std::move(redo), mergeKey,
                              m_clock.elapsed(), true));
    emit changed();
}

void UndoManager::apply(const QString& text, Action undo, Action redo, const QString& mergeKey)
{
    if (m_replaying) {
        if (redo) redo();
        return;
    }
    m_stack->push(new Command(this, text, std::move(undo), std::move(redo), mergeKey,
                              m_clock.elapsed(), false));
    emit changed();
}

bool UndoManager::canUndo() const { return m_stack->canUndo(); }
bool UndoManager::canRedo() const { return m_stack->canRedo(); }
QString UndoManager::undoText() const { return m_stack->undoText(); }
QString UndoManager::redoText() const { return m_stack->redoText(); }
int UndoManager::count() const { return m_stack->count(); }
bool UndoManager::replaying() const { return m_replaying; }

void UndoManager::undo() { m_stack->undo(); }
void UndoManager::redo() { m_stack->redo(); }

void UndoManager::clear()
{
    m_stack->clear();
    emit changed();
}
