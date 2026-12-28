import QtQuick

// Dial (potenciómetro rotativo) de 0 a 4095; arrastra en vertical o usa la
// rueda. Doble clic: al centro.
Item {
    id: knob
    property int hwId: 0
    property int value: 2048
    property real startValue: 0
    property real startY: 0
    implicitWidth: 44
    implicitHeight: 44

    function send(v) {
        knob.value = Math.max(0, Math.min(4095, Math.round(v)));
        PtyConsole.analog(knob.hwId, knob.value);
    }

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: "#2b3039"
        border.color: "#4a515d"
        border.width: 2
    }
    Rectangle {
        width: 3
        height: knob.height / 2 - 6
        radius: 1.5
        color: "#e8eaed"
        x: knob.width / 2 - 1.5
        y: 5
        transformOrigin: Item.Bottom
        rotation: (knob.value / 4095 - 0.5) * 270
    }
    MouseArea {
        anchors.fill: parent
        onPressed: mouse => {
            knob.startY = mouse.y;
            knob.startValue = knob.value;
        }
        onPositionChanged: mouse => knob.send(knob.startValue + (knob.startY - mouse.y) * 20)
        onDoubleClicked: knob.send(2048)
        onWheel: wheel => knob.send(knob.value + (wheel.angleDelta.y > 0 ? 80 : -80))
    }
}
