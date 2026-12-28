pragma ComponentBehavior: Bound
import QtQuick

// Marcas de la escala del fader (+6 … −∞) alineadas con FaderItem y MeterItem.
Item {
    id: labels
    property int inset: 14
    property bool horizontal: false

    Repeater {
        model: DbScale.marks()
        delegate: Text {
            required property var modelData
            readonly property real pos: DbScale.position(modelData)
            x: labels.horizontal ? labels.inset + pos * (labels.width - 2 * labels.inset) - width / 2 : labels.width - width
            y: labels.horizontal ? 0 : labels.inset + (1 - pos) * (labels.height - 2 * labels.inset) - height / 2
            text: modelData <= -96 ? "−∞" : (modelData > 0 ? "+" + modelData : String(modelData).replace("-", "−"))
            color: Theme.textSecondary
            font.family: Theme.monoFamily
            font.pixelSize: 11
        }
    }
}
