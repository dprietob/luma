// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "control/OscCodec.h"

#include <QtEndian>

#include <cstring>

namespace osc {

namespace {

constexpr int k_MaxBundleDepth = 8;

int padded(int size) { return (size + 4) & ~3; } // cadena con su '\0' y relleno a 4

class Reader
{
public:
    Reader(const char* data, int size)
        : m_data(data)
        , m_size(size)
    {}

    [[nodiscard]] bool atEnd() const { return m_pos >= m_size; }
    [[nodiscard]] int remaining() const { return m_size - m_pos; }

    bool string(QString* out)
    {
        const char* start = m_data + m_pos;
        const auto* nul = static_cast<const char*>(std::memchr(start, '\0', remaining()));
        if (!nul) return false;
        const int length = static_cast<int>(nul - start);
        const int step = padded(length);
        if (step > remaining()) return false;
        *out = QString::fromUtf8(start, length);
        m_pos += step;
        return true;
    }

    bool int32(qint32* out)
    {
        if (remaining() < 4) return false;
        *out = qFromBigEndian<qint32>(m_data + m_pos);
        m_pos += 4;
        return true;
    }

    bool int64(qint64* out)
    {
        if (remaining() < 8) return false;
        *out = qFromBigEndian<qint64>(m_data + m_pos);
        m_pos += 8;
        return true;
    }

    bool blob(QByteArray* out)
    {
        qint32 size = 0;
        if (!int32(&size) || size < 0) return false;
        const int step = (size + 3) & ~3;
        if (step > remaining()) return false;
        *out = QByteArray(m_data + m_pos, size);
        m_pos += step;
        return true;
    }

    bool skip(int bytes)
    {
        if (bytes > remaining()) return false;
        m_pos += bytes;
        return true;
    }

    [[nodiscard]] const char* here() const { return m_data + m_pos; }

private:
    const char* m_data;
    int m_size;
    int m_pos { 0 };
};

bool decodeMessage(const char* data, int size, QList<Message>* out)
{
    Reader r(data, size);
    Message msg;
    if (!r.string(&msg.address) || !msg.address.startsWith(QLatin1Char('/'))) return false;
    QString tags;
    if (r.atEnd()) { // OSC 1.0 antiguo: sin etiqueta de tipos
        out->append(msg);
        return true;
    }
    if (!r.string(&tags) || !tags.startsWith(QLatin1Char(','))) return false;
    for (int i = 1; i < tags.size(); ++i) {
        switch (tags.at(i).toLatin1()) {
        case 'i': {
            qint32 v = 0;
            if (!r.int32(&v)) return false;
            msg.args.append(static_cast<int>(v));
            break;
        }
        case 'f': {
            qint32 bits = 0;
            if (!r.int32(&bits)) return false;
            float v = 0.0f;
            std::memcpy(&v, &bits, sizeof v);
            msg.args.append(static_cast<double>(v));
            break;
        }
        case 'd': {
            qint64 bits = 0;
            if (!r.int64(&bits)) return false;
            double v = 0.0;
            std::memcpy(&v, &bits, sizeof v);
            msg.args.append(v);
            break;
        }
        case 'h': {
            qint64 v = 0;
            if (!r.int64(&v)) return false;
            msg.args.append(static_cast<qlonglong>(v));
            break;
        }
        case 't': { // marca de tiempo: se lee y se descarta
            qint64 v = 0;
            if (!r.int64(&v)) return false;
            msg.args.append(QVariant());
            break;
        }
        case 's':
        case 'S': {
            QString v;
            if (!r.string(&v)) return false;
            msg.args.append(v);
            break;
        }
        case 'b': {
            QByteArray v;
            if (!r.blob(&v)) return false;
            msg.args.append(v);
            break;
        }
        case 'T': msg.args.append(true); break;
        case 'F': msg.args.append(false); break;
        case 'N':
        case 'I': msg.args.append(QVariant()); break;
        default: return false; // tipo desconocido: no se puede seguir leyendo
        }
    }
    out->append(msg);
    return true;
}

bool decodePacket(const char* data, int size, QList<Message>* out, int depth)
{
    if (size < 4 || (size % 4) != 0) return false;
    if (data[0] == '/') return decodeMessage(data, size, out);
    if (size < 16 || std::memcmp(data, "#bundle\0", 8) != 0 || depth >= k_MaxBundleDepth)
        return false;
    Reader r(data, size);
    if (!r.skip(16)) return false; // "#bundle\0" + marca de tiempo
    bool ok = true;
    while (!r.atEnd()) {
        qint32 elementSize = 0;
        if (!r.int32(&elementSize) || elementSize <= 0 || elementSize > r.remaining()) return false;
        ok = decodePacket(r.here(), elementSize, out, depth + 1) && ok;
        r.skip(elementSize);
    }
    return ok;
}

void appendString(QByteArray* out, const QByteArray& utf8)
{
    out->append(utf8);
    out->append(padded(static_cast<int>(utf8.size())) - static_cast<int>(utf8.size()), '\0');
}

void appendInt32(QByteArray* out, qint32 v)
{
    char buf[4];
    qToBigEndian(v, buf);
    out->append(buf, 4);
}

void appendInt64(QByteArray* out, qint64 v)
{
    char buf[8];
    qToBigEndian(v, buf);
    out->append(buf, 8);
}

} // namespace

QList<Message> decode(const QByteArray& packet, bool* ok)
{
    QList<Message> out;
    const bool good = decodePacket(packet.constData(), static_cast<int>(packet.size()), &out, 0);
    if (ok) *ok = good;
    return out;
}

QByteArray encode(const QString& address, const QVariantList& args)
{
    QByteArray tags(",");
    QByteArray body;
    for (const QVariant& arg : args) {
        switch (arg.typeId()) {
        case QMetaType::Bool: tags.append(arg.toBool() ? 'T' : 'F'); break;
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::Short:
        case QMetaType::UShort:
            tags.append('i');
            appendInt32(&body, arg.toInt());
            break;
        case QMetaType::LongLong:
        case QMetaType::ULongLong:
            tags.append('h');
            appendInt64(&body, arg.toLongLong());
            break;
        case QMetaType::Double:
        case QMetaType::Float: {
            tags.append('f');
            const float v = arg.toFloat();
            qint32 bits = 0;
            std::memcpy(&bits, &v, sizeof bits);
            appendInt32(&body, bits);
            break;
        }
        case QMetaType::QByteArray: {
            const QByteArray blob = arg.toByteArray();
            tags.append('b');
            appendInt32(&body, static_cast<qint32>(blob.size()));
            body.append(blob);
            body.append(((blob.size() + 3) & ~3) - blob.size(), '\0');
            break;
        }
        default:
            if (!arg.isValid()) {
                tags.append('N');
            } else {
                tags.append('s');
                appendString(&body, arg.toString().toUtf8());
            }
            break;
        }
    }
    QByteArray out;
    appendString(&out, address.toUtf8());
    appendString(&out, tags);
    out.append(body);
    return out;
}

QStringList addressParts(const QString& address)
{
    return address.split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

} // namespace osc
