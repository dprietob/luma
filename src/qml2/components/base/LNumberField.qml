import QtQuick

// Campo numérico con unidad (segundos, dB…). Acepta coma o punto decimal y
// emite committed(valor) al pulsar Intro o salir del campo.
LTextField {
    id: field
    property real value: 0
    property int decimals: 1
    property real minimum: -1e9
    property real maximum: 1e9
    property string unit: ""
    signal committed(real value)

    mono: true
    implicitWidth: 92
    horizontalAlignment: TextInput.AlignRight
    rightPadding: unit.length > 0 ? 10 + unitLabel.implicitWidth + 4 : 10
    text: field.format(field.value)
    inputMethodHints: Qt.ImhFormattedNumbersOnly
    validator: RegularExpressionValidator {
        regularExpression: /^[-−]?\d*([.,]\d*)?$/
    }

    // Sin separador de miles: «4.096» o «4,096» se volvería a leer como decimal.
    function format(v) {
        const loc = Qt.locale();
        return Number(v).toLocaleString(loc, "f", field.decimals).split(loc.groupSeparator).join("");
    }

    function commit() {
        const raw = field.text.replace("−", "-").replace(",", ".");
        const parsed = parseFloat(raw);
        const v = isNaN(parsed) ? field.value : Math.max(field.minimum, Math.min(field.maximum, parsed));
        field.committed(v);
        // Vuelve a seguir a `value` (una asignación directa rompería el enlace y el
        // campo dejaría de reflejar cambios de fuera, p. ej. al cambiar de nodo).
        field.text = Qt.binding(() => field.format(field.value));
    }
    onEditingFinished: commit()

    Text {
        id: unitLabel
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        visible: field.unit.length > 0
        text: field.unit
        color: Theme.textSecondary
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSmall
    }
}
