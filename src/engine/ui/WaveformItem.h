// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#pragma once

// Forma de onda en miniatura a partir de los picos ya calculados al
// decodificar: lo reproducido en el color del canal, cabezal y región. Un clic
// pide saltar a esa posición; arrastrar marca una región (si se permite).

#include <QColor>
#include <QQuickPaintedItem>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace ui {

class WaveformItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList peaks READ peaks WRITE setPeaks NOTIFY peaksChanged FINAL)
    Q_PROPERTY(double progress READ progress WRITE setProgress NOTIFY progressChanged FINAL)
    Q_PROPERTY(double regionStart MEMBER m_regionStart NOTIFY regionChanged FINAL)
    Q_PROPERTY(double regionEnd MEMBER m_regionEnd NOTIFY regionChanged FINAL)
    Q_PROPERTY(bool regionEditable MEMBER m_regionEditable NOTIFY regionChanged FINAL)
    Q_PROPERTY(int bars MEMBER m_bars NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor playedColor MEMBER m_played NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor pendingColor MEMBER m_pending NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor cursorColor MEMBER m_cursor NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor backgroundColor MEMBER m_background NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor regionColor MEMBER m_regionColor NOTIFY colorsChanged FINAL)

public:
    explicit WaveformItem(QQuickItem* parent = nullptr);

    void paint(QPainter* painter) override;

    [[nodiscard]] QVariantList peaks() const;
    void setPeaks(const QVariantList& peaks);
    [[nodiscard]] double progress() const { return m_progress; }
    void setProgress(double progress);

signals:
    void peaksChanged();
    void progressChanged();
    void regionChanged();
    void colorsChanged();
    void seekRequested(double fraction);
    void regionRequested(double start, double end);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] double fractionAt(double x) const;

    std::vector<float> m_peaks;
    double m_progress { 0.0 };
    double m_regionStart { -1.0 };
    double m_regionEnd { -1.0 };
    bool m_regionEditable { false };
    int m_bars { 40 };
    QColor m_played { 0xFF, 0x6B, 0x2C };
    QColor m_pending { 0x3A, 0x41, 0x4D };
    QColor m_cursor { 0xE8, 0xEA, 0xED };
    QColor m_background { 0x0B, 0x0D, 0x10 };
    QColor m_regionColor { 0x60, 0xA5, 0xFA };
    double m_pressX { -1.0 };
    double m_dragX { -1.0 };
};

} // namespace ui
