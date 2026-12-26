#include "infrastructure/pdf_report_style.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSvgRenderer>
#include <QXmlStreamReader>

#include <algorithm>

namespace datalab::infrastructure {
namespace {

constexpr qint64 kFileLimit = 8 * 1024 * 1024;
constexpr qint64 kSvgLimit = 512 * 1024;
constexpr qint64 kMaxPixels = 16 * 1024 * 1024;

bool reject(QString* error, const char* reason)
{
    if (error) {
        *error = QCoreApplication::translate("DataLabUi", reason);
    }
    return false;
}

QSize asset_box(PdfImageRole role)
{
    return role == PdfImageRole::logo ? QSize(864, 320) : QSize(256, 256);
}

QSize fit_image(QSize source, QSize box)
{
    const QSize scaled = source.scaled(box, Qt::KeepAspectRatio);
    return QSize(std::max(1, scaled.width()), std::max(1, scaled.height()));
}

bool read_limited(const QString& path, QByteArray& bytes, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return reject(error, "无法打开文件，请检查文件和读取权限。");
    }
    bytes = file.read(kFileLimit + 1);
    if (bytes.size() > kFileLimit) {
        return reject(error, "文件超过 8 MB，请先压缩图片。");
    }
    if (bytes.isEmpty() || file.error() != QFileDevice::NoError || !file.atEnd()) {
        return reject(error, "文件为空或读取不完整。");
    }
    return true;
}

// Only static vector artwork. Reject external content, references to other
// drawings and active elements before any SVG renderer sees the input.
bool static_svg(const QByteArray& bytes)
{
    if (bytes.size() > kSvgLimit) return false;
    static const QStringList elements{
        "svg", "g", "defs", "path", "rect", "circle", "ellipse", "line", "polyline",
        "polygon", "title", "desc", "linearGradient", "radialGradient", "stop"
    };
    static const QRegularExpression local_paint(QStringLiteral(R"(^url\(#[A-Za-z0-9_.:-]+\)$)"));
    QXmlStreamReader xml(bytes);
    int nodes = 0;
    int depth = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::ProcessingInstruction
            || token == QXmlStreamReader::EntityReference) return false;
        if (xml.isEndElement()) --depth;
        if (!xml.isStartElement()) continue;
        if (++nodes > 3000 || ++depth > 32 || !elements.contains(xml.name().toString())
            || (nodes == 1 && xml.name() != QLatin1String("svg"))) return false;
        for (const auto& attribute : xml.attributes()) {
            const auto name = attribute.name();
            const QString value = attribute.value().toString();
            if (name == QLatin1String("href") || name.startsWith(QLatin1String("on"))
                || (value.contains(QLatin1String("url("), Qt::CaseInsensitive)
                    && !local_paint.match(value.trimmed()).hasMatch())) return false;
        }
    }
    return nodes > 0 && !xml.hasError();
}

QImage render_svg(const QByteArray& bytes, const QSize& box)
{
    if (!static_svg(bytes)) return {};
    QSvgRenderer svg;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    svg.setAnimationEnabled(false);
#endif
    if (!svg.load(bytes) || svg.animated()) return {};
    const QSize size = svg.defaultSize();
    if (size.isEmpty() || size.width() > 65535 || size.height() > 65535) return {};
    QImage image(fit_image(size, box), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    svg.render(&painter, QRectF(image.rect()));
    painter.end();
    return image;
}

QImage read_pixels(const QByteArray& bytes, const QSize& box, bool png_only)
{
    QBuffer input;
    input.setData(bytes);
    input.open(QIODevice::ReadOnly);
    QByteArray format;
    if (bytes.startsWith("\x89PNG\r\n\x1a\n")) format = "png";
    else if (!png_only && bytes.startsWith("\xff\xd8\xff")) format = "jpeg";
    else if (!png_only && bytes.startsWith(QByteArray("\0\0\1\0", 4))) format = "ico";
    else return {};
    QImageReader reader(&input, format);
    reader.setAutoDetectImageFormat(false);
    const QSize size = reader.size();
    if (size.isEmpty() || size.width() > 8192 || size.height() > 8192
        || qint64(size.width()) * size.height() > kMaxPixels) return {};
    if (png_only && (size.width() > box.width() || size.height() > box.height())) return {};
    reader.setAutoTransform(true);
    if (format == "jpeg" && !QRect(QPoint(), box).contains(QRect(QPoint(), size))) {
        // Decode large JPEGs at a lower resolution without assuming EXIF orientation.
        reader.setScaledSize(fit_image(size, QSize(box.width(), box.width())));
    }
    const QImage decoded = reader.read();
    if (decoded.isNull()) return {};
    const QSize target = decoded.width() > box.width() || decoded.height() > box.height()
        ? fit_image(decoded.size(), box) : decoded.size();
    // Copy pixels into a new surface so EXIF, filenames, DPI and text metadata
    // from the source do not follow the logo into a shared template.
    QImage clean(target, QImage::Format_ARGB32_Premultiplied);
    clean.fill(Qt::transparent);
    QPainter painter(&clean);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(QRectF(clean.rect()), decoded, QRectF(decoded.rect()));
    painter.end();
    return clean;
}

bool visible(const QImage& image)
{
    if (image.isNull()) return false;
    if (!image.hasAlphaChannel()) return true;
    const auto pixels = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < pixels.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        if (std::any_of(row, row + pixels.width(), [](QRgb px) { return qAlpha(px) > 0; })) {
            return true;
        }
    }
    return false;
}

