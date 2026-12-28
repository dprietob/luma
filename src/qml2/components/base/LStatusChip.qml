import QtQuick

// Chip de estado: punto + texto del color del estado (nunca solo color).
Rectangle {
    id: chip
    property string text: ""
    property color tone: Theme.textSecondary
    property color textColor: chip.tone
    property bool dot: true
    property bool pill: false

    implicitHeight: label.implicitHeight + 6
    implicitWidth: label.implicitWidth + (dot ? 13 : 0) + 14
    radius: pill ? height / 2 : 4
    color: Theme.raised
    border.color: Theme.border
    Accessible.role: Accessible.StaticText
    Accessible.name: chip.text

    Row {
        anchors.centerIn: parent
        spacing: 6
        Rectangle {
            visible: chip.dot
            anchors.verticalCenter: parent.verticalCenter
            width: 7
            height: 7
            radius: 3.5
            color: chip.tone
        }
        Text {
            id: label
            width: Math.min(implicitWidth, chip.width - (chip.dot ? 13 : 0) - 14)
            elide: Text.ElideRight
            text: chip.text
            color: chip.textColor
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontSmall
            font.weight: Font.DemiBold
        }
    }
}
