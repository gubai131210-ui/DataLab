#include "ui/page_renderer.h"
#include "ui/regularized_prediction_dialog.h"
#include "ui/row_visibility_clipboard.h"

#include "ui/analysis_chart_widget.h"
#include "ui/app_ui_tr.h"
#include "ui/report_table_model.h"
#include "ui/worksheet_sort_filter_proxy.h"
#include "reporting/chart_adapter.h"

#include <QAbstractItemView>
#include <QFile>
#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSaveFile>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableView>
#include <QTextStream>
#include <QVBoxLayout>

#include <set>
#include <memory>
#include <algorithm>
#include <utility>

namespace page_renderer {
namespace {

enum class PageContent { complete, charts, tables, diagnostics, method };

using datalab::ui::ui_tr;
using datalab::ui::ReportTableModel;
using datalab::ui::WorksheetSortFilterProxyModel;

// A pan or a style edit must not replace report labels with the current UI translation.
struct DisplayLabel {
    QString original;
    QString translated;

    void localize(QString& field)
    {
        original = field;
        translated = field = ui_tr(field);
    }

    void restore(std::string& field) const
    {
        if (!original.isEmpty() && field == translated.toStdString()) field = original.toStdString();
    }
};

struct ChartLabels {
    DisplayLabel title, horizontal, fit;

    void localize(ChartModel& model)
    {
        model.language_tag = ui_tr("zh-CN").toStdString();
        if (model.title == QStringLiteral("固定基准 T² 监控图")
            || model.title == QStringLiteral("观测值与分段均值"))
            title.localize(model.title);
        if (model.x_axis_title == QStringLiteral("工作表行号"))
            horizontal.localize(model.x_axis_title);
        if (!model.series.empty() && model.series.front().label == QStringLiteral("分段均值"))
            fit.localize(model.series.front().label);
    }

