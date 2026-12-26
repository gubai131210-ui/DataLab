#include "pdf_branding_sample.h"

#include "application/report_export_service.h"
#include "infrastructure/pdf_report_writer.h"
#include "infrastructure/report_export_writer.h"
#include "infrastructure/report_serialization.h"
#include "ui/pdf_style_editor.h"
#include "ui/report_preview_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QMimeData>
#include <QMessageBox>
#include <QTimer>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTranslator>
#include <QtTest/QtTest>
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#endif

using namespace datalab;
using namespace datalab::infrastructure;
using domain::ReportTemplateKind;

namespace {

bool write_bytes(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray read_bytes(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll();
}

QImage make_logo()
{
    QImage image(768, 256, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter pen(&image);
    pen.setRenderHint(QPainter::Antialiasing);
    pen.setPen(Qt::NoPen);
    pen.setBrush(QColor("#123854"));
    pen.drawRoundedRect(QRectF(4, 21, 214, 214), 48, 48);
    for (int i = 0; i < 3; ++i) {
        pen.setBrush(i == 2 ? QColor("#4be3c5") : QColor("#f1fcff"));
        pen.drawRoundedRect(QRectF(48 + i * 48, 126 - i * 32, 30, 60 + i * 32), 10, 10);
    }
    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(136);
    font.setBold(true);
    pen.setFont(font);
    pen.setPen(QColor("#123854"));
    pen.drawText(QRectF(240, 0, 527, 256), Qt::AlignCenter, QStringLiteral("DataLab"));
    pen.end();
    return image;
}

const QByteArray icon_svg =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 48 48'>"
    "<circle cx='24' cy='24' r='23' fill='#08796f'/>"
    "<path d='M10 30 L18 22 L26 27 L38 14' stroke='#ffffff' stroke-width='4' fill='none'/>"
    "</svg>";

PdfReportStyle sample_style(bool english)
{
    PdfReportStyle style;
    style.organization = english ? QStringLiteral("Sample Manufacturing  /  Quality Lab")
                                 : QStringLiteral("示例制造有限公司  /  质量工程部");
    style.title = english ? QStringLiteral("Shaft diameter · Process capability")
                          : QStringLiteral("轴径过程能力分析报告");
    style.reference = QStringLiteral("QA-2026-007");
    style.footer = english ? QStringLiteral("Synthetic data   /   For layout review only")
                           : QStringLiteral("模拟数据   /   仅供版式评审");
    style.accent = QColor("#08796f");
    style.logo = make_logo();
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("图标.svg"));
    if (directory.isValid() && write_bytes(path, icon_svg)) {
        load_pdf_image(path, PdfImageRole::icon, style.icon, nullptr);
    }
    return style;
}

domain::ReportDocument long_document(int rows)
{
    domain::ReportDocument doc;
    doc.profile = domain::make_report_profile(ReportTemplateKind::engineer);
    doc.profile.locale.language_tag = "en-US";
    doc.provenance.generated_at_utc = "2026-12-26T08:30:00Z";
    doc.provenance.source_path = "Shaft-07.csv";
    doc.provenance.report_id = "PDF-pagination";
    domain::ReportPageView view;
    view.source_page.title = "Worksheet summary";
    view.source_page.method_name = "Measurements";
    domain::StatisticTable table;
    table.title = "Diameter";
    table.headers = {"BatchID", "Diameter (mm)", "Note"};
    for (int i = 1; i <= rows; ++i) {
        table.rows.push_back({"Batch-" + std::to_string(1000 + i), "20.001", "Recorded"});
    }
    table.footnotes = {"Table-end-marker"};
    view.visible_tables.push_back(std::move(table));
    doc.pages.push_back(std::move(view));
    return doc;
}

QDir capture_directory()
{
    return QDir(qEnvironmentVariable("DATALAB_PDF_BRANDING_CAPTURE_DIR"));
}

bool capture_enabled()
{
    return !qEnvironmentVariableIsEmpty("DATALAB_PDF_BRANDING_CAPTURE_DIR");
}

void capture_pdf(const QString& path)
{
    if (!capture_enabled()) return;
    const auto dir = capture_directory();
    QVERIFY(dir.exists());
    const auto dest = dir.filePath(QFileInfo(path).fileName());
    QVERIFY2(QFile::copy(path, dest), qPrintable(dest));
}

domain::DataTable two_sensor_data()
{
    domain::DataTable table;
    table.columns = {"A", "B"};
    // The first row is incomplete. The ninth valid point is worksheet row 10.
    table.rows.push_back({"", "5"});
    for (int i = 0; i < 24; ++i) {
        table.rows.push_back({std::to_string(i == 8 ? 100 : i % 4),
                              std::to_string((i * 3) % 7)});
    }
    return table;
}

}  // namespace

class PdfBrandingTest final : public QObject {
    Q_OBJECT
private slots:
    void portable_style()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto path = folder.filePath(QStringLiteral("原始型号_内部.png"));
        auto source = make_logo().scaled(2304, 768);
        source.setText("Comment", "PRIVATE-METADATA");
        QVERIFY(source.save(path));
        auto style = sample_style(false);
        QVERIFY(!style.icon.isNull());
        QString error;
        QVERIFY2(load_pdf_image(path, PdfImageRole::logo, style.logo, &error), qPrintable(error));
        QCOMPARE(style.logo.size(), QSize(864, 288));
        QCOMPARE(style.logo.pixelColor(0, 0).alpha(), 0);
        QVERIFY(style.logo.textKeys().isEmpty());
        style.logo_on_right = true;
        style.first_page_only = true;
        const auto profile = folder.filePath(QStringLiteral("公司 样式.dlstyle"));
        QVERIFY2(save_pdf_style(profile, style, &error), qPrintable(error));
        QVERIFY(QFile::remove(path));
        const auto data = read_bytes(profile);
        QVERIFY(!data.contains(path.toUtf8()));
        QVERIFY(!data.contains("Shaft-07"));
        PdfReportStyle restored;
        QVERIFY2(load_pdf_style(profile, restored, &error), qPrintable(error));
        QCOMPARE(restored.organization, style.organization);
        QCOMPARE(restored.title, style.title);
        QCOMPARE(restored.reference, style.reference);
        QCOMPARE(restored.footer, style.footer);
        QCOMPARE(restored.accent, style.accent);
        QVERIFY(restored.logo_on_right && restored.first_page_only);
        QCOMPARE(restored.logo.size(), style.logo.size());
        QCOMPARE(restored.icon.size(), QSize(256, 256));
        QCOMPARE(restored.icon.pixelColor(128, 80), QColor("#08796f"));
        QVERIFY(restored.logo.textKeys().isEmpty());
        if (capture_enabled()) {
            QVERIFY(QFile::copy(profile, capture_directory().filePath("roundtrip.dlstyle")));
        }
    }

