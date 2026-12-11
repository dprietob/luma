// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Medidor de pico estéreo con pintado propio (sustituye a los Rectangle
// apilados): escala de DbScale, verde/amarillo/rojo por zonas, retención de
// pico por canal y aviso de clip. Vertical u horizontal.

#include <QColor>
#include <QElapsedTimer>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace ui {

class MeterItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(float levelLeft READ levelLeft WRITE setLevelLeft NOTIFY levelsChanged FINAL)
    Q_PROPERTY(float levelRight READ levelRight WRITE setLevelRight NOTIFY levelsChanged FINAL)
    Q_PROPERTY(bool clipped READ clipped WRITE setClipped NOTIFY clippedChanged FINAL)
    Q_PROPERTY(Qt::Orientation orientation READ orientation WRITE setOrientation NOTIFY
                   orientationChanged FINAL)
    Q_PROPERTY(QColor trackColor MEMBER m_track NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor okColor MEMBER m_ok NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor warnColor MEMBER m_warn NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor clipColor MEMBER m_clip NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor holdColor MEMBER m_hold NOTIFY colorsChanged FINAL)
    Q_PROPERTY(int barSpacing MEMBER m_spacing NOTIFY colorsChanged FINAL)

public:
    static constexpr double k_WarnDb = -6.0;
    static constexpr int k_HoldMs = 1500;
    static constexpr double k_DecayDbPerSecond = 20.0;

    explicit MeterItem(QQuickItem* parent = nullptr);

    void paint(QPainter* painter) override;

    [[nodiscard]] float levelLeft() const { return m_left; }
    [[nodiscard]] float levelRight() const { return m_right; }
    void setLevelLeft(float level);
    void setLevelRight(float level);
    [[nodiscard]] bool clipped() const { return m_clipped; }
    void setClipped(bool clipped);
    [[nodiscard]] Qt::Orientation orientation() const { return m_orientation; }
    void setOrientation(Qt::Orientation orientation);

signals:
    void levelsChanged();
    void clippedChanged();
    void orientationChanged();
    void colorsChanged();

private:
    struct Hold
    {
        double db { -200.0 };
        qint64 since { 0 };
    };
    void updateHold(Hold& hold, float level);
    void paintBar(QPainter* painter, const QRectF& rect, float level, double holdDb) const;

    float m_left { 0.0f };
    float m_right { 0.0f };
    bool m_clipped { false };
    Qt::Orientation m_orientation { Qt::Vertical };
    QColor m_track { 0x0B, 0x0D, 0x10 };
    QColor m_ok { 0x34, 0xD3, 0x99 };
    QColor m_warn { 0xFB, 0xBF, 0x24 };
    QColor m_clip { 0xF8, 0x71, 0x71 };
    QColor m_hold { 0xE8, 0xEA, 0xED };
    int m_spacing { 2 };
    Hold m_holdLeft;
    Hold m_holdRight;
    QElapsedTimer m_clock;
    // Sigue bajando la retención cuando ya no llegan niveles (canal parado).
    QTimer m_decay;
    void tick();
};

} // namespace ui
