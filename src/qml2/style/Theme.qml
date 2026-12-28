pragma Singleton
import QtQuick
import Luma

// Tokens del sistema visual de Luma 2.0 (lienzo de rediseño, «Sistema visual»):
// tres niveles de superficie, un único acento naranja y colores de estado que
// siempre van acompañados de texto. El tema claro usa los mismos nombres.
QtObject {
    id: theme

    readonly property bool light: AppSettings.lightTheme

    // --- Superficies y texto ---
    readonly property color bg: light ? "#F4F5F7" : "#0B0D10"
    readonly property color panel: light ? "#FFFFFF" : "#12151A"
    readonly property color raised: light ? "#ECEEF2" : "#1A1E25"
    readonly property color raisedHover: light ? "#E2E5EA" : "#222731"
    readonly property color border: light ? "#D3D8DF" : "#262B33"
    readonly property color borderActive: light ? "#AEB6C2" : "#3A414D"
    readonly property color text: light ? "#14171C" : "#E8EAED"
    readonly property color textSecondary: light ? "#4F5866" : "#A3AAB5"
    readonly property color textMuted: light ? "#6B7482" : "#8A929E"
    readonly property color placeholder: light ? "#7B8492" : "#6E7681"

    // --- Acento ---
    readonly property color accent: "#FF6B2C"
    readonly property color accentHover: "#FF8A55"
    readonly property color accentText: light ? "#B5420F" : "#FFA27A" // acento como texto
    readonly property color textOnAccent: "#16100C"

    // --- Estados (siempre con texto) ---
    readonly property color playing: light ? "#0E9F6E" : "#34D399"
    readonly property color playingText: light ? "#057A55" : "#6EE7B7"
    readonly property color paused: light ? "#C27803" : "#FBBF24"
    readonly property color pausedText: light ? "#8E5503" : "#FCD34D"
    readonly property color fading: light ? "#2563EB" : "#60A5FA"
    readonly property color fadingText: light ? "#1D4ED8" : "#93C5FD"
    readonly property color danger: light ? "#DC2626" : "#F87171"
    readonly property color dangerText: light ? "#B91C1C" : "#FCA5A5"
    readonly property color textOnPlaying: "#06281C"

    function tint(c, alpha) {
        return Qt.rgba(c.r, c.g, c.b, alpha);
    }

    // --- Tipografía: escala 11 / 13 / 15 / 20 / 32 ---
    readonly property string fontFamily: "Inter"
    readonly property string monoFamily: "JetBrains Mono"
    readonly property int fontSmall: 11
    readonly property int fontBase: 13
    readonly property int fontMid: 15
    readonly property int fontLarge: 20
    readonly property int fontHuge: 32

    // --- Radios y espaciado (múltiplos de 4) ---
    readonly property int radiusControl: 6
    readonly property int radiusButton: 8
    readonly property int radiusCard: 10
    readonly property int s1: 4
    readonly property int s2: 8
    readonly property int s3: 12
    readonly property int s4: 16
    readonly property int s6: 24

    // --- Objetivos táctiles ---
    readonly property int controlHeight: 32
    readonly property int smallControlHeight: 28
    readonly property int transportHeight: 40

    readonly property int focusWidth: 2
    readonly property color focus: accent

    readonly property int animFast: 120
}
