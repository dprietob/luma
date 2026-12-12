pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs

// Lista de cues: estado de cada uno (hecho, en curso, siguiente), notas,
// arrastrar para reordenar, doble clic para editar, clic derecho para ensayar
// desde un cue, exportar la hoja de cues y el GO grande (también con Espacio).
Item {
    id: panel
    // Reordenación con el asa: cue que se arrastra y posición de destino.
    property int dragFrom: -1
    property int dragTo: -1
    CueNames {
        id: names
    }
    // Fila del cue en espera (la lista sigue al standby): nombre y notas al día.
    readonly property var standbyRow: list.currentItem

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.s2

        RowLayout {
            Layout.fillWidth: true
            LSectionTitle {
                Layout.fillWidth: true
                text: qsTr("%n cue(s)", "", CueList.count)
            }
            LButton {
                compact: true
                variant: "tertiary"
                iconPath: Icons.list
                iconSize: 14
                implicitWidth: 28
                enabled: CueList.count > 0
                accessibleName: qsTr("Cue list options")
                onClicked: listMenu.popup()
                LMenu {
                    id: listMenu
                    LMenuItem {
                        text: qsTr("Rehearse from the cue in standby")
                        enabled: CueList.standby < CueList.count
                        onTriggered: ControlCommands.rehearseFrom(CueList.standby)
                    }
                    MenuSeparator {}
                    LMenuItem {
                        text: qsTr("Export cue sheet (PDF)…")
                        onTriggered: {
                            sheetDialog.pdf = true;
                            sheetDialog.open();
                        }
                    }
                    LMenuItem {
                        text: qsTr("Export cue sheet (CSV)…")
                        onTriggered: {
                            sheetDialog.pdf = false;
                            sheetDialog.open();
                        }
                    }
                }
            }
            LButton {
                compact: true
                iconPath: Icons.plus
                text: qsTr("Cue")
                enabled: !ControlCommands.showMode
                accessibleName: qsTr("Add cue")
                onClicked: {
                    const id = ControlCommands.addCue({
                        "channel": Math.max(0, ControlCommands.selectedChannel),
                        "name": qsTr("Cue %1").arg(CueList.count + 1)
                    });
                    editor.openFor(CueList.count - 1);
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            model: CueList
            currentIndex: CueList.standby
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            onCurrentIndexChanged: positionViewAtIndex(Math.max(0, currentIndex), ListView.Contain)
            moveDisplaced: Transition {
                NumberAnimation {
                    properties: "y"
                    duration: 120
                }
            }

            Column {
                anchors.centerIn: parent
                width: parent.width - 32
                spacing: Theme.s2
                visible: CueList.count === 0
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No cues yet.")
                    color: Theme.text
                    font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("A cue is one step of the show: play, fade, change preset or run a flow. GO fires the next one.")
                    color: Theme.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }

            delegate: Rectangle {
                id: row
                required property int index
                required property string cueId
                required property string name
                required property int action
                required property int channel
                required property int preset
                required property string flowId
                required property double targetDb
                required property double seconds
                required property double preWait
                required property int continueMode
                required property bool running
                required property var channels
                required property string notes
                required property bool fadeAll
                required property bool useLevel
                required property int curve
                readonly property bool next: index === CueList.standby
                readonly property bool done: index < CueList.standby && !running

                width: ListView.view.width
                height: row.notes.length > 0 ? 70 : 54
                radius: Theme.radiusButton
                color: next ? Theme.tint(Theme.accent, 0.1) : (hover.hovered ? Theme.raised : "transparent")
                border.color: next ? Theme.accent : (running ? Theme.playing : "transparent")
                opacity: panel.dragFrom === row.index ? 0.45 : (done ? 0.6 : 1)
                Accessible.role: Accessible.ListItem
                Accessible.name: (index + 1) + " " + name

                HoverHandler {
                    id: hover
                }
                // Línea de destino al arrastrar: encima o debajo de esta fila.
                Rectangle {
                    visible: panel.dragFrom >= 0 && panel.dragTo === row.index && panel.dragTo !== panel.dragFrom
                    width: parent.width
                    height: 3
                    radius: 1.5
                    color: Theme.accent
                    y: panel.dragTo > panel.dragFrom ? parent.height - height : 0
                    z: 5
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: {
                        rowMenu.target = row.index;
                        rowMenu.popup();
                    }
                }
                TapHandler {
                    onTapped: ControlCommands.setCueStandby(row.index)
                    onDoubleTapped: if (!ControlCommands.showMode)
                        editor.openFor(row.index)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 4
                    anchors.rightMargin: Theme.s2
                    spacing: Theme.s2

                    // Asa: arrastrar arriba o abajo reordena.
                    Item {
                        Layout.fillHeight: true
                        implicitWidth: 18
                        enabled: !ControlCommands.showMode
                        opacity: enabled ? 1 : 0.35
                        LIcon {
                            anchors.centerIn: parent
                            path: Icons.drag
                            size: 14
                            color: Theme.textMuted
                        }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.SizeVerCursor
                            preventStealing: true
                            // Dentro de la lista: el punto bajo el ratón decide el destino.
                            function targetAt(mouse) {
                                const p = mapToItem(list.contentItem, mouse.x, mouse.y);
                                const i = list.indexAt(10, Math.max(0, Math.min(list.contentHeight - 1, p.y)));
                                return i < 0 ? panel.dragTo : i;
                            }
                            onPressed: mouse => {
                                panel.dragFrom = row.index;
                                panel.dragTo = row.index;
                            }
                            onPositionChanged: mouse => {
                                if (panel.dragFrom >= 0)
                                    panel.dragTo = targetAt(mouse);
                            }
                            onReleased: {
                                if (panel.dragFrom >= 0 && panel.dragTo >= 0 && panel.dragTo !== panel.dragFrom)
                                    ControlCommands.moveCue(panel.dragFrom, panel.dragTo);
                                panel.dragFrom = -1;
                                panel.dragTo = -1;
                            }
                            onCanceled: {
                                panel.dragFrom = -1;
                                panel.dragTo = -1;
                            }
                        }
                    }
                    Text {
                        text: row.index + 1
                        color: Theme.textSecondary
                        font.family: Theme.monoFamily
                        font.pixelSize: 12
                        Layout.preferredWidth: 20
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: row.name
                            color: Theme.text
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            // Las propiedades del cue, delante, para que el texto se actualice.
                            text: (row.action, row.channels, row.seconds, row.targetDb, row.preset, row.flowId, row.fadeAll, row.useLevel, row.curve, AudioEngine.channelCount, CueList.describe(row.index)) + (row.preWait > 0 ? " · " + qsTr("wait %1 s").arg(Fmt.number(row.preWait, 1)) : "") + (row.continueMode > 0 ? " · " + names.continues[row.continueMode] : "")
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: row.notes.length > 0
                            text: row.notes.replace(/\n/g, " · ")
                            color: Theme.accentText
                            font.pixelSize: Theme.fontSmall
                            font.italic: true
                            elide: Text.ElideRight
                        }
                    }
                    LStatusChip {
                        visible: row.running || row.next || row.done
                        text: row.running ? qsTr("Running") : (row.next ? qsTr("Next") : qsTr("Done"))
                        tone: row.running ? Theme.playing : (row.next ? Theme.accent : Theme.textMuted)
                        textColor: row.running ? Theme.playingText : (row.next ? Theme.accentText : Theme.textSecondary)
                    }
                }
            }
        }

        // GO y BACK
        Text {
            Layout.fillWidth: true
            text: CueList.count === 0 ? "" : (CueList.standby < CueList.count ? qsTr("Next · %1").arg(CueList.standby + 1) + "  " + (panel.standbyRow ? panel.standbyRow.name : "") : qsTr("End of the list"))
            color: Theme.textSecondary
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        // Notas del cue en espera: lo que hay que mirar antes de pulsar GO.
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: CueList.standby < CueList.count && panel.standbyRow ? panel.standbyRow.notes : ""
            color: Theme.accentText
            font.pixelSize: Theme.fontBase
            font.italic: true
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.s2
            LButton {
                implicitHeight: 76
                implicitWidth: 64
                iconPath: Icons.back
                accessibleName: qsTr("Back one cue")
                enabled: CueList.standby > 0
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Back (%1)").arg(AppSettings.shortcut("back"))
                onClicked: ControlCommands.back()
            }
            LButton {
                Layout.fillWidth: true
                implicitHeight: 76
                variant: "primary"
                text: "GO"
                fontSize: Theme.fontHuge
                bold: true
                enabled: CueList.standby < CueList.count
                accessibleName: qsTr("Fire the next cue")
                onClicked: ControlCommands.go()
            }
        }
        Text {
            Layout.fillWidth: true
            text: ControlCommands.showMode ? qsTr("%1 fires the next cue · show mode").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("go"))) : qsTr("%1 fires the next cue · double-click to edit").arg((AppSettings.shortcutsRevision, AppSettings.shortcut("go")))
            color: Theme.textMuted
            font.pixelSize: Theme.fontSmall
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
        }
    }

    CueEditDialog {
        id: editor
        names: names
    }

    LMenu {
        id: rowMenu
        property int target: -1
        LMenuItem {
            text: qsTr("Rehearse from this cue")
            onTriggered: ControlCommands.rehearseFrom(rowMenu.target)
        }
        LMenuItem {
            text: qsTr("Edit…")
            enabled: !ControlCommands.showMode
            onTriggered: editor.openFor(rowMenu.target)
        }
    }

    FileDialog {
        id: sheetDialog
        property bool pdf: true
        title: pdf ? qsTr("Export cue sheet as PDF") : qsTr("Export cue sheet as CSV")
        fileMode: FileDialog.SaveFile
        defaultSuffix: pdf ? "pdf" : "csv"
        // Junto al proyecto, con su nombre.
        currentFolder: "file://" + ProjectManager.projectPath.substring(0, ProjectManager.projectPath.lastIndexOf("/"))
        currentFile: currentFolder + "/" + (ProjectManager.projectName || "Luma") + " - " + qsTr("cue sheet") + (pdf ? ".pdf" : ".csv")
        nameFilters: pdf ? [qsTr("PDF (*.pdf)")] : [qsTr("CSV (*.csv)")]
        onAccepted: {
            const ok = pdf ? CueList.exportPdf(selectedFile, ProjectManager.projectName || "Luma") : CueList.exportCsv(selectedFile);
            panel.exported(ok);
        }
    }
    signal exported(bool ok)
}
