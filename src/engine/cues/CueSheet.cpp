// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

// Hoja de cues: la lista en texto legible para el regidor (CSV para la hoja de
// cálculo, PDF para imprimir). Son métodos de CueList, separados aquí para no
// mezclar la exportación con la ejecución en directo.

#include "cues/CueList.h"

#include "AudioChannel.h"
#include "AudioEngine.h"
#include "PresetManager.h"
#include "flows/FlowManager.h"

#include <QDateTime>
#include <QFile>
#include <QFont>
#include <QFileInfo>
#include <QLocale>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>

#include <cmath>

namespace {

QString number(double v)
{
    return QLocale().toString(v, 'f', std::abs(v - std::round(v)) < 1e-6 ? 0 : 1);
}

QString dbText(double db) { return db <= -96.0 ? QStringLiteral("−∞ dB") : number(db) + " dB"; }

// Campo CSV: entre comillas si hace falta, con las comillas dobladas.
QString csvField(QString text)
{
    if (text.contains(QLatin1Char('"')) || text.contains(QLatin1Char(',')) ||
        text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char(';'))) {
        text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QLatin1Char('"') + text + QLatin1Char('"');
    }
    return text;
}

QString localPath(const QUrl& file)
{
    return file.isLocalFile() ? file.toLocalFile() : file.toString();
}

} // namespace

QString CueList::describe(int index) const
{
    if (index < 0 || index >= m_cues.size()) return {};
    const Cue& c = m_cues.at(index);
    static const char* const names[] = { QT_TR_NOOP("Play"),    QT_TR_NOOP("Fade in"),
                                         QT_TR_NOOP("Fade to"), QT_TR_NOOP("Fade out"),
                                         QT_TR_NOOP("Stop"),    QT_TR_NOOP("Pause"),
                                         QT_TR_NOOP("Preset"),  QT_TR_NOOP("Flow"),
                                         QT_TR_NOOP("Stop all") };
    QString out = tr(names[std::clamp(c.action, 0, int(ActionStopAll))]);
    QString target;
    switch (c.action) {
    case ActionPreset: {
        target = m_presets->presetName(c.preset);
        if (target.isEmpty()) target = tr("P%1").arg(c.preset + 1);
        break;
    }
    case ActionFlow: {
        target = tr("No flow");
        if (m_flows) {
            for (const QVariant& v : m_flows->flows()) {
                const QVariantMap f = v.toMap();
                if (f.value(QStringLiteral("id")).toString() == c.flowId)
                    target = f.value(QStringLiteral("name")).toString();
            }
        }
        break;
    }
    case ActionStopAll: target = tr("All channels"); break;
    default: {
        QStringList names;
        for (int id : channelsOf(c)) {
            const AudioChannel* ch = m_engine->channelAt(id);
            names << (ch && !ch->name().isEmpty() ? ch->name() : tr("Channel %1").arg(id + 1));
        }
        target = names.join(QStringLiteral(", "));
        break;
    }
    }
    out += QStringLiteral(" · ") + target;
    if ((c.action >= ActionFadeIn && c.action <= ActionFadeOut) ||
        (c.action == ActionStopAll && c.fadeAll))
        out += QStringLiteral(" · ") + number(c.seconds) + QStringLiteral(" s");
    if (c.action == ActionFadeIn || c.action == ActionFadeTo ||
        (c.action == ActionPlay && c.useLevel))
        out += QStringLiteral(" → ") + dbText(c.targetDb);
    // La curva, solo si no es la lineal (la habitual).
    const bool fades = (c.action >= ActionFadeIn && c.action <= ActionFadeOut) ||
                       (c.action == ActionStopAll && c.fadeAll);
    static const char* const curves[] = { QT_TR_NOOP("Linear"),      QT_TR_NOOP("Ease"),
                                          QT_TR_NOOP("Ease In"),     QT_TR_NOOP("Ease Out"),
                                          QT_TR_NOOP("Ease In-Out"), QT_TR_NOOP("Cubic Bezier") };
    if (fades && c.curve > 0 && c.curve < 6) out += QStringLiteral(" · ") + tr(curves[c.curve]);
    return out;
}

