#pragma once
#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QString>

// Normalize imported images to portable PNG, with a bound on storage and
// dimensions. Store bytes, never a link to a file that may later move.
namespace CardImages {
inline constexpr qsizetype maxFileBytes = 20 * 1024 * 1024;
inline constexpr int maxSide = 1600;

inline bool normalize(const QByteArray& bytes, QByteArray& result, QString* error = nullptr) {
    auto fail = [&](const QString& why) { if (error) *error = why; return false; };
    if (bytes.isEmpty() || bytes.size() > maxFileBytes)
        return fail("L'image est vide ou dépasse 20 Mo.");
    QBuffer source;
    source.setData(bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader(&source);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0)
        return fail("Format d'image non pris en charge.");
    if (size.width() > 20000 || size.height() > 20000 ||
        static_cast<qint64>(size.width()) * size.height() > 80000000)
        return fail("L'image est trop grande (80 mégapixels maximum).");
    if (size.width() > maxSide || size.height() > maxSide)
        reader.setScaledSize(size.scaled(maxSide, maxSide, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull()) return fail("Impossible de lire l'image : " + reader.errorString());
    if (image.width() > maxSide || image.height() > maxSide)
        image = image.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    image = image.convertToFormat(QImage::Format_ARGB32);
    QByteArray png;
    QBuffer target(&png);
    target.open(QIODevice::WriteOnly);
    if (!image.save(&target, "PNG")) return fail("Impossible d'enregistrer l'image.");
    result = png;
    return true;
}

inline bool fromFile(const QString& path, QByteArray& result, QString* error = nullptr) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxFileBytes) {
        if (error) *error = "Impossible de lire l'image (20 Mo maximum) : " + path;
        return false;
    }
    return normalize(file.read(maxFileBytes + 1), result, error);
}

inline bool fromCsv(const QString& field, const QDir& base, QByteArray& result, QString* error) {
    const QString value = field.trimmed();
    if (value.isEmpty()) { result.clear(); return true; }
    if (value.startsWith("base64:")) {
        const auto encoded = value.mid(7).toLatin1();
        if (encoded.size() > ((maxFileBytes + 2) / 3) * 4) {
            if (error) *error = "Image intégrée trop volumineuse.";
            return false;
        }
        const auto decoded = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
        return normalize(decoded, result, error);
    }
    return fromFile(base.absoluteFilePath(value), result, error);
}

inline QString toCsv(const QByteArray& data) {
    return data.isEmpty() ? QString() : QStringLiteral("base64:") + QString::fromLatin1(data.toBase64());
}
}
