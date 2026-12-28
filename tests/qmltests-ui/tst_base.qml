import QtQuick
import QtTest
import Luma

// Componentes base: activación con ratón y teclado, valores y accesibilidad.
TestCase {
    id: tc
    name: "BaseComponents"
    width: 400
    height: 400
    visible: true
    when: windowShown

    LButton {
        id: button
        text: "GO"
        property int clicks: 0
        onClicked: clicks++
    }
    LButton {
        id: toggle
        y: 50
        text: "M"
        checkable: true
    }
    LSwitch {
        id: sw
        y: 100
        text: "Loop"
    }
    LSegmented {
        id: seg
        y: 140
        model: ["A", "B", "C"]
        property int last: -1
        onActivated: i => last = i
    }
    LNumberField {
        id: num
        y: 190
        value: 2
        minimum: 0
        maximum: 10
        property real committedValue: -1
        onCommitted: v => committedValue = v
    }
    LNumberField {
        id: bigNum
        y: 215
        value: 4096
        decimals: 0
        maximum: 65535
        property real committedValue: -1
        onCommitted: v => committedValue = v
    }
    LTabBar {
        id: tabs
        y: 240
        width: 300
        model: ["Uno", "Dos"]
        property int last: -1
        onActivated: i => last = i
    }

    function test_button_click_and_keyboard() {
        mouseClick(button);
        compare(button.clicks, 1);
        button.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(button.clicks, 2);
        compare(button.Accessible.name, "GO");
    }

    function test_button_focus_ring_only_with_keyboard() {
        mouseClick(toggle);
        verify(!toggle.visualFocus);
        keyClick(Qt.Key_Backtab);
        verify(button.activeFocus);
        verify(button.visualFocus);
        mouseClick(toggle); // deja el interruptor como estaba
    }

    function test_toggle_and_switch() {
        mouseClick(toggle);
        verify(toggle.checked);
        verify(toggle.on);
        mouseClick(sw);
        verify(sw.checked);
    }

    function test_segmented_emits_index() {
        const second = seg.children[0].children[1];
        mouseClick(second);
        compare(seg.last, 1);
    }

    function test_number_field_accepts_comma_and_clamps() {
        num.forceActiveFocus();
        num.selectAll();
        keyClick(Qt.Key_3);
        keyClick(Qt.Key_Comma);
        keyClick(Qt.Key_5);
        keyClick(Qt.Key_Return);
        compare(num.committedValue, 3.5);
        num.selectAll();
        keyClick(Qt.Key_9);
        keyClick(Qt.Key_9);
        keyClick(Qt.Key_Return);
        compare(num.committedValue, 10);
    }

    // Miles sin separador: salir del campo sin tocarlo no debe cambiar el valor.
    function test_number_field_keeps_thousands() {
        verify(bigNum.text.indexOf(Qt.locale().groupSeparator) < 0 || Qt.locale().groupSeparator === "");
        bigNum.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(bigNum.committedValue, 4096);
    }

    function test_tabs() {
        const second = tabs.children[0].children[1];
        mouseClick(second);
        compare(tabs.last, 1);
    }

    function test_db_scale_roundtrip() {
        compare(DbScale.position(6), 1);
        compare(DbScale.position(-96), 0);
        fuzzyCompare(DbScale.fromPosition(DbScale.toPosition(0.5)), 0.5, 1e-6);
        verify(DbScale.formatDb(-200).indexOf("∞") >= 0);
    }
}