    datalab::domain::PlotSpec edited_plot(const ChartModel& model) const
    {
        auto plot = plot_from_chart_model(model);
        title.restore(plot.title);
        horizontal.restore(plot.x_axis_title);
        if (!plot.series.empty()) fit.restore(plot.series.front().label);
        return plot;
    }
};

// Claim Copy before a containing workspace can route it to a chart shortcut.
class ResultTableView final : public QTableView {
public:
    using QTableView::QTableView;

protected:
    bool event(QEvent* event) override
    {
        if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
            && static_cast<QKeyEvent*>(event)->matches(QKeySequence::Copy)) {
            if (auto* copy = findChild<QAction*>(QStringLiteral("copy_result_table"))) {
                event->accept();
                if (event->type() == QEvent::KeyPress) {
                    copy->trigger();
                }
                return true;
            }
        }
        return QTableView::event(event);
    }
};

// Both clipboard and CSV use the same view order. Only clipboard narrows to selected rows.
QString view_text(const ReportTableModel& model, const WorksheetSortFilterProxyModel& proxy,
                  QChar separator, const QString& footnote, QModelIndexList selected = {})
{
    const auto& table = model.table();
    QString text;
    QTextStream stream(&text);
    const auto append_cells = [&](const std::vector<std::string>& cells) {
        for (std::size_t column = 0; column < table.headers.size(); ++column) {
            if (column > 0) {
                stream << separator;
            }
            if (column >= cells.size()) {
                continue;
            }
            QString value = QString::fromStdString(cells[column]);
            if (value.contains(separator) || value.contains('"')
                || value.contains('\n') || value.contains('\r')) {
                value.replace('"', QStringLiteral("\"\""));
                stream << '"' << value << '"';
            } else {
                stream << value;
            }
        }
    };
    append_cells(table.headers);
    std::sort(selected.begin(), selected.end(), [](const QModelIndex& a, const QModelIndex& b) {
        return a.row() < b.row();
    });
    const int count = selected.isEmpty() ? proxy.rowCount() : static_cast<int>(selected.size());
    for (int row = 0; row < count; ++row) {
        const QModelIndex view = selected.isEmpty() ? proxy.index(row, 0) : selected.at(row);
        const QModelIndex source = proxy.mapToSource(view);
        if (source.isValid()) {
            stream << '\n';
            append_cells(table.rows[static_cast<std::size_t>(source.row())]);
        }
    }
    stream.flush();
    return footnote.isEmpty() ? text : datalab::ui::append_clipboard_footnote_comments(text, footnote);
}

void add_table_filter(QVBoxLayout* layout, QTableView* grid, WorksheetSortFilterProxyModel* proxy)
{
    auto* bar = new QHBoxLayout();
    auto* search = new QLineEdit(grid->parentWidget());
    search->setObjectName(QStringLiteral("result_table_filter"));
    search->setClearButtonEnabled(true);
    search->setAccessibleName(ui_tr("筛选当前结果表"));
    search->setPlaceholderText(ui_tr("筛选当前表  Ctrl+F"));
    search->setToolTip(ui_tr("按单元格内容筛选。回车进入表格，Esc 清空。仅影响此表的复制和 CSV 导出。"));
    auto* count = new QLabel(grid->parentWidget());
    count->setObjectName(QStringLiteral("result_table_count"));
    const int total = proxy->rowCount();
    const auto apply = [proxy, count, total](const QString& text) {
        proxy->set_text_filter(text);
        const int n = proxy->rowCount();
        count->setText(n == 0 && total > 0 ? ui_tr("无匹配行")
                                           : ui_tr("%1 / %2 行").arg(n).arg(total));
    };
    QObject::connect(search, &QLineEdit::textChanged, grid, apply);
    apply(QString());
    QObject::connect(search, &QLineEdit::returnPressed, grid, [grid] {
        if (grid->model()->rowCount() > 0) {
            grid->setFocus();
        }
    });
    auto* clear = new QShortcut(QKeySequence(Qt::Key_Escape), search);
    clear->setContext(Qt::WidgetShortcut);
    QObject::connect(clear, &QShortcut::activated, search, &QLineEdit::clear);
    bar->addWidget(search, 1);
    bar->addWidget(count);
    layout->addLayout(bar);
}

void add_table_actions(QTableView* grid, ReportTableModel* model,
                       WorksheetSortFilterProxyModel* proxy, const QString& footnote)
{
    auto* copy = new QAction(QStringLiteral("复制表格（TSV）"), grid);
    copy->setObjectName(QStringLiteral("copy_result_table"));
    copy->setShortcut(QKeySequence::Copy);
    copy->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(copy, &QAction::triggered, grid, [grid, model, proxy, footnote] {
        QApplication::clipboard()->setText(view_text(
            *model, *proxy, QLatin1Char('\t'), footnote, grid->selectionModel()->selectedRows()));
    });
    grid->addAction(copy);
    auto* export_table = new QAction(ui_tr("导出当前可见行（CSV）"), grid);
    export_table->setObjectName(QStringLiteral("export_visible_table"));
    QObject::connect(export_table, &QAction::triggered, grid, [grid, model, proxy, footnote] {
        const QPointer<QTableView> guard(grid);
        const QString path = QFileDialog::getSaveFileName(
            grid, ui_tr("导出统计表"), QString::fromStdString(model->table().title) + QStringLiteral(".csv"),
            ui_tr("CSV 文件 (*.csv)"));
        if (path.isEmpty() || !guard) {
            return;
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(grid, ui_tr("导出统计表"), file.errorString());
            return;
        }
        const QByteArray csv = view_text(*model, *proxy, QLatin1Char(','), footnote).toUtf8();
        if (file.write(csv) != csv.size() || !file.commit()) {
            QMessageBox::warning(grid, ui_tr("导出统计表"), file.errorString());
        }
    });
    grid->addAction(export_table);
}

}  // namespace

QString icon_resource(const std::string& analysis_id)
{
    const QString candidate =
        QStringLiteral(":/icons/%1.svg").arg(QString::fromStdString(analysis_id));
    return QFile::exists(candidate) ? candidate : QStringLiteral(":/icons/report.svg");
}

