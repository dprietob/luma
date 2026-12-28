pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Menu {
    id: menu
    padding: 4
    background: Rectangle {
        implicitWidth: 200
        radius: Theme.radiusButton
        color: Theme.panel
        border.color: Theme.borderActive
    }
    delegate: LMenuItem {}
}
