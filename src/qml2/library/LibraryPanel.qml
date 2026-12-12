pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Biblioteca: búsqueda, orden, etiquetas y preescucha por PFL. Las pistas se
// arrastran a una tira (o se asignan desde el menú de la fila).
Item {
    id: lib

    property string query: ""
    property string tagFilter: ""
    property int sortMode: 0 // 0 nombre, 1 duración, 2 formato
    function openImport() {
        if (ControlCommands.showMode)
            return;
        importDialog.open();
    }

    function matches(name, tags) {
        const q = lib.query.trim().toLowerCase();
        if (lib.tagFilter.length > 0 && (!tags || tags.indexOf(lib.tagFilter) < 0))
            return false;
        if (q.length === 0)
            return true;
        if (name.toLowerCase().indexOf(q) >= 0)
            return true;
        return tags && tags.some(t => t.toLowerCase().indexOf(q) >= 0);
    }

    // Vista ordenada y filtrada de TrackLibrary (se reconstruye al cambiar).
    property var rows: []
    function refresh() {
        const out = [];
        for (let i = 0; i < TrackLibrary.count; ++i) {
            const idx = TrackLibrary.index(i, 0);
            const r = {
                fileName: TrackLibrary.data(idx, TrackLibrary.FileNameRole),
                filePath: TrackLibrary.data(idx, TrackLibrary.FilePathRole),
                durationMs: TrackLibrary.data(idx, TrackLibrary.DurationMsRole),
                format: TrackLibrary.data(idx, TrackLibrary.FormatRole),
                missing: TrackLibrary.data(idx, TrackLibrary.MissingRole),
                loudnessLufs: TrackLibrary.data(idx, TrackLibrary.LoudnessRole),
                normalize: TrackLibrary.data(idx, TrackLibrary.NormalizeRole),
                tags: TrackLibrary.data(idx, TrackLibrary.TagsRole) || []
            };
            if (lib.matches(r.fileName, r.tags))
                out.push(r);
        }
        const key = r => r.fileName.toLowerCase();
        out.sort((a, b) => {
            if (lib.sortMode === 1 && a.durationMs !== b.durationMs)
                return a.durationMs - b.durationMs;
            if (lib.sortMode === 2 && a.format !== b.format)
                return a.format < b.format ? -1 : 1;
            return key(a) < key(b) ? -1 : (key(a) > key(b) ? 1 : 0);
        });
        lib.rows = out;
    }
    Component.onCompleted: refresh()
    Timer {
        id: refreshTimer
        interval: 0
        onTriggered: lib.refresh()
    }
    Connections {
        target: TrackLibrary
        function onCountChanged() {
            refreshTimer.restart();
        }
        function onTagsChanged() {
            lib.tagsRevision++;
            refreshTimer.restart();
        }
        function onDataChanged() {
            refreshTimer.restart();
        }
        function onModelReset() {
            refreshTimer.restart();
        }
        function onRowsInserted() {
            refreshTimer.restart();
        }
        function onRowsRemoved() {
            refreshTimer.restart();
        }
    }
    onQueryChanged: refreshTimer.restart()
    onTagFilterChanged: refreshTimer.restart()
    onSortModeChanged: refreshTimer.restart()

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.s2

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.s2
            LTextField {
                Layout.fillWidth: true
                iconPath: Icons.search
                placeholderText: qsTr("Search tracks or tags")
                onTextChanged: lib.query = text
                Keys.onEscapePressed: {
                    text = "";
                    focus = false;
                }
            }
            LButton {
                iconPath: Icons.plus
                accessibleName: qsTr("Add files")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Add files")
                enabled: !ControlCommands.showMode
                onClicked: importDialog.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            LComboBox {
                Layout.preferredWidth: 130
                implicitHeight: Theme.smallControlHeight
                accessibleName: qsTr("Sort by")
                model: [qsTr("By name"), qsTr("By duration"), qsTr("By format")]
                currentIndex: lib.sortMode
                onActivated: index => lib.sortMode = index
            }
            Flickable {
                Layout.fillWidth: true
                implicitHeight: 24
                contentWidth: tagRow.implicitWidth
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                Row {
                    id: tagRow
                    spacing: 4
                    Repeater {
                        model: (TrackLibrary.count, lib.tagsRevision, TrackLibrary.allTags())
                        delegate: LButton {
                            required property string modelData
                            compact: true
                            implicitHeight: 24
                            text: "#" + modelData
                            checkable: true
                            checked: lib.tagFilter === modelData
                            onClicked: lib.tagFilter = checked ? modelData : ""
                        }
                    }
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: lib.rows
            delegate: TrackRow {
                required property var modelData
                width: ListView.view ? ListView.view.width : 0
                fileName: modelData.fileName
                filePath: modelData.filePath
                durationMs: modelData.durationMs
                format: modelData.format
                missing: modelData.missing
                loudnessLufs: modelData.loudnessLufs
                normalize: modelData.normalize
                tags: modelData.tags
                onBindRequested: path => {
                    bindMenu.filePath = path;
                    bindMenu.popup();
                }
                onRemoveRequested: (path, name) => {
                    removeDialog.pendingPath = path;
                    removeDialog.pendingName = name;
                    removeDialog.open();
                }
                onTagsRequested: (path, tags) => {
                    tagDialog.filePath = path;
                    tagField.text = tags.join(", ");
                    tagDialog.open();
                }
            }
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            Column {
                anchors.centerIn: parent
                width: parent.width - 32
                spacing: Theme.s2
                visible: list.count === 0
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: TrackLibrary.count === 0 ? qsTr("The library is empty.") : qsTr("No tracks match the search.")
                    color: Theme.text
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    visible: TrackLibrary.count === 0
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Add audio files and drag them onto a channel.")
                    color: Theme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
                LButton {
                    visible: TrackLibrary.count === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    variant: "primary"
                    text: qsTr("Add files")
                    enabled: !ControlCommands.showMode
                    onClicked: importDialog.open()
                }
            }
        }
    }

    property int tagsRevision: 0

    // Archivos soltados desde el gestor de archivos.
    DropArea {
        anchors.fill: parent
        enabled: !ControlCommands.showMode
        keys: ["text/uri-list"]
        onDropped: drop => {
            for (let i = 0; i < drop.urls.length; ++i)
                ControlCommands.importTrackUrl(drop.urls[i]);
            drop.accept();
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Add audio files")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Audio (*.wav *.mp3 *.ogg *.flac)"), qsTr("All files (*)")]
        onAccepted: {
            for (let i = 0; i < selectedFiles.length; ++i)
                ControlCommands.importTrackUrl(selectedFiles[i]);
        }
    }

    LMenu {
        id: bindMenu
        property string filePath: ""
        Repeater {
            model: AudioEngine.channels
            delegate: LMenuItem {
                required property var modelData
                text: (modelData.id + 1) + " · " + modelData.name
                onTriggered: ControlCommands.bindTrack(modelData.id, bindMenu.filePath)
            }
        }
    }

    LDialog {
        id: removeDialog
        property string pendingPath: ""
        property string pendingName: ""
        title: qsTr("Remove track")
        message: qsTr("Remove “%1” from the library? It will be unbound from every channel in every preset.").arg(pendingName)
        acceptText: qsTr("Remove")
        dangerous: true
        onAccepted: {
            ControlCommands.unbindTrackEverywhere(pendingPath);
            ControlCommands.removeTrack(pendingPath);
        }
    }

    LDialog {
        id: tagDialog
        property string filePath: ""
        title: qsTr("Tags")
        message: qsTr("Separate tags with commas, e.g. “act 1, ambience”.")
        acceptText: qsTr("Save")
        LTextField {
            id: tagField
            Layout.fillWidth: true
            accessibleName: qsTr("Tags")
            onAccepted: tagDialog.accept()
        }
        onAccepted: {
            const tags = tagField.text.split(",").map(t => t.trim()).filter(t => t.length > 0);
            ControlCommands.setTrackTags(filePath, tags);
        }
        onOpened: tagField.forceActiveFocus()
    }
}