static QWidget* build_page_content(
    const datalab::domain::OutputPage& page,
    QWidget* parent,
    const PageRenderOptions& options,
    const PageContent content,
    const std::optional<std::size_t> table_index = std::nullopt)
{
    auto* container = new QWidget(parent);
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(22, 18, 22, 24);
    layout->setSpacing(14);
    if (options.interactive_charts && content == PageContent::tables) {
        layout->setContentsMargins(4, 2, 4, 4);
        layout->setSpacing(6);
    }

    if (content == PageContent::complete) {
    auto* title_row = new QHBoxLayout();
    auto* title_icon = new QLabel(container);
    title_icon->setPixmap(QIcon(icon_resource(page.id)).pixmap(28, 28));
    title_row->addWidget(title_icon);
    auto* title = new QLabel(QString::fromStdString(page.title), container);
    title->setStyleSheet(QStringLiteral(
        "font-size: 21px; font-weight: 700; color: #20343d; padding: 2px 0 0;"));
    title_row->addWidget(title);
    title_row->addStretch();
    if (options.on_formula_substitution) {
        auto* formula_button = new QPushButton(QStringLiteral("公式代入"), container);
        QObject::connect(formula_button, &QPushButton::clicked, container,
                         [callback = options.on_formula_substitution, page]() {
                             callback(page);
                         });
        title_row->addWidget(formula_button);
    }
    layout->addLayout(title_row);
    }

    if ((content == PageContent::complete || content == PageContent::method)
        && options.include_method) {
        auto* method_card = new QFrame(container);
        method_card->setStyleSheet(QStringLiteral(
            "QFrame { background:#f3f8f9; border:1px solid #d8e7e9; border-radius:8px; }"
            "QLabel { color:#526a73; padding:2px 0; }"));
        auto* method_layout = new QVBoxLayout(method_card);
        method_layout->setContentsMargins(12, 9, 12, 9);
        auto* method = new QLabel(
            QStringLiteral("<b>%1</b><br/>%2")
                .arg(QString::fromStdString(page.method_name).toHtmlEscaped(),
                     QString::fromStdString(page.parameter_summary).toHtmlEscaped()),
            method_card);
        method->setTextFormat(Qt::RichText);
        method->setWordWrap(true);
        method_layout->addWidget(method);
        layout->addWidget(method_card);
    } else if ((content == PageContent::complete || content == PageContent::method)
               && !page.parameter_summary.empty()) {
        auto* summary = new QLabel(
            QString::fromStdString(page.parameter_summary), container);
        summary->setWordWrap(true);
        summary->setStyleSheet(QStringLiteral(
            "background:#f3f8f9; color:#526a73; border:1px solid #d8e7e9;"
            " border-radius:8px; padding:10px;"));
        layout->addWidget(summary);
    }

    const std::size_t excluded_rows = page.configuration.excluded_rows.size();
    const std::size_t hidden_rows = page.configuration.hidden_rows.size();
    std::size_t analysis_n = 0;
    std::size_t display_n = 0;
    if (page.facts.eda.has_value()) {
        analysis_n = page.facts.eda->analysis_n != 0
            ? page.facts.eda->analysis_n
            : page.facts.eda->analysis_eligible_n;
        display_n = page.facts.eda->n != 0 ? page.facts.eda->n : display_n;
    }
    const bool monitoring = page.facts.historical_t2 || page.facts.mean_shift;
    if (page.facts.historical_t2) analysis_n = page.facts.historical_t2->monitored_count;
    if (page.facts.mean_shift) analysis_n = page.facts.mean_shift->observation_count;
    if (display_n == 0 && !page.plots.empty()) {
        display_n = page.plots.front().source_rows.size();
    }
    const QString visibility_footnote = datalab::ui::row_visibility_footnote(
        excluded_rows, hidden_rows, analysis_n, display_n, monitoring);

    if (content == PageContent::complete || content == PageContent::diagnostics) {
    for (const auto& section : page.interpretation) {
        auto* card = new QLabel(container);
        QString text = QStringLiteral("【%1】\n").arg(QString::fromStdString(section.heading));
        for (const auto& bullet : section.bullets) {
            text += QStringLiteral("• ") + QString::fromStdString(bullet) + QLatin1Char('\n');
        }
        card->setText(text.trimmed());
        card->setWordWrap(true);
        const QString color = section.severity == datalab::domain::DiagnosticMessage::Severity::error
            ? QStringLiteral("#fff0f0")
            : section.severity == datalab::domain::DiagnosticMessage::Severity::warning
                ? QStringLiteral("#fff8e6") : QStringLiteral("#f4f6f8");
        card->setStyleSheet(QStringLiteral(
            "background:%1; color:#49636d; padding:11px 13px; border:1px solid #d6e1e5;"
            " border-radius:8px;").arg(color));
        layout->addWidget(card);
    }
    }

    if (content == PageContent::complete || content == PageContent::tables) {
    for (std::size_t current_table = 0; current_table < page.tables.size(); ++current_table) {
        if (table_index.has_value() && *table_index != current_table) {
            continue;
        }
        const auto& table = page.tables[current_table];
        if (!options.interactive_charts || page.tables.size() == 1) {
            auto* caption = new QLabel(QString::fromStdString(table.title), container);
            caption->setTextFormat(Qt::PlainText);
            caption->setWordWrap(true);
            caption->setStyleSheet(QStringLiteral("font-weight: 600; margin-top: 4px;"));
            layout->addWidget(caption);
        }
        auto* model = new datalab::ui::ReportTableModel(container);
        model->set_table(table);
        auto* proxy = new datalab::ui::WorksheetSortFilterProxyModel(container);
        proxy->setSourceModel(model);
        std::set<int> sortable;
        for (int column = 0; column < static_cast<int>(table.headers.size()); ++column) {
            sortable.insert(column);
        }
        proxy->set_sortable_columns(sortable);
        auto* grid = new ResultTableView(container);
        grid->setModel(proxy);
        grid->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
        grid->setSortingEnabled(true);
        grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
        grid->setSelectionMode(QAbstractItemView::ContiguousSelection);
        grid->setSelectionBehavior(QAbstractItemView::SelectRows);
        grid->setContextMenuPolicy(Qt::ActionsContextMenu);
        if (options.interactive_charts) {
            add_table_filter(layout, grid, proxy);
        }
        add_table_actions(grid, model, proxy, visibility_footnote);
        grid->setWordWrap(true);
        grid->setShowGrid(false);
        grid->setMinimumHeight(42);
        grid->verticalHeader()->setDefaultSectionSize(28);
        grid->verticalHeader()->setVisible(false);
        grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        grid->setAlternatingRowColors(true);
        grid->setStyleSheet(QStringLiteral(
            "QTableView { background:#ffffff; alternate-background-color:#f6fafb;"
            " gridline-color:#dbe6e9; border:1px solid #d6e1e5; }"
            "QHeaderView::section { background:#e7f0f3; color:#29434e;"
            " border:0; border-right:1px solid #d6e1e5; padding:7px; font-weight:600; }"));
        grid->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        grid->horizontalHeader()->setMinimumSectionSize(64);
        grid->horizontalHeader()->setMaximumSectionSize(220);
        grid->horizontalHeader()->setStretchLastSection(false);
        if (options.interactive_charts && options.on_rows_selected && !table.row_ids.empty()) {
            QObject::connect(
                grid->selectionModel(),
                &QItemSelectionModel::selectionChanged,
                grid,
                [grid, callback = options.on_rows_selected]() {
                    auto selected = grid->selectionModel()->selectedRows();
                    std::sort(selected.begin(), selected.end(), [](const auto& a, const auto& b) {
                        return a.row() < b.row();
                    });
                    std::vector<std::size_t> rows;
                    for (const auto& index : selected) {
                        // The proxy forwards the stable row ID after sorting and filtering.
                        const auto id = index.data(datalab::ui::ReportRowIdRole);
                        if (id.isValid()) {
                            rows.push_back(static_cast<std::size_t>(id.toULongLong()));
                        }
                    }
                    callback(rows);
                });
        }
        if (options.interactive_charts) {
            grid->horizontalHeader()->setResizeContentsPrecision(100);
            grid->setWordWrap(false);
            grid->setMinimumHeight(160);
        } else {
            grid->resizeRowsToContents();
            grid->setMinimumHeight(24 * static_cast<int>(table.rows.size() + 2));
        }
        grid->resizeColumnsToContents();
        if (options.interactive_charts) {
            grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
            grid->horizontalHeader()->setMaximumSectionSize(1600);
            grid->horizontalHeader()->setSortIndicatorClearable(true);
        }
        layout->addWidget(grid);
    }
    }

    if ((content == PageContent::complete || content == PageContent::diagnostics)
        && !page.diagnostics.empty()) {
        auto* caption = new QLabel(QStringLiteral("诊断信息"), container);
        caption->setStyleSheet(QStringLiteral("font-weight: 600;"));
        layout->addWidget(caption);
        for (const auto& diagnostic : page.diagnostics) {
            auto* diagnostic_row = new QHBoxLayout();
            auto* diagnostic_icon = new QLabel(container);
            const QString icon = diagnostic.severity
                == datalab::domain::DiagnosticMessage::Severity::error
                ? QStringLiteral("error")
                : diagnostic.severity
                    == datalab::domain::DiagnosticMessage::Severity::warning
                    ? QStringLiteral("warning") : QStringLiteral("success");
            diagnostic_icon->setPixmap(
                QIcon(QStringLiteral(":/icons/%1.svg").arg(icon)).pixmap(20, 20));
            diagnostic_row->addWidget(diagnostic_icon);
            auto* message = new QLabel(QString::fromStdString(diagnostic.message), container);
            message->setWordWrap(true);
            const QString background =
                diagnostic.severity == datalab::domain::DiagnosticMessage::Severity::error
                    ? QStringLiteral("#fff0f0")
                    : diagnostic.severity == datalab::domain::DiagnosticMessage::Severity::warning
                        ? QStringLiteral("#fff8e6") : QStringLiteral("#eef8f3");
            message->setStyleSheet(QStringLiteral(
                "background:%1; color:#4d626a; border:1px solid #d6e1e5;"
                " border-radius:6px; padding:8px 10px;").arg(background));
            diagnostic_row->addWidget(message, 1);
            layout->addLayout(diagnostic_row);
        }
    }

    if (content == PageContent::complete || content == PageContent::charts) {
    QGridLayout* plot_grid = nullptr;
    if (page.method_name == "Capability Sixpack") {
        plot_grid = new QGridLayout();
        layout->addLayout(plot_grid);
    }
    for (std::size_t plot_index = 0; plot_index < page.plots.size(); ++plot_index) {
        const auto& plot = page.plots[plot_index];
        auto* chart = new AnalysisChartWidget(container);
        ChartModel model = chart_model_from_plot(plot);
        model.language_tag = options.chart_language_tag;
        ChartLabels labels;
        if (monitoring && options.interactive_charts) labels.localize(model);
        chart->set_model(model);
        chart->set_row_visibility_summary(excluded_rows, hidden_rows, analysis_n, display_n, monitoring);
        chart->setMinimumHeight(280);
        chart->setStyleSheet(QStringLiteral(
            "AnalysisChartWidget { background:#fff; border:1px solid #d6e1e5; border-radius:8px; }"));
        if (options.interactive_charts) {
            if (options.on_rows_selected) {
                QObject::connect(chart, &AnalysisChartWidget::rows_selected, chart,
                                 [handler = options.on_rows_selected](
                                     const std::vector<std::size_t>& rows) {
                                     handler(rows);
                                 });
            }
            if (options.on_display_properties_changed) {
                QObject::connect(
                    chart, &AnalysisChartWidget::display_properties_changed, chart,
                    [handler = options.on_display_properties_changed,
                     plot_index, labels](const ChartModel& model) {
                        handler(plot_index, labels.edited_plot(model));
                    });
            }
        }
        if (plot_grid != nullptr) {
            plot_grid->addWidget(chart, static_cast<int>(plot_index / 2),
                                 static_cast<int>(plot_index % 2));
        } else {
            layout->addWidget(chart, options.interactive_charts && page.plots.size() == 1 ? 1 : 0);
        }
    }
    }
    if (content != PageContent::tables
        && !(content == PageContent::charts && page.plots.size() == 1)) {
        layout->addStretch();
    }
    return container;
}

