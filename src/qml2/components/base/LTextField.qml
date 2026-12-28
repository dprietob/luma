import QtQuick
import QtQuick.Controls.Basic

// Campo de texto; con iconPath muestra un icono a la izquierda (buscador).
TextField {
    id: field
    opacity: enabled ? 1 : 0.5
    property string iconPath: ""
    property bool mono: false
    property string accessibleName: placeholderText
    Accessible.name: accessibleName

    implicitHeight: Theme.controlHeight + 2
    leftPadding: iconPath.length > 0 ? 32 : 10
    rightPadding: 10
    color: Theme.text
    placeholderTextColor: Theme.placeholder
    selectionColor: Theme.tint(Theme.accent, 0.4)
    selectedTextColor: Theme.text
    font.family: mono ? Theme.monoFamily : Theme.fontFamily
    font.pixelSize: Theme.fontBase
    verticalAlignment: TextInput.AlignVCenter

    background: Rectangle {
        radius: Theme.radiusButton
        color: Theme.bg
        border.color: field.activeFocus ? Theme.accent : Theme.border
        border.width: field.activeFocus ? 1.5 : 1
        LIcon {
            visible: field.iconPath.length > 0
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            path: field.iconPath
            size: 14
            color: Theme.placeholder
        }
    }
}
