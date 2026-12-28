import QtQuick
import QtQuick.Controls.Basic

// PÁNICO: mantener pulsado 1 s (o el atajo) para parar todo al instante.
LButton {
    id: panic
    variant: "danger"
    implicitHeight: 36
    text: qsTr("PANIC")
    bold: true
    accessibleName: qsTr("Panic: hold for one second to stop everything")
    ToolTip.visible: hovered
    ToolTip.text: qsTr("Hold 1 s · %1").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("panic")))
    property real holdProgress: 0

    onPressedChanged: {
        if (pressed) {
            holdAnim.restart();
        } else {
            holdAnim.stop();
            holdProgress = 0;
        }
    }
    NumberAnimation {
        id: holdAnim
        target: panic
        property: "holdProgress"
        from: 0
        to: 1
        duration: 1000
        onFinished: {
            ControlCommands.panic();
            panic.holdProgress = 0;
        }
    }
    Keys.onSpacePressed: ControlCommands.panic()
    Keys.onReturnPressed: ControlCommands.panic()

    Rectangle {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 2
        height: 3
        radius: 1.5
        width: (parent.width - 4) * panic.holdProgress
        color: Theme.danger
    }
}
