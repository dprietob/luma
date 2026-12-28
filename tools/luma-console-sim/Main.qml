import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window

// Simulador de la mesa de control física de Luma (protocolo serie 2).
ApplicationWindow {
    id: win
    width: 2150
    height: 900
    visible: true
    title: "Luma — simulador de mesa · " + PtyConsole.portPath
    color: "#111317"

    property real now: Date.now()
    Timer {
        interval: 50
        running: true
        repeat: true
        onTriggered: win.now = Date.now()
    }

    // Teclado: espacio = GO, retroceso = BACK, flechas = SET.
    Shortcut {
        sequence: "Space"
        onActivated: {
            PtyConsole.button(78, true);
            PtyConsole.button(78, false);
        }
    }
    Shortcut {
        sequence: "Backspace"
        onActivated: {
            PtyConsole.button(77, true);
            PtyConsole.button(77, false);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        // Cabecera: puerto, conexión y USB.
        RowLayout {
            spacing: 14
            Text {
                text: "LUMA · mesa de control (simulador)"
                color: "#e8eaed"
                font.pixelSize: 18
                font.bold: true
            }
            Rectangle {
                radius: 10
                implicitHeight: 24
                implicitWidth: status.implicitWidth + 20
                color: PtyConsole.connected ? "#14532d" : "#4c1d1d"
                Text {
                    id: status
                    anchors.centerIn: parent
                    text: PtyConsole.error.length > 0 ? PtyConsole.error : PtyConsole.connected ? "Conectada a Luma" : (PtyConsole.usbConnected ? "Esperando a Luma…" : "USB desenchufado")
                    color: "#e8eaed"
                    font.pixelSize: 12
                }
            }
            Text {
                text: "Puerto: " + PtyConsole.portPath
                color: "#a3aab5"
                font.family: "monospace"
                font.pixelSize: 12
            }
            Item {
                Layout.fillWidth: true
            }
            CheckBox {
                text: "USB conectado"
                checked: PtyConsole.usbConnected
                onToggled: PtyConsole.usbConnected = checked
                palette.windowText: "#e8eaed"
            }
            Text {
                text: "Espacio: GO · Retroceso: BACK"
                color: "#6b7482"
                font.pixelSize: 12
            }
        }

        RowLayout {
            spacing: 10
            Layout.fillWidth: true

            Repeater {
                model: 8
                delegate: Strip {
                    required property int index
                    Layout.alignment: Qt.AlignTop
                    number: index + 1
                    now: win.now
                }
            }

            // --- Sección general ---
            Rectangle {
                Layout.alignment: Qt.AlignTop
                implicitHeight: general.implicitHeight + 24
                implicitWidth: general.implicitWidth + 28
                radius: 8
                color: "#1d2128"
                border.color: "#2c323c"
                ColumnLayout {
                    id: general
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 12
                    spacing: 12

                    // OLED general 3,12″ (256 × 64).
                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 256 * 1.5
                        height: 64 * 1.5
                        color: "#000"
                        border.color: "#2a2f38"
                        opacity: 0.45 + 0.55 * (PtyConsole.brightness / 15)
                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            visible: PtyConsole.connected && PtyConsole.usbConnected
                            spacing: 1
                            Text {
                                width: parent.width
                                text: "▶ EN CURSO: " + (PtyConsole.lines[0] || "—")
                                color: "#ffd84a"
                                font.family: "monospace"
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                text: "▷ SIGUIENTE: " + (PtyConsole.lines[1] || "—")
                                color: "#ffd84a"
                                font.family: "monospace"
                                font.pixelSize: 13
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                text: PtyConsole.lines[2] || ""
                                color: "#ffd84a"
                                font.family: "monospace"
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                            Text {
                                width: parent.width
                                text: "SET " + PtyConsole.set + " · " + PtyConsole.preset + " · MST " + PtyConsole.masterDb + "dB" + (PtyConsole.showMode ? "  [FUNCIÓN]" : "")
                                color: PtyConsole.showMode ? "#ff8a1f" : "#ffd84a"
                                font.family: "monospace"
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !(PtyConsole.connected && PtyConsole.usbConnected)
                            text: "Luma desconectada"
                            color: "#ffd84a"
                            font.family: "monospace"
                            font.pixelSize: 26
                            font.bold: true
                        }
                    }

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 6
                        HwButton {
                            hwId: 72
                            label: "SET−"
                            implicitWidth: 60
                        }
                        HwButton {
                            hwId: 73
                            label: "SET+"
                            implicitWidth: 60
                        }
                        HwButton {
                            hwId: 74
                            label: "FUNCIÓN"
                            implicitWidth: 80
                            lit: PtyConsole.showMode
                            litColor: "#ff8a1f"
                        }
                        HwButton {
                            hwId: 75
                            label: "PST−"
                            implicitWidth: 60
                        }
                        HwButton {
                            hwId: 76
                            label: "PST+"
                            implicitWidth: 60
                        }
                    }

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 26
                        ColumnLayout {
                            spacing: 4
                            Fader {
                                hwId: 8
                                value: 3200
                                implicitHeight: 230
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: "MASTER"
                                color: "#a3aab5"
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }
                        ColumnLayout {
                            spacing: 14
                            // PÁNICO con tapa abatible: primero se abre la tapa.
                            Item {
                                implicitWidth: 120
                                implicitHeight: 64
                                HwButton {
                                    anchors.fill: parent
                                    hwId: 79
                                    label: "PÁNICO"
                                    baseColor: "#7f1d1d"
                                    big: true
                                    enabled: !cover.closed
                                }
                                Rectangle {
                                    id: cover
                                    property bool closed: true
                                    anchors.fill: parent
                                    visible: closed
                                    radius: 5
                                    color: "#c0392b"
                                    opacity: 0.85
                                    Text {
                                        anchors.centerIn: parent
                                        text: "tapa · clic para abrir"
                                        color: "#fff"
                                        font.pixelSize: 11
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: cover.closed = false
                                    }
                                }
                                Text {
                                    anchors.top: parent.bottom
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    visible: !cover.closed
                                    text: "cerrar tapa"
                                    color: "#a3aab5"
                                    font.pixelSize: 10
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: cover.closed = true
                                    }
                                }
                            }
                            HwButton {
                                hwId: 77
                                label: "BACK"
                                implicitWidth: 120
                                implicitHeight: 40
                            }
                            HwButton {
                                hwId: 78
                                label: "GO"
                                big: true
                                implicitHeight: 80
                                baseColor: "#14532d"
                            }
                            HwButton {
                                hwId: 80
                                label: "pedal"
                                implicitWidth: 120
                            }
                        }
                    }
                }
            }
        }

        // Registro de lo que pasa por el puerto.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#0b0d10"
            radius: 6
            ListView {
                anchors.fill: parent
                anchors.margins: 8
                clip: true
                model: PtyConsole.log
                delegate: Text {
                    required property string modelData
                    text: modelData
                    color: "#8a929e"
                    font.family: "monospace"
                    font.pixelSize: 11
                }
            }
        }
    }
}
