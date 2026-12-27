#include "infrastructure/pdf_report_writer.h"

#include "domain/report_text_catalog.h"
#include "infrastructure/report_layout_cursor.h"
#include "infrastructure/report_painter.h"
#include "infrastructure/pdf_text_file.h"
#include "reporting/chart_adapter.h"
#include "reporting/chart_renderer.h"

#include <QDateTime>
#include <QCoreApplication>
#include <QTextLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QPageSize>
#include <QPageLayout>
#include <QPdfWriter>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <vector>

namespace datalab::infrastructure {
namespace {

QString tr_report(
    const std::string& text_id,
    const std::string& language_tag,
    std::vector<domain::MissingTranslation>* missing)
{
    return QString::fromStdString(
        domain::resolve_report_text(text_id, language_tag, missing).text);
}

QString template_display_name(
    domain::ReportTemplateKind kind,
    const std::string& language_tag,
    std::vector<domain::MissingTranslation>* missing)
{
    return QString::fromStdString(
        domain::localize_template_kind(kind, language_tag, missing));
}

QString evidence_level_text(
    const domain::ReportProfile& profile,
    const std::string& language_tag,
    std::vector<domain::MissingTranslation>* missing)
{
    if (profile.include_full_evidence_appendix) {
        return tr_report("report.evidence.audit", language_tag, missing);
    }
    if (profile.include_rule_evidence) {
        return tr_report("report.evidence.engineer", language_tag, missing);
    }
    return tr_report("report.evidence.customer", language_tag, missing);
}

QString display_cell_text(const std::string& raw)
{
    if (raw.empty()) {
        return QStringLiteral("—");
    }
    bool ok = false;
    const double value = QString::fromStdString(raw).toDouble(&ok);
    if (!ok) {
        return QString::fromStdString(raw);
    }
    if (std::isnan(value)) {
        return QStringLiteral("NaN");
    }
    if (std::isinf(value)) {
        return value > 0.0 ? QStringLiteral("+∞") : QStringLiteral("-∞");
    }
    return QString::fromStdString(raw);
}

QString apply_one_arg(const QString& pattern, const QString& arg)
{
    QString out = pattern;
    out.replace(QStringLiteral("%1"), arg);
    return out;
}

QString format_evidence_appendix_line(
    const domain::EvidenceRef& ref,
    const std::string& language_tag,
    std::vector<domain::MissingTranslation>* missing,
    bool include_row_count)
{
    return QString::fromStdString(domain::format_evidence_ref_display_line(
        ref, language_tag, include_row_count, missing));
}

using NextPage = std::function<bool()>;

class ReportBody final {
public:
    ReportBody(QPainter& painter, PdfTextFile* output, const domain::ReportDocument& document,
               const QStringList& family, NextPage next_page, QString* error_message)
        : painter(painter), writer(*painter.device()), output(output), document(document),
          family(family), next_page(std::move(next_page)), error_message(error_message),
          lang(document.profile.locale.language_tag), english(lang == "en" || lang.rfind("en-", 0) == 0),
          separator(english ? QStringLiteral(": ") : QStringLiteral("：")),
          page_rect(PdfPageFrame::body_rect()), cursor(page_rect, 4.0),
          body_font(family, 10), heading_font(family, 13, QFont::Bold)
    {
    }

    bool paint();

private:
    void note_text(const QString& text) { if (output) output->note_text(text); }
    void new_page();
    void ensure_space(double height);
    void draw_wrapped(const QString& text, const QFont& font, double indent = 0.0);
    void draw_long_block(const QString& text, const QFont& font, double indent);
    void paint_source();
    void paint_metadata();
    void paint_summary(const domain::ReportPageView& page_view);
    void paint_monitoring_metrics(const domain::InterpretationFacts& facts);
    void paint_section(const domain::InterpretationSection& section, bool conclusion);
    void paint_evidence(const domain::ReportPageView& page_view);
    bool paint_baseline(const domain::ReportPageView& page);
    bool paint_table(const domain::StatisticTable& table_block);
    bool paint_plot(const domain::PlotSpec& plot, bool monitoring);

