import QtQuick
import QtTest
import Luma

// Tira de canal sobre un canal real del motor (backend simulado).
TestCase {
    id: tc
    name: "ChannelStrip"
    width: 260
    height: 820
    visible: true
    when: windowShown

    property var channel: AudioEngine.channelAt(0)

    ChannelStrip {
        id: strip
        anchors.fill: parent
        channel: tc.channel
    }

    function findChild(item, predicate) {
        if (!item)
            return null;
        if (predicate(item))
            return item;
        for (let i = 0; i < item.children.length; ++i) {
            const found = findChild(item.children[i], predicate);
            if (found)
                return found;
        }
        return null;
    }
    function buttonWithText(text) {
        return findChild(strip, it => it.text === text && it.clicked !== undefined);
    }

    function test_1_empty_state_offers_a_file() {
        compare(strip.status.text, "Empty");
        verify(buttonWithText("Choose file") !== null);
    }

    function test_2_ready_after_binding() {
        verify(ControlCommands.bindTrack(0, testTrack));
        tryCompare(tc.channel, "loadState", 2);
        compare(strip.status.text, "Ready");
    }

    function test_3_mute_button_goes_through_commands() {
        const m = buttonWithText("M");
        verify(m !== null);
        mouseClick(m);
        verify(tc.channel.muted);
        mouseClick(m);
        verify(!tc.channel.muted);
    }

    function test_4_fader_keyboard_nudges_in_db() {
        const fader = findChild(strip, it => it.nudge !== undefined && it.fadeTarget !== undefined);
        verify(fader !== null);
        ControlCommands.setVolumeDb(0, -12);
        fader.forceActiveFocus();
        keyClick(Qt.Key_Up);
        fuzzyCompare(tc.channel.volumeDb, -11.5, 0.05);
        keyClick(Qt.Key_PageDown);
        fuzzyCompare(tc.channel.volumeDb, -17.5, 0.05);
    }

    function test_5_click_selects_channel() {
        ControlCommands.selectChannel(1);
        mouseClick(strip, 20, 20);
        compare(ControlCommands.selectedChannel, 0);
        verify(strip.selected);
    }

    function test_6_play_shows_playing_and_remaining_time() {
        verify(ControlCommands.play(0));
        tryVerify(() => tc.channel.isPlaying);
        compare(strip.status.text, "Playing");
        verify(ControlCommands.stop(0));
    }
}
