// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ui/MeterItem.h"

#include "ui/DbScale.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace ui {

MeterItem::MeterItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
    setOpaquePainting(false);
    m_clock.start();
    m_decay.setInterval(33);
    connect(&m_decay, &QTimer::timeout, this, &MeterItem::tick);
    connect(this, &MeterItem::colorsChanged, this, [this]() { update(); });
}

void MeterItem::tick()
{
    updateHold(m_holdLeft, m_left);
    updateHold(m_holdRight, m_right);
    update();
    const auto settled = [](const Hold& h, float level) {
        return h.db <= (level > 0.0f ? 20.0 * std::log10(level) : -200.0) + 0.01 || h.db < -150.0;
    };
    if (settled(m_holdLeft, m_left) && settled(m_holdRight, m_right)) m_decay.stop();
}

void MeterItem::updateHold(Hold& hold, float level)
{
    const qint64 now = m_clock.elapsed();
    const double db = level > 0.0f ? 20.0 * std::log10(level) : -200.0;
    if (db >= hold.db) {
        hold.db = db;
        hold.since = now;
    } else if (now - hold.since > k_HoldMs) {
        // Cae a velocidad constante a partir del final de la retención.
        const double fall = (now - hold.since - k_HoldMs) / 1000.0 * k_DecayDbPerSecond;
        hold.db = std::max(db, hold.db - fall);
        hold.since = now - k_HoldMs;
    }
}

void MeterItem::setLevelLeft(float level)
{
    const float v = std::max(0.0f, level);
    updateHold(m_holdLeft, v);
    if (!m_decay.isActive()) m_decay.start();
    if (v == m_left) return;
    m_left = v;
    emit levelsChanged();
    update();
}

void MeterItem::setLevelRight(float level)
{
    const float v = std::max(0.0f, level);
    updateHold(m_holdRight, v);
    if (!m_decay.isActive()) m_decay.start();
    if (v == m_right) return;
    m_right = v;
    emit levelsChanged();
    update();
}

void MeterItem::setClipped(bool clipped)
{
    if (clipped == m_clipped) return;
    m_clipped = clipped;
    emit clippedChanged();
    update();
}

void MeterItem::setOrientation(Qt::Orientation orientation)
{
    if (orientation == m_orientation) return;
    m_orientation = orientation;
    emit orientationChanged();
    update();
}

void MeterItem::paintBar(QPainter* p, const QRectF& r, float level, double holdDb) const
{
    p->fillRect(r, m_track);
    const bool vertical = m_orientation == Qt::Vertical;
    const double length = vertical ? r.height() : r.width();
    const double pos = DbScale::positionForGain(level);
    const double warnPos = DbScale::positionForDb(k_WarnDb);
    const double zeroPos = DbScale::positionForDb(0.0);

    // Tres zonas: hasta −6 dB verde, de −6 a 0 amarillo, por encima rojo.
    const auto segment = [&](double from, double to, const QColor& color) {
        const double a = std::min(from, pos);
        const double b = std::min(to, pos);
        if (b <= a) return;
        if (vertical)
            p->fillRect(QRectF(r.left(), r.bottom() - b * length, r.width(), (b - a) * length),
                        color);
        else
            p->fillRect(QRectF(r.left() + a * length, r.top(), (b - a) * length, r.height()),
                        color);
    };
    segment(0.0, warnPos, m_ok);
    segment(warnPos, zeroPos, m_warn);
    segment(zeroPos, 1.0, m_clip);

    if (holdDb > -150.0) {
        const double hp = DbScale::positionForDb(holdDb);
        if (hp > 0.0) {
            const QColor c = holdDb >= 0.0 ? m_clip : m_hold;
            if (vertical)
                p->fillRect(QRectF(r.left(), r.bottom() - hp * length - 1, r.width(), 2), c);
            else
                p->fillRect(QRectF(r.left() + hp * length - 1, r.top(), 2, r.height()), c);
        }
    }
}

void MeterItem::paint(QPainter* p)
{
    const QRectF all = boundingRect();
    const bool vertical = m_orientation == Qt::Vertical;
    // Indicador de clip: una franja arriba (vertical) o a la derecha.
    const double clipSize = 4.0;
    QRectF bars = all;
    QRectF clipRect;
    if (vertical) {
        clipRect = QRectF(all.left(), all.top(), all.width(), clipSize);
        bars.setTop(all.top() + clipSize + 2);
    } else {
        clipRect = QRectF(all.right() - clipSize, all.top(), clipSize, all.height());
        bars.setRight(all.right() - clipSize - 2);
    }
    p->fillRect(clipRect, m_clipped ? m_clip : m_track);

    const double gap = m_spacing;
    if (vertical) {
        const double w = (bars.width() - gap) / 2.0;
        paintBar(p, QRectF(bars.left(), bars.top(), w, bars.height()), m_left, m_holdLeft.db);
        paintBar(p, QRectF(bars.left() + w + gap, bars.top(), w, bars.height()), m_right,
                 m_holdRight.db);
    } else {
        const double h = (bars.height() - gap) / 2.0;
        paintBar(p, QRectF(bars.left(), bars.top(), bars.width(), h), m_left, m_holdLeft.db);
        paintBar(p, QRectF(bars.left(), bars.top() + h + gap, bars.width(), h), m_right,
                 m_holdRight.db);
    }
}

} // namespace ui