    QPainter& painter;
    QPaintDevice& writer;
    PdfTextFile* output;
    const domain::ReportDocument& document;
    const QStringList& family;
    const NextPage next_page;
    QString* error_message;
    const std::string& lang;
    const bool english;
    const QString separator;
    const QRectF page_rect;
    ReportLayoutCursor cursor;
    const QFont body_font;
    const QFont heading_font;
    std::vector<domain::MissingTranslation> missing;
    bool page_error = false;
};

bool ReportBody::paint()
{
    paint_metadata();
    for (const auto& page : document.pages) {
        if (page_error) return false;
        paint_summary(page);
        if (page.source_page.facts.historical_t2 && !page.visible_tables.empty()) {
            if (!paint_baseline(page)) return false;
            paint_evidence(page);
            continue;
        }
        for (const auto& table : page.visible_tables) {
            if (page_error || !paint_table(table)) return false;
        }
        paint_evidence(page);
        const bool monitoring = page.source_page.facts.historical_t2 || page.source_page.facts.mean_shift;
        for (const auto& plot : page.visible_plots) {
            if (page_error || !paint_plot(plot, monitoring)) return false;
        }
    }
    return !page_error;
}

bool ReportBody::paint_baseline(const domain::ReportPageView& page)
{
    const auto& table = page.visible_tables.front();
    // Keep the chart beside its baseline summary, ahead of long per-row results.
    const bool pairs = table.headers.size() == 2 && table.rows.size() >= 6 && table.rows.size() <= 14
        && std::all_of(table.rows.begin(), table.rows.end(), [](const auto& row) { return row.size() == 2; });
    if (pairs) {
        auto summary = table;
        const auto half = (table.rows.size() + 1) / 2;
        summary.headers.insert(summary.headers.end(), table.headers.begin(), table.headers.end());
        summary.rows.resize(half);
        for (std::size_t i = 0; i < half; ++i) {
            auto& row = summary.rows[i];
            if (i + half < table.rows.size()) {
                const auto& right = table.rows[i + half];
                row.insert(row.end(), right.begin(), right.end());
            } else row.resize(4);
        }
        if (!paint_table(summary)) return false;
    } else if (!paint_table(table)) return false;
    for (const auto& plot : page.visible_plots)
        if (page_error || !paint_plot(plot, true)) return false;
    for (std::size_t i = 1; i < page.visible_tables.size(); ++i)
        if (page_error || !paint_table(page.visible_tables[i])) return false;
    return !page_error;
}

void ReportBody::new_page()
{
    if (page_error) return;
    if (!next_page()) {
        page_error = true;
        return;
    }
    cursor.new_page();
}

void ReportBody::ensure_space(double height)
{
    if (cursor.needs_page_break(height)) new_page();
}

void ReportBody::draw_wrapped(const QString& text, const QFont& font, double indent)
{
    if (page_error || text.isEmpty()) return;
    note_text(text);
    const double height = cursor.measure_text(text, font, &writer, indent);
    if (height > page_rect.height()) {
        draw_long_block(text, font, indent);
        return;
    }
    ensure_space(height);
    if (page_error) return;
    painter.setFont(font);
    painter.setPen(font.bold() ? QColor("#173c55") : QColor("#233748"));
    painter.drawText(
        QRectF(cursor.x() + indent, cursor.y(), page_rect.width() - indent, height),
        text, ReportLayoutCursor::text_options());
    cursor.advance(height);
}

// A long evidence line can span physical pages. Keep complete graphemes and
// explicit line breaks even for a single unbroken identifier or a CJK paragraph.
void ReportBody::draw_long_block(const QString& text, const QFont& font, double indent)
{
    auto paragraph = text;
    paragraph.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(paragraph, font, &writer);
    layout.setTextOption(ReportLayoutCursor::text_options());
    layout.beginLayout();
    while (!page_error) {
        auto row = layout.createLine();
        if (!row.isValid()) break;
        row.setLineWidth(page_rect.width() - indent);
        ensure_space(row.height());
        if (page_error) break;
        painter.setPen(QColor("#233748"));
        row.draw(&painter, {cursor.x() + indent, cursor.y()});
        cursor.advance(row.height());
    }
    layout.endLayout();
    cursor.advance(4.0);
}

void ReportBody::paint_source()
{
    const auto& origin = document.provenance;
    const auto source = QString::fromStdString(
        origin.source_path.empty() ? origin.source_dataset_id : origin.source_path);
    // The provenance records a UTC instant. Do not append a local zone name to
    // an unconverted ISO timestamp. The manifest keeps the profile's time zone.
    const auto generated = origin.generated_at_utc.empty()
        ? tr_report("report.unrecorded", lang, &missing)
        : QString::fromStdString(origin.generated_at_utc);
    const auto sample = QStringLiteral("N=") + QString::number(qulonglong(origin.row_count_n));
    const QString left = tr_report("report.source", lang, &missing);
    const QString right = tr_report("report.generated_at", lang, &missing) + QStringLiteral(" (UTC)");
    const QFont value_font(family, 10, QFont::DemiBold);
    const QFontMetricsF metric(value_font, &writer);
    if (metric.horizontalAdvance(source) > 304 || metric.horizontalAdvance(sample) > 106
        || metric.horizontalAdvance(generated) > 288 || source.contains(QLatin1Char('\n'))) {
        // The full source must stay searchable, even for long filesystem paths.
        draw_wrapped(left + separator + source, body_font);
        draw_wrapped(right + separator + generated + QStringLiteral("    ") + sample, body_font);
        return;
    }
    const double x = cursor.x();
    const double y = cursor.y();
    painter.fillRect(QRectF(x, y, page_rect.width(), 44), QColor("#eef4f8"));
    const auto field = [&](double start, double width, const QString& label, const QString& value) {
        note_text(label);
        note_text(value);
        painter.setPen(QColor("#496478"));
        painter.setFont(QFont(family, 8));
        painter.drawText(QRectF(start, y + 5, width, 14), Qt::AlignVCenter, label);
        painter.setPen(QColor("#163a54"));
        painter.setFont(value_font);
        painter.drawText(QRectF(start, y + 18, width, 21), Qt::AlignVCenter, value);
    };
    field(x + 12, 310, left, source);
    field(x + 344, 110, tr_report("header.row_count", lang, &missing), sample);
    field(x + 472, 294, right, generated);
    cursor.advance(51);
}

void ReportBody::paint_metadata()
{
    paint_source();
    const QFont details(family, 9);
    draw_wrapped(
        tr_report("report.template", lang, &missing) + separator
            + template_display_name(document.profile.template_kind, lang, &missing)
            + QStringLiteral("    ")
            + tr_report("report.language", lang, &missing) + separator
            + QString::fromStdString(document.profile.locale.language_tag)
            + QStringLiteral("    ")
            + tr_report("report.evidence_level", lang, &missing) + separator
            + evidence_level_text(document.profile, lang, &missing),
        details);
    draw_wrapped(
        tr_report("report.source_kind", lang, &missing) + separator
            + QString::fromStdString(document.provenance.source_kind)
            + QStringLiteral("    ")
            + tr_report("report.filter", lang, &missing) + separator
            + (document.provenance.filter_summary.empty()
                   ? tr_report("report.filter.none", lang, &missing)
                   : QString::fromStdString(document.provenance.filter_summary)),
        details);
    draw_wrapped(
        tr_report("report.software_version", lang, &missing) + separator
            + QString::fromStdString(document.provenance.software_version)
            + QStringLiteral("    ")
            + tr_report("report.algorithm_version", lang, &missing) + separator
            + (document.provenance.algorithm_version.empty()
                   ? tr_report("report.unrecorded", lang, &missing)
                   : QString::fromStdString(document.provenance.algorithm_version)),
        details);

    if (document.profile.include_import_plan) {
        draw_wrapped(
            tr_report("report.import_plan", lang, &missing) + separator
                + (document.provenance.import_plan_summary.empty()
                       ? tr_report("report.import_plan.worksheet_fallback", lang, &missing)
                       : QString::fromStdString(document.provenance.import_plan_summary)),
            details);
    }
    if (document.profile.include_source_hashes) {
        draw_wrapped(
            tr_report("report.input_hash", lang, &missing) + separator
                + QString::fromStdString(document.provenance.input_snapshot_hash),
            details);
        draw_wrapped(
            tr_report("report.facts_hash", lang, &missing) + separator
                + QString::fromStdString(document.provenance.facts_hash),
            details);
    }
    draw_wrapped(tr_report("report.pdfa_banner", lang, &missing), details);
    cursor.advance(5.0);

    if (!missing.empty()) {
        draw_wrapped(tr_report("diag.missing_translation", lang, nullptr), details);
    }

    if (document.pages.empty()) {
        draw_wrapped(tr_report("report.no_results", lang, &missing), details);
    }
}

void ReportBody::paint_monitoring_metrics(const domain::InterpretationFacts& facts)
{
    if (!facts.historical_t2 && !facts.mean_shift) return;
    ensure_space(72);
    if (page_error) return;
    const auto tile = [&](int index, const QString& label, const QString& value, bool alert = false) {
        const auto width = (page_rect.width() - 16) / 3;
        const auto x = cursor.x() + index * (width + 8);
        const auto y = cursor.y() + 3;
        note_text(label);
        note_text(value);
        const QColor accent(alert ? "#AA4025" : "#15696D");
        painter.fillRect(QRectF(x, y, width, 42), QColor(alert ? "#FEF1EA" : "#EAF5F4"));
        painter.fillRect(QRectF(x, y, 3, 42), accent);
        painter.setPen(QColor("#405C67"));
        painter.setFont(QFont(family, 8));
        painter.drawText(QRectF(x + 11, y + 4, width - 16, 13), Qt::AlignVCenter, label);
        painter.setPen(accent);
        painter.setFont(QFont(family, 12, QFont::Bold));
        painter.drawText(QRectF(x + 11, y + 17, width - 16, 22), Qt::AlignVCenter, value);
    };
    if (facts.historical_t2) {
        const auto& f = *facts.historical_t2;
        tile(0, english ? "Monitored rows" : "监控有效行数", QString::number(f.monitored_count));
        tile(1, english ? "Above UCL" : "超限行数", QString::number(f.alarm_count), f.alarm_count != 0);
        tile(2, english ? "Peak T²" : "最大 T²", QString::number(f.maximum, 'g', 9));
    } else {
        const auto& f = *facts.mean_shift;
        tile(0, english ? "Observations" : "有效观测数", QString::number(f.observation_count));
        tile(1, english ? "Mean shifts" : "均值变点数", QString::number(f.starts.size()));
        tile(2, english ? "First new segment starts at row" : "首个变点后的起始行",
             f.starts.empty() ? QStringLiteral("—") : QString::number(f.starts.front()));
    }
    cursor.advance(52);
}

void ReportBody::paint_summary(const domain::ReportPageView& page_view)
{
    const domain::OutputPage& page = page_view.source_page;
    ensure_space(80.0);
    draw_wrapped(QString::fromStdString(page.title), heading_font);
    if (page_view.show_parameter_summary) {
        draw_wrapped(
            QString::fromStdString(page.parameter_summary.rfind(page.method_name + "    ", 0) == 0
                ? page.parameter_summary : page.method_name + "    " + page.parameter_summary),
            body_font);
    } else {
        draw_wrapped(QString::fromStdString(page.method_name), body_font);
    }
    if (page_view.show_method_metadata) {
        draw_wrapped(
            tr_report("report.method_metadata", lang, &missing) + separator
                + QString::fromStdString(page.method_metadata.algorithm) + QStringLiteral(" @ ")
                + QString::fromStdString(page.method_metadata.version),
            body_font);
    }

    const auto& sections = page_view.visible_interpretation;
    const auto conclusion = tr_report("interp.section.conclusion", lang, &missing).toStdString();
    const auto is_error = [](const auto& item) {
        return item.severity == domain::DiagnosticMessage::Severity::error;
    };
    if (!sections.empty() && std::none_of(page.diagnostics.begin(), page.diagnostics.end(), is_error))
        paint_monitoring_metrics(page.facts);
    // In a customer summary, put results on the first page, unless an error
    // makes the original warning-first order essential.
    const bool lead = document.profile.template_kind == domain::ReportTemplateKind::customer
        && std::none_of(sections.begin(), sections.end(), is_error)
        && std::none_of(page.diagnostics.begin(), page.diagnostics.end(), is_error)
        && std::none_of(page_view.visible_diagnostics.begin(), page_view.visible_diagnostics.end(), is_error);
    if (lead) {
        for (const auto& section : sections) {
            if (section.heading == conclusion) paint_section(section, true);
        }
    }
    for (const auto& section : sections) {
        if (lead && section.heading == conclusion) continue;
        paint_section(section, section.heading == conclusion);
    }
    if (page_view.show_parameter_summary && (page.facts.historical_t2 || page.facts.mean_shift)
        && !page.computation_traces.empty()) {
        const auto& trace = page.computation_traces.front();
        std::string title = page.facts.historical_t2
            ? (english ? "Phase II upper limit" : "第二阶段控制上限")
            : (english ? "Segmentation objective" : "分段目标值");
        if (document.profile.include_formula_references && !page_view.show_evidence_appendix)
            title += " · " + tr_report("report.formula_references", lang, &missing).toStdString()
                + " " + trace.formula_id;
        paint_section({title, {trace.plain_formula + "    " + trace.substituted_text}}, false);
    }
}

void ReportBody::paint_section(const domain::InterpretationSection& section, bool conclusion)
{
    if (page_error) return;
    const auto heading = QString::fromStdString(section.heading);
    const QFont font(family, 11, QFont::Bold);
    const auto line = [](const std::string& bullet) {
        return QStringLiteral("• ") + QString::fromStdString(bullet);
    };
    const double indent = conclusion ? 9.0 : 0.0;
    const double title_height = cursor.measure_text(heading, font, &writer, indent);
    double reserve = title_height;
    for (const auto& bullet : section.bullets) {
        const auto height = cursor.measure_text(line(bullet), body_font, &writer, 8.0);
        if (reserve + height > page_rect.height()) break;
        reserve += height;
        if (!conclusion) break;
    }
    ensure_space(reserve);
    if (page_error) return;
    if (conclusion) {
        painter.fillRect(QRectF(cursor.x(), cursor.y(), 3, title_height - 3), QColor("#156588"));
    }
    draw_wrapped(heading, font, indent);
    for (const auto& bullet : section.bullets) {
        draw_wrapped(line(bullet), body_font, 8.0);
    }
}

void ReportBody::paint_evidence(const domain::ReportPageView& page_view)
{
    if (page_view.truncated_table_row_count > 0) {
        draw_wrapped(
            apply_one_arg(
                tr_report("report.table_truncated", lang, &missing),
                QString::number(static_cast<qulonglong>(page_view.truncated_table_row_count))),
            body_font);
    }

    // InterpretationService already quotes some diagnostics verbatim. Omit
    // only a proven duplicate in this physical report, never audit evidence.
    QSet<QString> bullets;
    for (const auto& section : page_view.visible_interpretation) {
        for (const auto& bullet : section.bullets) bullets.insert(QString::fromStdString(bullet));
    }
    const auto limitation = tr_report("interp.analysis_limitation_prefix", lang, &missing);
    const auto error = tr_report("interp.analysis_error_prefix", lang, &missing);
    for (const auto& diagnostic : page_view.visible_diagnostics) {
        const auto message = QString::fromStdString(diagnostic.message);
        if (bullets.contains(message)) continue;
        using Severity = domain::DiagnosticMessage::Severity;
        if (diagnostic.severity == Severity::warning
            && bullets.contains(apply_one_arg(limitation, message))) continue;
        if (diagnostic.severity == Severity::error
            && bullets.contains(apply_one_arg(error, message))) continue;
        draw_wrapped(QStringLiteral("• ") + message, body_font, 8.0);
    }

    if (document.profile.include_rule_evidence) {
        for (const domain::RuleEvidence& rule : page_view.visible_rules) {
            QStringList row_ids;
            for (domain::RowId row : rule.related_rows) {
                row_ids.append(QString::number(static_cast<qulonglong>(row)));
            }
            draw_wrapped(
                tr_report("report.rule_line", lang, &missing) + QStringLiteral(" ")
                    + QString::fromStdString(rule.id.empty() ? rule.name : rule.id)
                    + QStringLiteral(" [") + QString::fromStdString(rule.status)
                    + QStringLiteral("] ")
                    + tr_report("report.threshold", lang, &missing) + QStringLiteral("=")
                    + QString::fromStdString(rule.threshold) + QStringLiteral(" ")
                    + tr_report("report.anomaly_rows", lang, &missing) + QStringLiteral("=")
                    + (row_ids.isEmpty() ? tr_report("report.no_row_id", lang, &missing)
                                         : row_ids.join(QLatin1Char(',')))
                    + separator + QString::fromStdString(rule.message),
                body_font,
                8.0);
        }
    }

    if (document.profile.include_formula_references && !page_view.show_evidence_appendix) {
        // Engineer summary: formula refs only (not full evidence dump).
        bool drew_heading = false;
        for (const domain::EvidenceRef& ref : page_view.visible_evidence) {
            if (ref.kind != domain::EvidenceKind::formula_reference) {
                continue;
            }
            const auto& page = page_view.source_page;
            if (page_view.show_parameter_summary && (page.facts.historical_t2 || page.facts.mean_shift)
                && !page.computation_traces.empty()
                && ref.formula_ref_id == page.computation_traces.front().formula_id) continue;
            if (!drew_heading) {
                draw_wrapped(
                    tr_report("report.formula_references", lang, &missing),
                    QFont(family, 11, QFont::Bold));
                drew_heading = true;
            }
            draw_wrapped(
                format_evidence_appendix_line(ref, lang, &missing, false),
                body_font,
                8.0);
        }
    }

    if (page_view.show_evidence_appendix) {
        draw_wrapped(
            tr_report("report.evidence_appendix", lang, &missing),
            QFont(family, 11, QFont::Bold));
        for (const domain::EvidenceRef& ref : page_view.visible_evidence) {
            draw_wrapped(
                format_evidence_appendix_line(ref, lang, &missing, true),
                body_font,
                8.0);
        }
        if (page_view.truncated_evidence_count > 0) {
            draw_wrapped(
                apply_one_arg(
                    tr_report("report.evidence_truncated", lang, &missing),
                    QString::number(
                        static_cast<qulonglong>(page_view.truncated_evidence_count))),
                body_font);
        }
    }
}

bool ReportBody::paint_table(const domain::StatisticTable& table_block)
{
    const QString table_title = QString::fromStdString(table_block.title);
    const QFont table_font(family, 11, QFont::Bold);
    const QFont header_font(family, 9, QFont::Bold);
    const QFont cell_font(family, 9);
    auto column_widths = ReportPainter::measure_column_widths(
        table_block.headers, table_block.rows, header_font, cell_font, page_rect.width(), &writer);
    const double total = std::accumulate(column_widths.begin(), column_widths.end(), 0.0);
    if (!column_widths.empty() && total < page_rect.width()) {
        const double extra = (page_rect.width() - total) / column_widths.size();
        for (auto& width : column_widths) width += extra;
    }
    const auto measure_row = [&](const std::vector<std::string>& row, bool header) {
        const auto& font = header ? header_font : cell_font;
        double height = header ? 23.0 : 20.0;
        for (std::size_t column = 0; column < column_widths.size(); ++column) {
            const double width = column_widths[column] - 8.0;
            if (width <= 0) {
                return page_rect.height() + 1.0;
            }
            const QString text = header ? QString::fromStdString(row[column])
                : column < row.size() ? display_cell_text(row[column]) : QStringLiteral("—");
            const auto lines = ReportLayoutCursor::wrapped_height(text, font, &writer, width);
            height = std::max(height, lines + 8.0);
        }
        return height;
    };
    const double header_height = measure_row(table_block.headers, true);
    std::vector<double> row_heights;
    row_heights.reserve(table_block.rows.size());
    double tallest = 0.0;
    for (const auto& row : table_block.rows) {
        row_heights.push_back(measure_row(row, false));
        tallest = std::max(tallest, row_heights.back());
    }
    if (header_height + tallest > page_rect.height()) {
        if (error_message) {
            *error_message = QCoreApplication::translate("DataLabUi",
                "表格“%1”的表头或单行超出页面。请减少列数或缩短文字后再导出。")
                                 .arg(QString::fromStdString(table_block.title));
        }
        return false;
    }
    // Prefer a whole table for short summaries. In a longer table keep
    // the last row and its explanatory notes together where possible.
    const QFont note_font(family, 9);
    double notes_height = 0.0;
    for (const auto& note : table_block.footnotes) {
        if (!note.empty()) {
            notes_height += cursor.measure_text(QString::fromStdString(note), note_font, &writer, 8.0);
        }
    }
    const bool reserve_notes = !row_heights.empty()
        && header_height + row_heights.back() + notes_height <= page_rect.height();
    const double first_row = row_heights.empty() ? 0.0 : row_heights.front();
    const double start_height = cursor.measure_text(table_title, table_font, &writer, 0.0)
        + header_height + first_row;
    double full_height = start_height - first_row + notes_height;
    for (const double row_height : row_heights) full_height += row_height;
    if (full_height <= page_rect.height()) ensure_space(full_height);
    else if (start_height <= page_rect.height()) ensure_space(start_height);
    draw_wrapped(table_title, table_font);
    const auto paint_header_row = [&] {
        if (page_error) return;
        painter.setFont(header_font);
        double x = page_rect.left();
        for (std::size_t column = 0; column < table_block.headers.size(); ++column) {
            const QRectF cell(x, cursor.y(), column_widths[column], header_height);
            note_text(QString::fromStdString(table_block.headers[column]));
            painter.fillRect(cell, QColor("#e5eef4"));
            painter.setPen(QPen(QColor("#c7d6df"), 0.5));
            painter.drawRect(cell);
            painter.setPen(QColor("#163c55"));
            painter.drawText(
                cell.adjusted(4, 4, -4, -4),
                QString::fromStdString(table_block.headers[column]),
                ReportLayoutCursor::text_options(Qt::AlignLeft | Qt::AlignVCenter));
            x += column_widths[column];
        }
        cursor.advance(header_height);
        painter.setFont(cell_font);
    };
    ReportPainter::paint_paginated_table(
        table_block.rows.size(),
        header_height,
        [&](std::size_t row_index) {
            return row_heights[row_index]
                + (reserve_notes && row_index + 1 == row_heights.size() ? notes_height : 0.0);
        },
        [&](double needed) { return cursor.needs_page_break(needed); },
        [&] { new_page(); },
        paint_header_row,
        [&](std::size_t row_index) {
            if (page_error) return;
            const auto& row = table_block.rows[row_index];
            const bool alarm = (table_block.title == "逐行监控" || table_block.title == "Observation scores")
                && row.size() == 4 && (row.back() == "超限" || row.back() == "Above UCL");
            const double row_height = row_heights[row_index];
            double x = page_rect.left();
            for (std::size_t column = 0; column < table_block.headers.size(); ++column) {
                const QRectF cell(x, cursor.y(), column_widths[column], row_height);
                if (alarm) painter.fillRect(cell, QColor("#fef1ea"));
                else if (row_index % 2) painter.fillRect(cell, QColor("#f5f9fb"));
                painter.setPen(QPen(QColor("#d3dfe6"), 0.5));
                painter.drawRect(cell);
                painter.setPen(alarm ? QColor("#993511") : QColor("#223949"));
                const QString text = column < row.size()
                    ? display_cell_text(row[column])
                    : QStringLiteral("—");
                note_text(text);
                painter.drawText(
                    cell.adjusted(4, 4, -4, -4),
                    text, ReportLayoutCursor::text_options(Qt::AlignLeft | Qt::AlignVCenter));
                x += column_widths[column];
            }
            cursor.advance(row_height);
        });
    if (page_error) return false;
    for (const auto& footnote : table_block.footnotes) {
        if (!footnote.empty()) {
            draw_wrapped(QString::fromStdString(footnote), note_font, 8.0);
        }
    }
    cursor.advance(4.0);
    return !page_error;
}

bool ReportBody::paint_plot(const domain::PlotSpec& plot, bool monitoring)
{
    ChartModel chart_model = chart_model_from_plot(plot);
    chart_model.language_tag = lang;
    // The interactive renderer has room for a single subtitle line.
    // In a PDF, reserve a separate, searchable caption with the plot.
    for (const auto* text : {&chart_model.title, &chart_model.subtitle,
                             &chart_model.x_axis_title, &chart_model.y_axis_title,
                             &chart_model.center_label, &chart_model.center_style.label,
                             &chart_model.lower_style.label, &chart_model.upper_style.label}) {
        note_text(*text);
    }
    for (const auto* labels : {&chart_model.categories, &chart_model.box_labels,
                               &chart_model.point_labels, &chart_model.point_groups,
                               &chart_model.matrix_labels}) {
        for (const auto& text : *labels) {
            note_text(text);
        }
    }
    for (const auto& series : chart_model.series) {
        note_text(series.label);
    }
    const QString caption = chart_model.subtitle;
    chart_model.subtitle.clear();
    const QFont caption_font(family, 9);
    const double caption_height = caption.isEmpty() ? 0.0
        : ReportLayoutCursor::wrapped_height(caption, caption_font, &writer, page_rect.width()) + 6.0;
    constexpr double spacing = 10.0;
    const double limit = page_rect.height() - caption_height - spacing;
    const double remaining = page_rect.bottom() - cursor.y() - caption_height - spacing;
    const double share_threshold = monitoring ? 216.0 : 340.0;
    const double chart_height = std::min(410.0, remaining >= share_threshold ? remaining : limit);
    if (chart_height < 180.0) {
        if (error_message) {
            *error_message = QCoreApplication::translate("DataLabUi",
                "图注过长，无法与图形放在同一页。请缩短图注后再导出。");
        }
        return false;
    }
    const QRectF chart_bounds(page_rect.left(), 0.0, page_rect.width(), chart_height);
    const double aspect = monitoring
        ? std::clamp(page_rect.width() / chart_height, 16.0 / 9.0, 3.1) : 16.0 / 9.0;
    QRectF chart_rect = ReportPainter::contain(chart_bounds, aspect);
    ensure_space(chart_height + caption_height + spacing);
    if (page_error) return false;
    chart_rect.translate(0.0, cursor.y());
    painter.save();
    painter.setClipRect(chart_rect, Qt::IntersectClip);
    ChartRenderer::render(painter, chart_rect, chart_model);
    painter.restore();
    cursor.advance(chart_height);
    if (!caption.isEmpty()) {
        painter.setPen(QColor("#424c56"));
        painter.setFont(caption_font);
        painter.drawText(
            QRectF(page_rect.left(), cursor.y(), page_rect.width(), caption_height),
            caption, ReportLayoutCursor::text_options(Qt::AlignHCenter));
    }
    cursor.advance(caption_height + spacing);
    return !page_error;
}

constexpr qreal preview_scale = 1.5;

bool begin_preview_page(QImage& image, QPainter& painter)
{
    image = QImage(PdfPageFrame::page_size() * preview_scale, QImage::Format_RGB32);
    if (image.isNull()) return false;
    // Logical sizes are in PDF points at 72 dpi. The larger raster is only
    // for a sharp preview on high-density screens.
    image.setDotsPerMeterX(2835);
    image.setDotsPerMeterY(2835);
    image.fill(Qt::white);
    if (!painter.begin(&image)) return false;
    painter.scale(preview_scale, preview_scale);
    return true;
}

bool check_fonts(const PdfPageFrame& frame, QString* error)
{
    if (!frame.families().isEmpty()) return true;
    if (error) {
        *error = QCoreApplication::translate("DataLabUi", "没有可用的报告字体，请检查系统字体。");
    }
    return false;
}

}  // namespace

QImage PdfReportPreview::page_image(int index, const PdfReportStyle& style) const
{
    if (index < 0 || index >= bodies.size()) return {};
    QImage page = bodies.at(index);
    QPainter painter(&page);
    painter.scale(preview_scale, preview_scale);
    frame.paint(painter, style, index + 1);
    painter.end();
    return page;
}

PdfReportPreview PdfReportWriter::preview(const domain::ReportDocument& document)
{
    PdfReportPreview result;
    result.frame = PdfPageFrame::for_document(document);
    if (!check_fonts(result.frame, &result.error)) return result;

    QImage page;
    QPainter painter;
    const auto next = [&] {
        painter.end();
        result.bodies.append(std::move(page));
        if (result.bodies.size() >= PdfReportPreview::kPageLimit) {
            result.more = true;
            return false;
        }
        return begin_preview_page(page, painter);
    };
    const bool ok = begin_preview_page(page, painter)
        && ReportBody(painter, nullptr, document, result.frame.families(), next, &result.error).paint();
    if (painter.isActive()) painter.end();
    if (ok) {
        result.bodies.append(std::move(page));
    } else if (!result.more && result.error.isEmpty()) {
        result.error = QCoreApplication::translate("DataLabUi", "无法生成页面预览。");
    }
    return result;
}

bool PdfReportWriter::write_document(
    const QString& file_path, const domain::ReportDocument& document,
    QString* error_message, const PdfReportStyle& style)
{
    if (error_message) error_message->clear();
    if (!validate_pdf_style(style, error_message)) return false;
    const auto frame = PdfPageFrame::for_document(document);
    if (!check_fonts(frame, error_message)) return false;
    PdfTextFile output(file_path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error_message) *error_message = output.errorString();
        return false;
    }
    QPdfWriter writer(&output);
    writer.setResolution(72);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setPageMargins(QMarginsF(), QPageLayout::Point);
    QString title = frame.title(style);
    if (!document.provenance.report_id.empty()) {
        title += QStringLiteral(" [%1]").arg(QString::fromStdString(document.provenance.report_id));
    }
    writer.setTitle(title);
    writer.setCreator(QString::fromStdString(
        document.software_version.empty() ? "DataLab" : document.software_version));