bool encode_png(const QImage& image, QString& encoded)
{
    if (image.isNull()) return true;
    QByteArray bytes;
    QBuffer device(&bytes);
    if (!device.open(QIODevice::WriteOnly) || !image.save(&device, "PNG")) return false;
    encoded = QString::fromLatin1(bytes.toBase64());
    return true;
}

bool decode_png(const QJsonValue& value, PdfImageRole role, QImage& image)
{
    if (!value.isString()) return false;
    const QString encoded = value.toString();
    if (encoded.isEmpty()) return true;
    if (encoded.size() > 2 * 1024 * 1024) return false;
    const QByteArray bytes = QByteArray::fromBase64(
        encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    image = read_pixels(bytes, asset_box(role), true);
    return !image.isNull() && visible(image);
}

bool valid_field(const QString& value, int limit)
{
    if (value.size() > limit) return false;
    for (QChar c : value) {
        if (c.category() == QChar::Other_Control || c == QChar::ParagraphSeparator
            || c == QChar::LineSeparator) return false;
    }
    return true;
}

bool fits_box(const QImage& image, PdfImageRole role)
{
    const QSize size = asset_box(role);
    return image.isNull()
        || (image.width() <= size.width() && image.height() <= size.height() && visible(image));
}

}  // namespace

bool load_pdf_image(const QString& path, PdfImageRole role, QImage& image, QString* error)
{
    QByteArray bytes;
    if (!read_limited(path, bytes, error)) return false;
    const QSize box = asset_box(role);
    const bool svg = path.endsWith(".svg", Qt::CaseInsensitive);
    QImage next = svg ? render_svg(bytes, box) : read_pixels(bytes, box, false);
    if (next.isNull()) {
        return reject(error, svg
            ? "请使用 512 KB 以内的静态 SVG 图形，或另存为透明 PNG。"
            : "无法读取图片。请使用 PNG、JPEG 或 ICO，最长边不超过 8192 像素且总像素不超过 16777216。");
    }
    if (!visible(next)) return reject(error, "图片完全透明，请选择可见的标识。");
    image = std::move(next);
    return true;
}

bool validate_pdf_style(const PdfReportStyle& style, QString* error)
{
    if (!valid_field(style.organization, PdfReportStyle::kOrganizationLength)
        || !valid_field(style.title, PdfReportStyle::kTitleLength)
        || !valid_field(style.reference, PdfReportStyle::kReferenceLength)
        || !valid_field(style.footer, PdfReportStyle::kFooterLength)
        || !style.accent.isValid() || style.accent.alpha() != 255
        || !fits_box(style.logo, PdfImageRole::logo) || !fits_box(style.icon, PdfImageRole::icon)) {
        return reject(error, "样式包含无效颜色、过长文字或超出限制的图片。");
    }
    return true;
}

bool save_pdf_style(const QString& path, const PdfReportStyle& style, QString* error)
{
    if (!validate_pdf_style(style, error)) return false;
    QString logo;
    QString icon;
    if (!encode_png(style.logo, logo) || !encode_png(style.icon, icon)) {
        return reject(error, "无法保存标识图片。");
    }
    const QJsonObject object{
        {"type", "DataLab.PdfStyle"}, {"version", 1},
        {"organization", style.organization}, {"title", style.title},
        {"reference", style.reference}, {"footer", style.footer},
        {"accent", style.accent.name()}, {"logoOnRight", style.logo_on_right},
        {"firstPageOnly", style.first_page_only}, {"logoPng", logo}, {"iconPng", icon}
    };
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        return reject(error, "无法保存样式，请检查保存位置和写入权限。");
    }
    return true;
}

bool load_pdf_style(const QString& path, PdfReportStyle& style, QString* error)
{
    QByteArray data;
    if (!read_limited(path, data, error)) return false;
    const auto obj = QJsonDocument::fromJson(data).object();
    static const QRegularExpression color(QStringLiteral("^#[a-fA-F0-9]{6}$"));
    if (obj.value("type").toString() != "DataLab.PdfStyle" || obj.value("version") != QJsonValue(1)
        || !obj.value("logoOnRight").isBool() || !obj.value("firstPageOnly").isBool()
        || !color.match(obj.value("accent").toString()).hasMatch()) {
        return reject(error, "请选择有效的 DataLab PDF 样式文件。");
    }
    for (const auto* key : {"organization", "title", "reference", "footer"}) {
        if (!obj.value(key).isString()) return reject(error, "样式缺少文字字段。");
    }
    PdfReportStyle next;
    next.organization = obj.value("organization").toString();
    next.title = obj.value("title").toString();
    next.reference = obj.value("reference").toString();
    next.footer = obj.value("footer").toString();
    next.accent = QColor(obj.value("accent").toString());
    next.logo_on_right = obj.value("logoOnRight").toBool();
    next.first_page_only = obj.value("firstPageOnly").toBool();
    if (!decode_png(obj.value("logoPng"), PdfImageRole::logo, next.logo)
        || !decode_png(obj.value("iconPng"), PdfImageRole::icon, next.icon)) {
        return reject(error, "样式中的图片已损坏或超出尺寸限制。");
    }
    if (!validate_pdf_style(next, error)) return false;
    style = std::move(next);
    return true;
}

}  // namespace datalab::infrastructure