    void supported_rasters()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto raster = make_logo().scaled(128, 64);
        for (const char* extension : {"png", "jpg", "ico"}) {
            const auto path = folder.filePath(QStringLiteral("asset.") + extension);
            QVERIFY2(raster.save(path), extension);
            QImage image;
            QString error;
            QVERIFY2(load_pdf_image(path, PdfImageRole::icon, image, &error), qPrintable(error));
            QVERIFY(!image.isNull());
            QVERIFY(image.width() <= 256 && image.height() <= 256);
        }
    }

    void invalid_images_preserve_previous()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QImage logo = make_logo();
        const auto key = logo.cacheKey();
        QString error;
        const auto invalid = [&](const QString& path) {
            error.clear();
            QVERIFY(!load_pdf_image(path, PdfImageRole::logo, logo, &error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(logo.cacheKey(), key);
        };
        const auto path = folder.filePath("image.png");
        invalid(path);
        for (const auto& bytes : {QByteArray(), QByteArray("not an image"), icon_svg,
                                  QByteArray(8 * 1024 * 1024 + 1, 'x')}) {
            QVERIFY(write_bytes(path, bytes));
            invalid(path);
        }
        QImage blank(200, 200, QImage::Format_ARGB32);
        blank.fill(Qt::transparent);
        QVERIFY(blank.save(path));
        invalid(path);
        QImage wide(8193, 10, QImage::Format_RGB32);
        wide.fill(Qt::green);
        QVERIFY(wide.save(path));
        invalid(path);
        const auto svg = folder.filePath("image.svg");
        for (const auto& data : {QByteArray("<svg>"), QByteArray("<svg><image href='x'/></svg>"),
                                 QByteArray("<svg><rect width='8' height='8' fill='url(x)'/></svg>"),
                                 QByteArray("<svg><animate attributeName='x'/></svg>"),
                                 QByteArray(512 * 1024 + 1, 'x')}) {
            QVERIFY(write_bytes(svg, data));
            invalid(svg);
        }
    }

    void invalid_styles_are_atomic()
    {
        QTemporaryDir folder;
        const auto path = folder.filePath("quality.dlstyle");
        auto current = sample_style(true);
        QString error;
        QVERIFY(save_pdf_style(path, current, &error));
        const auto bytes = read_bytes(path);
        auto invalid = current;
        invalid.title = QString(PdfReportStyle::kTitleLength + 1, 'W');
        QVERIFY(!save_pdf_style(path, invalid, &error));
        QCOMPARE(read_bytes(path), bytes);
        invalid = current;
        invalid.logo = QImage(16, 8, QImage::Format_RGBA8888);
        invalid.logo.fill(Qt::transparent);
        QVERIFY(!save_pdf_style(path, invalid, &error));
        QCOMPARE(read_bytes(path), bytes);
        for (const char* key : {"version", "type", "logoPng", "iconPng", "title", "accent",
                                "firstPageOnly", "logoOnRight"}) {
            auto obj = QJsonDocument::fromJson(bytes).object();
            obj.insert(key, QStringLiteral("invalid\nvalue"));
            QVERIFY(write_bytes(path, QJsonDocument(obj).toJson()));
            QVERIFY(!load_pdf_style(path, current, &error));
            QCOMPARE(current.reference, QStringLiteral("QA-2026-007"));
            QVERIFY(!current.logo.isNull());
        }
        auto manifest = application::build_export_manifest(long_document(2),
            application::make_report_export_paths("rejected.pdf"));
        const auto pdf = folder.filePath("rejected.pdf");
        const auto result = export_report_package(pdf, long_document(2), manifest, {}, invalid);
        QVERIFY(!result.ok);
        QVERIFY(!QFile::exists(pdf));
        QVERIFY(!QFile::exists(pdf + ".tmp"));
        QVERIFY(!QFile::exists(result.manifest_path));
        QVERIFY(!QFile::exists(result.audit_json_path));
    }

    void overwrite_failure_preserves_existing_package()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto doc = long_document(4);
        const auto path = folder.filePath(QStringLiteral("校验报告.pdf"));
        const auto audit = folder.filePath(QStringLiteral("校验报告.audit.json"));
        const auto manifest_path = folder.filePath(QStringLiteral("校验报告.manifest.json"));
        const auto manifest = application::build_export_manifest(
            doc, application::make_report_export_paths("校验报告.pdf"));
        QVERIFY(write_bytes(path, "old pdf"));
        QVERIFY(write_bytes(audit, "old audit"));
        QVERIFY(write_bytes(path + ".tmp", "unrelated"));
        QVERIFY(QDir().mkdir(manifest_path));
        const auto blocked = export_report_package(path, doc, manifest);
        QVERIFY(!blocked.ok);
        QCOMPARE(read_bytes(path), QByteArray("old pdf"));
        QCOMPARE(read_bytes(audit), QByteArray("old audit"));
        QCOMPARE(read_bytes(path + ".tmp"), QByteArray("unrelated"));
        QVERIFY(QDir().rmdir(manifest_path));
        QVERIFY(write_bytes(manifest_path, "old manifest"));
        const auto missing = export_report_package(path, doc, manifest,
            [](domain::ReportExportManifest&, const QString& staged) {
                QVERIFY(QFile::remove(staged));
            });
        QVERIFY(!missing.ok);
        QCOMPARE(read_bytes(path), QByteArray("old pdf"));
        QCOMPARE(read_bytes(audit), QByteArray("old audit"));
        QCOMPARE(read_bytes(manifest_path), QByteArray("old manifest"));
        auto collision = manifest;
        collision.audit_json_relative_path = "校验报告.pdf";
        QVERIFY(!export_report_package(path, doc, collision).ok);
        QCOMPARE(read_bytes(path), QByteArray("old pdf"));
#ifdef Q_OS_WIN
        // Hold the last companion file open without delete sharing. The two
        // earlier backups must be restored after the third rename fails.
        const auto native = QDir::toNativeSeparators(manifest_path).toStdWString();
        const auto handle = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(handle != INVALID_HANDLE_VALUE);
        const auto locked = export_report_package(path, doc, manifest);
        CloseHandle(handle);
        QVERIFY(!locked.ok);
        QCOMPARE(read_bytes(path), QByteArray("old pdf"));
        QCOMPARE(read_bytes(audit), QByteArray("old audit"));
        QCOMPARE(read_bytes(manifest_path), QByteArray("old manifest"));
#endif
        const auto success = export_report_package(path, doc, manifest);
        QVERIFY2(success.ok, qPrintable(success.error_message));
        QVERIFY(read_bytes(path).startsWith("%PDF-"));
        QVERIFY(!QJsonDocument::fromJson(read_bytes(audit)).isNull());
        QVERIFY(!QJsonDocument::fromJson(read_bytes(manifest_path)).isNull());
        QCOMPARE(read_bytes(path + ".tmp"), QByteArray("unrelated"));
        QCOMPARE(QDir(folder.path()).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).size(), 0);
    }

    void repeated_subgroup_values()
    {
        auto doc = long_document(0);
        auto& view = doc.pages.front();
        view.visible_tables.clear();
        domain::PlotSpec plot;
        plot.kind = domain::PlotKind::control;
        plot.title = "Subgroup means";
        plot.x_axis_title = "Subgroup";
        plot.y_axis_title = "Diameter";
        for (int group = 1; group <= 5; ++group) {
            for (int offset = 0; offset < 5; ++offset) {
                plot.x_values.push_back(group);
                plot.values.push_back(10.0 + group * 0.01 + offset * 0.03);
                plot.point_groups.push_back(group <= 2 ? "Trial" : "Production");
            }
        }
        plot.point_labels = plot.point_groups;
        view.visible_plots.push_back(plot);
        QTemporaryDir folder;
        QString error;
        const auto path = folder.filePath("subgroup.pdf");
        QVERIFY2(PdfReportWriter::write_document(path, doc, &error), qPrintable(error));
        capture_pdf(path);
        auto& control = view.visible_plots.front();
        for (const bool implicit : {false, true}) {
            if (implicit) control.x_values.clear();
            control.point_labels = control.point_groups;
            const auto labeled = PdfReportWriter::preview(doc);
            control.point_labels.clear();
            const auto plain = PdfReportWriter::preview(doc);
            QVERIFY(!labeled.bodies.isEmpty() && !plain.bodies.isEmpty());
            QCOMPARE(labeled.bodies.last(), plain.bodies.last());
        }
    }

    void upper_limit_only_data()
    {
        QTest::addColumn<bool>("smooth");
        QTest::newRow("Hotelling") << false;
        QTest::newRow("MEWMA") << true;
    }

    void upper_limit_only()
    {
        QFETCH(bool, smooth);
        const auto table = two_sensor_data();
        domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        config.inference.confidence_level = 0.99;
        config.control.ewma_lambda = 1.0;
        config.control.historical_sigma = 8.0;
        const auto result = smooth ? application::AnalysisService::mewma(table, config)
                                   : application::AnalysisService::hotelling_t2(table, config);
        QCOMPARE(result.plots.size(), 1U);
        const auto& plot = result.plots.front();
        QCOMPARE(plot.upper.size(), 24U);
        QVERIFY(plot.center.empty() && plot.lower.empty());
        QCOMPARE(plot.y_min.value_or(-1), 0.0);
        QCOMPARE(plot.source_rows.size(), 24U);
        QCOMPARE(plot.source_rows[8], 9U);
        QVERIFY(plot.values.at(8) > plot.upper[8]);
        QCOMPARE(result.tables.at(1).rows.at(8).at(1), std::string("10"));
        QCOMPARE(result.tables.at(1).rows.at(8).at(3), std::string("超限"));
        auto doc = long_document(0);
        auto& view = doc.pages.front();
        view.visible_tables.clear();
        view.visible_plots = {plot};
        QTemporaryDir folder;
        const auto path = folder.filePath(smooth ? "mewma.pdf" : "hotelling.pdf");
        QString error;
        QVERIFY2(PdfReportWriter::write_document(path, doc, &error), qPrintable(error));
        capture_pdf(path);
    }

    void multivariate_evidence()
    {
        const auto table = two_sensor_data();
        domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        const auto original = application::AnalysisService::hotelling_t2(table, config);
        QVERIFY(original.facts.multivariate_spc.has_value());
        auto changed = original;
        const auto digest = application::facts_fingerprint(original.facts);
        auto& stats = *changed.facts.multivariate_spc;
        stats.phase = "phase2";
        QVERIFY(application::facts_fingerprint(changed.facts) != digest);
        stats = *original.facts.multivariate_spc;
        stats.upper_control_limit = 1234.0;
        QVERIFY(application::facts_fingerprint(changed.facts) != digest);
        stats = *original.facts.multivariate_spc;
        ++stats.out_of_control_count;
        QVERIFY(application::facts_fingerprint(changed.facts) != digest);

        config.control.subgroup_size = 4;
        const auto variance = application::AnalysisService::generalized_variance(table, config);
        QCOMPARE(variance.plots.size(), 1U);
        const auto& chart = variance.plots.front();
        QVERIFY(!chart.center.empty() && !chart.lower.empty() && !chart.upper.empty());
        QCOMPARE(chart.source_rows.at(1), 5U);
        QCOMPARE(variance.tables.at(1).rows.at(1).at(1), std::string("6"));
    }

    void singular_covariance_reports()
    {
        auto table = two_sensor_data();
        for (auto& row : table.rows) row[1] = row[0];
        domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        for (const bool smooth : {false, true}) {
            const auto page = smooth ? application::AnalysisService::mewma(table, config)
                                     : application::AnalysisService::hotelling_t2(table, config);
            QVERIFY(!page.diagnostics.empty());
            QCOMPARE(page.diagnostics.front().severity, domain::DiagnosticMessage::Severity::error);
            QVERIFY(page.tables.empty() && page.plots.empty());
            QVERIFY(!page.facts.multivariate_spc.has_value());
            QVERIFY(page.parameter_summary.empty());
            auto profile = domain::make_report_profile(ReportTemplateKind::engineer);
            profile.locale.language_tag = "en-US";
            auto doc = application::build_report_document(table, {page}, profile, {});
            doc = application::localize_report_document(doc).document;
            QTemporaryDir folder;
            const auto path = folder.filePath(smooth ? "singular-mewma.pdf" : "singular-t2.pdf");
            QString error;
            QVERIFY2(PdfReportWriter::write_document(path, doc, &error), qPrintable(error));
            capture_pdf(path);
        }
    }

    void mewma_warning_keeps_results()
    {
        const auto table = two_sensor_data();
        domain::AnalysisConfiguration config;
        config.variable_columns = {0, 1};
        const auto page = application::AnalysisService::mewma(table, config);
        QVERIFY(page.facts.multivariate_spc.has_value());
        QCOMPARE(page.plots.size(), 1U);
        for (const auto kind : {ReportTemplateKind::engineer, ReportTemplateKind::audit}) {
            auto profile = domain::make_report_profile(kind);
            profile.locale.language_tag = "en-US";
            auto doc = application::build_report_document(table, {page}, profile, {});
            doc = application::localize_report_document(doc).document;
            const auto& tables = doc.pages.at(0).visible_tables;
            QCOMPARE(tables.at(0).rows.at(4).at(0), std::string("Limit method"));
            QCOMPARE(tables.at(1).rows.size(), 24U);
            QTemporaryDir folder;
            const auto path = folder.filePath(kind == ReportTemplateKind::engineer
                ? "warning-engineer.pdf" : "warning-audit.pdf");
            QString error;
            QVERIFY2(PdfReportWriter::write_document(path, doc, &error), qPrintable(error));
            capture_pdf(path);
        }
    }

    void high_count_histogram()
    {
        auto doc = long_document(0);
        auto& view = doc.pages.front();
        view.visible_tables.clear();
        domain::PlotSpec plot;
        plot.kind = domain::PlotKind::histogram;
        plot.title = "Frequency detail";
        plot.histogram_edges = {10, 11, 12};
        plot.histogram_counts = {100001, 100003};
        plot.y_min = 100000.0;
        plot.y_max = 100004.0;
        view.visible_plots.push_back(plot);
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto path = folder.filePath("frequency-zoom.pdf");
        QString error;
        QVERIFY2(PdfReportWriter::write_document(path, doc, &error), qPrintable(error));
        capture_pdf(path);
    }

    void missing_timestamp_is_not_invented()
    {
        auto doc = long_document(2);
        doc.provenance.generated_at_utc.clear();
        const auto missing = PdfReportWriter::preview(doc).page_image(0, {});
        QVERIFY(!missing.isNull());
        doc.provenance.generated_at_utc = "(not recorded)";
        QCOMPARE(PdfReportWriter::preview(doc).page_image(0, {}), missing);
        doc.provenance.generated_at_utc = "2026-12-26T08:30:00Z";
        QVERIFY(PdfReportWriter::preview(doc).page_image(0, {}) != missing);
    }

    void customer_summary_preserves_risks()
    {
        using Severity = domain::DiagnosticMessage::Severity;
        auto doc = long_document(0);
        doc.profile = domain::make_report_profile(ReportTemplateKind::customer);
        doc.profile.locale.language_tag = "en-US";
        auto& view = doc.pages.front();
        view.visible_tables.clear();
        view.visible_interpretation = {
            {"Limitations and data quality", {"Analysis limitation: Verify the gauge."}, Severity::warning},
            {"Statistical conclusion", {"Measurement summary."}, Severity::info}};
        const auto page = [&] { return PdfReportWriter::preview(doc).page_image(0, {}); };
        const auto initial = page();
        QVERIFY(!initial.isNull());
        std::swap(view.visible_interpretation[0], view.visible_interpretation[1]);
        QCOMPARE(page(), initial);
        std::swap(view.visible_interpretation[0], view.visible_interpretation[1]);
        domain::DiagnosticMessage diagnostic;
        diagnostic.message = "Verify the gauge.";
        diagnostic.severity = Severity::warning;
        view.visible_diagnostics.push_back(diagnostic);
        QCOMPARE(page(), initial);
        view.visible_diagnostics.front().message += " Recheck batch 17.";
        QVERIFY(page() != initial);
        view.visible_diagnostics.clear();
        view.visible_interpretation.front().severity = Severity::error;
        QVERIFY(page() != initial);
    }

    void drop_local_image()
    {
        QTemporaryDir folder;
        const auto path = folder.filePath(QStringLiteral("企业标识.png"));
        QVERIFY(make_logo().save(path));
        PdfStyleEditor editor(long_document(2));
        editor.show();
        QCoreApplication::processEvents();
        auto* logo = editor.findChild<QPushButton*>("pdfLogo");
        QVERIFY(logo && logo->acceptDrops());
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(path)});
        QDragEnterEvent enter({4, 4}, Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(logo, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop({4, 4}, Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(logo, &drop);
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
        QVERIFY(!editor.report_style().logo.isNull());
        QVERIFY(editor.report_style().icon.isNull());
        QVERIFY(QFile::exists(path));
        mime.setUrls({QUrl(QStringLiteral("https://example.invalid/mark.png"))});
        QDragEnterEvent web({4, 4}, Qt::CopyAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(logo, &web);
        QVERIFY(!web.isAccepted());
    }

    void confirm_existing_companion()
    {
        const auto names = application::make_report_export_paths("Lot.12.Pdf");
        QCOMPARE(names.pdf_file_name, std::string("Lot.12.Pdf"));
        QCOMPARE(names.audit_json_file_name, std::string("Lot.12.audit.json"));
        QCOMPARE(names.manifest_file_name, std::string("Lot.12.manifest.json"));
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto audit = folder.filePath("Lot.12.audit.json");
        QVERIFY(write_bytes(audit, "existing audit"));
        ReportPreviewDialog dialog(long_document(1));
        const bool original = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        bool seen = false;
        bool chosen = false;
        QString selection;
        int ticks = 0;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &dialog, [&] {
            auto* active = QApplication::activeModalWidget();
            if (auto* question = qobject_cast<QMessageBox*>(active)) {
                seen = question->informativeText().contains("Lot.12.audit.json")
                    && question->defaultButton() == question->button(QMessageBox::No);
                question->button(QMessageBox::No)->click();
            } else if (auto* file = qobject_cast<QFileDialog*>(active)) {
                if (chosen || ++ticks > 50) {
                    file->reject();
                    return;
                }
                chosen = true;
                // selectFile() can leave a visible, focused filename field
                // untouched. Exercise the same edit as a user pasting a path.
                auto* edit = file->findChild<QLineEdit*>("fileNameEdit");
                if (!edit) {
                    file->reject();
                    return;
                }
                edit->setText(QDir::toNativeSeparators(folder.filePath("Lot.12.Pdf")));
                selection = file->selectedFiles().value(0);
                static_cast<QDialog*>(file)->accept();
            } else if (active == &dialog) {
                if (chosen || ticks > 50) dialog.reject();
                else dialog.accept();
            }
        });
        poll.start(25);
        const auto path = dialog.choose_export_path();
        poll.stop();
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, original);
        QCOMPARE(QDir::fromNativeSeparators(selection), folder.filePath("Lot.12.Pdf"));
        QVERIFY(path.isEmpty());
        QVERIFY(seen);
        QCOMPARE(read_bytes(audit), QByteArray("existing audit"));
    }

    void cancelled_save_keeps_style()
    {
        ReportPreviewDialog dialog(long_document(2));
        auto* editor = dialog.findChild<PdfStyleEditor*>();
        QVERIFY(editor && editor->set_report_style(sample_style(false), nullptr));
        const bool original = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        int step = 0;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &dialog, [&] {
            auto* active = QApplication::activeModalWidget();
            if (step == 0 && active == &dialog) {
                ++step;
                dialog.accept();
            } else if (auto* file = qobject_cast<QFileDialog*>(active)) {
                ++step;
                file->reject();
            } else if (active == &dialog) {
                ++step;
                dialog.reject();
            }
        });
        poll.start(15);
        const auto path = dialog.choose_export_path();
        poll.stop();
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, original);
        QCOMPARE(step, 3);
        QVERIFY(path.isEmpty());
        QCOMPARE(dialog.report_style().reference, QStringLiteral("QA-2026-007"));
        QVERIFY(!dialog.report_style().logo.isNull());
    }

    void physical_pages_and_limit()
    {
        QTemporaryDir folder;
        auto document = long_document(289);
        const auto preview = PdfReportWriter::preview(document);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QCOMPARE(preview.bodies.size(), PdfReportPreview::kPageLimit);
        QVERIFY(preview.more);
        auto style = sample_style(true);
        style.first_page_only = true;
        const auto first = preview.page_image(0, style);
        const auto second = preview.page_image(1, style);
        QVERIFY(!first.isNull() && !second.isNull());
        QVERIFY(preview.page_image(-1, style).isNull());
        QVERIFY(preview.page_image(8, style).isNull());
        const auto plain = preview.page_image(0, {});
        const QRect body(55, 129, 1152, 664);
        QCOMPARE(plain.copy(body), first.copy(body));
        auto no_images = style;
        no_images.icon = {};
        no_images.logo = {};
        QCOMPARE(preview.page_image(1, no_images), second);
        QVERIFY(preview.page_image(0, no_images) != first);
        style.logo_on_right = true;
        const auto right = preview.page_image(0, style);
        QVERIFY(right.copy(1000, 30, 215, 68) != first.copy(1000, 30, 215, 68));
        const auto path = folder.filePath("right-first-only.pdf");
        QString error;
        QVERIFY2(PdfReportWriter::write_document(path, document, &error, style), qPrintable(error));
        QVERIFY(read_bytes(path).count("/Type /Page\n") > PdfReportPreview::kPageLimit);
        capture_pdf(path);
    }

    void long_text_and_oversized_rows()
    {
        QTemporaryDir folder;
        auto doc = long_document(1);
        doc.provenance.source_path = "source-start-" + std::string(9000, 'M') + "-source-end";
        const auto preview = PdfReportWriter::preview(doc);
        QVERIFY2(preview.error.isEmpty(), qPrintable(preview.error));
        QVERIFY(preview.bodies.size() >= 3);
        auto style = sample_style(false);
        style.title = QString(PdfReportStyle::kTitleLength, QChar(0x8f74));
        style.footer = QString(PdfReportStyle::kFooterLength, 'W');
        style.reference = QString(PdfReportStyle::kReferenceLength, 'M');
        style.organization = QString(PdfReportStyle::kOrganizationLength, QChar(0x5de5));
        const auto path = folder.filePath("long-field.pdf");
        QString error;
        QVERIFY2(PdfReportWriter::write_document(path, doc, &error, style), qPrintable(error));
        capture_pdf(path);
        doc.pages[0].visible_tables[0].rows[0][0] = std::string(10000, 'W');
        QVERIFY(!PdfReportWriter::preview(doc).error.isEmpty());
        QVERIFY(!PdfReportWriter::write_document(path, doc, &error, style));
        QVERIFY(!error.isEmpty());
    }

    void dialog_controls()
    {
        const auto doc = long_document(55);
        ReportPreviewDialog dialog(doc);
        dialog.resize(1024, 620);
        dialog.show();
        QCoreApplication::processEvents();
        auto* editor = dialog.findChild<PdfStyleEditor*>();
        QVERIFY(editor);
        QVERIFY(editor->can_export());
        auto* tabs = dialog.findChild<QTabWidget*>("reportPreviewTabs");
        QVERIFY(tabs && tabs->count() == 2);
        auto* panel = editor->findChild<QScrollArea*>("pdfStylePanel");
        QVERIFY(panel);
        QCOMPARE(panel->horizontalScrollBar()->maximum(), 0);
        QVERIFY(editor->set_report_style(sample_style(false), nullptr));
        auto* title = editor->findChild<QLineEdit*>("pdfTitle");
        auto* next = editor->findChild<QToolButton*>("pdfNextPage");
        auto* previous = editor->findChild<QToolButton*>("pdfPreviousPage");
        auto* page = editor->findChild<QLabel*>("pdfPageNumber");
        auto* zoom = editor->findChild<QPushButton*>("pdfZoom");
        auto* position = editor->findChild<QComboBox*>("pdfLogoPosition");
        auto* first = editor->findChild<QCheckBox*>("pdfFirstPageOnly");
        auto* remove = editor->findChild<QToolButton*>("pdfClearLogo");
        auto* reset = editor->findChild<QPushButton*>("pdfResetStyle");
        QVERIFY(title && next && previous && page && zoom && position && first && remove && reset);
        QVERIFY(!previous->isEnabled());
        next->click();
        QVERIFY(page->text().startsWith("2 /"));
        zoom->click();
        QVERIFY(zoom->isChecked());
        zoom->click();
        previous->click();
        QVERIFY(page->text().startsWith("1 /"));
        title->setText(QStringLiteral("质量报告"));
        QCOMPARE(dialog.report_style().title, QStringLiteral("质量报告"));
        position->setCurrentIndex(1);
        first->click();
        QVERIFY(dialog.report_style().first_page_only && dialog.report_style().logo_on_right);
        remove->click();
        QVERIFY(dialog.report_style().logo.isNull());
        QVERIFY(!dialog.report_style().icon.isNull());
        QVERIFY(!position->isEnabled());
        reset->click();
        QVERIFY(dialog.report_style().icon.isNull());
        QVERIFY(dialog.report_style().title.isEmpty());
        QVERIFY(!first->isEnabled());
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(0);
        dialog.reject();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }

    void report_matrix_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("language");
        for (const auto kind : {ReportTemplateKind::customer, ReportTemplateKind::engineer,
                                ReportTemplateKind::audit}) {
            for (const auto* lang : {"zh-CN", "en-US"}) {
                const auto name = domain::report_template_kind_id(kind) + "-" + lang;
                QTest::newRow(name.c_str()) << int(kind) << QString::fromLatin1(lang);
            }
        }
    }

    void report_matrix()
    {
        QFETCH(int, kind);
        QFETCH(QString, language);
        const bool english = language == "en-US";
        const auto type = static_cast<ReportTemplateKind>(kind);
        const auto doc = test::pdf_sample(type, language.toUtf8().constData());
        QVERIFY(!doc.provenance.facts_hash.empty());
        QCOMPARE(doc.provenance.row_count_n, std::size_t(100));
        const auto original = report_document_to_json(doc);
        const auto name = QString::fromStdString(domain::report_template_kind_id(type)) + "-" + language;
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto style = sample_style(english);
        QVERIFY(!style.logo.isNull() && !style.icon.isNull());
        for (bool branded : {false, true}) {
            const auto filename = (branded ? "brand-" : "default-") + name + ".pdf";
            auto manifest = application::build_export_manifest(
                doc, application::make_report_export_paths(filename.toStdString()));
            manifest.consistency_status = "ok";
            const auto result = export_report_package(
                folder.filePath(filename), doc, manifest, {}, branded ? style : PdfReportStyle{});
            QVERIFY2(result.ok, qPrintable(result.error_message));
            QVERIFY(application::manifest_matches_document(result.manifest, doc));
            QCOMPARE(result.manifest.facts_hash, doc.provenance.facts_hash);
            QCOMPARE(QJsonDocument::fromJson(read_bytes(result.audit_json_path)).object(), original);
            QVERIFY(!read_bytes(result.audit_json_path).contains("QA-2026-007"));
            QVERIFY(!read_bytes(result.manifest_path).contains("logoPng"));
            const auto data = read_bytes(result.pdf_path);
            QVERIFY(data.startsWith("%PDF-"));
            if (branded) QVERIFY(data.contains("/Subtype /Image"));
            capture_pdf(result.pdf_path);
        }
        if (type == ReportTemplateKind::engineer) check_dialog(doc, style, english);
    }

