// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Luma Contributors

#include "ProjectPackage.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSaveFile>

#include <cstring>

Q_LOGGING_CATEGORY(lcPackage, "luma.package")

namespace ProjectPackage {

namespace {

constexpr int k_Block = 512;
constexpr qint64 k_CopyChunk = 1 << 20;
constexpr char k_Manifest[] = "luma-package.json";
constexpr char k_ExternalDir[] = "tracklist/externas";
constexpr int k_FormatVersion = 1;
// Límites de los campos ustar: más largo o más grande va en una cabecera pax.
constexpr int k_NameField = 100;
constexpr qint64 k_MaxUstarSize = 077777777777LL;

QString tr(const char* text) { return QCoreApplication::translate("ProjectPackage", text); }

// --- Escritura de tar ------------------------------------------------------------

void putOctal(char* field, int width, qint64 value)
{
    // width incluye el terminador.
    const QByteArray digits = QByteArray::number(value, 8).rightJustified(width - 1, '0');
    std::memcpy(field, digits.constData(), static_cast<size_t>(width - 1));
    field[width - 1] = '\0';
}

QByteArray header(const QByteArray& name, qint64 size, char type, qint64 mtime)
{
    QByteArray h(k_Block, '\0');
    char* p = h.data();
    std::memcpy(p, name.constData(), static_cast<size_t>(std::min<qsizetype>(name.size(), 99)));
    putOctal(p + 100, 8, type == '5' ? 0755 : 0644);
    putOctal(p + 108, 8, 0);
    putOctal(p + 116, 8, 0);
    putOctal(p + 124, 12, std::min(size, k_MaxUstarSize));
    putOctal(p + 136, 12, mtime);
    std::memset(p + 148, ' ', 8); // la suma se calcula con el campo en blanco
    p[156] = type;
    std::memcpy(p + 257, "ustar", 6); // magic con su '\0'
    std::memcpy(p + 263, "00", 2);
    unsigned sum = 0;
    for (int i = 0; i < k_Block; ++i) sum += static_cast<unsigned char>(p[i]);
    putOctal(p + 148, 7, sum); // 6 dígitos + '\0', y el espacio que ya había
    p[155] = ' ';
    return h;
}

QByteArray paxRecord(const QByteArray& key, const QByteArray& value)
{
    // «<longitud> clave=valor\n», donde la longitud se cuenta a sí misma.
    const QByteArray body = ' ' + key + '=' + value + '\n';
    qsizetype len = body.size() + 1;
    while (QByteArray::number(len).size() + body.size() != len) ++len;
    return QByteArray::number(len) + body;
}

class TarWriter
{
public:
    explicit TarWriter(QIODevice* out)
        : m_out(out)
    {}

    bool entry(const QString& path, qint64 size, char type, qint64 mtime)
    {
        const QByteArray name = path.toUtf8();
        QByteArray pax;
        if (name.size() >= k_NameField || !isAscii(name)) pax += paxRecord("path", name);
        if (size > k_MaxUstarSize) pax += paxRecord("size", QByteArray::number(size));
        if (!pax.isEmpty()) {
            if (!write(header("PaxHeader", pax.size(), 'x', mtime))) return false;
            if (!write(pax) || !pad(pax.size())) return false;
        }
        return write(header(isAscii(name) ? name : QByteArray("file"), size, type, mtime));
    }

    bool write(const QByteArray& data) { return m_out->write(data) == data.size(); }

    bool pad(qint64 size)
    {
        const qint64 rest = size % k_Block;
        return rest == 0 || write(QByteArray(static_cast<int>(k_Block - rest), '\0'));
    }

