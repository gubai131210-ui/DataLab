#include "infrastructure/pdf_report_writer.h"

#include "domain/report_text_catalog.h"
#include "infrastructure/report_layout_cursor.h"
#include "infrastructure/report_painter.h"
#include "infrastructure/pdf_text_file.h"
#include "reporting/chart_adapter.h"
#include "reporting/chart_renderer.h"

#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPageSize>
#include <QPageLayout>
#include <QPdfWriter>
#include <QStringList>

#include <algorithm>
#include <cmath>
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

bool write_with_document(
    const QString& file_path,
    const domain::ReportDocument& document,
    QString* error_message)
{
    std::vector<domain::MissingTranslation> missing;
    const std::string lang = document.profile.locale.language_tag;
    const bool english = lang == "en" || lang.rfind("en-", 0) == 0;
    const QString separator = english ? QStringLiteral(": ") : QStringLiteral("：");

    const auto families = QFontDatabase::families();
    if (families.isEmpty()) {
        if (error_message) {
            *error_message = QStringLiteral("没有可用的报告字体，无法导出 PDF。请检查系统字体或 Qt 字体目录。");
        }
        return false;
    }
    // Prefer the platform UI font for Latin identifiers and digits. Keep a
    // Chinese fallback in the same font request for mixed-script labels.
    QStringList family;
    const auto append_family = [&](const QString& name) {
        if (families.contains(name) && !family.contains(name)) {
            family.append(name);
        }
    };
    append_family(QStringLiteral("Segoe UI"));
    append_family(QStringLiteral("Microsoft YaHei"));
    append_family(QStringLiteral("Noto Sans SC"));
    append_family(QStringLiteral("Noto Sans CJK SC"));
    append_family(QStringLiteral("SimSun"));
    append_family(QFontDatabase::systemFont(QFontDatabase::GeneralFont).family());
    if (family.isEmpty()) {
        family.append(families.front());
    }

    PdfTextFile output(file_path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error_message) {
            *error_message = output.errorString();
        }
        return false;
    }
    QPdfWriter writer(&output);
    writer.setResolution(72);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    const QString report_title = tr_report("report.title", lang, &missing)
        + (document.provenance.report_id.empty()
               ? QString()
               : QStringLiteral(" [")
                   + QString::fromStdString(document.provenance.report_id)
                   + QLatin1Char(']'));
    writer.setTitle(report_title);
    writer.setCreator(QString::fromStdString(
        document.software_version.empty() ? "DataLab" : document.software_version));
    // Qt QPdfWriter does not make DataLab PDF/A or PDF/UA compliant by setting metadata.
    QPainter painter(&writer);
    if (!painter.isActive()) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("无法创建 PDF 报告。");
        }
        return false;
    }

    const QRectF page_rect(90.0, 100.0, writer.width() - 180.0, writer.height() - 190.0);
    ReportLayoutCursor cursor(page_rect, 8.0);
    const QFont body_font(family, 10);
    const QFont heading_font(family, 13, QFont::Bold);
    const QFont title_font(family, 18, QFont::Bold);

    output.note_text(QString::fromStdString(document.provenance.report_id));
    output.note_text(QString::fromStdString(document.profile.profile_id));
    const auto draw_header = [&] {
        painter.setFont(QFont(family, 8));
        painter.setPen(QColor("#68737d"));
        painter.drawText(
            QRectF(90.0, 48.0, writer.width() - 180.0, 36.0),
            Qt::TextWordWrap,
            QStringLiteral("report_id=%1  template=%2@%3  locale=%4  facts_hash=%5")
                .arg(QString::fromStdString(document.provenance.report_id))
                .arg(QString::fromStdString(
                    document.profile.profile_id.empty()
                        ? domain::report_template_kind_id(document.profile.template_kind)
                        : document.profile.profile_id))
                .arg(QString::fromStdString(document.profile.template_version))
                .arg(QString::fromStdString(document.profile.locale.language_tag))
                .arg(QString::fromStdString(document.provenance.facts_hash)));
    };
    const auto draw_footer = [&] {
        painter.setFont(QFont(family, 8));
        painter.setPen(QColor("#68737d"));
        painter.drawText(
            QRectF(90.0, writer.height() - 65.0, writer.width() - 180.0, 20.0),
            Qt::AlignCenter,
            tr_report("report.footer", lang, &missing)
                + QStringLiteral(" · ")
                + template_display_name(document.profile.template_kind, lang, &missing)
                + QStringLiteral(" · ")
                + apply_one_arg(
                      tr_report("report.page", lang, &missing),
                      QString::number(cursor.page_number()))
                + QStringLiteral(" · PDF/A=not_validated · PDF/UA=unsupported"));
    };
    bool page_error = false;
    const auto new_page = [&] {
        draw_footer();
        if (!writer.newPage()) {
            page_error = true;
        }
        cursor.new_page();
        draw_header();
    };
    const auto ensure_space = [&](double height) {
        if (cursor.needs_page_break(height)) {
            new_page();
        }
    };
    const auto draw_wrapped = [&](const QString& text, const QFont& font, double indent = 0.0) {
        output.note_text(text);
        const double height = cursor.measure_text(text, font, &writer, indent);
        ensure_space(height);
        painter.setFont(font);
        painter.setPen(Qt::black);
        painter.drawText(
            QRectF(cursor.x() + indent, cursor.y(), page_rect.width() - indent, height),
            Qt::TextWordWrap,
            text);
        cursor.advance(height);
    };

    draw_header();
    draw_wrapped(tr_report("report.title", lang, &missing), title_font);
    draw_wrapped(
        tr_report("report.template", lang, &missing) + separator
            + template_display_name(document.profile.template_kind, lang, &missing)
            + QStringLiteral("    ")
            + tr_report("report.language", lang, &missing) + separator
            + QString::fromStdString(document.profile.locale.language_tag)
            + QStringLiteral("    ")
            + tr_report("report.evidence_level", lang, &missing) + separator
            + evidence_level_text(document.profile, lang, &missing),
        body_font);
    draw_wrapped(
        tr_report("report.generated_at", lang, &missing) + separator
            + QString::fromStdString(domain::format_report_datetime_utc(
                  document.provenance.generated_at_utc.empty()
                      ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString()
                      : document.provenance.generated_at_utc,
                  document.profile.locale)),
        body_font);
    draw_wrapped(
        tr_report("report.source", lang, &missing) + separator
            + QString::fromStdString(
                document.provenance.source_path.empty() ? document.provenance.source_dataset_id
                                                        : document.provenance.source_path),
        body_font);
    draw_wrapped(
        tr_report("report.source_kind", lang, &missing) + separator
            + QString::fromStdString(document.provenance.source_kind)
            + QStringLiteral("    N=")
            + QString::number(static_cast<qulonglong>(document.provenance.row_count_n))
            + QStringLiteral("    ")
            + tr_report("report.filter", lang, &missing) + separator
            + (document.provenance.filter_summary.empty()
                   ? tr_report("report.filter.none", lang, &missing)
                   : QString::fromStdString(document.provenance.filter_summary)),
        body_font);
    draw_wrapped(
        tr_report("report.software_version", lang, &missing) + separator
            + QString::fromStdString(document.provenance.software_version)
            + QStringLiteral("    ")
            + tr_report("report.algorithm_version", lang, &missing) + separator
            + (document.provenance.algorithm_version.empty()
                   ? tr_report("report.unrecorded", lang, &missing)
                   : QString::fromStdString(document.provenance.algorithm_version)),
        body_font);

    if (document.profile.include_import_plan) {
        draw_wrapped(
            tr_report("report.import_plan", lang, &missing) + separator
                + (document.provenance.import_plan_summary.empty()
                       ? tr_report("report.import_plan.worksheet_fallback", lang, &missing)
                       : QString::fromStdString(document.provenance.import_plan_summary)),
            body_font);
    }
    if (document.profile.include_source_hashes) {
        draw_wrapped(
            tr_report("report.input_hash", lang, &missing) + separator
                + QString::fromStdString(document.provenance.input_snapshot_hash),
            body_font);
        draw_wrapped(
            tr_report("report.facts_hash", lang, &missing) + separator
                + QString::fromStdString(document.provenance.facts_hash),
            body_font);
    }
    draw_wrapped(tr_report("report.pdfa_banner", lang, &missing), body_font);

    if (!missing.empty()) {
        draw_wrapped(tr_report("diag.missing_translation", lang, nullptr), body_font);
    }

    if (document.pages.empty()) {
        draw_wrapped(tr_report("report.no_results", lang, &missing), body_font);
    }

    for (const domain::ReportPageView& page_view : document.pages) {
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

        for (const auto& section : page_view.visible_interpretation) {
            draw_wrapped(
                english ? QString::fromStdString(section.heading)
                        : QStringLiteral("【") + QString::fromStdString(section.heading) + QStringLiteral("】"),
                QFont(family, 11, QFont::Bold));
            for (const auto& bullet : section.bullets) {
                draw_wrapped(QStringLiteral("• ") + QString::fromStdString(bullet), body_font, 8.0);
            }
        }

        for (const auto& table_block : page_view.visible_tables) {
            const QString table_title = QString::fromStdString(table_block.title);
            const QFont table_font(family, 11, QFont::Bold);
            const QFont header_font(family, 8, QFont::Bold);
            const QFont cell_font(family, 8);
            QFontMetrics cell_metrics(cell_font, &writer);
            const std::vector<double> column_widths = ReportPainter::measure_column_widths(
                table_block.headers, table_block.rows, header_font, cell_font, page_rect.width(), &writer);
            const QFontMetrics header_metrics(header_font, &writer);
            const auto measure_row = [&](const std::vector<std::string>& row, bool header) {
                const auto& metrics = header ? header_metrics : cell_metrics;
                double height = header ? 32.0 : 24.0;
                for (std::size_t column = 0; column < column_widths.size(); ++column) {
                    const int width = static_cast<int>(column_widths[column] - 8.0);
                    if (width <= 0) {
                        return page_rect.height() + 1.0;
                    }
                    const QString text = header ? QString::fromStdString(row[column])
                        : column < row.size() ? display_cell_text(row[column]) : QStringLiteral("—");
                    const auto bounds = metrics.boundingRect(
                        QRect(0, 0, width, 1000), Qt::TextWordWrap | Qt::TextWrapAnywhere, text);
                    height = std::max(height, bounds.height() + 8.0);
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
                    *error_message = QStringLiteral("表格“%1”的表头或单行超出页面。请减少列数或缩短文字后再导出。")
                                         .arg(QString::fromStdString(table_block.title));
                }
                painter.end();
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
            if (notes_height > 0.0 && full_height <= page_rect.height()) ensure_space(full_height);
            else if (start_height <= page_rect.height()) ensure_space(start_height);
            draw_wrapped(table_title, table_font);
            const auto paint_header_row = [&] {
                painter.setPen(Qt::black);
                painter.setFont(header_font);
                double x = page_rect.left();
                for (std::size_t column = 0; column < table_block.headers.size(); ++column) {
                    const QRectF cell(x, cursor.y(), column_widths[column], header_height);
                    output.note_text(QString::fromStdString(table_block.headers[column]));
                    painter.fillRect(cell, QColor("#e8f0f7"));
                    painter.drawRect(cell);
                    painter.drawText(
                        cell.adjusted(4, 4, -4, -4),
                        Qt::TextWordWrap | Qt::TextWrapAnywhere | Qt::AlignVCenter,
                        QString::fromStdString(table_block.headers[column]));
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
                    const auto& row = table_block.rows[row_index];
                    const double row_height = row_heights[row_index];
                    double x = page_rect.left();
                    for (std::size_t column = 0; column < table_block.headers.size(); ++column) {
                        const QRectF cell(x, cursor.y(), column_widths[column], row_height);
                        painter.drawRect(cell);
                        const QString text = column < row.size()
                            ? display_cell_text(row[column])
                            : QStringLiteral("—");
                        output.note_text(text);
                        painter.drawText(
                            cell.adjusted(4, 4, -4, -4),
                            Qt::TextWordWrap | Qt::TextWrapAnywhere | Qt::AlignVCenter,
                            text);
                        x += column_widths[column];
                    }
                    cursor.advance(row_height);
                });
            for (const auto& footnote : table_block.footnotes) {
                if (!footnote.empty()) {
                    draw_wrapped(QString::fromStdString(footnote), note_font, 8.0);
                }
            }
        }
        if (page_view.truncated_table_row_count > 0) {
            draw_wrapped(
                apply_one_arg(
                    tr_report("report.table_truncated", lang, &missing),
                    QString::number(static_cast<qulonglong>(page_view.truncated_table_row_count))),
                body_font);
        }

        for (const auto& diagnostic : page_view.visible_diagnostics) {
            draw_wrapped(
                QStringLiteral("• ") + QString::fromStdString(diagnostic.message), body_font, 8.0);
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

        for (const auto& plot : page_view.visible_plots) {
            ChartModel chart_model = chart_model_from_plot(plot);
            chart_model.language_tag = lang;
            // The interactive renderer has room for a single subtitle line.
            // In a PDF, reserve a separate, searchable caption with the plot.
            for (const auto* text : {&chart_model.title, &chart_model.subtitle,
                                     &chart_model.x_axis_title, &chart_model.y_axis_title,
                                     &chart_model.center_label, &chart_model.center_style.label,
                                     &chart_model.lower_style.label, &chart_model.upper_style.label}) {
                output.note_text(*text);
            }
            for (const auto* labels : {&chart_model.categories, &chart_model.box_labels,
                                       &chart_model.point_labels, &chart_model.point_groups,
                                       &chart_model.matrix_labels}) {
                for (const auto& text : *labels) {
                    output.note_text(text);
                }
            }
            for (const auto& series : chart_model.series) {
                output.note_text(series.label);
            }
            const QString caption = chart_model.subtitle;
            chart_model.subtitle.clear();
            const QFont caption_font(family, 9);
            constexpr int caption_flags = Qt::TextWordWrap | Qt::TextWrapAnywhere;
            const double caption_height = caption.isEmpty() ? 0.0
                : QFontMetricsF(caption_font, &writer).boundingRect(
                      QRectF(0.0, 0.0, page_rect.width(), 100000.0),
                      caption_flags, caption).height() + 6.0;
            constexpr double spacing = 10.0;
            const double chart_height =
                std::min(340.0, page_rect.height() - caption_height - spacing);
            if (chart_height < 180.0) {
                if (error_message) {
                    *error_message = QStringLiteral("图注过长，无法与图形放在同一页。请缩短图注后再导出。");
                }
                painter.end();
                return false;
            }
            const QRectF chart_bounds(page_rect.left(), 0.0, page_rect.width(), chart_height);
            QRectF chart_rect = ReportPainter::contain(chart_bounds, 16.0 / 9.0);
            ensure_space(chart_height + caption_height + spacing);
            chart_rect.translate(0.0, cursor.y());
            ChartRenderer::render(painter, chart_rect, chart_model);
            cursor.advance(chart_height);
            if (!caption.isEmpty()) {
                painter.setPen(QColor("#424c56"));
                painter.setFont(caption_font);
                painter.drawText(
                    QRectF(page_rect.left(), cursor.y(), page_rect.width(), caption_height),
                    caption_flags | Qt::AlignHCenter, caption);
            }
            cursor.advance(caption_height + spacing);
        }
    }

    draw_footer();
    if (!painter.end() || page_error || !output.flush() || output.error() != QFileDevice::NoError) {
        if (error_message) {
            *error_message = QStringLiteral("PDF 分页或写入未完成，请检查保存位置和可用空间。");
        }
        return false;
    }
    return true;
}

}  // namespace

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
    return write_with_document(file_path, document, error_message);
}

bool PdfReportWriter::write_document(
    const QString& file_path,
    const domain::ReportDocument& document,
    QString* error_message)
{
    return write_with_document(file_path, document, error_message);
}

}  // namespace datalab::infrastructure
