pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Pantalla de bienvenida: crear (con plantillas), abrir y proyectos recientes.
Rectangle {
    id: welcome
    color: Theme.bg
    signal newProjectRequested(int channels)
    signal openRequested
    signal importRequested
    signal preferencesRequested

    readonly property var templates: [
        {
            "name": qsTr("Theatre"),
            "detail": qsTr("12 channels"),
            "channels": 12
        },
        {
            "name": qsTr("Radio / podcast"),
            "detail": qsTr("8 channels"),
            "channels": 8
        },
        {
            "name": qsTr("Large show"),
            "detail": qsTr("24 channels"),
            "channels": 24
        }
    ]

    RowLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 96, 1040)
        height: Math.min(parent.height - 96, 620)
        spacing: 48

        // Crear y abrir
        ColumnLayout {
            Layout.preferredWidth: 380
            Layout.maximumWidth: 380
            Layout.fillHeight: true
            spacing: Theme.s4
            Row {
                spacing: 12
                Image {
                    source: "qrc:/icons/luma_128.png"
                    width: 48
                    height: 48
                    sourceSize: Qt.size(96, 96)
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        text: "Luma"
                        color: Theme.text
                        font.pixelSize: Theme.fontHuge
                        font.weight: Font.ExtraBold
                    }
                    Text {
                        text: qsTr("Multitrack mixer for live shows · %1").arg(Qt.application.version)
                        color: Theme.textSecondary
                    }
                }
            }
            Item {
                Layout.preferredHeight: Theme.s4
            }
            LButton {
                Layout.fillWidth: true
                implicitHeight: 44
                variant: "primary"
                iconPath: Icons.plus
                text: qsTr("New project")
                onClicked: welcome.newProjectRequested(12)
            }
            LButton {
                Layout.fillWidth: true
                implicitHeight: 44
                iconPath: Icons.folder
                text: qsTr("Open project…")
                onClicked: welcome.openRequested()
            }
            LButton {
                Layout.fillWidth: true
                implicitHeight: 44
                iconPath: Icons.packageBox
                enabled: !ProjectManager.packaging
                text: qsTr("Open a project package…")
                onClicked: welcome.importRequested()
            }
            LSectionTitle {
                Layout.topMargin: Theme.s4
                text: qsTr("Start from a template")
            }
            Repeater {
                model: welcome.templates
                delegate: LButton {
                    id: tpl
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 48
                    leftPadding: 14
                    rightPadding: 14
                    accessibleName: modelData.name
                    onClicked: welcome.newProjectRequested(modelData.channels)
                    contentItem: RowLayout {
                        Text {
                            Layout.fillWidth: true
                            text: tpl.modelData.name
                            color: Theme.text
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: tpl.modelData.detail
                            color: Theme.textSecondary
                            font.pixelSize: 12
                        }
                    }
                }
            }
            Item {
                Layout.fillHeight: true
            }
            RowLayout {
                LButton {
                    variant: "tertiary"
                    iconPath: Icons.gear
                    text: qsTr("Preferences")
                    onClicked: welcome.preferencesRequested()
                }
                LButton {
                    variant: "tertiary"
                    iconPath: Icons.info
                    text: qsTr("About")
                    onClicked: aboutDialog.open()
                }
            }
        }

        // Recientes
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radiusCard + 2
            color: Theme.panel
            border.color: Theme.border
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.s4
                spacing: Theme.s3
                LSectionTitle {
                    text: qsTr("Recent projects")
                }
                ListView {
                    id: recents
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 4
                    model: ProjectManager.recentProjects
                    keyNavigationEnabled: true
                    ScrollBar.vertical: ScrollBar {}
                    Text {
                        anchors.centerIn: parent
                        visible: recents.count === 0
                        text: qsTr("No recent projects yet.")
                        color: Theme.textSecondary
                    }
                    delegate: Button {
                        id: recent
                        required property var modelData
                        width: ListView.view.width
                        height: 56
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        Accessible.name: modelData.name
                        onClicked: ProjectManager.openProject(modelData.path)
                        contentItem: RowLayout {
                            spacing: Theme.s3
                            LIcon {
                                path: Icons.folder
                                size: 18
                                color: Theme.textSecondary
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    Layout.fillWidth: true
                                    text: recent.modelData.name
                                    color: Theme.text
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: recent.modelData.path
                                    color: Theme.textSecondary
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideMiddle
                                }
                            }
                            LButton {
                                compact: true
                                variant: "tertiary"
                                iconPath: Icons.close
                                accessibleName: qsTr("Remove from recent")
                                onClicked: {
                                    removeDialog.pendingPath = recent.modelData.path;
                                    removeDialog.pendingName = recent.modelData.name;
                                    removeDialog.open();
                                }
                            }
                        }
                        background: Rectangle {
                            radius: Theme.radiusButton
                            color: recent.hovered ? Theme.raised : "transparent"
                            LFocusRing {
                                target: recent
                            }
                        }
                    }
                }
            }
        }
    }

    LDialog {
        id: removeDialog
        property string pendingPath: ""
        property string pendingName: ""
        title: qsTr("Remove from recent")
        message: qsTr("Remove “%1” from the recent projects list? The project files will not be deleted.").arg(pendingName)
        acceptText: qsTr("Remove")
        onAccepted: ProjectManager.removeRecent(pendingPath)
    }

    LDialog {
        id: aboutDialog
        title: "Luma " + Qt.application.version
        message: qsTr("Real-time multitrack audio mixer for Linux.") + "\n" + qsTr("License: %1").arg("GPL-3.0-or-later") + "\n" + qsTr("Fonts: Inter and JetBrains Mono (SIL Open Font License).")
        showReject: false
        acceptText: qsTr("Close")
    }
}