    bool finish() { return write(QByteArray(2 * k_Block, '\0')); }

private:
    static bool isAscii(const QByteArray& s)
    {
        for (char c : s)
            if (static_cast<unsigned char>(c) >= 0x80) return false;
        return true;
    }
    QIODevice* m_out;
};

// --- Lectura de tar --------------------------------------------------------------

qint64 readOctal(const char* field, int width)
{
    qint64 v = 0;
    for (int i = 0; i < width; ++i) {
        const char c = field[i];
        if (c == '\0' || c == ' ') {
            if (v > 0) break;
            continue;
        }
        if (c < '0' || c > '7') return -1;
        v = v * 8 + (c - '0');
    }
    return v;
}

bool headerChecksumOk(const char* p)
{
    const qint64 stored = readOctal(p + 148, 8);
    unsigned sum = 0;
    for (int i = 0; i < k_Block; ++i)
        sum += (i >= 148 && i < 156) ? ' ' : static_cast<unsigned char>(p[i]);
    return stored == static_cast<qint64>(sum);
}

QHash<QByteArray, QByteArray> parsePax(const QByteArray& data)
{
    QHash<QByteArray, QByteArray> out;
    qsizetype pos = 0;
    while (pos < data.size()) {
        const qsizetype space = data.indexOf(' ', pos);
        if (space < 0) break;
        bool ok = false;
        const qsizetype len = data.mid(pos, space - pos).toLongLong(&ok);
        if (!ok || len <= 0 || pos + len > data.size()) break;
        const QByteArray record = data.mid(space + 1, len - (space - pos) - 2); // sin '\n'
        const qsizetype eq = record.indexOf('=');
        if (eq > 0) out.insert(record.left(eq), record.mid(eq + 1));
        pos += len;
    }
    return out;
}

// Ruta segura y relativa: sin «..», sin raíz, sin componentes vacíos.
bool safeRelative(const QString& path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')))
        return false;
    for (const QString& part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts))
        if (part == QLatin1String("..") || part == QLatin1String(".")) return false;
    return true;
}

// --- Rutas del proyecto ---------------------------------------------------------

// Cambia en todo el documento (valores y claves) las rutas absolutas de fuera
// de la carpeta del proyecto por su copia dentro del paquete.
QJsonValue remap(const QJsonValue& v, const QHash<QString, QString>& map)
{
    if (v.isString()) return map.value(v.toString(), v.toString());
    if (v.isArray()) {
        QJsonArray a = v.toArray();
        for (qsizetype i = 0; i < a.size(); ++i) a[i] = remap(a.at(i), map);
        return a;
    }
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        QJsonObject out;
        for (auto it = o.constBegin(); it != o.constEnd(); ++it)
            out.insert(map.value(it.key(), it.key()), remap(it.value(), map));
        return out;
    }
    return v;
}

void collectStrings(const QJsonValue& v, QStringList* out)
{
    if (v.isString()) {
        out->append(v.toString());
    } else if (v.isArray()) {
        for (const QJsonValue& x : v.toArray()) collectStrings(x, out);
    } else if (v.isObject()) {
        const QJsonObject o = v.toObject();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
            out->append(it.key());
            collectStrings(it.value(), out);
        }
    }
}

bool copyData(QIODevice* from, QIODevice* to, qint64 size, qint64* done, qint64 total,
              const Progress& progress)
{
    QByteArray buffer;
    qint64 left = size;
    while (left > 0) {
        buffer = from->read(std::min(left, k_CopyChunk));
        if (buffer.isEmpty()) return false;
        if (to && to->write(buffer) != buffer.size()) return false;
        left -= buffer.size();
        *done += buffer.size();
        if (progress && !progress(*done, total)) return false;
    }
    return true;
}

} // namespace