private:
    void check_dialog(const domain::ReportDocument& doc, const PdfReportStyle& style, bool english)
    {
        QTranslator translator;
        if (english) {
            const auto path = QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
                + QStringLiteral("/../translations/DataLab_en_US.qm");
            QVERIFY(translator.load(path));
            QVERIFY(qApp->installTranslator(&translator));
        }
        ReportPreviewDialog dialog(doc);
        auto* editor = dialog.findChild<PdfStyleEditor*>();
        QVERIFY(editor && editor->set_report_style(style, nullptr));
        auto* logo = editor->findChild<QPushButton*>("pdfLogo");
        QVERIFY(logo);
        QVERIFY(logo->text().contains(english ? QStringLiteral("Select header") : QStringLiteral("选择页眉")));
        dialog.resize(1150, 770);
        dialog.show();
        QCoreApplication::processEvents();
        if (capture_enabled()) {
            const auto path = capture_directory().filePath(english ? "dialog-en.png" : "dialog-zh.png");
            QVERIFY(dialog.grab().save(path));
        }
        auto* controls = dialog.findChild<QDialogButtonBox*>();
        QVERIFY(controls && controls->button(QDialogButtonBox::Ok)->isEnabled());
        controls->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.report_style().title, style.title);
        if (english) qApp->removeTranslator(&translator);
    }
};

QTEST_MAIN(PdfBrandingTest)
#include "pdf_branding_test.moc"
