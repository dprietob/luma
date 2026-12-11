import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Diálogo modal del sistema visual: título, texto opcional, contenido y botones.
Dialog {
    id: dialog
    property string message: ""
    property string acceptText: qsTr("Accept")
    property string rejectText: qsTr("Cancel")
    property bool showReject: true
    property bool dangerous: false
    default property alias content: body.data

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: Math.min(520, (parent ? parent.width : 800) - 48)
    padding: Theme.s6
    topPadding: Theme.s4
    closePolicy: Popup.CloseOnEscape

    Overlay.modal: Rectangle {
        color: Theme.tint("#000000", 0.5)
    }

    background: Rectangle {
        radius: Theme.radiusCard + 2
        color: Theme.panel
        border.color: Theme.borderActive
    }

    header: Text {
        leftPadding: Theme.s6
        rightPadding: Theme.s6
        topPadding: Theme.s6
        text: dialog.title
        color: Theme.text
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontLarge
        font.weight: Font.Bold
        wrapMode: Text.WordWrap
    }

    contentItem: ColumnLayout {
        spacing: Theme.s4
        Text {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            color: Theme.textSecondary
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBase
            lineHeight: 1.35
            wrapMode: Text.WordWrap
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: Theme.s3
        }
    }

    footer: RowLayout {
        spacing: Theme.s2
        Item {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.s6
        }
        LButton {
            Layout.bottomMargin: Theme.s6
            visible: dialog.showReject
            text: dialog.rejectText
            onClicked: dialog.reject()
        }
        LButton {
            id: acceptButton
            Layout.bottomMargin: Theme.s6
            Layout.rightMargin: Theme.s6
            variant: dialog.dangerous ? "danger" : "primary"
            text: dialog.acceptText
            onClicked: dialog.accept()
        }
    }

    onOpened: acceptButton.forceActiveFocus()
}
