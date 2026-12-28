import QtQuick

// Pulsador de la mesa: envía B<id>:1 al pulsar y B<id>:0 al soltar.
Rectangle {
    id: btn
    property int hwId: 0
    property string label: ""
    property bool lit: false
    property color litColor: "#f2c94c"
    property color baseColor: "#2a2f38"
    property bool big: false
    readonly property bool down: area.pressed

    implicitWidth: big ? 120 : 46
    implicitHeight: big ? 64 : 30
    radius: 5
    color: down ? Qt.darker(baseColor, 1.4) : baseColor
    border.color: lit ? litColor : "#444b57"
    border.width: lit ? 2 : 1

    Text {
        anchors.centerIn: parent
        text: btn.label
        color: btn.lit ? btn.litColor : "#d9dde3"
        font.pixelSize: btn.big ? 22 : 11
        font.bold: true
    }
    MouseArea {
        id: area
        anchors.fill: parent
        onPressed: PtyConsole.button(btn.hwId, true)
        onReleased: PtyConsole.button(btn.hwId, false)
        onCanceled: PtyConsole.button(btn.hwId, false)
    }
}
