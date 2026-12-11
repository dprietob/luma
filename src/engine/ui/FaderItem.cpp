// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ui/FaderItem.h"

#include "dsp/Decibels.h"
#include "ui/DbScale.h"

#include <QCursor>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace ui {

namespace {
constexpr double k_ThumbLong = 34.0;  // a lo largo del recorrido
constexpr double k_ThumbShort = 26.0; // a lo ancho
constexpr double k_Track = 5.0;
} // namespace

FaderItem::FaderItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setActiveFocusOnTab(true);
    setFlag(ItemAcceptsInputMethod, false);
    setCursor(Qt::PointingHandCursor);
    connect(this, &FaderItem::colorsChanged, this, [this]() { update(); });
}

void FaderItem::setValue(double gain)
{
    const double v = std::clamp(gain, 0.0, static_cast<double>(dsp::maxFaderGain()));
    if (qFuzzyCompare(1.0 + v, 1.0 + m_value)) return;
    m_value = v;
    emit valueChanged();
    update();
}

void FaderItem::setFadeTarget(double gain)
{
    if (qFuzzyCompare(1.0 + gain, 1.0 + m_fadeTarget)) return;
    m_fadeTarget = gain;
    emit fadeChanged();
    update();
}

void FaderItem::setFading(bool fading)
{
    if (fading == m_fading) return;
    m_fading = fading;
    emit fadeChanged();
    update();
}

void FaderItem::setOrientation(Qt::Orientation orientation)
{
    if (orientation == m_orientation) return;
    m_orientation = orientation;
    emit orientationChanged();
    update();
}

QRectF FaderItem::trackRect() const
{
    const QRectF r = boundingRect();
    if (m_orientation == Qt::Vertical) {
        const double margin = k_ThumbLong / 2.0;
        return { r.center().x() - k_Track / 2.0, r.top() + margin, k_Track,
                 std::max(1.0, r.height() - 2.0 * margin) };
    }
    const double margin = k_ThumbLong / 2.0;
    return { r.left() + margin, r.center().y() - k_Track / 2.0,
             std::max(1.0, r.width() - 2.0 * margin), k_Track };
}

QRectF FaderItem::thumbRect(double position) const
{
    const QRectF t = trackRect();
    const QRectF r = boundingRect();
    if (m_orientation == Qt::Vertical) {
        const double w = std::min(k_ThumbShort, r.width());
        const double y = t.bottom() - position * t.height();
        return { r.center().x() - w / 2.0, y - k_ThumbLong / 2.0, w, k_ThumbLong };
    }
    const double h = std::min(k_ThumbShort, r.height());
    const double x = t.left() + position * t.width();
    return { x - k_ThumbLong / 2.0, r.center().y() - h / 2.0, k_ThumbLong, h };
}

double FaderItem::positionAt(const QPointF& p) const
{
    const QRectF t = trackRect();
    return m_orientation == Qt::Vertical ? (t.bottom() - p.y()) / t.height()
                                         : (p.x() - t.left()) / t.width();
}

void FaderItem::paint(QPainter* p)
{
    p->setRenderHint(QPainter::Antialiasing, true);
    const QRectF t = trackRect();
    p->setPen(Qt::NoPen);
    p->setBrush(m_track);
    p->drawRoundedRect(t, k_Track / 2.0, k_Track / 2.0);

    const double pos = DbScale::positionForGain(m_value);
    if (m_showFill) {
        QRectF fill = t;
        if (m_orientation == Qt::Vertical)
            fill.setTop(t.bottom() - pos * t.height());
        else
            fill.setWidth(pos * t.width());
        p->setBrush(m_fill);
        p->drawRoundedRect(fill, k_Track / 2.0, k_Track / 2.0);
    }

    // Destino del fundido: una raya del color de fundido a lo ancho.
    if (m_fading) {
        const double fp = DbScale::positionForGain(m_fadeTarget);
        const QRectF r = boundingRect();
        p->setBrush(m_fadeColor);
        if (m_orientation == Qt::Vertical)
            p->drawRect(QRectF(r.left(), t.bottom() - fp * t.height() - 1.0, r.width(), 2.0));
        else
            p->drawRect(QRectF(t.left() + fp * t.width() - 1.0, r.top(), 2.0, r.height()));
    }

    const QRectF thumb = thumbRect(pos);
    p->setBrush(m_thumb);
    p->setPen(QPen(hasActiveFocus() ? m_focusColor : m_thumbBorder, 2.0));
    p->drawRoundedRect(thumb.adjusted(1, 1, -1, -1), 6.0, 6.0);
    // Raya central del mando, para leer la posición con precisión.
    p->setPen(QPen(m_thumbBorder, 1.5));
    if (m_orientation == Qt::Vertical)
        p->drawLine(QPointF(thumb.left() + 5, thumb.center().y()),
                    QPointF(thumb.right() - 5, thumb.center().y()));
    else
        p->drawLine(QPointF(thumb.center().x(), thumb.top() + 5),
                    QPointF(thumb.center().x(), thumb.bottom() - 5));
}

