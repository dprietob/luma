// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Fader con escala en dB (DbScale) y pintado propio. Muestra el destino del
// fundido en curso. Ratón (arrastre, rueda, doble clic = 0 dB) y teclado
// (↑/↓ 0,5 dB, RePág/AvPág 6 dB, Inicio = 0 dB, Fin = −∞). Solo emite
// moved(gain): quien lo usa decide (ControlCommands); el valor no cambia solo.

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace ui {

class FaderItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(double value READ value WRITE setValue NOTIFY valueChanged FINAL) // ganancia
    Q_PROPERTY(double fadeTarget READ fadeTarget WRITE setFadeTarget NOTIFY fadeChanged FINAL)
    Q_PROPERTY(bool fading READ fading WRITE setFading NOTIFY fadeChanged FINAL)
    Q_PROPERTY(Qt::Orientation orientation READ orientation WRITE setOrientation NOTIFY
                   orientationChanged FINAL)
    Q_PROPERTY(bool pressed READ pressed NOTIFY pressedChanged FINAL)
    Q_PROPERTY(QColor trackColor MEMBER m_track NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor fillColor MEMBER m_fill NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor thumbColor MEMBER m_thumb NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor thumbBorderColor MEMBER m_thumbBorder NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor fadeColor MEMBER m_fadeColor NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor focusColor MEMBER m_focusColor NOTIFY colorsChanged FINAL)
    Q_PROPERTY(bool showFill MEMBER m_showFill NOTIFY colorsChanged FINAL)

public:
    explicit FaderItem(QQuickItem* parent = nullptr);

    void paint(QPainter* painter) override;

    [[nodiscard]] double value() const { return m_value; }
    void setValue(double gain);
    [[nodiscard]] double fadeTarget() const { return m_fadeTarget; }
    void setFadeTarget(double gain);
    [[nodiscard]] bool fading() const { return m_fading; }
    void setFading(bool fading);
    [[nodiscard]] Qt::Orientation orientation() const { return m_orientation; }
    void setOrientation(Qt::Orientation orientation);
    [[nodiscard]] bool pressed() const { return m_pressed; }

    // Movimiento por teclado/rueda: dB relativos al valor actual.
    Q_INVOKABLE void nudge(double deltaDb);

signals:
    void valueChanged();
    void fadeChanged();
    void orientationChanged();
    void pressedChanged();
    void colorsChanged();
    void moved(double gain);
    void resetRequested();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    [[nodiscard]] QRectF trackRect() const;
    [[nodiscard]] QRectF thumbRect(double position) const;
    [[nodiscard]] double positionAt(const QPointF& point) const;
    void emitPosition(double position);

    double m_value { 1.0 };
    double m_fadeTarget { 0.0 };
    bool m_fading { false };
    Qt::Orientation m_orientation { Qt::Vertical };
    bool m_pressed { false };
    double m_grabOffset { 0.0 };
    QColor m_track { 0x26, 0x2B, 0x33 };
    QColor m_fill { 0xFF, 0x6B, 0x2C };
    QColor m_thumb { 0xE8, 0xEA, 0xED };
    QColor m_thumbBorder { 0x0B, 0x0D, 0x10 };
    QColor m_fadeColor { 0x60, 0xA5, 0xFA };
    QColor m_focusColor { 0xFF, 0x6B, 0x2C };
    bool m_showFill { false };
};

} // namespace ui