static QString monitoring_summary(const datalab::domain::InterpretationFacts& facts)
{
    if (const auto& f = facts.historical_t2) {
        return ui_tr("历史 %1 行    监控 %2 行    超限 %3 行    UCL %4")
            .arg(f->history_count).arg(f->monitored_count).arg(f->alarm_count)
            .arg(QString::number(f->upper_limit, 'g', 8));
    }
    const auto& f = *facts.mean_shift;
    return ui_tr("观测 %1 行    变点 %2 个    最短段长 %3    β %4")
        .arg(f.observation_count).arg(f.starts.size()).arg(f.minimum_length)
        .arg(QString::number(f.penalty, 'g', 8));
}

static std::vector<std::size_t> event_rows(const datalab::domain::OutputPage& page)
{
    std::vector<std::size_t> rows;
    if (const auto& shifts = page.facts.mean_shift) {
        for (auto start : shifts->starts) {
            if (start) rows.push_back(start - 1);
        }
    } else if (page.facts.historical_t2 && !page.plots.empty()) {
        const auto& plot = page.plots.front();
        // Never parse the rounded score column or assume that every worksheet row was eligible.
        const auto count = std::min(plot.values.size(), plot.source_rows.size());
        for (std::size_t i = 0; i < count; ++i) {
            if (plot.values[i] > page.facts.historical_t2->upper_limit)
                rows.push_back(plot.source_rows[i]);
        }
    }
    return rows;
}