void FaderItem::emitPosition(double position)
{
    const double gain = DbScale::gainForPosition(std::clamp(position, 0.0, 1.0));
    emit moved(gain);
}

void FaderItem::nudge(double deltaDb)
{
    const double db = m_value > 0.0 ? 20.0 * std::log10(m_value) : -60.0;
    const double next =
        std::clamp(db + deltaDb, double(dsp::k_SilenceDb), double(dsp::k_MaxFaderDb));
    emit moved(next <= -95.0 ? 0.0 : std::pow(10.0, next / 20.0));
}

void FaderItem::mousePressEvent(QMouseEvent* e)
{
    forceActiveFocus(Qt::MouseFocusReason);
    const double pos = DbScale::positionForGain(m_value);
    // Agarrar el mando no lo hace saltar: se conserva el desfase del clic.
    if (thumbRect(pos).contains(e->position()))
        m_grabOffset = positionAt(e->position()) - pos;
    else {
        m_grabOffset = 0.0;
        emitPosition(positionAt(e->position()));
    }
    m_pressed = true;
    emit pressedChanged();
    e->accept();
}

void FaderItem::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_pressed) return;
    // Con Mayús, movimiento fino (una décima parte).
    if (e->modifiers() & Qt::ShiftModifier) {
        const QRectF t = trackRect();
        const double length = m_orientation == Qt::Vertical ? t.height() : t.width();
        const double target = positionAt(e->position()) - m_grabOffset;
        const double current = DbScale::positionForGain(m_value);
        emitPosition(current + (target - current) * 0.1 * std::min(1.0, 200.0 / length));
    } else {
        emitPosition(positionAt(e->position()) - m_grabOffset);
    }
    e->accept();
}

void FaderItem::mouseReleaseEvent(QMouseEvent* e)
{
    m_pressed = false;
    emit pressedChanged();
    e->accept();
}

void FaderItem::mouseDoubleClickEvent(QMouseEvent* e)
{
    emit resetRequested();
    e->accept();
}

void FaderItem::wheelEvent(QWheelEvent* e)
{
    const double steps = e->angleDelta().y() / 120.0;
    if (steps != 0.0) nudge(steps * ((e->modifiers() & Qt::ShiftModifier) ? 0.1 : 1.0));
    e->accept();
}

void FaderItem::keyPressEvent(QKeyEvent* e)
{
    const bool up =
        m_orientation == Qt::Vertical ? e->key() == Qt::Key_Up : e->key() == Qt::Key_Right;
    const bool down =
        m_orientation == Qt::Vertical ? e->key() == Qt::Key_Down : e->key() == Qt::Key_Left;
    if (up)
        nudge(0.5);
    else if (down)
        nudge(-0.5);
    else if (e->key() == Qt::Key_PageUp)
        nudge(6.0);
    else if (e->key() == Qt::Key_PageDown)
        nudge(-6.0);
    else if (e->key() == Qt::Key_Home)
        emit resetRequested();
    else if (e->key() == Qt::Key_End)
        emit moved(0.0);
    else {
        QQuickPaintedItem::keyPressEvent(e);
        return;
    }
    e->accept();
}

void FaderItem::focusInEvent(QFocusEvent* e)
{
    QQuickPaintedItem::focusInEvent(e);
    update();
}

void FaderItem::focusOutEvent(QFocusEvent* e)
{
    QQuickPaintedItem::focusOutEvent(e);
    update();
}

} // namespace ui
