import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Fila de la biblioteca: asa de arrastre, nombre, uso, LUFS, duración, formato,
// preescucha (PFL) y menú.
Rectangle {
    id: row

    property string fileName: ""
    property int durationMs: 0
    property string format: ""
    property string filePath: ""
    property bool missing: false
    property double loudnessLufs: NaN
    property bool normalize: false
    property var tags: []

    readonly property bool previewing: AudioEngine.previewPath === row.filePath
    readonly property string usage: (PresetManager.bindingsRevision, PresetManager.bindingsFor(row.filePath))

    signal bindRequested(string path, real x, real y)
    signal removeRequested(string path, string name)
    signal tagsRequested(string path, var tags)

    implicitHeight: 48
    radius: Theme.radiusButton
    color: hover.hovered || drag.active ? Theme.raised : "transparent"
    Accessible.role: Accessible.ListItem
    Accessible.name: row.fileName

    HoverHandler {
        id: hover
    }

    // Representante que se arrastra hasta una tira (DropArea con clave trackFile).
    Rectangle {
        id: proxy
        property string filePath: row.filePath
        visible: drag.active
        parent: drag.active ? row.Window.contentItem : row
        z: 1000
        width: proxyText.implicitWidth + 24
        height: 30
        radius: Theme.radiusButton
        color: Theme.raised
        border.color: Theme.accent
        Drag.active: drag.active
        Drag.keys: ["trackFile"]
        Drag.hotSpot.x: 12
        Drag.hotSpot.y: 15
        Text {
            id: proxyText
            anchors.centerIn: parent
            text: row.fileName
            color: Theme.text
            font.pixelSize: 12
        }
    }
    DragHandler {
        id: drag
        enabled: !ControlCommands.showMode
        target: proxy
        onActiveChanged: {
            if (active) {
                const p = row.mapToItem(row.Window.contentItem, centroid.position.x, centroid.position.y);
                proxy.x = p.x - 12;
                proxy.y = p.y - 15;
            } else {
                proxy.Drag.drop();
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 4
        spacing: Theme.s2

        LIcon {
            path: Icons.drag
            size: 14
            color: Theme.textMuted
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: row.fileName
                color: row.missing ? Theme.dangerText : Theme.text
                font.pixelSize: Theme.fontBase
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                text: {
                    const parts = [];
                    if (row.missing)
                        parts.push(qsTr("missing"));
                    parts.push(row.format);
                    if (!isNaN(row.loudnessLufs) && row.loudnessLufs > -69.9)
                        parts.push(qsTr("%1 LUFS").arg(Fmt.number(row.loudnessLufs, 1)) + (row.normalize ? " ✓" : ""));
                    if (row.usage.length > 0)
                        parts.push(row.usage);
                    for (const t of (row.tags || []))
                        parts.push("#" + t);
                    return parts.join(" · ");
                }
                color: Theme.textSecondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }
        Text {
            text: Fmt.timeMs(row.durationMs)
            color: Theme.textSecondary
            font.family: Theme.monoFamily
            font.pixelSize: 12
        }
        LButton {
            compact: true
            variant: row.previewing ? "secondary" : "tertiary"
            iconPath: Icons.headphones
            iconSize: 14
            implicitWidth: 28
            checkable: true
            checked: row.previewing
            activeColor: Theme.fading
            activeTextColor: Theme.fadingText
            enabled: !row.missing
            accessibleName: row.previewing ? qsTr("Stop preview") : qsTr("Preview on the PFL output")
            ToolTip.visible: hovered
            ToolTip.text: accessibleName
            onClicked: {
                checked = Qt.binding(() => row.previewing);
                if (row.previewing)
                    ControlCommands.stopPreview();
                else
                    ControlCommands.previewTrack(row.filePath);
            }
        }
        LButton {
            compact: true
            variant: "tertiary"
            iconPath: Icons.list
            iconSize: 14
            implicitWidth: 28
            accessibleName: qsTr("Track options")
            onClicked: menu.popup()
        }
    }

    LMenu {
        id: menu
        LMenuItem {
            text: qsTr("Bind to channel…")
            enabled: !ControlCommands.showMode
            onTriggered: Qt.callLater(() => row.bindRequested(row.filePath, 0, 0))
        }
        LMenuItem {
            text: qsTr("Tags…")
            enabled: !ControlCommands.showMode
            onTriggered: row.tagsRequested(row.filePath, row.tags || [])
        }
        LMenuItem {
            text: row.normalize ? qsTr("Stop normalizing loudness") : qsTr("Normalize loudness")
            enabled: !ControlCommands.showMode
            onTriggered: ControlCommands.setNormalize(row.filePath, !row.normalize)
        }
        MenuSeparator {}
        LMenuItem {
            text: qsTr("Remove")
            danger: true
            enabled: !ControlCommands.showMode
            onTriggered: row.removeRequested(row.filePath, row.fileName)
        }
    }
}