namespace {

QString continueText(int mode)
{
    switch (mode) {
    case CueList::ContinueAuto: return CueList::tr("Auto-continue");
    case CueList::ContinueFollow: return CueList::tr("Auto-follow");
    default: return CueList::tr("Wait for GO");
    }
}

} // namespace

bool CueList::exportCsv(const QUrl& file) const
{
    QSaveFile out(localPath(file));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QStringList lines;
    lines << QStringList { tr("#"),    tr("Name"), tr("Action"), tr("Wait before (s)"),
                           tr("Then"), tr("Notes") }
                 .join(QLatin1Char(','));
    for (int i = 0; i < m_cues.size(); ++i) {
        const Cue& c = m_cues.at(i);
        lines << QStringList { QString::number(i + 1),
                               csvField(c.name),
                               csvField(describe(i)),
                               csvField(QString::number(c.preWait, 'f', 1)),
                               csvField(continueText(c.continueMode)),
                               csvField(c.notes) }
                     .join(QLatin1Char(','));
    }
    // BOM: las hojas de cálculo reconocen así el UTF-8 (acentos, «−∞»).
    out.write("\xEF\xBB\xBF");
    out.write(lines.join(QLatin1Char('\n')).toUtf8());
    out.write("\n");
    return out.commit();
}

bool CueList::exportPdf(const QUrl& file, const QString& title) const
{
    const QString path = localPath(file);
    {
        QFile probe(path);
        if (!probe.open(QIODevice::WriteOnly)) return false;
    }
    QString html;
    html +=
        QStringLiteral("<html><head><style>"
                       "body { font-family: sans-serif; font-size: 9pt; }"
                       "h1 { font-size: 15pt; margin: 0; }"
                       ".meta { color: #666; font-size: 8pt; }"
                       "table { border-collapse: collapse; }"
                       "th { text-align: left; background: #eee; padding: 4px; }"
                       "td { padding: 4px; border-bottom: 1px solid #ccc; vertical-align: top; }"
                       ".n { font-weight: bold; }"
                       ".notes { color: #333; font-style: italic; }"
                       "</style></head><body>");
    html += QStringLiteral("<h1>%1</h1>").arg(title.toHtmlEscaped());
    html +=
        QStringLiteral("<p class='meta'>%1</p>")
            .arg(tr("Cue sheet · %n cue(s) · %1", "", static_cast<int>(m_cues.size()))
                     .arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat))
                     .toHtmlEscaped());
    html +=
        QStringLiteral("<table width='100%' cellspacing='0'><tr><th width='5%'>%1</th>"
                       "<th width='22%'>%2</th><th width='33%'>%3</th><th width='15%'>%4</th>"
                       "<th width='25%'>%5</th></tr>")
            .arg(tr("#").toHtmlEscaped(), tr("Name").toHtmlEscaped(), tr("Action").toHtmlEscaped(),
                 tr("Then").toHtmlEscaped(), tr("Notes").toHtmlEscaped());
    for (int i = 0; i < m_cues.size(); ++i) {
        const Cue& c = m_cues.at(i);
        QString then = continueText(c.continueMode);
        if (c.preWait > 0.0) then = tr("Wait %1 s · %2").arg(number(c.preWait), then);
        QString notes = c.notes.toHtmlEscaped();
        notes.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        html += QStringLiteral("<tr><td class='n'>%1</td><td>%2</td><td>%3</td><td>%4</td>"
                               "<td class='notes'>%5</td></tr>")
                    .arg(i + 1)
                    .arg(c.name.toHtmlEscaped(), describe(i).toHtmlEscaped(), then.toHtmlEscaped(),
                         notes);
    }
    html += QStringLiteral("</table></body></html>");

    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setPageMargins(QMarginsF(12, 12, 12, 12), QPageLayout::Millimeter);
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Luma"));
    // A 96 ppp el tamaño de página y el de la letra del documento coinciden.
    writer.setResolution(96);
    QTextDocument doc;
    // El documento ocupa el área imprimible de la página (si no, la tabla se
    // queda con el ancho por defecto de QTextDocument).
    doc.setPageSize(writer.pageLayout().paintRectPixels(writer.resolution()).size());
    QFont font = doc.defaultFont();
    font.setPointSizeF(9.0);
    doc.setDefaultFont(font);
    doc.setHtml(html);
    doc.print(&writer);
    return QFile::exists(path) && QFileInfo(path).size() > 0;
}
