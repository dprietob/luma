import QtQuick
import QtQuick.Layouts

// Una tira de canal de la mesa. Ids físicos del mapa por defecto:
// fader A(n−1), dial A(16+n−1), M/S/PFL/PLAY/STOP B(32+(n−1)·5+0…4).
Rectangle {
    id: strip
    required property int number
    property var info: PtyConsole.strips[number - 1] || ({})
    property real now: 0
    property bool live: PtyConsole.connected && PtyConsole.usbConnected
    readonly property int base: 32 + (number - 1) * 5
    readonly property real position: (now, PtyConsole.position(number))
    readonly property real remaining: (info.duration || 0) - position

    // LED: apagado sin pista; fijo parado; parpadeo sonando (rápido en los
    // últimos 10 s); naranja parpadeando en pausa.
    readonly property bool blinkSlow: Math.floor(now / 400) % 2 === 0
    readonly property bool blinkFast: Math.floor(now / 120) % 2 === 0
    readonly property color ledColor: {
        if (!live || (info.state || 0) === 0)
            return "#1b1e23";
        if (info.state === 3)
            return blinkSlow ? "#ff8a1f" : "#1b1e23";
        if (info.state === 2) {
            const on = remaining <= 10 ? blinkFast : blinkSlow;
            return on ? info.color : "#1b1e23";
        }
        return info.color;
    }

    implicitWidth: 196
    implicitHeight: col.implicitHeight + 20
    radius: 8
    color: "#1d2128"
    border.color: "#2c323c"

    ColumnLayout {
        id: col
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10
        spacing: 10
        Oled {
            Layout.alignment: Qt.AlignHCenter
            info: strip.info
            number: strip.number
            position: strip.position
            on: strip.live
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 18
            Knob {
                hwId: 16 + strip.number - 1
            }
            Rectangle {
                width: 18
                height: 18
                radius: 9
                color: strip.ledColor
                border.color: "#000"
            }
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            HwButton {
                hwId: strip.base
                label: "M"
                lit: (strip.info.flags || "").indexOf("M") >= 0
                litColor: "#ff6b6b"
            }
            HwButton {
                hwId: strip.base + 1
                label: "S"
                lit: (strip.info.flags || "").indexOf("S") >= 0
            }
            HwButton {
                hwId: strip.base + 2
                label: "PFL"
                lit: (strip.info.flags || "").indexOf("P") >= 0
                litColor: "#5ec8ff"
            }
        }
        Fader {
            Layout.alignment: Qt.AlignHCenter
            hwId: strip.number - 1
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            HwButton {
                hwId: strip.base + 3
                label: "▶ ❚❚"
                implicitWidth: 70
                lit: strip.info.state === 2
                litColor: "#34d399"
            }
            HwButton {
                hwId: strip.base + 4
                label: "■"
                implicitWidth: 70
            }
        }
    }
}