bool write(const QString& projectFile, const QString& packageFile, QString* error,
           const Progress& progress)
{
    const auto fail = [error](const QString& message) {
        if (error) *error = message;
        qCWarning(lcPackage) << message;
        return false;
    };

    const QFileInfo info(projectFile);
    QFile in(projectFile);
    if (!in.open(QIODevice::ReadOnly)) return fail(tr("Could not read the project file."));
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll(), &parseError);
    in.close();
    if (!doc.isObject()) return fail(tr("The project file is not valid."));

    const QString name = info.completeBaseName();
    const QDir projectDir = info.absoluteDir();
    const QString base = projectDir.absolutePath() + QLatin1Char('/');

    // 1 · Archivos: todo lo de la carpeta del proyecto (menos el propio .luma,
    // autoguardados y ocultos) y las pistas de fuera.
    struct Item
    {
        QString source;
        QString target; // ruta dentro de <Nombre>/
    };
    QList<Item> items;
    QDirIterator it(projectDir.absolutePath(), QDir::Files | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString rel = projectDir.relativeFilePath(path);
        if (path == info.absoluteFilePath() || rel.endsWith(QLatin1String(".autosave")) ||
            rel.split(QLatin1Char('/')).last().startsWith(QLatin1Char('.')))
            continue;
        items.append({ path, rel });
    }

    QStringList strings;
    collectStrings(doc.object(), &strings);
    QHash<QString, QString> remapped;
    QSet<QString> usedNames;
    for (const Item& item : items) usedNames.insert(item.target);
    for (const QString& s : std::as_const(strings)) {
        if (remapped.contains(s) || !QFileInfo(s).isAbsolute() || s.startsWith(base)) continue;
        const QFileInfo f(s);
        if (!f.isFile()) continue;
        QString target = QStringLiteral("%1/%2").arg(QLatin1String(k_ExternalDir), f.fileName());
        for (int n = 2; usedNames.contains(target); ++n)
            target = QStringLiteral("%1/%2 (%3).%4")
                         .arg(QLatin1String(k_ExternalDir), f.completeBaseName())
                         .arg(n)
                         .arg(f.suffix());
        usedNames.insert(target);
        remapped.insert(s, target);
        items.append({ f.absoluteFilePath(), target });
    }
    if (!remapped.isEmpty())
        qCInfo(lcPackage) << remapped.size() << "external tracks copied into the package";

    const QByteArray projectJson =
        QJsonDocument(remap(doc.object(), remapped).toObject()).toJson(QJsonDocument::Indented);
    QJsonObject manifest { { QStringLiteral("format"), QStringLiteral("luma-package") },
                           { QStringLiteral("version"), k_FormatVersion },
                           { QStringLiteral("name"), name },
                           { QStringLiteral("project"), name + QStringLiteral(".luma") },
                           { QStringLiteral("files"), static_cast<int>(items.size()) + 1 },
                           { QStringLiteral("created"),
                             QDateTime::currentDateTimeUtc().toString(Qt::ISODate) } };
    const QByteArray manifestJson = QJsonDocument(manifest).toJson(QJsonDocument::Compact);

    qint64 total = projectJson.size();
    for (const Item& item : std::as_const(items)) total += QFileInfo(item.source).size();

    // 2 · Escritura (archivo temporal: si algo falla, no queda un paquete a medias).
    QSaveFile out(packageFile);
    if (!out.open(QIODevice::WriteOnly)) return fail(tr("Could not create the package file."));
    TarWriter tar(&out);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    qint64 done = 0;
    bool ok = tar.entry(QLatin1String(k_Manifest), manifestJson.size(), '0', now) &&
              tar.write(manifestJson) && tar.pad(manifestJson.size()) &&
              tar.entry(name + QLatin1Char('/'), 0, '5', now) &&
              tar.entry(QStringLiteral("%1/%1.luma").arg(name), projectJson.size(), '0', now) &&
              tar.write(projectJson) && tar.pad(projectJson.size());
    done += projectJson.size();
    if (ok && progress && !progress(done, total)) {
        out.cancelWriting();
        return fail(tr("Cancelled."));
    }
    for (const Item& item : std::as_const(items)) {
        if (!ok) break;
        QFile file(item.source);
        if (!file.open(QIODevice::ReadOnly)) {
            out.cancelWriting();
            return fail(tr("Could not read %1.").arg(item.source));
        }
        const qint64 size = file.size();
        ok = tar.entry(name + QLatin1Char('/') + item.target, size, '0',
                       QFileInfo(file).lastModified().toSecsSinceEpoch()) &&
             copyData(&file, &out, size, &done, total, progress) && tar.pad(size);
        if (!ok && progress && !progress(done, total)) {
            out.cancelWriting();
            return fail(tr("Cancelled."));
        }
    }
    if (!ok || !tar.finish()) {
        out.cancelWriting();
        return fail(tr("Could not write the package (is there enough free space?)."));
    }
    if (!out.commit())
        return fail(tr("Could not write the package (is there enough free space?)."));
    qCInfo(lcPackage) << "package written:" << packageFile << items.size() + 1 << "files" << total
                      << "bytes";
    return true;
}

