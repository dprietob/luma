pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Selector de curva de fundido: una miniatura de cada curva de FadeModes.
GridLayout {
    id: picker
    opacity: enabled ? 1 : 0.5
    property int mode: 0
    // Compacto: las seis curvas en una fila, más bajas (editor de cues).
    property bool compact: false
    signal selected(int mode)
    columns: compact ? 6 : 3
    columnSpacing: 6
    rowSpacing: 6

    Repeater {
        model: FadeModes.count()
        delegate: Button {
            id: option
            required property int index
            readonly property bool active: index === picker.mode
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            implicitHeight: picker.compact ? 48 : 58
            focusPolicy: Qt.StrongFocus
            hoverEnabled: true
            Accessible.role: Accessible.RadioButton
            Accessible.name: FadeModes.labelAt(index)
            Accessible.checked: active
            onClicked: picker.selected(index)
            ToolTip.visible: picker.compact && option.hovered
            ToolTip.delay: 400
            ToolTip.text: FadeModes.labelAt(option.index)
            contentItem: Column {
                spacing: 4
                FadeCurve {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: picker.compact ? 40 : 52
                    height: picker.compact ? 18 : 26
                    modeIndex: option.index
                    curveColor: option.active ? Theme.accent : Theme.textSecondary
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: FadeModes.labelAt(option.index)
                    color: option.active ? Theme.text : Theme.textSecondary
                    font.pixelSize: picker.compact ? 10 : 11
                    elide: Text.ElideRight
                }
            }
            background: Rectangle {
                radius: Theme.radiusControl
                color: option.active ? Theme.tint(Theme.accent, 0.12) : (option.hovered ? Theme.raisedHover : Theme.raised)
                border.color: option.active ? Theme.accent : Theme.border
                LFocusRing {
                    target: option
                    radius_: Theme.radiusControl
                }
            }
        }
    }
}