static QHBoxLayout* monitoring_bar(const datalab::domain::OutputPage& page, QWidget* parent,
                                   const PageRenderOptions& options)
{
    auto* bar = new QHBoxLayout();
    auto* label = new QLabel(monitoring_summary(page.facts), parent);
    label->setObjectName(QStringLiteral("monitoring_summary"));
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    bar->addWidget(label, 1);
    if (!options.on_locate_row) return bar;
    const auto rows = std::make_shared<const std::vector<std::size_t>>(event_rows(page));
    if (rows->empty()) return bar;

    auto* item = new QSpinBox(parent);
    item->setObjectName(QStringLiteral("monitoring_event_index"));
    item->setAccessibleName(page.facts.mean_shift ? ui_tr("变点序号") : ui_tr("超限点序号"));
    item->setToolTip(item->accessibleName());
    item->setRange(1, static_cast<int>(rows->size()));
    item->setSuffix(QStringLiteral(" / %1").arg(rows->size()));
    auto* locate = new QPushButton(parent);
    locate->setObjectName(QStringLiteral("monitoring_locate"));
    const auto refresh = [rows, locate](int index) {
        locate->setText(ui_tr("定位第 %1 行").arg((*rows)[index - 1] + 1));
    };
    refresh(1);
    QObject::connect(item, &QSpinBox::valueChanged, locate, refresh);
    QObject::connect(locate, &QPushButton::clicked, parent,
                     [item, rows, select = options.on_locate_row] {
                         select((*rows)[item->value() - 1]);
                     });
    bar->addWidget(item);
    item->setVisible(rows->size() > 1);
    bar->addWidget(locate);
    return bar;
}

