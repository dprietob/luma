// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Protocolo serie de la mesa de control física (versión 2).
//
// Líneas de texto UTF-8 terminadas en '\n' por el puerto serie USB de la
// Raspberry Pi Pico. Los canales de los mensajes son las tiras físicas (1–8);
// Luma traduce según el set visible.
//
//   Mesa → Luma                      Luma → Mesa
//   HELLO <versión> <canales>        WELCOME <versión>
//   A<id>:<0-4095>  potenciómetro    N<tira>:<nombre>
//   B<id>:<1|0>     botón            R<tira>:<RRGGBB>
//   HB              latido           S<tira>:<estado>,<indicadores>
//                                    T<tira>:<décimas>,<décimas>
//                                    V<tira>:<dB×10>,<pan −100…100>
//                                    K<tira>:<fader>,<dial>  (1 subir, −1 bajar, 0)
//                                    G<1-3>:<texto>
//                                    G4:<set>,<preset>,<master dB>,<función 0|1>
//                                    I:<0-15>  brillo
//                                    HB  respuesta al latido
//
// Los id de A y B son físicos: (multiplexor − 1) × 16 + canal. Luma los
// traduce a funciones con un mapa editable (ControlSurfaceManager).
//
// Las funciones de análisis nunca lanzan: una línea mal formada devuelve un
// mensaje de tipo Invalid y la conexión sigue.

#include <QByteArray>
#include <QColor>
#include <QString>

namespace surface {

inline constexpr int k_ProtocolVersion = 2;
inline constexpr int k_Strips = 8;
inline constexpr int k_AnalogMax = 4095;
inline constexpr int k_MaxLine = 256; // más larga: se descarta
inline constexpr int k_MaxText = 40;  // textos de pantalla

// Estado de una tira (mensaje S).
enum StripState : int { StripEmpty = 0, StripStopped = 1, StripPlaying = 2, StripPaused = 3 };

// --- Mesa → Luma ---

struct Incoming
{
    enum Type { Invalid, Hello, Analog, Button, Heartbeat };
    Type type { Invalid };
    int id { 0 };       // A, B
    int value { 0 };    // A: 0–4095; B: 1 pulsado, 0 soltado
    int version { 0 };  // HELLO
    int channels { 0 }; // HELLO
};

[[nodiscard]] Incoming parseIncoming(const QByteArray& line);

[[nodiscard]] QByteArray hello(int version, int channels);
[[nodiscard]] QByteArray analog(int id, int value);
[[nodiscard]] QByteArray button(int id, bool pressed);

// --- Luma → Mesa ---

struct Outgoing
{
    enum Type {
        Invalid,
        Welcome,
        Name,
        Color,
        State,
        Time,
        Level,
        Pickup,
        Line,
        Status,
        Brightness,
        Heartbeat
    };
    Type type { Invalid };
    int strip { 0 }; // 1–8 (Line: 1–3)
    QString text;    // N, G1–3
    QColor color;    // R
    int state { 0 }; // S
    QString flags;   // S: letras A F E L M S P
    int a { 0 };     // T posición · V dB×10 · K fader · I brillo · WELCOME versión
    int b { 0 };     // T duración · V pan · K dial
    // G4
    int set { 0 };
    QString preset;
    int masterDb { 0 };
    bool showMode { false };
};

[[nodiscard]] Outgoing parseOutgoing(const QByteArray& line);

[[nodiscard]] QByteArray welcome(int version = k_ProtocolVersion);
[[nodiscard]] QByteArray name(int strip, const QString& text);
[[nodiscard]] QByteArray color(int strip, const QColor& color);
[[nodiscard]] QByteArray state(int strip, int state, const QString& flags);
[[nodiscard]] QByteArray time(int strip, int positionTenths, int durationTenths);
[[nodiscard]] QByteArray level(int strip, int dbTenths, int pan);
[[nodiscard]] QByteArray pickup(int strip, int fader, int dial);
[[nodiscard]] QByteArray line(int index, const QString& text);
[[nodiscard]] QByteArray status(int set, const QString& preset, int masterDb, bool showMode);
[[nodiscard]] QByteArray brightness(int level);
[[nodiscard]] QByteArray heartbeat();

// Texto apto para una línea del protocolo: sin saltos de línea ni caracteres
// de control, sin espacios sobrantes y con como mucho `max` caracteres.
[[nodiscard]] QString cleanText(const QString& text, int max = k_MaxText);

// Ids físicos: (multiplexor − 1) × 16 + canal.
[[nodiscard]] constexpr int physicalId(int mux, int channel) { return (mux - 1) * 16 + channel; }

} // namespace surface
