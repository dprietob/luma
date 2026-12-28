import QtQuick

// Dibujo de una curva de fundido de FadeModes.
Canvas {
    property int modeIndex: 0
    property color curveColor: Theme.accent
    onModeIndexChanged: requestPaint()
    onCurveColorChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        ctx.lineWidth = 1.5;
        ctx.strokeStyle = curveColor;
        ctx.lineJoin = "round";
        ctx.beginPath();
        const pad = 2;
        const w = width - 2 * pad;
        const h = height - 2 * pad;
        const n = 32;
        for (let i = 0; i <= n; ++i) {
            const t = i / n;
            const y = Math.max(0, Math.min(1, FadeModes.sample(modeIndex, t)));
            const px = pad + t * w;
            const py = pad + (1 - y) * h;
            if (i === 0)
                ctx.moveTo(px, py);
            else
                ctx.lineTo(px, py);
        }
        ctx.stroke();
    }
}
