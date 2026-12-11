import QtQuick

// Notificación temporal en la parte inferior (errores y avisos).
Rectangle {
    id: toast
    property string message: ""
    property bool error: false
    property int timeout: 5000

    function show(text, isError) {
        toast.message = text;
        toast.error = isError === true;
        hideTimer.restart();
    }

    z: 100
    visible: opacity > 0
    opacity: message.length > 0 ? 1 : 0
    width: Math.min(row.implicitWidth + 2 * Theme.s4, parent ? parent.width - 48 : 600)
    height: row.implicitHeight + 2 * Theme.s3
    radius: Theme.radiusCard
    color: Theme.panel
    border.color: error ? Theme.danger : Theme.borderActive
    border.width: error ? 1.5 : 1
    Accessible.role: Accessible.AlertMessage
    Accessible.name: message
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.animFast
        }
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: Theme.s2
        LIcon {
            anchors.verticalCenter: parent.verticalCenter
            path: toast.error ? Icons.warning : Icons.info
            size: 16
            color: toast.error ? Theme.dangerText : Theme.textSecondary
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, toast.parent ? toast.parent.width - 120 : 560)
            text: toast.message
            color: Theme.text
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBase
            wrapMode: Text.WordWrap
        }
    }

    Timer {
        id: hideTimer
        interval: toast.timeout
        onTriggered: toast.message = ""
    }
    TapHandler {
        onTapped: toast.message = ""
    }
}
