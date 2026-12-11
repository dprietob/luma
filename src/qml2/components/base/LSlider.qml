import QtQuick
import QtQuick.Controls.Basic

// Deslizador horizontal con etiqueta y valor (paneles de efectos). Solo emite
// moved(value): el valor lo fija quien lo usa (ControlCommands).
Item {
    id: root
    property string label: ""
    property real from: 0
    property real to: 1
    property real value: 0
    property real stepSize: 0
    property real defaultValue: from
    // Texto del valor; por defecto con decimales.
    property var format: function (v) {
        return v.toFixed(2);
    }
    signal moved(real value)

    implicitHeight: col.implicitHeight
    implicitWidth: 200

    Column {
        id: col
        width: parent.width
        spacing: 6
        Row {
            width: parent.width
            Text {
                width: parent.width - val.width
                text: root.label
                color: Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                elide: Text.ElideRight
            }
            Text {
                id: val
                text: root.format(root.value)
                color: Theme.text
                font.family: Theme.monoFamily
                font.pixelSize: 12
            }
        }
        Slider {
            id: slider
            width: parent.width
            height: 18
            from: root.from
            to: root.to
            stepSize: root.stepSize
            value: root.value
            focusPolicy: Qt.StrongFocus
            Accessible.name: root.label
            onMoved: root.moved(slider.value)
            background: Rectangle {
                x: slider.leftPadding
                y: slider.topPadding + slider.availableHeight / 2 - height / 2
                width: slider.availableWidth
                height: 4
                radius: 2
                color: Theme.border
                Rectangle {
                    width: slider.visualPosition * parent.width
                    height: parent.height
                    radius: 2
                    color: Theme.accent
                }
            }
            handle: Rectangle {
                x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
                y: slider.topPadding + slider.availableHeight / 2 - height / 2
                width: 14
                height: 14
                radius: 7
                color: Theme.text
                border.color: slider.visualFocus ? Theme.focus : "transparent"
                border.width: 2
            }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onDoubleTapped: root.moved(root.defaultValue)
            }
        }
    }
}
