import QtQuick

// Tarjeta: superficie elevada con borde (efectos, opciones).
Rectangle {
    property bool active: false
    radius: Theme.radiusCard
    color: active ? Theme.raised : "transparent"
    border.color: active ? Theme.borderActive : Theme.border
}
