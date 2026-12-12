// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Entrada MIDI por el secuenciador ALSA. Luma aparece como cliente «Luma» con
// un puerto de entrada «Luma control»; se conecta solo a la fuente elegida (o
// a todas) y vuelve a conectarse cuando el mando se desenchufa y se enchufa.
// Todo ocurre en el hilo principal: el descriptor del secuenciador se vigila
// con un QSocketNotifier, sin hilos propios.
//
// Sin ALSA al compilar (LUMA_HAVE_ALSA sin definir) la clase existe pero
// supported() devuelve false y open() falla.

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>

class QSocketNotifier;
class QTimer;

class MidiInput final : public QObject
{
    Q_OBJECT

public:
    enum Kind : int { NoteOn = 0, NoteOff, ControlChange, ProgramChange };
    Q_ENUM(Kind)

    explicit MidiInput(QObject* parent = nullptr);
    ~MidiInput() override;

    [[nodiscard]] static bool supported();

    bool open();
    void close();
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] QString error() const;

    // Puertos que envían MIDI, como «Cliente: Puerto».
    [[nodiscard]] QStringList sources() const;
    // Vacío: todas las fuentes.
    void setSource(const QString& name);
    [[nodiscard]] QString source() const;
    // Número de fuentes conectadas ahora mismo.
    [[nodiscard]] int connectedCount() const;

    // Vuelve a leer las fuentes y ajusta las conexiones.
    void refresh();

signals:
    // channel: 1–16.
    void received(int kind, int channel, int number, int value);
    void sourcesChanged();
    void connectionChanged();

private:
    void readEvents();
    void reconnect();

    struct Alsa;
    std::unique_ptr<Alsa> m_alsa;
    QList<QSocketNotifier*> m_notifiers;
    QTimer* m_refreshTimer { nullptr };
    QString m_source;
    QString m_error;
    QStringList m_sources;
};
