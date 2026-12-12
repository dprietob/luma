pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Panel lateral contextual del canal seleccionado: Canal, Efectos, EQ, Región.
Rectangle {
    id: panel
    readonly property var channel: ControlCommands.selectedChannel >= 0 ? AudioEngine.channelAt(ControlCommands.selectedChannel) : null
    property int tab: 0
    readonly property var tabKeys: ["channel", "effects", "eq", "region"]
    signal closeRequested

    function showTab(key) {
        const i = tabKeys.indexOf(key);
        if (i >= 0)
            panel.tab = i;
    }

    color: Theme.panel
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Channel settings")

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Cabecera: canal y cierre.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.s4
            Layout.bottomMargin: Theme.s2
            spacing: Theme.s2
            Rectangle {
                implicitWidth: 10
                implicitHeight: 10
                radius: 5
                color: panel.channel && panel.channel.color.a > 0 ? panel.channel.color : Theme.borderActive
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    Layout.fillWidth: true
                    text: panel.channel ? panel.channel.name : qsTr("No channel selected")
                    color: Theme.text
                    font.pixelSize: Theme.fontMid
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    visible: panel.channel !== null
                    text: panel.channel ? qsTr("Channel %1").arg(panel.channel.id + 1) : ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontSmall
                }
            }
            LButton {
                compact: true
                variant: "tertiary"
                iconPath: Icons.close
                accessibleName: qsTr("Close panel")
                onClicked: panel.closeRequested()
            }
        }

        LTabBar {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.s3
            Layout.rightMargin: Theme.s3
            model: [qsTr("Channel"), qsTr("Effects"), qsTr("EQ"), qsTr("Region")]
            currentIndex: panel.tab
            enabled: panel.channel !== null
            onActivated: index => panel.tab = index
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }

        // Modo función: los ajustes se ven pero no se editan.
        RowLayout {
            visible: ControlCommands.showMode && panel.channel !== null
            Layout.fillWidth: true
            Layout.leftMargin: Theme.s4
            Layout.rightMargin: Theme.s4
            Layout.topMargin: Theme.s2
            spacing: Theme.s2
            LIcon {
                path: Icons.lock
                size: 13
                color: Theme.accentText
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("Show mode: settings are locked")
                color: Theme.accentText
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }

        Text {
            visible: panel.channel === null
            Layout.fillWidth: true
            Layout.margins: Theme.s6
            text: qsTr("Select a channel to see its settings.")
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
        }

        ScrollView {
            id: scroll
            visible: panel.channel !== null
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            Loader {
                width: scroll.availableWidth
                active: panel.channel !== null
                sourceComponent: [channelTab, effectsTab, eqTab, regionTab][panel.tab]
            }
        }
    }

    Component {
        id: channelTab
        Item {
            implicitHeight: c.implicitHeight + 2 * Theme.s4
            ChannelSettings {
                id: c
                x: Theme.s4
                y: Theme.s4
                width: parent.width - 2 * Theme.s4
                channel: panel.channel
            }
        }
    }
    Component {
        id: effectsTab
        Item {
            implicitHeight: e.implicitHeight + 2 * Theme.s4
            EffectsEditor {
                id: e
                enabled: !ControlCommands.showMode
                x: Theme.s4
                y: Theme.s4
                width: parent.width - 2 * Theme.s4
                effects: panel.channel.effects
                channelId: panel.channel.id
                onOpenEq: panel.tab = 2
            }
        }
    }
    Component {
        id: eqTab
        Item {
            implicitHeight: q.implicitHeight + 2 * Theme.s4
            EqEditor {
                id: q
                enabled: !ControlCommands.showMode
                x: Theme.s4
                y: Theme.s4
                width: parent.width - 2 * Theme.s4
                effects: panel.channel.effects
                channelId: panel.channel.id
            }
        }
    }
    Component {
        id: regionTab
        Item {
            implicitHeight: r.implicitHeight + 2 * Theme.s4
            RegionEditor {
                id: r
                enabled: !ControlCommands.showMode
                x: Theme.s4
                y: Theme.s4
                width: parent.width - 2 * Theme.s4
                timeline: panel.channel.timeline
                channelId: panel.channel.id
                position: panel.channel.isPlaying || panel.channel.isPaused ? panel.channel.progress : -1
            }
        }
    }
}
