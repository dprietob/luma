// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "control/MidiInput.h"

#include <QHash>
#include <QSocketNotifier>
#include <QTimer>

#ifdef LUMA_HAVE_ALSA
#include <alsa/asoundlib.h>

#include <vector>
#endif

namespace {
// Agrupa los avisos de conexión/desconexión que llegan en ráfaga.
constexpr int k_RefreshDelayMs = 250;
} // namespace

#ifdef LUMA_HAVE_ALSA

struct MidiInput::Alsa
{
    snd_seq_t* seq { nullptr };
    int client { -1 };
    int port { -1 };
    // Dirección (cliente << 8 | puerto) → nombre, de las fuentes presentes.
    QHash<int, QString> available;
    QSet<int> connected;
};

namespace {
int addrKey(int client, int port) { return (client << 8) | port; }
} // namespace

MidiInput::MidiInput(QObject* parent)
    : QObject(parent)
    , m_alsa(std::make_unique<Alsa>())
{
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(k_RefreshDelayMs);
    connect(m_refreshTimer, &QTimer::timeout, this, &MidiInput::refresh);
}

MidiInput::~MidiInput() { close(); }

bool MidiInput::supported() { return true; }

bool MidiInput::open()
{
    if (m_alsa->seq) return true;
    m_error.clear();
    if (snd_seq_open(&m_alsa->seq, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) {
        m_alsa->seq = nullptr;
        m_error = tr("The ALSA MIDI sequencer is not available.");
        return false;
    }
    snd_seq_set_client_name(m_alsa->seq, "Luma");
    m_alsa->client = snd_seq_client_id(m_alsa->seq);
    m_alsa->port = snd_seq_create_simple_port(
        m_alsa->seq, "Luma control", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
        SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    if (m_alsa->port < 0) {
        snd_seq_close(m_alsa->seq);
        m_alsa->seq = nullptr;
        m_error = tr("Could not create the MIDI input port.");
        return false;
    }
    // Avisos del sistema: fuentes que aparecen o desaparecen.
    snd_seq_connect_from(m_alsa->seq, m_alsa->port, SND_SEQ_CLIENT_SYSTEM,
                         SND_SEQ_PORT_SYSTEM_ANNOUNCE);

    const int count = snd_seq_poll_descriptors_count(m_alsa->seq, POLLIN);
    std::vector<pollfd> fds(static_cast<size_t>(std::max(count, 0)));
    snd_seq_poll_descriptors(m_alsa->seq, fds.data(), static_cast<unsigned>(fds.size()), POLLIN);
    for (const pollfd& fd : fds) {
        auto* notifier = new QSocketNotifier(fd.fd, QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, &MidiInput::readEvents);
        m_notifiers.append(notifier);
    }
    refresh();
    return true;
}

void MidiInput::close()
{
    if (!m_alsa || !m_alsa->seq) return;
    qDeleteAll(m_notifiers);
    m_notifiers.clear();
    snd_seq_close(m_alsa->seq);
    m_alsa->seq = nullptr;
    m_alsa->available.clear();
    m_alsa->connected.clear();
    m_sources.clear();
    emit sourcesChanged();
    emit connectionChanged();
}

bool MidiInput::isOpen() const { return m_alsa->seq != nullptr; }

void MidiInput::refresh()
{
    if (!m_alsa->seq) return;
    QHash<int, QString> found;
    QStringList names;
    snd_seq_client_info_t* clientInfo = nullptr;
    snd_seq_port_info_t* portInfo = nullptr;
    snd_seq_client_info_alloca(&clientInfo);
    snd_seq_port_info_alloca(&portInfo);
    snd_seq_client_info_set_client(clientInfo, -1);
    while (snd_seq_query_next_client(m_alsa->seq, clientInfo) >= 0) {
        const int client = snd_seq_client_info_get_client(clientInfo);
        if (client == SND_SEQ_CLIENT_SYSTEM || client == m_alsa->client) continue;
        snd_seq_port_info_set_client(portInfo, client);
        snd_seq_port_info_set_port(portInfo, -1);
        while (snd_seq_query_next_port(m_alsa->seq, portInfo) >= 0) {
            const unsigned caps = snd_seq_port_info_get_capability(portInfo);
            const unsigned need = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
            if ((caps & need) != need || (caps & SND_SEQ_PORT_CAP_NO_EXPORT)) continue;
            const QString name = QStringLiteral("%1: %2").arg(
                QString::fromUtf8(snd_seq_client_info_get_name(clientInfo)),
                QString::fromUtf8(snd_seq_port_info_get_name(portInfo)));
            found.insert(addrKey(client, snd_seq_port_info_get_port(portInfo)), name);
            names.append(name);
        }
    }
    m_alsa->available = found;
    // Conexiones de fuentes que ya no existen: ALSA las retira solo.
    for (auto it = m_alsa->connected.begin(); it != m_alsa->connected.end();) {
        if (!found.contains(*it))
            it = m_alsa->connected.erase(it);
        else
            ++it;
    }
    if (names != m_sources) {
        m_sources = names;
        emit sourcesChanged();
    }
    reconnect();
}

void MidiInput::reconnect()
{
    if (!m_alsa->seq) return;
    const int before = static_cast<int>(m_alsa->connected.size());
    QSet<int> wanted;
    for (auto it = m_alsa->available.cbegin(); it != m_alsa->available.cend(); ++it) {
        if (m_source.isEmpty() || it.value() == m_source) wanted.insert(it.key());
    }
    for (const int key : QSet<int>(m_alsa->connected)) {
        if (wanted.contains(key)) continue;
        snd_seq_disconnect_from(m_alsa->seq, m_alsa->port, key >> 8, key & 0xff);
        m_alsa->connected.remove(key);
    }
    bool changed = before != static_cast<int>(m_alsa->connected.size());
    for (const int key : wanted) {
        if (m_alsa->connected.contains(key)) continue;
        if (snd_seq_connect_from(m_alsa->seq, m_alsa->port, key >> 8, key & 0xff) >= 0) {
            m_alsa->connected.insert(key);
            changed = true;
        }
    }
    if (changed) emit connectionChanged();
}

void MidiInput::readEvents()
{
    if (!m_alsa->seq) return;
    snd_seq_event_t* ev = nullptr;
    int result = 0;
    while ((result = snd_seq_event_input(m_alsa->seq, &ev)) >= 0 || result == -ENOSPC) {
        if (result == -ENOSPC || !ev) continue; // desbordamiento: se pierden eventos, se sigue
        switch (ev->type) {
        case SND_SEQ_EVENT_NOTEON:
            emit received(ev->data.note.velocity > 0 ? NoteOn : NoteOff, ev->data.note.channel + 1,
                          ev->data.note.note, ev->data.note.velocity);
            break;
        case SND_SEQ_EVENT_NOTEOFF:
            emit received(NoteOff, ev->data.note.channel + 1, ev->data.note.note,
                          ev->data.note.velocity);
            break;
        case SND_SEQ_EVENT_CONTROLLER:
            emit received(ControlChange, ev->data.control.channel + 1,
                          static_cast<int>(ev->data.control.param),
                          static_cast<int>(ev->data.control.value));
            break;
        case SND_SEQ_EVENT_PGMCHANGE:
            emit received(ProgramChange, ev->data.control.channel + 1,
                          static_cast<int>(ev->data.control.value), 0);
            break;
        case SND_SEQ_EVENT_CLIENT_START:
        case SND_SEQ_EVENT_CLIENT_EXIT:
        case SND_SEQ_EVENT_CLIENT_CHANGE:
        case SND_SEQ_EVENT_PORT_START:
        case SND_SEQ_EVENT_PORT_EXIT:
        case SND_SEQ_EVENT_PORT_CHANGE: m_refreshTimer->start(); break;
        default: break;
        }
    }
}

#else // sin ALSA

struct MidiInput::Alsa
{};

MidiInput::MidiInput(QObject* parent)
    : QObject(parent)
    , m_alsa(std::make_unique<Alsa>())
{}

MidiInput::~MidiInput() = default;

bool MidiInput::supported() { return false; }

bool MidiInput::open()
{
    m_error = tr("This build of Luma has no MIDI support (ALSA was not found).");
    return false;
}

void MidiInput::close() {}
bool MidiInput::isOpen() const { return false; }
void MidiInput::refresh() {}
void MidiInput::reconnect() {}
void MidiInput::readEvents() {}

#endif

QString MidiInput::error() const { return m_error; }
QStringList MidiInput::sources() const { return m_sources; }
QString MidiInput::source() const { return m_source; }

int MidiInput::connectedCount() const
{
#ifdef LUMA_HAVE_ALSA
    return static_cast<int>(m_alsa->connected.size());
#else
    return 0;
#endif
}

void MidiInput::setSource(const QString& name)
{
    if (name == m_source) return;
    m_source = name;
    reconnect();
}
