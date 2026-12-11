pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Pistas que faltan al abrir un proyecto: localizarlas una a una o buscar en
// una carpeta.
LDialog {
    id: dialog
    readonly property var tracks: ProjectManager.missingTracks
    property string pendingPath: ""

    onTracksChanged: tracks.length > 0 ? open() : close()
    Component.onCompleted: if (tracks.length > 0)
        open()
    title: qsTr("Missing tracks")
    message: qsTr("%n track(s) of this project could not be found. Locate them or search a folder; the channels that use them stay silent until then.", "", tracks.length)
    acceptText: qsTr("Search folder…")
    rejectText: qsTr("Ignore")
    width: 600
    closePolicy: Popup.NoAutoClose
    onAccepted: {
        searchFolderDialog.open();
    }
    onRejected: ProjectManager.dismissMissingTracks()

    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, 260)
        clip: true
        spacing: 4
        model: dialog.tracks
        ScrollBar.vertical: ScrollBar {}
        delegate: RowLayout {
            id: missingRow
            required property string modelData
            width: ListView.view.width
            spacing: Theme.s3
            LIcon {
                path: Icons.warning
                size: 16
                color: Theme.dangerText
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: Fmt.fileName(missingRow.modelData)
                    color: Theme.text
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: missingRow.modelData
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideMiddle
                }
            }
            LButton {
                compact: true
                text: qsTr("Locate…")
                onClicked: {
                    dialog.pendingPath = missingRow.modelData;
                    locateDialog.open();
                }
            }
        }
    }

    FileDialog {
        id: locateDialog
        title: qsTr("Locate %1").arg(Fmt.fileName(dialog.pendingPath))
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: ProjectManager.relocateTrack(dialog.pendingPath, selectedFile)
    }
    FolderDialog {
        id: searchFolderDialog
        title: qsTr("Search folder")
        onAccepted: ProjectManager.relocateFromFolder(selectedFolder)
        onRejected: dialog.open()
    }
}
