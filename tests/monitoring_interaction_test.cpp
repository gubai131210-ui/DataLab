#include "application/interpretation_service.h"
#include "application/learning/learning_dataset_store.h"
#include "application/monitoring_analysis.h"
#include "application/report_assembly_service.h"
#include "application/report_localization.h"
#include "domain/column_extract.h"
#include "infrastructure/pdf_report_writer.h"
#include "infrastructure/project_repository.h"
#include "infrastructure/table_fingerprint.h"
#include "reporting/chart_adapter.h"
#include "reporting/chart_interaction.h"
#include "reporting/chart_plot_context.h"
#include "reporting/chart_renderer.h"
#include "ui/analysis_chart_widget.h"
#include "ui/analysis_setup_dialog.h"
#include "ui/app_ui_tr.h"
#include "ui/command_registry.h"
#include "ui/mainwindow.h"
#include "ui/monitoring_commands.h"
#include "ui/monitoring_task.h"
#include "ui/output_workspace.h"
#include "ui/row_visibility_clipboard.h"
#include "ui/usage_permission_dialog.h"
#include "ui/worksheet_model.h"
#include "ui/worksheet_sort_filter_proxy.h"
#include "ui/worksheet_view.h"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolTip>
#include <QTranslator>
#include <QtTest/QtTest>

using namespace datalab;
using namespace datalab::application;
using namespace datalab::domain;

namespace {

DataTable example()
{
    DataTable t;
    t.name = "Test 07";
    t.columns = {"Bore (mm)", "Load (N)", "Batch"};
    t.column_types = {ColumnType::numeric, ColumnType::numeric, ColumnType::unknown};
    for (int i = 0; i < 84; ++i) {
        const auto change = i < 40 ? 0.0 : i < 62 ? 0.10 : -0.05;
        t.rows.push_back({std::to_string(15.0 + (i * 17 % 13 - 6) * 0.002 + change),
                          std::to_string(90 + (i * 31 % 11 - 5) * 1.5),
                          "B-" + std::to_string(101 + i)});
    }
    return t;
}

AnalysisConfiguration config(bool history)
{
    AnalysisConfiguration c;
    if (history) {
        c.variable_columns = {0, 1};
        c.historical_t2.history_end = 40;
        c.historical_t2.label = "Line 07 / 2026-12";
    } else {
        c.mean_shift.minimum_length = 8;
        c.selection.time_column = 2;
    }
    return c;
}

DataTable fixture(const QString& path, int columns)
{
    DataTable t;
    t.name = QFileInfo(path).baseName().toStdString();
    for (int i = 0; i < columns; ++i)
        t.columns.push_back(columns == 2 ? (i ? "Flow (10^8 m3)" : "Year") : "T" + std::to_string(i + 1));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    while (!file.atEnd()) {
        const auto cells = file.readLine().trimmed().split('\t');
        if (cells.size() != columns) return {};
        auto& row = t.rows.emplace_back();
        for (const auto& cell : cells) row.push_back(cell.toStdString());
    }
    return t;
}

QStringList names(const DataTable& table)
{
    QStringList list;
    for (const auto& s : table.columns) list.append(QString::fromStdString(s));
    return list;
}

void populate(AnalysisSetupDialog& dialog, const DataTable& t, const QString& id)
{
    const auto* command = analysis_commands::find(id);
    for (const auto& role : command->roles) dialog.add_role(role);
    for (const auto& input : command->inputs) dialog.add_input(input);
    analysis_commands::setup_monitoring(dialog, id, t, {});
}

analysis_commands::AnalysisApplyResult apply(AnalysisSetupDialog& dialog, const DataTable& t,
                                              const QString& id, AnalysisConfiguration& c)
{
    const auto* command = analysis_commands::find(id);
    AnalysisIntent intent;
    intent.command_id = id.toStdString();
    for (const auto& role : command->roles)
        for (auto i : dialog.role_indices(role.id))
            intent.roles[role.id.toStdString()].push_back(static_cast<std::size_t>(i));
    for (const auto& input : command->inputs)
        intent.inputs[input.id.toStdString()] = dialog.line_text(input.id).toStdString();
    analysis_commands::collect_monitoring(dialog, t, intent);
    return command->apply(c, intent);
}

QString template_name(ReportTemplateKind kind)
{
    if (kind == ReportTemplateKind::audit) return "audit";
    if (kind == ReportTemplateKind::customer) return "customer";
    return "engineer";
}

ChartModel spiky_monitoring_trace(int count)
{
    ChartModel model;
    model.kind = ChartKind::Control;
    model.value_style.color = "#1565c0";
    model.value_style.line_width = 1.8;
    model.value_style.point_style = ChartPointStyle::Circle;
    for (int i = 0; i < count; ++i) {
        model.values.push_back(i % 2500 == 1250 ? 90.0 : 1.0);
        model.source_rows.push_back(i + 30);
        model.x_values.push_back(i + 31.0);
        model.upper.push_back(12.0);
    }
    return model;
}

template<typename Accept>
int color_count(const QImage& image, QRect area, Accept accept)
{
    area = area.intersected(image.rect());
    int n = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            if (accept(image.pixelColor(x, y))) ++n;
    return n;
}

}  // namespace

class MonitoringInteractionTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp_;
    QString destination_;

    void capture(QWidget& widget, const QString& name)
    {
        if (destination_.isEmpty()) return;
        widget.ensurePolished();
        QCoreApplication::processEvents();
        QVERIFY(widget.grab().save(QDir(destination_).filePath(name + ".png")));
    }

    static void show_result(OutputWorkspace& workspace, const DataTable& t, OutputPage page)
    {
        const auto source = infrastructure::table_fingerprint(t);
        workspace.set_source_fingerprint_provider([source] { return source; });
        page.source_data_fingerprint = source;
        page.source_worksheet_name = t.name;
        const auto id = QString::fromStdString(page.id);
        workspace.add_page(std::move(page));
        workspace.show_page(id);
        QCoreApplication::processEvents();
    }

    void check_reopened_workspace(const QString& path)
    {
        infrastructure::ProjectRepository repo;
        QString error;
        DataTable table;
        std::vector<OutputPage> pages;
        std::vector<CleaningOperation> operations;
        QVERIFY2(repo.load(path, &table, &operations, &pages, &error), qPrintable(error));
        QCOMPARE(pages.size(), 2u);
        OutputWorkspace workspace;
        for (const auto& saved : pages) workspace.add_page(saved);
        for (const auto& saved : pages) {
            const auto* cmd = analysis_commands::find(QString::fromStdString(saved.analysis_command_id));
            QVERIFY(cmd);
            auto again = cmd->run(table, saved.configuration);
            QCOMPARE(facts_fingerprint(again.facts), facts_fingerprint(saved.facts));
            QVERIFY(!again.plots.empty() && !saved.plots.empty());
            QCOMPARE(again.plots.front().source_rows, saved.plots.front().source_rows);
            if (saved.facts.mean_shift) {
                QCOMPARE(saved.configuration.included_rows.size(), 38u);
                QCOMPARE(again.plots.front().source_rows.front(), 2u);
                QCOMPARE(again.plots.front().source_rows.back(), 39u);
            }
            const auto new_id = again.id;
            QVERIFY(new_id != saved.id);
            workspace.add_page(std::move(again));
            for (const auto& id : {saved.id, new_id}) {
                workspace.show_page(QString::fromStdString(id));
                QCOMPARE(workspace.current_page().id, id);
            }
        }
    }

    void check_all_rows(AnalysisChartWidget& chart, const std::vector<std::size_t>& rows)
    {
        QElapsedTimer timer;
        timer.start();
        chart.set_selected_source_rows(rows);
        QVERIFY(!chart.grab().isNull());
        const auto rendered = timer.elapsed();
        QVERIFY(chart.selected_source_rows() == rows);
        chart.set_selected_source_rows({});
        QVERIFY(chart.selected_source_rows().empty());
        QVERIFY(!chart.grab().isNull());
        qInfo() << rows.size() << "select / redraw (ms)" << rendered
                << "read back, clear / redraw (ms)" << timer.elapsed() - rendered;
    }

    void check_english_hover(const DataTable& t, bool history)
    {
        const auto page = history ? historical_t2_page(t, config(true)) : mean_shift_page(t, config(false));
        OutputWorkspace workspace;
        workspace.resize(1010, 730);
        workspace.show();
        show_result(workspace, t, page);
        auto* surface = workspace.findChild<QWidget*>("chart_surface");
        QVERIFY(surface && surface->isVisible());
        const auto model = chart_model_from_plot(page.plots.at(0));
        const auto context = build_chart_plot_context(model, surface->rect());
        QVERIFY(context.valid);
        const int index = history ? 4 : 40;
        const auto pos = context.mapper.to_pixel(model.x_values[index], model.values[index]);
        QMouseEvent event(QEvent::MouseMove, pos, surface->mapToGlobal(pos.toPoint()),
                          Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(surface, &event);
        QTRY_VERIFY_WITH_TIMEOUT(QToolTip::text().contains(history ? "Above UCL" : "New segment"), 3000);
        QVERIFY(QToolTip::text().contains("Worksheet row") && QToolTip::text().contains(history ? "45" : "41"));
        QToolTip::hideText();
        QWheelEvent zoom(pos, surface->mapToGlobal(pos.toPoint()), {}, QPoint(0, 120),
                         Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(surface, &zoom);
        const auto& source = page.plots.at(0);
        const auto edited = workspace.current_page().plots.at(0);
        QVERIFY(edited.view_zoom_factor > source.view_zoom_factor);
        QCOMPARE(edited.title, source.title);
        QCOMPARE(edited.x_axis_title, source.x_axis_title);
        if (!history) QCOMPARE(edited.series.at(0).label, source.series.at(0).label);
        auto* chart = workspace.findChild<AnalysisChartWidget*>();
        QVERIFY(chart);
        auto custom = chart_model_from_plot(edited);
        custom.title = "Inspection A";
        custom.x_axis_title = "Item";
        if (!history) custom.series.front().label = "Average";
        chart->display_properties_changed(custom);
        const auto named = workspace.current_page().plots.at(0);
        QCOMPARE(named.title, "Inspection A");
        QCOMPARE(named.x_axis_title, "Item");
        if (history) return;
        QCOMPARE(named.series.at(0).label, "Average");
        auto reopened = chart_model_from_plot(named);
        reopened.language_tag = "en-US";
        const chart_interaction::Hit observation{chart_interaction::HitKind::Point, 40};
        const chart_interaction::Hit step{chart_interaction::HitKind::SeriesPoint, 86, 0, 2};
        const auto point_tip = chart_interaction::tooltip_text(reopened, observation);
        QVERIFY(point_tip.contains("New segment") && point_tip.contains("Worksheet row"));
        const auto step_tip = chart_interaction::tooltip_text(reopened, step);
        QVERIFY(step_tip.contains("Segment mean") && step_tip.contains("41–62"));
        reopened.series.front().values[3] += 1;
        QVERIFY(!chart_interaction::tooltip_text(reopened, observation).contains("New segment"));
    }

    void check_navigation(const DataTable& t, OutputPage page, const QString& name,
                          const std::vector<std::size_t>& one_based)
    {
        InterpretationService::enrich(page);
        OutputWorkspace workspace;
        workspace.resize(1080, 760);
        workspace.show();
        show_result(workspace, t, std::move(page));
        QVERIFY(workspace.findChild<QLabel*>("monitoring_summary"));
        auto* locate = workspace.findChild<QPushButton*>("monitoring_locate");
        if (one_based.empty()) {
            QVERIFY(!locate);
            return;
        }
        auto* item = workspace.findChild<QSpinBox*>("monitoring_event_index");
        auto* chart = workspace.findChild<AnalysisChartWidget*>();
        QVERIFY(locate && item && chart);
        QCOMPARE(item->maximum(), static_cast<int>(one_based.size()));
        QCOMPARE(item->isVisible(), one_based.size() > 1);
        capture(workspace, name + "-result");
        const auto rows = workspace.current_page().plots.at(0).source_rows;
        if (rows.size() >= 100000) check_all_rows(*chart, rows);
        chart->set_selected_source_rows({rows.front()});

        std::vector<std::size_t> selected;
        connect(&workspace, &OutputWorkspace::rows_selected, &workspace,
                [&](const auto& rows) { selected = rows; });
        for (std::size_t i = 0; i < one_based.size(); ++i) {
            item->setValue(static_cast<int>(i + 1));
            QVERIFY(locate->text().contains(QString::number(one_based[i])));
            locate->click();
            QCOMPARE(selected, std::vector<std::size_t>{one_based[i] - 1});
            QCOMPARE(chart->selected_source_rows(), selected);
        }
        workspace.set_source_fingerprint_provider([] { return "changed"; });
        QSignalSpy blocked(&workspace, &OutputWorkspace::source_link_unavailable);
        selected.clear();
        locate->click();
        QVERIFY(selected.empty());
        QCOMPARE(blocked.count(), 1);
    }

    void export_reports(DataTable t, OutputPage page, const QString& name, bool failure = false)
    {
        populate_data_table_contract(t);
        t.import_metadata.dataset_id = t.name;
        InterpretationService::enrich(page);
        QVERIFY(!page.interpretation.empty());
        QCOMPARE(page.plots.empty(), failure);
        if (failure) {
            QVERIFY(page.tables.empty() && !page.facts.mean_shift && !page.facts.historical_t2);
            QVERIFY(!page.diagnostics.empty());
        }
        const auto before = facts_fingerprint(page.facts);
        const QDir folder(destination_.isEmpty() ? temp_.path() : destination_);
        if (name.startsWith("example-") && !destination_.isEmpty()) {
            // English reports keep the original worksheet column names, including CJK units.
            QFile fields(folder.filePath(name + "-columns.txt"));
            QVERIFY(fields.open(QIODevice::WriteOnly));
            const auto bytes = names(t).join('\n').toUtf8();
            QCOMPARE(fields.write(bytes), bytes.size());
        }
        for (auto kind : {ReportTemplateKind::customer, ReportTemplateKind::engineer, ReportTemplateKind::audit}) {
            for (const char* language : {"zh-CN", "en-US"}) {
                auto profile = make_report_profile(kind);
                profile.locale.language_tag = language;
                ReportAssemblyOptions options;
                options.generated_at_utc = "2026-12-27T05:00:00Z";
                options.software_version = "DataLab";
                auto doc = build_report_document(t, {page}, profile, options);
                auto localized = localize_report_document(doc);
                const auto& view = localized.document.pages.at(0);
                QCOMPARE(facts_fingerprint(view.source_page.facts), before);
                QVERIFY(!view.visible_interpretation.empty());
                QCOMPARE(view.visible_plots.empty(), failure);
                if (language[0] == 'e') {
                    const auto title = QString::fromStdString(view.source_page.title);
                    QVERIFY(title.contains("monitoring") || title.contains("detection"));
                }
                const auto file = folder.filePath(name + "-" + template_name(kind) + "-" + language + ".pdf");
                QString error;
                QVERIFY2(infrastructure::PdfReportWriter::write_document(file, localized.document, &error),
                         qPrintable(error));
                QVERIFY(QFileInfo(file).size() > 2000);
            }
        }
    }

private slots:
    void initTestCase()
    {
        QVERIFY(temp_.isValid());
        destination_ = qEnvironmentVariable("DATALAB_MONITORING_EVIDENCE");
        if (!destination_.isEmpty()) QVERIFY(QDir().mkpath(destination_));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp_.path());
        QVERIFY(analysis_commands::find("historical_t2"));
        QVERIFY(analysis_commands::find("mean_shift_pelt"));
    }

    void saveLoadAndReplay()
    {
        const auto t = example();
        const auto ref = build_t2_reference(t, config(true));
        const auto bytes = encode_t2_reference(ref);
        QVERIFY(!bytes.empty());
        const auto path = temp_.filePath(QStringLiteral("生产线 历史样本.dlt2"));
        QVERIFY(analysis_commands::save_baseline(path, bytes).isEmpty());
        QVERIFY(!analysis_commands::save_baseline(path, "bad").isEmpty());
        auto current = t;
        current.rows.erase(current.rows.begin(), current.rows.begin() + 40);
        std::swap(current.columns[0], current.columns[1]);
        for (auto& row : current.rows) std::swap(row[0], row[1]);
        AnalysisSetupDialog dialog("历史基准监控 T²", names(current), nullptr, ":/icons/hotelling_t2.svg");
        populate(dialog, current, "historical_t2");
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* source = dialog.findChild<QComboBox*>("baseline_source");
        auto* end = dialog.findChild<QSpinBox*>("history_end");
        QVERIFY(source && end && end->isVisible());
        const auto* alpha = dialog.findChild<QDoubleSpinBox*>("monitor_alpha");
        QVERIFY(alpha && alpha->toolTip().contains("一批内至少一次误报"));
        QVERIFY(alpha->accessibleDescription().contains("单个新点"));
        dialog.findChild<QPushButton*>("baseline_all")->click();
        QCOMPARE(end->value(), 44);
        source->setCurrentIndex(1);
        QVERIFY(!end->isVisible());
        AnalysisConfiguration c;
        QVERIFY(!apply(dialog, current, "historical_t2", c).valid);
        const auto err = analysis_commands::load_baseline(dialog, current, path);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(dialog.role_indices("variables"), QList<int>({1, 0}));
        const auto* description = dialog.findChild<QLabel*>("dialog_description");
        QVERIFY(description && description->text().contains("Line 07 / 2026-12"));
        QVERIFY(apply(dialog, current, "historical_t2", c).valid);
        QCOMPARE(c.historical_t2.model_json, bytes);
        const auto expected = historical_t2_page(t, config(true));
        QCOMPARE(historical_t2_page(current, c).plots[0].values, expected.plots[0].values);
        capture(dialog, "saved-baseline");
        const auto snapshot = dialog.snapshot();
        QVERIFY(!snapshot.input_texts.value("baseline_payload").contains(path));
        QVERIFY(!analysis_commands::load_baseline(dialog, current, path + ".missing").isEmpty());
        QVERIFY(!apply(dialog, current, "historical_t2", c).valid);
        dialog.restore(snapshot);
        source->setCurrentIndex(0);
        QVERIFY(dialog.line_text("baseline_payload").isEmpty());
        QVERIFY(QFile::remove(path));
        dialog.restore(snapshot);
        QVERIFY(apply(dialog, current, "historical_t2", c).valid);
        QCOMPARE(c.historical_t2.model_json, bytes);
        dialog.reset_defaults();
        QVERIFY(dialog.line_text("baseline_payload").isEmpty());
        QVERIFY(end->isVisible());
    }

    void reopenProjectAndRecalculate()
    {
        const auto existing = qEnvironmentVariable("DATALAB_MONITORING_REOPEN");
        if (!existing.isEmpty()) {
            check_reopened_workspace(existing);
            return;
        }
        auto t = example();
        auto ref = config(true);
        ref.historical_t2.model_json = encode_t2_reference(build_t2_reference(t, ref));
        QVERIFY(!ref.historical_t2.model_json.empty());
        ref.historical_t2.history_end = 0;
        t.rows.erase(t.rows.begin(), t.rows.begin() + 40);
        populate_data_table_contract(t);
        auto shift = config(false);
        shift.mean_shift.penalty = 0.02;
        for (std::size_t i = 2; i < 40; ++i) shift.included_rows.push_back(i);
        const std::vector<OutputPage> original{historical_t2_page(t, ref), mean_shift_page(t, shift)};
        const auto path = temp_.filePath(QStringLiteral("复核 监控项目.dlab"));
        infrastructure::ProjectRepository repo;
        QString error;
        QVERIFY2(repo.save(path, t, {}, original, &error), qPrintable(error));
        DataTable table;
        std::vector<OutputPage> pages;
        std::vector<CleaningOperation> operations;
        QVERIFY2(repo.load(path, &table, &operations, &pages, &error), qPrintable(error));
        QCOMPARE(pages.size(), original.size());
        for (std::size_t i = 0; i < pages.size(); ++i) {
            const auto& page = pages[i];
            QVERIFY(!page.computation_traces.empty() && !page.plots.empty());
            QCOMPARE(page.plots[0].source_rows, original[i].plots[0].source_rows);
            const auto expected = facts_fingerprint(original[i].facts);
            QCOMPARE(facts_fingerprint(page.facts), expected);
            const auto* cmd = analysis_commands::find(QString::fromStdString(page.analysis_command_id));
            QVERIFY(cmd);
            const auto replay = cmd->run(table, page.configuration);
            QCOMPARE(facts_fingerprint(replay.facts), expected);
            QVERIFY(!replay.tables.empty() && !original[i].tables.empty());
            QCOMPARE(replay.tables.back().rows, original[i].tables.back().rows);
        }
        QCOMPARE(pages[0].configuration.historical_t2.model_json, ref.historical_t2.model_json);
        QCOMPARE(pages[1].configuration.selection.time_column, shift.selection.time_column);
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("DATALAB_MONITORING_REOPEN", path);
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {"reopenProjectAndRecalculate"});
        QVERIFY(child.waitForFinished(25000));
        const auto messages = child.readAll();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, messages.constData());
    }

    void inputInteractions()
    {
        const auto t = example();
        AnalysisSetupDialog dialog("均值变点检测 · PELT", names(t), nullptr, ":/icons/trend_analysis.svg");
        populate(dialog, t, "mean_shift_pelt");
        dialog.preselect_columns({0});
        dialog.resize(660, 460);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* mode = dialog.findChild<QComboBox*>("penalty_mode");
        auto* penalty = dialog.findChild<QLineEdit*>("shift_penalty");
        QVERIFY(mode && penalty && !penalty->isVisible());
        const auto* hint = dialog.findChild<QLabel*>("dialog_description");
        QVERIFY(hint && hint->text().contains("正自相关"));
        mode->setCurrentIndex(1);
        QVERIFY(!hint->text().contains("自动惩罚"));
        QVERIFY(penalty->isVisible());
        AnalysisConfiguration c;
        for (const char* invalid : {"", "0", "-2", "inf", "nan", "1e999", "3abc"}) {
            penalty->setText(invalid);
            QVERIFY(!apply(dialog, t, "mean_shift_pelt", c).valid);
        }
        penalty->setText("0.001");
        QVERIFY(apply(dialog, t, "mean_shift_pelt", c).valid);
        QCOMPARE(c.mean_shift.penalty.value_or(0), 0.001);
        capture(dialog, "manual-small");
        mode->setCurrentIndex(0);
        QVERIFY(hint->text().contains("正自相关"));
        QVERIFY(apply(dialog, t, "mean_shift_pelt", c).valid);
        QVERIFY(!c.mean_shift.penalty);
    }

    void locatingInSortedWorksheetPreservesSelectedRows()
    {
        WorksheetModel model;
        model.replace_table(example());
        ui::WorksheetSortFilterProxyModel proxy;
        proxy.setSourceModel(&model);
        proxy.set_sortable_columns({0});
        proxy.sort(0, Qt::DescendingOrder);
        WorksheetView view;
        view.setModel(&proxy);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        for (const auto& rows : {std::vector<std::size_t>{37}, std::vector<std::size_t>{44, 46, 47}}) {
            QItemSelection selection;
            for (auto i : rows) {
                const auto point = proxy.mapFromSource(model.index(static_cast<int>(i), 0));
                QVERIFY(point.isValid());
                selection.select(point, point);
            }
            auto* selected = view.selectionModel();
            selected->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            view.scroll_source_rows_into_view(&proxy, rows);
            QCOMPARE(proxy.mapToSource(view.currentIndex()).row(), static_cast<int>(rows[0]));
            QCOMPARE(selected->selectedRows().size(), static_cast<qsizetype>(rows.size()));
        }
    }

    void selectedInterval()
    {
        auto t = example();
        t.rows[12][0] = "NA";
        AnalysisSetupDialog dialog("均值变点检测 · PELT", names(t), nullptr, ":/icons/trend_analysis.svg");
        populate(dialog, t, "mean_shift_pelt");
        dialog.preselect_columns({0});
        auto* range = dialog.findChild<QLineEdit*>("shift_rows");
        QVERIFY(range && range->text().isEmpty());
        AnalysisConfiguration c;
        for (const char* bad : {"0-40", "40-14", "14-85", "14-20", "1-23x", "14-80-84", "all"}) {
            range->setText(bad);
            const auto validation = apply(dialog, t, "mean_shift_pelt", c);
            QVERIFY(!validation.valid);
            QCOMPARE(validation.field_id, QStringLiteral("shift_rows"));
        }
        range->setText("14-80");
        QVERIFY(apply(dialog, t, "mean_shift_pelt", c).valid);
        const auto result = mean_shift_page(t, c);
        QVERIFY(result.facts.mean_shift);
        QCOMPARE(result.facts.mean_shift->observation_count, 67u);
        QCOMPARE(result.facts.mean_shift->starts, std::vector<std::size_t>({41, 63}));
        QCOMPARE(result.plots[0].source_rows.front(), 13u);
        QCOMPARE(result.plots[0].source_rows.back(), 79u);
        export_reports(t, result, "interval");
        auto shorter = t;
        shorter.rows.resize(78);
        QCOMPARE(mean_shift_page(shorter, c).diagnostics.at(0).code, "shift_interval");
        c.excluded_rows = {32};
        QCOMPARE(mean_shift_page(t, c).diagnostics.at(0).code, "shift_gap");
        range->clear();
        QVERIFY(apply(dialog, t, "mean_shift_pelt", c).valid);
        QVERIFY(c.included_rows.empty());
    }

    void englishControls()
    {
        QTranslator translator;
        const auto path = QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + QStringLiteral("/../translations/DataLab_en_US.qm");
        QVERIFY(translator.load(path));
        QVERIFY(qApp->installTranslator(&translator));
        const auto t = example();
        for (const char* id : {"historical_t2", "mean_shift_pelt"}) {
            const auto* cmd = analysis_commands::find(id);
            AnalysisSetupDialog dialog(ui::ui_tr(cmd->dialog_title), names(t), nullptr,
                                       ":/icons/" + cmd->icon_file + ".svg", t.column_types);
            populate(dialog, t, id);
            const bool history = cmd->id == "historical_t2";
            auto* spin = dialog.findChild<QSpinBox*>(history ? "history_end" : "min_segment");
            QVERIFY(spin && spin->toolTip().endsWith(QString::number(spin->value())));
            auto* mode = dialog.findChild<QComboBox*>(history ? "baseline_source" : "penalty_mode");
            QVERIFY(mode);
            QCOMPARE(mode->itemText(1), history ? "Saved baseline" : "Set manually");
            auto* description = dialog.findChild<QLabel*>("dialog_description");
            QVERIFY(description);
            if (history) {
                const auto* alpha = dialog.findChild<QDoubleSpinBox*>("monitor_alpha");
                QVERIFY(alpha && alpha->toolTip().contains("at least one false alarm"));
            } else {
                QVERIFY(description->text().contains("Positive autocorrelation"));
            }
            mode->setCurrentIndex(1);
            QVERIFY(description->text().contains(history ? "units" : "penalty"));
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            capture(dialog, cmd->id + "-en");
        }
        check_english_hover(t, true);
        check_english_hover(t, false);
        QVERIFY(qApp->removeTranslator(&translator));
    }

    void largeCommandStaysResponsive()
    {
        bool heartbeat = false;
        QTimer check;
        connect(&check, &QTimer::timeout, this, [&] {
            auto* box = QApplication::activeModalWidget();
            if (box && box->objectName() == "monitoring_progress") heartbeat = true;
        });
        check.start(2);
        auto* uiThread = QThread::currentThread();
        const auto background = analysis_commands::run_monitoring_work(4000, [uiThread] {
            QThread::msleep(120);
            return QThread::currentThread() != uiThread;
        });
        check.stop();
        QVERIFY(background && heartbeat);
        DataTable t;
        t.columns = {"Width"};
        for (int i = 0; i < 4000; ++i)
            t.rows.push_back({std::to_string((i < 2000 ? 5.0 : 8.0) + (i % 9) * .07)});
        AnalysisConfiguration c;
        c.mean_shift.minimum_length = 20;
        const auto page = analysis_commands::find("mean_shift_pelt")->run(t, c);
        QVERIFY(page.facts.mean_shift);
        QCOMPARE(page.facts.mean_shift->starts, std::vector<std::size_t>{2001});
        const auto model = chart_model_from_plot(page.plots.at(0));
        const auto image = ChartRenderer::render_to_pixmap(model, QSize(1080, 500)).toImage();
        int blue = 0, orange = 0;
        for (int y = 80; y < 410; ++y) {
            for (int x = 140; x < 780; ++x) {
                const auto color = image.pixelColor(x, y);
                if (color.blue() - color.red() > 65 && color.blue() > 130) ++blue;
                if (color.red() - color.blue() > 100 && color.red() > 170) ++orange;
            }
        }
        if (!destination_.isEmpty()) QVERIFY(image.save(destination_ + "/dense-plot.png"));
        QVERIFY2(blue > 500, qPrintable(QString::number(blue)));
        QVERIFY2(orange > 150, qPrintable(QString::number(orange)));
    }

    void fixedLimitOnPaper()
    {
        const QSize size(1010, 500);
        const auto red = [](QColor c) { return c.red() > 155 && c.blue() < 115 && c.green() < 115; };
        const auto orange = [](QColor c) { return c.red() > 205 && c.green() > 110 && c.blue() < 75; };
        for (int n : {1, 10000}) {
            auto t = example();
            t.rows.resize(40);
            const auto normal = t.rows[5];
            t.rows.resize(40 + n, normal);
            if (n > 1) t.rows[40 + 7303][0] = "15.043";
            const auto page = historical_t2_page(t, config(true));
            QVERIFY(page.facts.historical_t2 && !page.plots.empty());
            auto model = chart_model_from_plot(page.plots.at(0));
            if (n > 1) model.view.selected_points = {3307};
            const auto context = build_control_plot_context(model, QRectF(QPointF(), size));
            QVERIFY(context.valid);
            const auto image = ChartRenderer::render_to_pixmap(model, size).toImage();
            const auto limit = context.mapper.to_pixel(model.x_values.front(), model.upper.front());
            const QRect band(int(context.plot.left()), qRound(limit.y()) - 2, int(context.plot.width()), 5);
            QVERIFY(color_count(image, band, red) > 240);
            const auto hit = chart_interaction::hit_test(model, QRectF(QPointF(), size),
                QPointF(context.plot.center().x(), limit.y()));
            QVERIFY(hit && hit->kind == chart_interaction::HitKind::ReferenceLine && hit->index == 2);
            if (n == 1) continue;
            QCOMPARE(page.facts.historical_t2->alarm_count, 1u);
            const auto point = context.mapper.to_pixel(model.x_values[3307], model.values[3307]);
            const auto selected = chart_interaction::hit_test(model, QRectF(QPointF(), size), point);
            QVERIFY(selected && selected->kind == chart_interaction::HitKind::Point);
            QCOMPARE(selected->index, 3307u);
            QVERIFY(chart_interaction::tooltip_text(model, *selected).contains("限内"));
            const chart_interaction::Hit alarm{chart_interaction::HitKind::Point, 7303};
            const auto tip = chart_interaction::tooltip_text(model, alarm);
            QVERIFY(tip.contains("T²") && tip.contains("UCL") && tip.contains("超限") && !tip.contains("未触发"));
            model.language_tag = "en-US";
            QVERIFY(chart_interaction::tooltip_text(model, alarm).contains("Above UCL"));
            QVERIFY(chart_interaction::tooltip_text(model, *selected).contains("Within limit"));
            const auto limit_tip = chart_interaction::tooltip_text(model, *hit);
            QVERIFY(limit_tip.startsWith("UCL") && !limit_tip.contains("值"));
            const auto area = [&](int i) {
                const auto pt = context.mapper.to_pixel(model.x_values[i], model.values[i]).toPoint();
                return QRect(pt - QPoint(5, 5), QSize(11, 11));
            };
            QVERIFY(color_count(image, area(7303), red) > 4);
            QVERIFY(color_count(image, area(3307), orange) > 4);
            auto overlap = model;
            overlap.view.selected_points.clear();
            overlap.values[2] = model.values[7303] * 0.5;
            overlap.values[4] = model.values[7303] * 0.8;
            QVERIFY(overlap.values[2] > model.upper.front());
            const auto twin = ChartRenderer::render_to_pixmap(overlap, size).toImage();
            for (const int i : {2, 4}) {
                const auto p = context.mapper.to_pixel(overlap.x_values[i], overlap.values[i]).toPoint();
                QVERIFY(color_count(twin, QRect(p - QPoint(5, 5), QSize(11, 11)), red) > 4);
            }
            overlap.view.hovered_point = 3307;
            const auto hovered = ChartRenderer::render_to_pixmap(overlap, size).toImage();
            QCOMPARE(hovered.copy(area(7303)), twin.copy(area(7303)));
            model.view.selected_points.clear();
            for (std::size_t i = 0; i < model.values.size(); ++i) model.view.selected_points.push_back(i);
            model.view.hovered_point = 3307;
            const auto dense = ChartRenderer::render_to_pixmap(model, size).toImage();
            const auto blue = [](QColor c) { return c.red() < 55 && c.green() < 125 && c.blue() > 160; };
            const auto ring = [&](int i) { return area(i).adjusted(-10, -10, 10, 10); };
            QVERIFY(color_count(dense, ring(3307), blue) > 6);
            QVERIFY(color_count(dense, ring(7303), orange) > 6);
            QVERIFY(color_count(dense, area(7303), red) > 4);
            QVERIFY(color_count(dense, ring(9999), orange) > 6);
            QCOMPARE(model.view.selected_points.size(), model.values.size());
        }
    }

    void denseSpikesStayConnected()
    {
        auto model = spiky_monitoring_trace(100000);
        for (std::size_t i = 0; i < model.values.size(); ++i) model.view.selected_points.push_back(i);
        const auto blue = [](QColor c) { return c.blue() > 130 && c.blue() > c.red() + 50; };
        const auto red = [](QColor c) { return c.red() > 150 && c.blue() < 115 && c.green() < 115; };
        const auto orange = [](QColor c) { return c.red() > 205 && c.green() > 110 && c.blue() < 75; };
        const QSize size(1008, 500);
        for (const auto dpi : {1.0, 1.25, 2.0}) {
            const auto image = ChartRenderer::render_to_pixmap(model, size, dpi).toImage();
            const auto context = build_control_plot_context(model, QRectF(QPointF(), size));
            QVERIFY(context.valid);
            for (int i = 1250; i < 100000; i += 2500) {
                const auto point = [&](double value) {
                    return (context.mapper.to_pixel(model.x_values[i], value) * dpi).toPoint();
                };
                const auto peak = point(90.0);
                const auto radius = qRound((model.value_style.point_size + 3.0) * dpi);
                QVERIFY(color_count(image, QRect(peak - QPoint(4, 4), QSize(9, 9)), red) > 4);
                for (int dx : {-radius, radius})
                    QVERIFY(color_count(image, QRect(peak + QPoint(dx - 2, -2), QSize(5, 5)), orange) > 1);
                const int top = point(65.0).y();
                const int bottom = point(25.0).y();
                QVERIFY(top < bottom);
                for (int y = top; y <= bottom; ++y)
                    QVERIFY(color_count(image, QRect(peak.x() - 4, y, 9, 1), blue) > 0);
            }
        }
    }

    void monitoringTraceOpacity()
    {
        auto model = spiky_monitoring_trace(5000);
        const QSize size(1008, 500);
        const auto context = build_control_plot_context(model, QRectF(QPointF(), size));
        QVERIFY(context.valid);
        const auto center = context.mapper.to_pixel(model.x_values[1250], 45.0).toPoint();
        const QRect band(center - QPoint(4, 10), QSize(9, 21));
        const auto strong = [](QColor c) { return c.blue() > c.red() + 110; };
        const auto overdrawn = [](QColor c) { return c.blue() > c.red() + 60; };
        const auto soft = [](QColor c) { return c.blue() > c.red() + 15; };
        const auto render = [&] { return ChartRenderer::render_to_pixmap(model, size).toImage(); };
        QVERIFY(color_count(render(), band, strong) > 8);
        model.value_style.opacity = 0.25;
        const auto faded = render();
        // A single pass at 25% yields a blue/red difference of 43, two passes yield 75.
        QCOMPARE(color_count(faded, band, overdrawn), 0);
        QVERIFY(color_count(faded, band, soft) > 8);
        model.value_style.opacity = 0.0;
        QCOMPARE(color_count(render(), band, soft), 0);
    }

    void denseShiftSelectionAndHover()
    {
        DataTable table;
        table.columns = {"Width"};
        for (int i = 0; i < 5000; ++i) table.rows.push_back({i < 2500 ? "5" : "8"});
        table.rows[1250][0] = "11";
        table.rows[3750][0] = "11";
        AnalysisConfiguration options;
        options.mean_shift.minimum_length = 20;
        options.mean_shift.penalty = 40.0;
        const auto page = mean_shift_page(table, options);
        QVERIFY(page.facts.mean_shift && !page.plots.empty());
        QCOMPARE(page.facts.mean_shift->starts, std::vector<std::size_t>{2501});
        auto model = chart_model_from_plot(page.plots.front());
        for (std::size_t i = 0; i < model.values.size(); ++i) model.view.selected_points.push_back(i);
        model.view.hovered_point = 3750;
        const QSize size(1008, 500);
        const QRectF area(QPointF(), size);
        const auto context = build_chart_plot_context(model, area);
        QVERIFY(context.valid);
        for (const auto dpi : {1.0, 1.25, 2.0}) {
            QImage overlay(size * dpi, QImage::Format_ARGB32_Premultiplied);
            overlay.setDevicePixelRatio(dpi);
            overlay.fill(Qt::transparent);
            QPainter painter(&overlay);
            painter.setRenderHint(QPainter::Antialiasing);
            chart_interaction::paint_selection(painter, model, area);
            painter.end();
            const auto ring = [&](int i) {
                const auto right = context.mapper.to_pixel(model.x_values[i], model.values[i])
                                   + QPointF(model.value_style.point_size + 3.0, 0.0);
                return QRect((right * dpi).toPoint() - QPoint(2, 2), QSize(5, 5));
            };
            const auto orange = [](QColor c) { return c.alpha() > 140 && c.red() > 205 && c.blue() < 75; };
            const auto blue = [](QColor c) { return c.alpha() > 140 && c.blue() > 150 && c.red() < 80; };
            QVERIFY(color_count(overlay, ring(1250), orange) > 1);
            QVERIFY(color_count(overlay, ring(3750), blue) > 1);
        }
    }

    void largeWorksheetToReport()
    {
        if (!qEnvironmentVariableIsSet("DATALAB_MONITORING_STRESS")) return;
        for (bool history : {true, false}) {
            auto options = config(history);
            options.historical_t2.history_end = 1024;
            options.selection.time_column.reset();
            const int count = history ? 101024 : 250000;
            DataTable t;
            t.name = history ? "Long baseline test" : "Long change test";
            t.columns = {"Width", "Load"};
            t.rows.reserve(count);
            for (int i = 0; i < count; ++i) {
                const auto x = history ? (i >= 1024 && i % 1000 == 0 ? "25" : (i % 2 ? "1" : "0"))
                                       : (i < 125000 ? "0" : "10");
                t.rows.push_back({x, i % 4 >= 2 ? "1" : "0"});
            }
            QElapsedTimer timer;
            timer.start();
            const auto id = history ? "historical_t2" : "mean_shift_pelt";
            auto page = analysis_commands::find(id)->run(t, options);
            const auto analysis_ms = timer.elapsed();
            std::vector<std::size_t> events;
            if (history) {
                QVERIFY(page.facts.historical_t2);
                QCOMPARE(page.facts.historical_t2->monitored_count, 100000u);
                for (int i = 2000; i < count; i += 1000) events.push_back(i + 1);
                QCOMPARE(page.facts.historical_t2->alarm_count, events.size());
            } else {
                QVERIFY(page.facts.mean_shift);
                events = {125001};
                QCOMPARE(page.facts.mean_shift->starts, events);
            }
            check_navigation(t, page, id + QStringLiteral("-stress"), events);
            const auto workspace_ms = timer.elapsed() - analysis_ms;
            export_reports(std::move(t), std::move(page), id + QStringLiteral("-stress"));
            qInfo() << id << count << "rows, times (ms): analysis" << analysis_ms
                    << "workspace" << workspace_ms << "six PDFs" << timer.elapsed() - analysis_ms - workspace_ms;
        }
    }

    void launchFromMainWindow()
    {
        QTimer guard;
        QString unexpected;
        bool permissionRequested = false;
        connect(&guard, &QTimer::timeout, this, [&] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (qobject_cast<ui::UsagePermissionDialog*>(modal)) {
                permissionRequested = true;
                modal->reject();
            } else if (modal && !qobject_cast<AnalysisSetupDialog*>(modal)) {
                unexpected = QString::fromLatin1(modal->metaObject()->className());
                modal->reject();
            }
        });
        guard.start(150);
        MainWindow window;
        QVERIFY(window.centralWidget());
        if (!window.centralWidget()->isEnabled()) {
            QTRY_VERIFY_WITH_TIMEOUT(permissionRequested, 3000);
            QSKIP("Main window requires a valid usage permission. No license changes made.");
        }
        guard.setInterval(2000);
        window.resize(1290, 870);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY2(unexpected.isEmpty(), qPrintable(unexpected));
        auto* model = window.findChild<WorksheetModel*>();
        auto* registry = window.findChild<CommandRegistry*>();
        auto* workspace = window.findChild<OutputWorkspace*>();
        QVERIFY(model && registry && workspace);
        model->replace_table(example());
        for (const auto& id : {QStringLiteral("historical_t2"), QStringLiteral("mean_shift_pelt")}) {
            bool completed = false;
            auto* action = registry->get(id);
            QVERIFY(action && action->isEnabled());
            QTimer timeout;
            timeout.setSingleShot(true);
            connect(&timeout, &QTimer::timeout, this, [] {
                if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) modal->reject();
            });
            timeout.start(6000);
            QTimer::singleShot(80, &window, [&, id] {
                auto* dialog = qobject_cast<AnalysisSetupDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                if (id == "historical_t2") {
                    dialog->preselect_columns({0, 1});
                    dialog->findChild<QSpinBox*>("history_end")->setValue(40);
                    dialog->findChild<QLineEdit*>("history_label")->setText("Line 07 / 2026-12");
                } else {
                    dialog->preselect_columns({0});
                    dialog->findChild<QSpinBox*>("min_segment")->setValue(8);
                }
                if (auto* box = dialog->findChild<QDialogButtonBox*>())
                    box->button(QDialogButtonBox::Ok)->click();
                completed = dialog->result() == QDialog::Accepted;
            });
            action->trigger();
            QVERIFY2(unexpected.isEmpty(), qPrintable(unexpected));
            QVERIFY(completed);
            QTRY_VERIFY_WITH_TIMEOUT(workspace->has_pages()
                                     && workspace->current_page().analysis_command_id == id.toStdString(), 3000);
            const auto page = workspace->current_page();
            QCOMPARE(page.analysis_command_id, id.toStdString());
            auto* locate = workspace->currentWidget()->findChild<QPushButton*>("monitoring_locate");
            auto* worksheet = window.findChild<WorksheetView*>();
            QVERIFY(locate && worksheet);
            locate->click();
            QTRY_COMPARE(worksheet->selectionModel()->selectedRows().size(), 1);
            QCOMPARE(worksheet->selectionModel()->selectedRows().first().row(), 40);
            if (id == "historical_t2") {
                QVERIFY(page.facts.historical_t2);
                QCOMPARE(page.facts.historical_t2->history_count, 40u);
                QCOMPARE(page.facts.historical_t2->monitored_count, 44u);
            } else {
                QVERIFY(page.facts.mean_shift);
                QCOMPARE(page.facts.mean_shift->starts, std::vector<std::size_t>({41, 63}));
            }
        }
    }

    void commandToWorkspace()
    {
        const auto table = example();
        OutputWorkspace workspace;
        workspace.resize(1130, 795);
        workspace.show();
        for (const auto& id : {QStringLiteral("historical_t2"), QStringLiteral("mean_shift_pelt")}) {
            const auto* cmd = analysis_commands::find(id);
            AnalysisSetupDialog dialog(cmd->dialog_title, names(table), nullptr,
                                       ":/icons/" + cmd->icon_file + ".svg", table.column_types);
            populate(dialog, table, id);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            if (id == "historical_t2") {
                dialog.preselect_columns({0, 1});
                dialog.findChild<QSpinBox*>("history_end")->setValue(40);
                dialog.findChild<QLineEdit*>("history_label")->setText("Line 07 / 2026-12");
            } else {
                AnalysisDialogSnapshot s;
                s.role_columns.insert("value", {"Bore (mm)"});
                s.role_columns.insert("row_label", {"Batch"});
                s.input_texts.insert("min_segment", "8");
                dialog.restore(s);
            }
            capture(dialog, id + "-setup");
            AnalysisConfiguration c;
            dialog.set_accept_validator([&](QString*, QString*) { return apply(dialog, table, id, c).valid; });
            QVERIFY(dialog.try_accept());
            auto page = cmd->run(table, c);
            InterpretationService::enrich(page);
            QVERIFY(!page.plots.empty() && !page.computation_traces.empty());
            if (id == "mean_shift_pelt")
                QCOMPARE(page.facts.mean_shift->starts, std::vector<std::size_t>({41, 63}));
            else
                QCOMPARE(page.facts.historical_t2->monitored_count, 44u);
            show_result(workspace, table, page);
            QCOMPARE(workspace.current_page().analysis_command_id, id.toStdString());
            capture(workspace, id + "-result");
            AnalysisChartWidget chart;
            chart.resize(1080, 490);
            chart.set_model(chart_model_from_plot(page.plots.at(0)));
            chart.show();
            QVERIFY(QTest::qWaitForWindowExposed(&chart));
            capture(chart, id + "-plot");
        }
    }

    void learningCenterWalkthrough()
    {
        using learning::LearningDatasetStore;
        QString error;
        const auto pair = LearningDatasetStore::load_dataset("t2_two_var_shift", &error);
        QVERIFY2(pair.has_value(), qPrintable(error));
        AnalysisConfiguration a;
        a.variable_columns = {1, 2};
        a.historical_t2.history_end = 30;
        const auto page = analysis_commands::find("historical_t2")->run(*pair, a);
        QVERIFY(page.facts.historical_t2);
        QVERIFY(std::abs(page.facts.historical_t2->upper_limit - 11.671881648048368) < 1e-10);
        std::vector<std::string> alarms;
        for (const auto& row : page.tables.at(2).rows)
            if (row.at(3) == "超限") alarms.push_back(row.at(0));
        QCOMPARE(alarms, std::vector<std::string>({"38", "45", "47", "48"}));
        check_navigation(*pair, page, "example-t2", {38, 45, 47, 48});
        const auto sequence = LearningDatasetStore::load_dataset("imr_spi_shift", &error);
        QVERIFY2(sequence.has_value(), qPrintable(error));
        AnalysisConfiguration b;
        b.selection.measurement_column = 1;
        b.selection.time_column = 0;
        b.mean_shift.minimum_length = 15;
        const auto detected = analysis_commands::find("mean_shift_pelt")->run(*sequence, b);
        QVERIFY(detected.facts.mean_shift);
        QCOMPARE(detected.facts.mean_shift->starts, std::vector<std::size_t>{41});
        auto model = chart_model_from_plot(detected.plots.front());
        const chart_interaction::Hit new_segment{chart_interaction::HitKind::Point, 40};
        const auto first = chart_interaction::tooltip_text(model, new_segment);
        QVERIFY(first.contains("新段首行") && first.contains("分段均值"));
        model.language_tag = "en-US";
        QVERIFY(chart_interaction::tooltip_text(model, new_segment).contains("New segment"));
        const chart_interaction::Hit fitted{chart_interaction::HitKind::SeriesPoint, 62, 0, 2};
        const auto fit_tip = chart_interaction::tooltip_text(model, fitted);
        QVERIFY(fit_tip.contains("Segment mean") && fit_tip.contains("Worksheet rows") && fit_tip.contains("41–60"));
        check_navigation(*sequence, detected, "example-pelt", {41});
        if (!destination_.isEmpty()) {
            export_reports(*pair, page, "example-t2");
            export_reports(*sequence, detected, "example-pelt");
        }
    }

    void bilingualReports()
    {
        const auto t = example();
        const auto a = historical_t2_page(t, config(true));
        const auto b = mean_shift_page(t, config(false));
        QVERIFY(a.facts.historical_t2 && b.facts.mean_shift);
        export_reports(t, a, "historical");
        export_reports(t, b, "changes");
        auto quiet = t;
        for (auto& row : quiet.rows) row[0] = "15.0";
        const auto flat = mean_shift_page(quiet, config(false));
        QVERIFY(flat.facts.mean_shift && flat.facts.mean_shift->starts.empty());
        check_navigation(quiet, flat, "flat", {});
        export_reports(quiet, flat, "flat");
        auto selected = config(true);
        selected.hidden_rows = {5, 42};
        selected.excluded_rows = {3, 75};
        const auto filtered = historical_t2_page(t, selected);
        QCOMPARE(filtered.facts.historical_t2->history_count, 39u);
        QCOMPARE(filtered.facts.historical_t2->monitored_count, 43u);
        std::vector<std::size_t> alarms;
        for (std::size_t row = 41; row <= t.rows.size(); ++row) {
            if (row != 76) alarms.push_back(row);
        }
        check_navigation(t, filtered, "filtered", alarms);
        const auto note = ui::row_visibility_footnote(2, 2, 43, 43, true);
        QVERIFY(note.contains("N = 43") && note.contains("隐藏行参与分析和绘图"));
        export_reports(t, filtered, "filtered");
        auto quantized = t;
        for (int i = 0; i < 84; ++i) quantized.rows[i][0] = i < 31 ? "1" : "2";
        export_reports(quantized, mean_shift_page(quantized, config(false)), "quantized");
    }

    void failuresAreNotCleanRuns()
    {
        auto t = example();
        t.rows[12][0] = "NA";
        const auto gap = mean_shift_page(t, config(false));
        QCOMPARE(gap.diagnostics.at(0).code, "shift_missing");
        export_reports(t, gap, "gap", true);
        auto masked = gap;
        masked.configuration.excluded_rows = {3};
        InterpretationService::enrich(masked);
        QCOMPARE(masked.interpretation.front().bullets.size(), 1u);
        QVERIFY(masked.interpretation.back().severity == DiagnosticMessage::Severity::info);
        t = example();
        for (auto& row : t.rows) row[1] = row[0];
        const auto singular = historical_t2_page(t, config(true));
        QCOMPARE(singular.diagnostics.at(0).code, "baseline_singular");
        export_reports(t, singular, "singular", true);
    }

    void downloadedDataIfProvided()
    {
        const auto input = qEnvironmentVariable("DATALAB_MONITORING_FIXTURES");
        if (input.isEmpty()) return;
        const auto boiler = fixture(QDir(input).filePath("boiler.tsv"), 8);
        const auto nile = fixture(QDir(input).filePath("nile.tsv"), 2);
        QCOMPARE(boiler.rows.size(), 25u);
        QCOMPARE(nile.rows.size(), 100u);

        AnalysisConfiguration a;
        a.variable_columns = {0, 1, 2, 3, 4, 5, 6, 7};
        a.historical_t2.history_end = 18;
        const auto t2 = historical_t2_page(boiler, a);
        QVERIFY(t2.facts.historical_t2);
        const double expected[] = {24.697222788798694, 16.61653688825911, 53.87287347218443,
            15.577624564469058, 36.33393927359258, 38.1418479995762, 22.78959622554477};
        QCOMPARE(t2.plots.at(0).values.size(), 7u);
        for (int i = 0; i < 7; ++i)
            QVERIFY(std::abs(t2.plots[0].values[i] - expected[i]) < 1e-9);
        QVERIFY(std::abs(t2.facts.historical_t2->upper_limit - 72.59163918015314) < 1e-9);
        export_reports(boiler, t2, "boiler");
        check_navigation(boiler, t2, "boiler", {});

        AnalysisConfiguration b;
        b.selection.measurement_column = 1;
        b.selection.time_column = 0;
        const auto pelt = mean_shift_page(nile, b);
        QVERIFY(pelt.facts.mean_shift);
        QCOMPARE(pelt.facts.mean_shift->starts, std::vector<std::size_t>{29});
        QCOMPARE(pelt.tables.at(0).rows.at(0).back(), "1899");
        b.mean_shift.penalty = 50000;
        const auto manual = mean_shift_page(nile, b);
        QCOMPARE(manual.facts.mean_shift->starts, std::vector<std::size_t>{29});
        export_reports(nile, pelt, "nile");
    }
};

QTEST_MAIN(MonitoringInteractionTest)
#include "monitoring_interaction_test.moc"
