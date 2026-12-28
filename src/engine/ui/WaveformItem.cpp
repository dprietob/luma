// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ui/WaveformItem.h"

#include <QCursor>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace ui {

namespace {
constexpr double k_DragThreshold = 4.0; // píxeles: menos es un clic
}

WaveformItem::WaveformItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::PointingHandCursor);
    connect(this, &WaveformItem::colorsChanged, this, [this]() { update(); });
    connect(this, &WaveformItem::regionChanged, this, [this]() { update(); });
}

QVariantList WaveformItem::peaks() const
{
    QVariantList out;
    out.reserve(static_cast<qsizetype>(m_peaks.size()));
    for (const float p : m_peaks) out.append(p);
    return out;
}

void WaveformItem::setPeaks(const QVariantList& peaks)
{
    m_peaks.clear();
    m_peaks.reserve(static_cast<size_t>(peaks.size()));
    for (const QVariant& v : peaks) m_peaks.push_back(v.toFloat());
    emit peaksChanged();
    update();
}

void WaveformItem::setProgress(double progress)
{
    const double p = std::clamp(progress, 0.0, 1.0);
    // La interfaz se repinta a lo sumo por cada barra que cambia de color.
    const double step = 1.0 / std::max(1.0, width());
    if (std::fabs(p - m_progress) < step) return;
    m_progress = p;
    emit progressChanged();
    update();
}

void WaveformItem::paint(QPainter* p)
{
    const QRectF r = boundingRect();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);
    p->setBrush(m_background);
    p->drawRoundedRect(r, 6.0, 6.0);

    // Región marcada: fondo tenue entre inicio y fin.
    if (m_regionStart >= 0.0 || m_regionEnd >= 0.0) {
        const double a = std::max(0.0, m_regionStart);
        const double b = m_regionEnd >= 0.0 ? m_regionEnd : 1.0;
        QColor c = m_regionColor;
        c.setAlphaF(0.18);
        p->setBrush(c);
        p->drawRect(QRectF(r.left() + a * r.width(), r.top(), (b - a) * r.width(), r.height()));
    }

    const int bars = std::max(1, std::min(m_bars, static_cast<int>(r.width() / 2.0)));
    const double pad = 3.0;
    const double slot = (r.width() - 2 * pad) / bars;
    const double barW = std::max(1.0, slot - 1.0);
    const double maxH = r.height() - 2 * pad;
    for (int i = 0; i < bars; ++i) {
        double peak = 0.15;
        if (!m_peaks.empty()) {
            // Máximo de los picos que caen en esta barra.
            const size_t a = static_cast<size_t>(i * m_peaks.size() / bars);
            const size_t b = std::max(a + 1, static_cast<size_t>((i + 1) * m_peaks.size() / bars));
            float m = 0.0f;
            for (size_t k = a; k < b && k < m_peaks.size(); ++k) m = std::max(m, m_peaks[k]);
            peak = std::clamp(static_cast<double>(m), 0.06, 1.0);
        }
        const double h = std::max(2.0, peak * maxH);
        const double x = r.left() + pad + i * slot;
        const bool played = (i + 0.5) / bars <= m_progress;
        p->setBrush(played ? m_played : m_pending);
        p->drawRoundedRect(QRectF(x, r.center().y() - h / 2.0, barW, h), 1.0, 1.0);
    }

    if (m_progress > 0.0) {
        p->setBrush(m_cursor);
        p->drawRect(QRectF(r.left() + pad + m_progress * (r.width() - 2 * pad) - 1.0, r.top() + 2,
                           2.0, r.height() - 4));
    }

    // Arrastre en curso para marcar región.
    if (m_pressX >= 0.0 && m_dragX >= 0.0 && std::fabs(m_dragX - m_pressX) >= k_DragThreshold) {
        QColor c = m_regionColor;
        c.setAlphaF(0.35);
        p->setBrush(c);
        const double a = std::min(m_pressX, m_dragX);
        p->drawRect(QRectF(a, r.top(), std::fabs(m_dragX - m_pressX), r.height()));
    }
}

double WaveformItem::fractionAt(double x) const
{
    return std::clamp((x - 3.0) / std::max(1.0, width() - 6.0), 0.0, 1.0);
}

void WaveformItem::mousePressEvent(QMouseEvent* e)
{
    m_pressX = e->position().x();
    m_dragX = -1.0;
    e->accept();
}

void WaveformItem::mouseMoveEvent(QMouseEvent* e)
{
    if (m_pressX < 0.0 || !m_regionEditable) return;
    m_dragX = e->position().x();
    update();
    e->accept();
}

void WaveformItem::mouseReleaseEvent(QMouseEvent* e)
{
    const double x = e->position().x();
    if (m_regionEditable && m_dragX >= 0.0 && std::fabs(x - m_pressX) >= k_DragThreshold) {
        const double a = fractionAt(std::min(x, m_pressX));
        const double b = fractionAt(std::max(x, m_pressX));
        emit regionRequested(a, b);
    } else {
        emit seekRequested(fractionAt(x));
    }
    m_pressX = m_dragX = -1.0;
    update();
    e->accept();
}

} // namespace ui
