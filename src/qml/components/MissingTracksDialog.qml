import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Pistas del proyecto que no están en disco. Se abre solo al abrir un proyecto
// con pistas que faltan; permite indicar cada archivo a mano o buscar en una
// carpeta por nombre. "Ignore" cierra la lista: las pistas siguen marcadas en
// la biblioteca y los canales afectados, en error.
Dialog {
    id: dialog
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: 640
    title: qsTr("Missing tracks")
    closePolicy: Popup.CloseOnEscape

    readonly property var tracks: projectManager.missingTracks
    property string pendingPath: ""

    function fileName(path) {
        const slash = Math.max(path.lastIndexOf("/"), path.lastIndexOf("\\"));
        return slash >= 0 ? path.substring(slash + 1) : path;
    }

    onTracksChanged: {
        if (dialog.tracks.length > 0 && !dialog.opened)
            dialog.open();
        else if (dialog.tracks.length === 0 && dialog.opened)
            dialog.close();
    }
    onRejected: projectManager.dismissMissingTracks()

    FileDialog {
        id: locateFileDialog
        title: qsTr("Locate %1").arg(dialog.fileName(dialog.pendingPath))
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: projectManager.relocateTrack(dialog.pendingPath, selectedFile)
    }

    FolderDialog {
        id: searchFolderDialog
        title: qsTr("Search folder")
        onAccepted: projectManager.relocateFromFolder(selectedFolder)
    }

    header: Item {
        implicitHeight: titleColumn.implicitHeight + 2 * Theme.spacingL

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: dialogBg.border.width
            anchors.leftMargin: dialogBg.border.width
            anchors.rightMargin: dialogBg.border.width
            color: Theme.bgBase
            topLeftRadius: dialogBg.radius
            topRightRadius: dialogBg.radius

            ColumnLayout {
                id: titleColumn
                anchors.fill: parent
                anchors.margins: Theme.spacingL
                spacing: Theme.spacingXS

                Text {
                    text: dialog.title
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeMid
                    font.bold: true
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("%n track(s) of this project could not be found. Locate them or search a folder; the channels that use them stay silent until then.", "", dialog.tracks.length)
                    color: Theme.textSecondary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    contentItem: ListView {
        id: list
        implicitHeight: Math.min(contentHeight, 280)
        clip: true
        spacing: Theme.spacingS
        model: dialog.tracks
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        delegate: RowLayout {
            required property string modelData
            width: ListView.view.width
            spacing: Theme.spacingM

            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: Theme.trackError
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: dialog.fileName(modelData)
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeBase
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: modelData
                    color: Theme.textMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontSizeSmall
                    elide: Text.ElideMiddle
                }
            }
            CButton {
                symbol: qsTr("Locate…")
                fontSmall: true
                onClicked: {
                    dialog.pendingPath = modelData;
                    locateFileDialog.open();
                }
            }
        }
    }

    footer: Item {
        implicitHeight: footerRow.implicitHeight + 2 * Theme.spacingL

        RowLayout {
            id: footerRow
            anchors.fill: parent
            anchors.margins: Theme.spacingL
            spacing: Theme.spacingM

            CButton {
                symbol: qsTr("Search folder…")
                fontSmall: true
                onClicked: searchFolderDialog.open()
            }
            Item {
                Layout.fillWidth: true
            }
            CButton {
                symbol: qsTr("Ignore")
                fontSmall: true
                onClicked: dialog.reject()
            }
        }
    }

    background: Rectangle {
        id: dialogBg
        color: Theme.bgPanel
        border.color: Theme.borderBright
        border.width: 2
        radius: Theme.radiusXS
    }
}
