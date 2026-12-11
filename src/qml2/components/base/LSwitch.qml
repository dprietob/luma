import QtQuick
import QtQuick.Controls.Basic

// Interruptor 34×20 con el acento; acepta texto a la izquierda.
Switch {
    id: control
    property string accessibleName: control.text
    focusPolicy: Qt.StrongFocus
    Accessible.name: accessibleName
    spacing: Theme.s2
    padding: 0

    indicator: Rectangle {
        x: control.text.length > 0 ? control.width - width : 0
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: 34
        implicitHeight: 20
        radius: 10
        color: control.checked ? Theme.accent : Theme.border
        opacity: control.enabled ? 1 : 0.5
        Rectangle {
            x: control.checked ? parent.width - width - 2 : 2
            y: 2
            width: 16
            height: 16
            radius: 8
            color: control.checked ? "#FFFFFF" : Theme.textSecondary
            Behavior on x {
                NumberAnimation {
                    duration: Theme.animFast
                }
            }
        }
        LFocusRing {
            target: control
            radius_: 10
        }
    }

    contentItem: Text {
        visible: control.text.length > 0
        rightPadding: control.indicator.width + control.spacing
        text: control.text
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBase
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