namespace {

// Recorre las entradas del tar. visit(path, size, type, device) debe consumir
// exactamente `size` bytes o devolver false.
bool walk(QIODevice* in, const std::function<bool(const QString&, qint64, char)>& visit,
          QString* error)
{
    QHash<QByteArray, QByteArray> pax;
    while (true) {
        const QByteArray h = in->read(k_Block);
        if (h.size() < k_Block) {
            if (error) *error = tr("The package is incomplete.");
            return false;
        }
        if (h.count('\0') == k_Block) return true; // fin del archivo
        const char* p = h.constData();
        if (!headerChecksumOk(p)) {
            if (error) *error = tr("The file is not a Luma package.");
            return false;
        }
        const char type = p[156];
        qint64 size = readOctal(p + 124, 12);
        QByteArray name(p, static_cast<int>(strnlen(p, k_NameField)));
        const QByteArray prefix(p + 345, static_cast<int>(strnlen(p + 345, 155)));
        if (!prefix.isEmpty()) name = prefix + '/' + name;
        if (pax.contains("path")) name = pax.value("path");
        if (pax.contains("size")) size = pax.value("size").toLongLong();
        pax.clear();
        if (size < 0) {
            if (error) *error = tr("The package is damaged.");
            return false;
        }
        if (type == 'x') {
            pax = parsePax(in->read(size));
        } else if (!visit(QString::fromUtf8(name), size, type)) {
            return false;
        }
        const qint64 rest = size % k_Block;
        if (rest && in->read(k_Block - rest).size() != k_Block - rest) {
            if (error) *error = tr("The package is incomplete.");
            return false;
        }
    }
}

} // namespace

QString projectName(const QString& packageFile)
{
    QFile in(packageFile);
    if (!in.open(QIODevice::ReadOnly)) return {};
    QString name;
    QString error;
    walk(
        &in,
        [&](const QString& path, qint64 size, char) {
            if (path != QLatin1String(k_Manifest)) return false; // solo el primero
            const QJsonObject m = QJsonDocument::fromJson(in.read(size)).object();
            if (m.value(QStringLiteral("format")).toString() == QLatin1String("luma-package"))
                name = m.value(QStringLiteral("name")).toString();
            return false;
        },
        &error);
    return name;
}

bool read(const QString& packageFile, const QString& destinationDir, QString* projectFile,
          QString* error, const Progress& progress)
{
    const auto fail = [error](const QString& message) {
        if (error) *error = message;
        qCWarning(lcPackage) << message;
        return false;
    };
    const QString name = projectName(packageFile);
    if (name.isEmpty() || !safeRelative(name) || name.contains(QLatin1Char('/')))
        return fail(tr("The file is not a Luma package."));

    QDir dest(destinationDir);
    if (!dest.exists()) return fail(tr("The destination folder does not exist."));
    QString folder = name;
    for (int n = 2; dest.exists(folder); ++n) folder = QStringLiteral("%1 (%2)").arg(name).arg(n);
    const QString root = dest.absoluteFilePath(folder);
    if (!dest.mkpath(folder)) return fail(tr("Could not create %1.").arg(root));

    QFile in(packageFile);
    if (!in.open(QIODevice::ReadOnly)) return fail(tr("Could not read the package."));
    const qint64 total = in.size();
    qint64 done = 0;
    bool cancelled = false;
    QString failure;
    bool sawProject = false;
    const QString prefix = name + QLatin1Char('/');

    const bool ok = walk(
        &in,
        [&](const QString& path, qint64 size, char type) {
            if (path == QLatin1String(k_Manifest)) return in.skip(size) == size;
            if (!safeRelative(path) || !(path + QLatin1Char('/')).startsWith(prefix)) {
                failure = tr("The package contains an unsafe path: %1").arg(path);
                return false;
            }
            const QString rel = path.mid(prefix.size());
            if (type == '5' || rel.isEmpty()) return in.skip(size) == size;
            if (type != '0' && type != '\0') return in.skip(size) == size; // enlaces: fuera
            const QString target = QDir(root).absoluteFilePath(rel);
            if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
                failure = tr("Could not create %1.").arg(QFileInfo(target).absolutePath());
                return false;
            }
            QFile out(target);
            if (!out.open(QIODevice::WriteOnly)) {
                failure = tr("Could not write %1.").arg(target);
                return false;
            }
            if (rel == name + QStringLiteral(".luma")) sawProject = true;
            if (!copyData(&in, &out, size, &done, total, progress)) {
                cancelled = progress && !progress(done, total);
                failure = cancelled
                              ? tr("Cancelled.")
                              : tr("Could not write %1 (is there enough free space?).").arg(target);
                return false;
            }
            return true;
        },
        &failure);

    if (!ok || !sawProject) {
        QDir(root).removeRecursively();
        return fail(failure.isEmpty() ? tr("The package does not contain a project.") : failure);
    }
    if (projectFile) *projectFile = QDir(root).absoluteFilePath(name + QStringLiteral(".luma"));
    qCInfo(lcPackage) << "package extracted to" << root;
    return true;
}

} // namespace ProjectPackage
