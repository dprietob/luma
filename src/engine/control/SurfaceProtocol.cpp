// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "SurfaceProtocol.h"

#include <QList>

#include <algorithm>

namespace surface {

namespace {

// Entero con signo opcional, sin espacios ni nada más.
bool toInt(QByteArrayView text, int* out)
{
    if (text.isEmpty() || text.size() > 11) return false;
    bool ok = false;
    const int v = text.toInt(&ok);
    if (ok && out) *out = v;
    return ok;
}

QByteArray trimmed(const QByteArray& line)
{
    QByteArray t = line;
    while (!t.isEmpty() && (t.endsWith('\n') || t.endsWith('\r'))) t.chop(1);
    return t.trimmed();
}

// "<letra><tira>:<resto>" → tira y resto.
bool stripAndRest(const QByteArray& t, int* strip, QByteArray* rest)
{
    const qsizetype colon = t.indexOf(':');
    if (colon < 2) return false;
    if (!toInt(QByteArrayView(t).sliced(1, colon - 1), strip)) return false;
    *rest = t.mid(colon + 1);
    return true;
}

bool twoInts(const QByteArray& rest, int* a, int* b)
{
    const QList<QByteArray> parts = rest.split(',');
    return parts.size() == 2 && toInt(parts.at(0), a) && toInt(parts.at(1), b);
}

} // namespace

QString cleanText(const QString& text, int max)
{
    QString out;
    out.reserve(std::min<qsizetype>(text.size(), max));
    for (const QChar c : text) {
        if (c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
            c == QChar::ParagraphSeparator)
            out += QLatin1Char(' ');
        else
            out += c;
    }
    return out.simplified().left(max);
}

// --- Mesa → Luma ---

Incoming parseIncoming(const QByteArray& raw)
{
    Incoming m;
    if (raw.size() > k_MaxLine) return m;
    const QByteArray t = trimmed(raw);
    if (t.isEmpty()) return m;

    if (t == "HB") {
        m.type = Incoming::Heartbeat;
        return m;
    }
    if (t.startsWith("HELLO ")) {
        const QList<QByteArray> parts = t.split(' ');
        if (parts.size() == 3 && toInt(parts.at(1), &m.version) &&
            toInt(parts.at(2), &m.channels) && m.version > 0 && m.channels > 0 && m.channels <= 64)
            m.type = Incoming::Hello;
        return m;
    }
    if (t.at(0) == 'A' || t.at(0) == 'B') {
        int id = 0;
        QByteArray rest;
        int value = 0;
        if (!stripAndRest(t, &id, &rest) || !toInt(rest, &value) || id < 0 || id > 255) return m;
        if (t.at(0) == 'A') {
            if (value < 0 || value > k_AnalogMax) return m;
            m.type = Incoming::Analog;
        } else {
            if (value != 0 && value != 1) return m;
            m.type = Incoming::Button;
        }
        m.id = id;
        m.value = value;
    }
    return m;
}

QByteArray hello(int version, int channels)
{
    return "HELLO " + QByteArray::number(version) + ' ' + QByteArray::number(channels) + '\n';
}

QByteArray analog(int id, int value)
{
    return 'A' + QByteArray::number(id) + ':' +
           QByteArray::number(std::clamp(value, 0, k_AnalogMax)) + '\n';
}

QByteArray button(int id, bool pressed)
{
    return 'B' + QByteArray::number(id) + ':' + (pressed ? "1" : "0") + '\n';
}

// --- Luma → Mesa ---

Outgoing parseOutgoing(const QByteArray& raw)
{
    Outgoing m;
    if (raw.size() > k_MaxLine) return m;
    const QByteArray t = trimmed(raw);
    if (t.isEmpty()) return m;

    if (t == "HB") {
        m.type = Outgoing::Heartbeat;
        return m;
    }
    if (t.startsWith("WELCOME ")) {
        if (toInt(QByteArrayView(t).sliced(8), &m.a) && m.a > 0) m.type = Outgoing::Welcome;
        return m;
    }
    if (t.startsWith("I:")) {
        if (toInt(QByteArrayView(t).sliced(2), &m.a) && m.a >= 0 && m.a <= 15)
            m.type = Outgoing::Brightness;
        return m;
    }

    QByteArray rest;
    if (!stripAndRest(t, &m.strip, &rest)) return m;
    const bool stripOk = m.strip >= 1 && m.strip <= 64;
    switch (t.at(0)) {
    case 'N':
        if (!stripOk) break;
        m.text = QString::fromUtf8(rest);
        m.type = Outgoing::Name;
        break;
    case 'R': {
        if (!stripOk || rest.size() != 6) break;
        const QColor c(QStringLiteral("#") + QString::fromLatin1(rest));
        if (!c.isValid()) break;
        m.color = c;
        m.type = Outgoing::Color;
        break;
    }
    case 'S': {
        if (!stripOk) break;
        const qsizetype comma = rest.indexOf(',');
        const QByteArray st = comma < 0 ? rest : rest.left(comma);
        if (!toInt(st, &m.state) || m.state < 0 || m.state > 3) break;
        m.flags = comma < 0 ? QString() : QString::fromLatin1(rest.mid(comma + 1));
        for (const QChar c : std::as_const(m.flags))
            if (!QStringLiteral("AFELMSP").contains(c)) return Outgoing {};
        m.type = Outgoing::State;
        break;
    }
    case 'T':
        if (stripOk && twoInts(rest, &m.a, &m.b) && m.a >= 0 && m.b >= 0) m.type = Outgoing::Time;
        break;
    case 'V':
        if (stripOk && twoInts(rest, &m.a, &m.b) && m.b >= -100 && m.b <= 100)
            m.type = Outgoing::Level;
        break;
    case 'K':
        if (stripOk && twoInts(rest, &m.a, &m.b) && m.a >= -1 && m.a <= 1 && m.b >= -1 && m.b <= 1)
            m.type = Outgoing::Pickup;
        break;
    case 'G':
        if (m.strip >= 1 && m.strip <= 3) {
            m.text = QString::fromUtf8(rest);
            m.type = Outgoing::Line;
        } else if (m.strip == 4) {
            // set,preset,master,función; el nombre del preset puede llevar comas.
            const QString s = QString::fromUtf8(rest);
            const qsizetype first = s.indexOf(QLatin1Char(','));
            const qsizetype last = s.lastIndexOf(QLatin1Char(','));
            const qsizetype prev = last > 0 ? s.lastIndexOf(QLatin1Char(','), last - 1) : -1;
            if (first < 0 || prev <= first) break;
            bool ok1 = false;
            bool ok2 = false;
            bool ok3 = false;
            m.set = s.left(first).toInt(&ok1);
            m.preset = s.mid(first + 1, prev - first - 1);
            m.masterDb = s.mid(prev + 1, last - prev - 1).toInt(&ok2);
            const int fn = s.mid(last + 1).toInt(&ok3);
            if (!ok1 || !ok2 || !ok3 || (fn != 0 && fn != 1)) break;
            m.showMode = fn == 1;
            m.type = Outgoing::Status;
        }
        break;
    default: break;
    }
    return m;
}

QByteArray welcome(int version) { return "WELCOME " + QByteArray::number(version) + '\n'; }

QByteArray name(int strip, const QString& text)
{
    return 'N' + QByteArray::number(strip) + ':' + cleanText(text).toUtf8() + '\n';
}

QByteArray color(int strip, const QColor& c)
{
    return 'R' + QByteArray::number(strip) + ':' +
           c.name(QColor::HexRgb).mid(1).toUpper().toLatin1() + '\n';
}

QByteArray state(int strip, int st, const QString& flags)
{
    QByteArray out =
        'S' + QByteArray::number(strip) + ':' + QByteArray::number(std::clamp(st, 0, 3));
    if (!flags.isEmpty()) out += ',' + flags.toLatin1();
    return out + '\n';
}

QByteArray time(int strip, int positionTenths, int durationTenths)
{
    return 'T' + QByteArray::number(strip) + ':' + QByteArray::number(std::max(0, positionTenths)) +
           ',' + QByteArray::number(std::max(0, durationTenths)) + '\n';
}

QByteArray level(int strip, int dbTenths, int pan)
{
    return 'V' + QByteArray::number(strip) + ':' + QByteArray::number(dbTenths) + ',' +
           QByteArray::number(std::clamp(pan, -100, 100)) + '\n';
}

QByteArray pickup(int strip, int fader, int dial)
{
    return 'K' + QByteArray::number(strip) + ':' + QByteArray::number(std::clamp(fader, -1, 1)) +
           ',' + QByteArray::number(std::clamp(dial, -1, 1)) + '\n';
}

QByteArray line(int index, const QString& text)
{
    return 'G' + QByteArray::number(std::clamp(index, 1, 3)) + ':' + cleanText(text).toUtf8() +
           '\n';
}

QByteArray status(int set, const QString& preset, int masterDb, bool showMode)
{
    return "G4:" + QByteArray::number(set) + ',' + cleanText(preset, 24).toUtf8() + ',' +
           QByteArray::number(masterDb) + ',' + (showMode ? "1" : "0") + '\n';
}

QByteArray brightness(int lvl) { return "I:" + QByteArray::number(std::clamp(lvl, 0, 15)) + '\n'; }

QByteArray heartbeat() { return "HB\n"; }

} // namespace surface
