#include "infrastructure/pdf_page_frame.h"

#include "domain/report_text_catalog.h"
#include "infrastructure/pdf_text_file.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPageSize>
#include <QPainter>

#include <algorithm>

namespace datalab::infrastructure {
namespace {

const QColor ink("#162f44");
const QColor muted("#495f70");
const QColor rule("#c4d4df");

QStringList report_families()
{
    const auto installed = QFontDatabase::families();
    QStringList result;
    for (const auto* name : {"Segoe UI", "Microsoft YaHei", "Noto Sans SC",
                             "Noto Sans CJK SC", "SimSun"}) {
        if (installed.contains(QLatin1String(name))) result.append(QLatin1String(name));
    }
    const auto system = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    if (installed.contains(system) && !result.contains(system)) result.append(system);
    if (result.isEmpty() && !installed.isEmpty()) result.append(installed.front());
    return result;
}

// Scale the entire line for long names. Eliding a report number would make it
// impossible to identify the report or extract its complete identifier.
void line(QPainter& painter, const QRectF& slot, const QString& text, const QFont& font,
          const QColor& color, bool right = false)
{
    if (text.isEmpty()) return;
    painter.save();
    painter.setFont(font);
    painter.setPen(color);
    const QFontMetricsF metrics(font, painter.device());
    const double width = std::max(1.0, metrics.horizontalAdvance(text) + 2.0);
    const double ratio = std::min({1.0, slot.width() / width, slot.height() / metrics.height()});
    painter.translate(right ? slot.right() - width * ratio : slot.left(),
                      slot.center().y() - ratio * metrics.height() / 2.0);
    painter.scale(ratio, ratio);
    painter.drawText(QPointF(0.0, metrics.ascent()), text);
    painter.restore();
}

void draw_asset(QPainter& painter, const QImage& image, const QRectF& box)
{
    const auto size = QSizeF(image.size()).scaled(box.size(), Qt::KeepAspectRatio);
    QRectF dest(QPointF(), size);
    dest.moveCenter(box.center());
    painter.drawImage(dest, image, QRectF(image.rect()));
}

}  // namespace

QSize PdfPageFrame::page_size()
{
    return QPageSize(QPageSize::A4).sizePoints().transposed();
}

QRectF PdfPageFrame::body_rect()
{
    return QRectF(QPointF(), page_size()).adjusted(36, 86, -36, -65);
}

PdfPageFrame PdfPageFrame::for_document(const domain::ReportDocument& document)
{
    PdfPageFrame frame;
    frame.families_ = report_families();
    const auto& profile = document.profile;
    const auto& lang = profile.locale.language_tag;
    const auto label = [&](const char* key) {
        return QString::fromStdString(domain::resolve_report_text(key, lang, nullptr).text);
    };
    frame.title_ = label("report.title");
    frame.role_ = QString::fromStdString(domain::localize_template_kind(profile.template_kind,
                                                                       lang, nullptr));
    frame.footer_ = label("report.footer");
    frame.page_label_ = label("report.page");
    const auto name = profile.profile_id.empty()
        ? domain::report_template_kind_id(profile.template_kind) : profile.profile_id;
    frame.trace_ = QStringLiteral("report_id=%1    template=%2@%3    locale=%4    facts_hash=%5")
        .arg(QString::fromStdString(document.provenance.report_id), QString::fromStdString(name),
             QString::fromStdString(profile.template_version), QString::fromStdString(lang),
             QString::fromStdString(document.provenance.facts_hash));
    return frame;
}

QString PdfPageFrame::title(const PdfReportStyle& style) const
{
    return style.title.trimmed().isEmpty() ? title_ : style.title.trimmed();
}

void PdfPageFrame::paint(QPainter& painter, const PdfReportStyle& style, int page,
                         PdfTextFile* output) const
{
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF body = body_rect();
    const bool images = page == 1 || !style.first_page_only;
    const bool logo = images && !style.logo.isNull();
    const bool icon = images && !style.icon.isNull();
    const qreal left = body.left() + (logo && !style.logo_on_right ? 108 : 0);
    const qreal right = body.right() - (logo && style.logo_on_right ? 108 : 0);
    if (logo) {
        const qreal x = style.logo_on_right ? right + 16 : body.left();
        draw_asset(painter, style.logo, QRectF(x, 22, 92, 42));
    }
    const auto name = style.organization.trimmed();
    const auto reference = style.reference.trimmed();
    const auto header = title(style);
    const auto note = style.footer.trimmed().isEmpty() ? footer_ : style.footer.trimmed();
    const auto number = page_label_.arg(page);
    if (output) {
        for (const auto& value : {name, header, reference, role_, note, number, trace_}) {
            output->note_text(value);
        }
    }
    const QFont small(families_, 9, QFont::DemiBold);
    const auto label = name.isEmpty() ? role_ : name;
    line(painter, {left, 19, right - left - 182, 17}, label, small, muted);
    line(painter, {left, 35, right - left - 182, 30}, header, QFont(families_, 18, QFont::Bold), ink);
    if (!name.isEmpty()) line(painter, {right - 166, 19, 166, 17}, role_, small, muted, true);
    line(painter, {right - 166, 37, 166, 24}, reference, QFont(families_, 12, QFont::Bold), ink, true);
    painter.fillRect(QRectF(body.left(), 73, body.width(), 1), rule);
    painter.fillRect(QRectF(body.left(), 71, 106, 3), style.accent);
    painter.fillRect(QRectF(body.left(), body.bottom() + 9, body.width(), 1), rule);
    if (icon) draw_asset(painter, style.icon, QRectF(body.left(), body.bottom() + 16, 24, 24));
    const qreal start = body.left() + (icon ? 32 : 0);
    line(painter, {start, body.bottom() + 13, body.right() - start - 96, 15}, note, small, ink);
    line(painter, {body.right() - 90, body.bottom() + 13, 90, 15}, number, small, ink, true);
    const QFont fine(families_, 7);
    line(painter, {start, body.bottom() + 29, body.right() - start - 182, 13}, trace_, fine, muted);
    line(painter, {body.right() - 178, body.bottom() + 29, 178, 13},
         QStringLiteral("PDF/A=not_validated · PDF/UA=unsupported"), fine, muted, true);
    painter.restore();
}

}  // namespace datalab::infrastructure
