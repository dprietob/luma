// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Codificación de OSC 1.0 (Open Sound Control) sin dependencias externas.
// Se aceptan mensajes y bundles (anidados); la marca de tiempo de los bundles
// se ignora y su contenido se ejecuta en el acto, como hacen las mesas de luces
// y TouchOSC. Tipos: i f s S b h d t T F N I.

#include <QByteArray>
#include <QList>
#include <QString>
#include <QVariantList>

namespace osc {

struct Message
{
    QString address;
    QVariantList args; // int, double, QString, QByteArray, qlonglong, bool o nulo
};

// Mensajes contenidos en un paquete UDP. Si el paquete está mal formado
// devuelve los que se hayan podido leer y *ok = false.
[[nodiscard]] QList<Message> decode(const QByteArray& packet, bool* ok = nullptr);

// Paquete con un mensaje. Tipos: int → i, double/float → f, bool → T/F,
// QString → s, QByteArray → b, qlonglong → h; el resto se envía como texto.
[[nodiscard]] QByteArray encode(const QString& address, const QVariantList& args = {});

// Partes de una dirección: "/luma/channel/3/play" → [luma, channel, 3, play].
[[nodiscard]] QStringList addressParts(const QString& address);

} // namespace osc
