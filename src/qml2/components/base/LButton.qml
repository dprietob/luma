import QtQuick
import QtQuick.Controls.Basic

// Botón del sistema visual. variant: primary | secondary | tertiary | danger.
// Como interruptor (checkable) usa activeColor de fondo tenue y borde al marcarse
// (mute, solo, PFL, Fade in…).
Button {
    id: control

    property string variant: "secondary"
    property string iconPath: ""
    property int iconSize: 16
    property color activeColor: Theme.accent
    property color activeTextColor: Theme.accentText
    property bool compact: false
    property bool mono: false
    property int fontSize: control.compact ? Theme.fontSmall : Theme.fontBase
    property bool bold: control.variant === "primary" || control.variant === "danger"
    // Texto para lectores de pantalla cuando el botón solo tiene icono.
    property string accessibleName: control.text

    implicitHeight: control.compact ? Theme.smallControlHeight : Theme.controlHeight
    implicitWidth: Math.max(implicitHeight, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: control.text.length > 0 ? (control.compact ? 8 : 14) : 0
    rightPadding: leftPadding
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    Accessible.name: control.accessibleName

    // Los botones que solo tienen icono explican siempre qué hacen al pasar el ratón.
    ToolTip.visible: control.hovered && control.text.length === 0 && control.accessibleName.length > 0
    ToolTip.text: control.accessibleName
    ToolTip.delay: 500
    Accessible.role: control.checkable ? Accessible.CheckBox : Accessible.Button

    readonly property bool on: control.checkable && control.checked
    // Color del contenido forzado (p. ej. el play en verde de la tira).
    property color fgOverride: "transparent"
    readonly property color fg: {
        if (control.fgOverride.a > 0)
            return control.fgOverride;
        if (!control.enabled)
            return Theme.textMuted;
        if (control.on)
            return control.activeTextColor;
        switch (control.variant) {
        case "primary":
            return Theme.textOnAccent;
        case "danger":
            return Theme.dangerText;
        case "tertiary":
            return control.hovered ? Theme.text : Theme.textSecondary;
        default:
            return Theme.text;
        }
    }

    contentItem: Item {
        implicitWidth: (control.iconPath.length > 0 ? control.iconSize : 0) + (control.text.length > 0 ? label.implicitWidth + (control.iconPath.length > 0 ? 6 : 0) : 0)
        implicitHeight: Math.max(control.iconSize, label.implicitHeight)
        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: control.iconPath.length > 0 && control.text.length > 0 ? 6 : 0
            LIcon {
                anchors.verticalCenter: parent.verticalCenter
                visible: control.iconPath.length > 0
                path: control.iconPath
                size: control.iconSize
                color: control.fg
            }
            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                visible: control.text.length > 0
                width: Math.min(implicitWidth, Math.max(0, control.availableWidth - (control.iconPath.length > 0 ? control.iconSize + 6 : 0)))
                text: control.text
                color: control.fg
                font.family: control.mono ? Theme.monoFamily : Theme.fontFamily
                font.pixelSize: control.fontSize
                font.weight: control.bold || control.on ? Font.DemiBold : Font.Medium
                elide: Text.ElideRight
            }
        }
    }

    background: Rectangle {
        radius: control.compact ? Theme.radiusControl : Theme.radiusButton
        color: {
            if (control.on)
                return Theme.tint(control.activeColor, 0.18);
            switch (control.variant) {
            case "primary":
                return control.down ? Qt.darker(Theme.accent, 1.1) : (control.hovered ? Theme.accentHover : Theme.accent);
            case "danger":
                return Theme.tint(Theme.danger, control.hovered ? 0.2 : 0.12);
            case "tertiary":
                return control.hovered ? Theme.raised : "transparent";
            default:
                return control.down ? Theme.border : (control.hovered ? Theme.raisedHover : Theme.raised);
            }
        }
        border.width: control.variant === "danger" ? 1.5 : (control.variant === "secondary" || control.on ? 1 : 0)
        border.color: control.on ? control.activeColor : (control.variant === "danger" ? Theme.danger : Theme.border)
        opacity: control.enabled ? 1 : 0.55

        LFocusRing {
            target: control
            radius_: parent.radius
        }
    }
}
