pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Ventana principal con proyecto abierto: cabecera, columna izquierda
// (biblioteca, cues, flows), tiras, panel contextual y master.
Item {
    id: ws

    property bool panelOpen: true
    property int leftTab: 0
    property string editingFlow: ""
    signal preferencesRequested(int tab)
    signal saveRequested
    signal packageRequested
    signal showModeToggleRequested
    signal closeProjectRequested
    signal toastRequested(string text, bool error)

    function openPanel(channelId, tab) {
        ControlCommands.selectChannel(channelId);
        ws.panelOpen = true;
        channelPanel.showTab(tab);
    }
    function editFlow(id) {
        ws.editingFlow = id;
    }
    function addTrack() {
        ws.leftTab = 0;
        library.openImport();
    }
    function newFlow() {
        flowList.createFlow();
    }

    Component.onCompleted: {
        if (ControlCommands.selectedChannel < 0 && AudioEngine.channelCount > 0)
            ControlCommands.selectChannel(AudioEngine.channelOrder()[0] || 0);
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: ws.editingFlow === ""

        TopBar {
            Layout.fillWidth: true
            onPreferencesRequested: tab => ws.preferencesRequested(tab)
            onProjectsRequested: ws.closeProjectRequested()
            onSaveRequested: ws.saveRequested()
            onPackageRequested: ws.packageRequested()
            onShowModeToggleRequested: ws.showModeToggleRequested()
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // --- Columna izquierda ---
            Rectangle {
                Layout.preferredWidth: 300
                Layout.fillHeight: true
                color: Theme.panel
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.s3
                    spacing: Theme.s3
                    LTabBar {
                        Layout.fillWidth: true
                        style: "pill"
                        model: [qsTr("Library"), qsTr("Cues"), qsTr("Flows")]
                        currentIndex: ws.leftTab
                        onActivated: i => ws.leftTab = i
                    }
                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: ws.leftTab
                        LibraryPanel {
                            id: library
                        }
                        CuePanel {
                            onExported: ok => ws.toastRequested(ok ? qsTr("Cue sheet exported") : qsTr("The cue sheet could not be written."), !ok)
                        }
                        FlowListPanel {
                            id: flowList
                            onEditRequested: id => ws.editFlow(id)
                        }
                    }
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1
                    height: parent.height
                    color: Theme.border
                }
            }

            // --- Tiras ---
            ChannelGrid {
                id: grid
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                Layout.margins: Theme.s4
                onOpenPanel: (id, tab) => ws.openPanel(id, tab)
            }

            // --- Panel contextual ---
            Item {
                Layout.preferredWidth: ws.panelOpen ? (ws.width < 1500 ? 300 : 340) : 36
                Layout.minimumWidth: Layout.preferredWidth
                Layout.fillHeight: true
                Rectangle {
                    width: 1
                    height: parent.height
                    color: Theme.border
                }
                ChannelPanel {
                    id: channelPanel
                    visible: ws.panelOpen
                    anchors.fill: parent
                    anchors.leftMargin: 1
                    onCloseRequested: ws.panelOpen = false
                }
                LButton {
                    visible: !ws.panelOpen
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.topMargin: Theme.s3
                    compact: true
                    variant: "tertiary"
                    iconPath: Icons.back
                    accessibleName: qsTr("Show channel panel")
                    onClicked: ws.panelOpen = true
                }
            }
        }

        MasterBar {
            Layout.fillWidth: true
        }
    }

    Loader {
        anchors.fill: parent
        active: ws.editingFlow !== ""
        sourceComponent: FlowEditor {
            Component.onCompleted: load(ws.editingFlow)
            onClosed: ws.editingFlow = ""
        }
    }
}
