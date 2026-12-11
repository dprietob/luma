import QtQuick
import QtQuick.Controls.Basic

CButton {
    id: presetButton

    property int index: 0
    readonly property bool active: PresetManager.activePreset === index
    readonly property var info: PresetManager.presets[presetButton.index] || ({})

    signal activationRequested(int index)
    signal contextRequested(int index)

    symbol: qsTr("P%1").arg(presetButton.index + 1)
    fontSmall: true
    highlighted: presetButton.active
    // Se puede cambiar de preset mientras el anterior carga; no durante un flow.
    enabled: !FlowManager.running
    onClicked: presetButton.activationRequested(index)

    ToolTip.visible: hovered && (presetButton.info.name || "").length > 0
    ToolTip.text: presetButton.info.dirty ? qsTr("%1 (unsaved changes)").arg(presetButton.info.name)
                                          : (presetButton.info.name || "")

    // Color del preset (si tiene) como franja inferior.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 3
        // Un color no asignado llega como color inválido (alfa 0).
        visible: presetButton.info.color !== undefined && presetButton.info.color.a > 0
        color: presetButton.info.color !== undefined ? presetButton.info.color : "transparent"
    }

    // Marca de cambios sin guardar.
    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 2
        width: 5
        height: 5
        radius: 2.5
        visible: presetButton.info.dirty === true
        color: Theme.textPrimary
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: presetButton.contextRequested(presetButton.index)
    }
}
