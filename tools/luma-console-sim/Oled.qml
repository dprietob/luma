import QtQuick

// OLED de canal de 0,96″ (128 × 64), bicolor: franja amarilla arriba.
Rectangle {
    id: oled
    property var info: ({})
    property int number: 1
    property real position: 0
    property bool on: true
    readonly property real scale: 1.35
    readonly property color yellow: "#ffd84a"
    readonly property color blue: "#5ec8ff"
    readonly property bool hasTrack: (info.state || 0) > 0

    function clock(s) {
        s = Math.max(0, Math.floor(s));
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
    }
    function panText(p) {
        if (Math.abs(p) < 5)
            return "C";
        return (p < 0 ? "I" : "D") + Math.round(Math.abs(p) / 10);
    }

    width: 128 * scale
    height: 64 * scale
    color: "#000"
    border.color: "#2a2f38"
    radius: 2
    opacity: 0.45 + 0.55 * (PtyConsole.brightness / 15)

    Item {
        anchors.fill: parent
        anchors.margins: 4
        visible: oled.on

        // Franja amarilla: nombre y número.
        Text {
            id: nameText
            width: parent.width - numText.width - 4
            text: oled.info.name || ""
            color: oled.yellow
            font.family: "monospace"
            font.pixelSize: 13
            font.bold: true
            elide: Text.ElideRight
        }
        Text {
            id: numText
            anchors.right: parent.right
            text: oled.number
            color: oled.yellow
            font.family: "monospace"
            font.pixelSize: 13
        }
        Column {
            y: 20
            width: parent.width
            spacing: 1
            visible: oled.hasTrack
            Row {
                spacing: 4
                Text {
                    text: ((oled.info.flags || "").indexOf("A") >= 0 ? "AUX · " : "") + oled.panText(oled.info.pan || 0) + (oled.info.kDial === 1 ? "▶" : oled.info.kDial === -1 ? "◀" : "")
                    color: oled.blue
                    font.family: "monospace"
                    font.pixelSize: 11
                }
                Text {
                    readonly property real db: oled.info.db === undefined ? -96 : oled.info.db
                    text: "· " + (db <= -96 ? "−∞" : (db > 0 ? "+" : "") + db.toFixed(1)) + "dB" + (oled.info.kFader === 1 ? " ▲" : oled.info.kFader === -1 ? " ▼" : "")
                    color: oled.info.kFader ? oled.yellow : oled.blue
                    font.family: "monospace"
                    font.pixelSize: 11
                }
            }
            Text {
                text: "-" + oled.clock((oled.info.duration || 0) - oled.position)
                color: oled.blue
                font.family: "monospace"
                font.pixelSize: 24
                font.bold: true
            }
            Row {
                spacing: 6
                Text {
                    text: oled.clock(oled.position) + " / " + oled.clock(oled.info.duration || 0)
                    color: oled.blue
                    font.family: "monospace"
                    font.pixelSize: 10
                }
                Text {
                    text: ((oled.info.flags || "").indexOf("F") >= 0 ? "FX " : "") + ((oled.info.flags || "").indexOf("E") >= 0 ? "EQ" : "")
                    color: oled.blue
                    font.family: "monospace"
                    font.pixelSize: 10
                }
            }
            Row {
                spacing: 3
                Repeater {
                    model: [["∞", "L"], ["M", "M"], ["S", "S"], ["PFL", "P"]]
                    delegate: Rectangle {
                        id: tag
                        required property var modelData
                        readonly property bool active: (oled.info.flags || "").indexOf(modelData[1]) >= 0
                        width: tagText.implicitWidth + 6
                        height: 13
                        color: active ? oled.blue : "transparent"
                        border.color: oled.blue
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: tag.modelData[0]
                            color: tag.active ? "#000" : oled.blue
                            font.family: "monospace"
                            font.pixelSize: 10
                        }
                    }
                }
            }
        }
        Text {
            anchors.centerIn: parent
            visible: !oled.hasTrack && (oled.info.name || "").length > 0
            text: "Sin pista"
            color: oled.blue
            font.family: "monospace"
            font.pixelSize: 13
        }
    }
}
