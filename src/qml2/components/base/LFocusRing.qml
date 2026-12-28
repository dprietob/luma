import QtQuick

// Anillo de foco visible para la navegación por teclado.
Rectangle {
    property Item target: parent
    property real radius_: Theme.radiusButton
    anchors.fill: parent
    anchors.margins: -3
    radius: radius_ + 3
    color: "transparent"
    border.color: Theme.focus
    border.width: Theme.focusWidth
    visible: target && target.visualFocus === true
}
