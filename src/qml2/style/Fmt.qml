pragma Singleton
import QtQuick

// Formato de tiempos y niveles para toda la interfaz (cifras en JetBrains Mono).
QtObject {
    function pad(n) {
        return n < 10 ? "0" + n : "" + n;
    }

    // 83.4 → "1:23"; con décimas, "1:23.4"; desde una hora, "1:02:03".
    function time(seconds, tenths) {
        if (!isFinite(seconds) || seconds < 0)
            seconds = 0;
        const total = tenths ? Math.floor(seconds * 10) / 10 : Math.floor(seconds);
        const h = Math.floor(total / 3600);
        const m = Math.floor((total % 3600) / 60);
        const s = Math.floor(total % 60);
        let out = h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s);
        if (tenths)
            out += Qt.locale().decimalPoint + Math.floor((total * 10) % 10);
        return out;
    }

    function timeMs(ms) {
        return ms > 0 ? time(ms / 1000, false) : "--:--";
    }

    // Reloj de pared hh:mm:ss.
    function clock(date) {
        return pad(date.getHours()) + ":" + pad(date.getMinutes()) + ":" + pad(date.getSeconds());
    }

    function db(value, decimals) {
        return DbScale.formatDb(value, decimals === undefined ? 1 : decimals);
    }

    function gainDb(gain, decimals) {
        return DbScale.formatDb(DbScale.gainToDb(gain), decimals === undefined ? 1 : decimals);
    }

    function number(value, decimals) {
        return Number(value).toLocaleString(Qt.locale(), "f", decimals).replace("-", "−");
    }

    // Tiempo transcurrido desde una fecha, en palabras cortas.
    function ago(date, now) {
        if (!date || isNaN(date.getTime()))
            return "";
        const s = Math.max(0, Math.floor((now.getTime() - date.getTime()) / 1000));
        if (s < 60)
            return qsTr("%n s ago", "", s);
        if (s < 3600)
            return qsTr("%n min ago", "", Math.floor(s / 60));
        return qsTr("at %1").arg(pad(date.getHours()) + ":" + pad(date.getMinutes()));
    }

    function fileName(path) {
        return String(path).split("/").pop();
    }
}