    QPainter painter(&writer);
    if (!painter.isActive()) {
        if (error_message) *error_message = QCoreApplication::translate("DataLabUi", "无法创建 PDF 报告。");
        return false;
    }
    int page = 1;
    frame.paint(painter, style, page, &output);
    const auto next = [&] {
        if (!writer.newPage()) return false;
        frame.paint(painter, style, ++page, &output);
        return true;
    };
    const bool ok = ReportBody(painter, &output, document, frame.families(), next, error_message).paint();
    if (!painter.end() || !ok || !output.flush() || output.error() != QFileDevice::NoError) {
        if (error_message && error_message->isEmpty()) {
            *error_message = QCoreApplication::translate(
                "DataLabUi", "PDF 分页或写入未完成，请检查保存位置和可用空间。");
        }
        return false;
    }
    return true;
}

bool PdfReportWriter::write(
    const QString& file_path,
    const domain::DataTable& table,
    const std::vector<domain::OutputPage>& pages,
    QString* error_message)
{
    domain::ReportProfile profile =
        domain::make_report_profile(domain::ReportTemplateKind::engineer);
    domain::ReportDocument document;
    document.schema_version = 1;
    document.profile = profile;
    document.software_version = "DataLab";
    document.provenance.source_path = table.source_path;
    document.provenance.source_dataset_id = table.import_metadata.dataset_id.empty()
        ? table.name
        : table.import_metadata.dataset_id;
    document.provenance.source_kind = "worksheet_snapshot";
    document.provenance.row_count_n = table.rows.size();
    document.provenance.column_count = table.columns.size();
    document.provenance.filter_summary = table.import_metadata.filter_summary;
    document.provenance.generated_at_utc =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    document.provenance.software_version = "DataLab";

    for (const domain::OutputPage& page : pages) {
        domain::ReportPageView view;
        view.source_page = page;
        view.visible_interpretation = page.interpretation;
        view.visible_tables = page.tables;
        view.visible_plots = page.plots;
        view.visible_diagnostics = page.diagnostics;
        view.show_parameter_summary = true;
        view.show_method_metadata = true;
        document.pages.push_back(std::move(view));
    }
    return write_document(file_path, document, error_message);
}

}  // namespace datalab::infrastructure
