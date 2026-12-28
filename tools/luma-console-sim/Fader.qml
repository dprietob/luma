import QtQuick

// Fader de 0 (abajo) a 4095 (arriba); arrastra el cuadradito.
Item {
    id: fader
    property int hwId: 0
    property int value: 0
    implicitWidth: 44
    implicitHeight: 190

    function setFromY(y) {
        const travel = height - cap.height;
        const v = Math.round((1 - Math.max(0, Math.min(travel, y - cap.height / 2)) / travel) * 4095);
        fader.value = v;
        PtyConsole.analog(fader.hwId, v);
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        width: 6
        height: parent.height
        radius: 3
        color: "#0d0f12"
        border.color: "#3a404a"
    }
    Repeater {
        model: 11
        delegate: Rectangle {
            required property int index
            x: fader.width / 2 + 7
            y: cap.height / 2 + index * (fader.height - cap.height) / 10
            width: index % 5 === 0 ? 10 : 5
            height: 1
            color: "#555c68"
        }
    }
    Rectangle {
        id: cap
        width: 34
        height: 22
        radius: 3
        anchors.horizontalCenter: parent.horizontalCenter
        y: (1 - fader.value / 4095) * (fader.height - height)
        color: area.pressed ? "#d0d4da" : "#b9bec6"
        Rectangle {
            anchors.centerIn: parent
            width: parent.width - 6
            height: 2
            color: "#20242b"
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        onPressed: mouse => fader.setFromY(mouse.y)
        onPositionChanged: mouse => fader.setFromY(mouse.y)
        onWheel: wheel => {
            fader.value = Math.max(0, Math.min(4095, fader.value + (wheel.angleDelta.y > 0 ? 60 : -60)));
            PtyConsole.analog(fader.hwId, fader.value);
        }
    }
}
