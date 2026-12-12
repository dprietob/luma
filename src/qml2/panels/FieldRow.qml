import QtQuick
import QtQuick.Layouts

// Fila etiqueta + control para los paneles.
RowLayout {
    id: row
    property string label: ""
    property string hint: ""
    default property alias control: holder.data
    spacing: Theme.s3

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text {
            Layout.fillWidth: true
            text: row.label
            color: row.enabled ? Theme.text : Theme.textMuted
            font.pixelSize: Theme.fontBase
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            visible: row.hint.length > 0
            text: row.hint
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WordWrap
        }
    }
    Item {
        id: holder
        implicitWidth: childrenRect.width
        implicitHeight: childrenRect.height
    }
}