QWidget* build_page_widget(
    const datalab::domain::OutputPage& page,
    QWidget* parent,
    const PageRenderOptions& options)
{
    if (!options.interactive_charts) {
        return build_page_content(page, parent, options, PageContent::complete);
    }
    // The same immutable result feeds lazy interactive sections and complete reports.
    const auto result = std::make_shared<const datalab::domain::OutputPage>(page);
    auto* container = new QWidget(parent);
    container->setObjectName(QStringLiteral("interactive_analysis_page"));
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(8);
    auto* heading = new QHBoxLayout();
    auto* title = new QLabel(QString::fromStdString(page.title), container);
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    QFont title_font = title->font();
    title_font.setPointSize(13);
    title_font.setBold(true);
    title->setFont(title_font);
    heading->addWidget(title, 1);
    if (page.facts.regularized_regression && page.facts.regularized_regression->fitted_model) {
        auto* save = new QPushButton(QStringLiteral("导出模型"), container);
        save->setObjectName(QStringLiteral("export_regularized_model"));
        save->setToolTip(QStringLiteral("保存全量拟合参数，在统计 → 回归中对新工作表批量预测。"));
        QObject::connect(save, &QPushButton::clicked, container, [result, container] {
            datalab::ui::export_regularized_model(*result->facts.regularized_regression->fitted_model,
                                                  container);
        });
        heading->addWidget(save);
    }
    if (options.on_formula_substitution) {
        auto* formula = new QPushButton(QStringLiteral("公式代入"), container);
        QObject::connect(formula, &QPushButton::clicked, container,
            [result, callback = options.on_formula_substitution] { callback(*result); });
        heading->addWidget(formula);
    }
    layout->addLayout(heading);
    QStringList summary;
    if (page.facts.historical_t2 || page.facts.mean_shift) {
        layout->addLayout(monitoring_bar(page, container, options));
    } else if (page.method_metadata.valid_count > 0) {
        summary << QStringLiteral("有效 N = %1").arg(
            static_cast<qulonglong>(page.method_metadata.valid_count));
    }
    if (page.facts.capability.has_value()) {
        const auto& facts = *page.facts.capability;
        for (const auto& metric : {std::make_pair("Cp", facts.cp),
                                  std::make_pair("Cpk", facts.cpk),
                                  std::make_pair("Ppk", facts.ppk)}) {
            if (metric.second.has_value()) {
                summary << QStringLiteral("%1 = %2").arg(
                    QString::fromLatin1(metric.first), QString::number(*metric.second, 'g', 6));
            }
        }
    }
    if (!summary.isEmpty()) {
        auto* metrics = new QLabel(summary.join(QStringLiteral("     ")), container);
        metrics->setTextFormat(Qt::PlainText);
        metrics->setWordWrap(true);
        layout->addWidget(metrics);
    }
    auto* sections = new QTabWidget(container);
    sections->setObjectName(QStringLiteral("analysis_result_sections"));
    sections->setDocumentMode(true);
    const auto add_section = [sections](const QString& name) {
        auto* host = new QWidget(sections);
        auto* host_layout = new QVBoxLayout(host);
        host_layout->setContentsMargins(0, 0, 0, 0);
        sections->addTab(host, name);
        return host;
    };
    if (!page.plots.empty()) {
        QWidget* charts = add_section(QStringLiteral("图表"));
        auto* scroll = new QScrollArea(charts);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(build_page_content(*result, scroll, options, PageContent::charts));
        charts->layout()->addWidget(scroll);
    }
    if (!page.tables.empty()) {
        QWidget* statistics = add_section(QStringLiteral("统计结果"));
        auto* selector = new QComboBox(statistics);
        selector->setObjectName(QStringLiteral("result_table_selector"));
        auto* stack = new QStackedWidget(statistics);
        for (const auto& table : page.tables) {
            selector->addItem(QString::fromStdString(table.title));
            auto* host = new QWidget(stack);
            auto* host_layout = new QVBoxLayout(host);
            host_layout->setContentsMargins(0, 0, 0, 0);
            stack->addWidget(host);
        }
        auto* find = new QShortcut(QKeySequence(QKeySequence::Find), sections);
        find->setContext(Qt::WidgetWithChildrenShortcut);
        QObject::connect(find, &QShortcut::activated, statistics, [sections, statistics, stack] {
            if (sections->currentWidget() != statistics || !stack->currentWidget()) {
                return;
            }
            auto* search = stack->currentWidget()->findChild<QLineEdit*>(
                QStringLiteral("result_table_filter"));
            if (search) {
                search->setFocus();
                search->selectAll();
            }
        });
        selector->setVisible(page.tables.size() > 1);
        selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        selector->setMinimumContentsLength(10);
        statistics->layout()->addWidget(selector);
        statistics->layout()->addWidget(stack);
        const auto show_table = [result, stack, options](int index) {
            if (index < 0 || index >= stack->count()) {
                return;
            }
            QWidget* host = stack->widget(index);
            if (!host->property("result_built").toBool()) {
                host->layout()->addWidget(build_page_content(
                    *result, host, options, PageContent::tables, static_cast<std::size_t>(index)));
                host->setProperty("result_built", true);
            }
            stack->setCurrentIndex(index);
        };
        QObject::connect(selector, &QComboBox::currentIndexChanged, statistics, show_table);
        QObject::connect(sections, &QTabWidget::currentChanged, statistics,
            [sections, statistics, selector, show_table](int) {
                if (sections->currentWidget() == statistics) {
                    show_table(selector->currentIndex());
                }
            });
        if (sections->currentWidget() == statistics) {
            show_table(0);
        }
    }
    int diagnostics_index = -1;
    if (!page.diagnostics.empty() || !page.interpretation.empty()) {
        QWidget* diagnostics = add_section(QStringLiteral("解读与诊断"));
        diagnostics_index = sections->indexOf(diagnostics);
        auto* scroll = new QScrollArea(diagnostics);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(build_page_content(*result, scroll, options, PageContent::diagnostics));
        diagnostics->layout()->addWidget(scroll);
    }
    QWidget* method = add_section(QStringLiteral("方法与参数"));
    auto* method_scroll = new QScrollArea(method);
    method_scroll->setWidgetResizable(true);
    method_scroll->setFrameShape(QFrame::NoFrame);
    method_scroll->setWidget(build_page_content(*result, method_scroll, options, PageContent::method));
    method->layout()->addWidget(method_scroll);
    QStringList warnings;
    QStringList errors;
    for (const auto& diagnostic : page.diagnostics) {
        if (diagnostic.severity != datalab::domain::DiagnosticMessage::Severity::info) {
            auto& messages = diagnostic.severity == datalab::domain::DiagnosticMessage::Severity::error
                ? errors : warnings;
            messages << QString::fromStdString(diagnostic.message);
        }
    }
    for (const auto& interpretation : page.interpretation) {
        if (interpretation.severity != datalab::domain::DiagnosticMessage::Severity::info) {
            for (const auto& bullet : interpretation.bullets) {
                auto& messages = interpretation.severity == datalab::domain::DiagnosticMessage::Severity::error
                    ? errors : warnings;
                messages << QString::fromStdString(bullet);
            }
        }
    }
    warnings.removeDuplicates();
    errors.removeDuplicates();
    const QStringList messages = errors + warnings;
    if (!messages.isEmpty()) {
        auto* warning_row = new QHBoxLayout();
        auto* banner = new QLabel(QStringLiteral("错误 %1 · 警告 %2：%3")
            .arg(errors.size()).arg(warnings.size()).arg(messages.front().simplified().left(180)), container);
        banner->setTextFormat(Qt::PlainText);
        banner->setWordWrap(true);
        banner->setObjectName(QStringLiteral("analysis_warning_summary"));
        banner->setToolTip(messages.join(QLatin1Char('\n')));
        banner->setStyleSheet(errors.isEmpty()
            ? QStringLiteral("padding:6px; color:#8a5a00; background:#fff8e6; border:0;")
            : QStringLiteral("padding:6px; color:#b3261e; background:#fff0f0; border:0;"));
        auto* details = new QPushButton(QStringLiteral("查看详情"), container);
        QObject::connect(details, &QPushButton::clicked, sections,
            [sections, diagnostics_index] { sections->setCurrentIndex(diagnostics_index); });
        warning_row->addWidget(banner, 1);
        warning_row->addWidget(details);
        layout->addLayout(warning_row);
    }
    layout->addWidget(sections, 1);
    return container;
}

}  // namespace page_renderer
