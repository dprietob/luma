// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Historial de deshacer/rehacer de la edición del proyecto (sobre QUndoStack).
// Entra lo que cambia el documento: asignación de pistas, nombres, colores,
// efectos, región, orden de canales, presets, flows y cues. El transporte y
// la mezcla en directo (volumen, panorama, mute, solo) no entran: deshacer un
// cambio de nombre no debe mover un fader en mitad de una función.
//
// Cada entrada guarda dos funciones (deshacer y rehacer). Las ediciones
// continuas (arrastrar un mando) con la misma clave y seguidas en el tiempo se
// funden en una sola entrada.

#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <functional>

class QUndoStack;

class UndoManager final : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed FINAL)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed FINAL)
    Q_PROPERTY(QString undoText READ undoText NOTIFY changed FINAL)
    Q_PROPERTY(QString redoText READ redoText NOTIFY changed FINAL)

public:
    using Action = std::function<void()>;
    static constexpr int k_MergeWindowMs = 1500;

    explicit UndoManager(QObject* parent = nullptr);
    ~UndoManager() override;

    // Registra un cambio YA aplicado. `mergeKey` vacío: nunca se funde.
    void push(const QString& text, Action undo, Action redo, const QString& mergeKey = {});

    // Aplica `redo` y lo registra (atajo para cambios que aún no se han hecho).
    void apply(const QString& text, Action undo, Action redo, const QString& mergeKey = {});

    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] QString undoText() const;
    [[nodiscard]] QString redoText() const;
    [[nodiscard]] int count() const;
    // true mientras se ejecuta un deshacer o rehacer (para no registrar lo que provoca).
    [[nodiscard]] bool replaying() const;

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Al abrir o cerrar un proyecto: el historial no cruza documentos.
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    class Command;
    QUndoStack* m_stack;
    QElapsedTimer m_clock;
    bool m_replaying { false };
};
