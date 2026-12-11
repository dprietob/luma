import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

// Nuevo proyecto: nombre, carpeta y número de canales.
LDialog {
    id: dialog
    property url location: ""
    property int channels: 12

    function openWith(channelCount) {
        dialog.channels = channelCount;
        nameField.text = "";
        dialog.open();
    }

    title: qsTr("New project")
    acceptText: qsTr("Create")
    onOpened: nameField.forceActiveFocus()

    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: Theme.s3
        rowSpacing: Theme.s3
        Text {
            text: qsTr("Name")
            color: Theme.textSecondary
        }
        LTextField {
            id: nameField
            Layout.fillWidth: true
            placeholderText: qsTr("My show")
            accessibleName: qsTr("Project name")
            onAccepted: dialog.accept()
        }
        Text {
            text: qsTr("Folder")
            color: Theme.textSecondary
        }
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: dialog.location == "" ? qsTr("(choose a folder)") : decodeURIComponent(dialog.location.toString().replace("file://", ""))
                color: dialog.location == "" ? Theme.textMuted : Theme.text
                elide: Text.ElideMiddle
            }
            LButton {
                compact: true
                text: qsTr("Choose…")
                onClicked: folderDialog.open()
            }
        }
        Text {
            text: qsTr("Channels")
            color: Theme.textSecondary
        }
        LNumberField {
            value: dialog.channels
            decimals: 0
            minimum: 1
            maximum: 40
            accessibleName: qsTr("Number of channels")
            onCommitted: v => dialog.channels = Math.round(v)
        }
    }
    Text {
        id: errorText
        visible: error.length > 0
        property string error: ""
        text: error
        color: Theme.dangerText
    }

    // Validar sin cerrar si falta algo.
    onAccepted: {
        const name = nameField.text.trim();
        if (name.length === 0 || dialog.location == "") {
            errorText.error = qsTr("Write a name and choose a folder.");
            Qt.callLater(dialog.open);
            return;
        }
        errorText.error = "";
        if (ProjectManager.createProjectFromUrl(dialog.location, name) && dialog.channels !== AudioEngine.channelCount)
            ControlCommands.setChannelCount(dialog.channels);
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Choose location")
        onAccepted: dialog.location = selectedFolder
    }
}
