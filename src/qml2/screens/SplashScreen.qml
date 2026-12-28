import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    color: Theme.bg
    Column {
        anchors.centerIn: parent
        spacing: Theme.s4
        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            source: "qrc:/icons/luma_128.png"
            width: 72
            height: 72
            sourceSize: Qt.size(144, 144)
        }
        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            running: true
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Starting up… loading your project.")
            color: Theme.textSecondary
        }
    }
}
