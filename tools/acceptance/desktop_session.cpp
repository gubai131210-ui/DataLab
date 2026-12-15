#include "desktop_session.h"

#include <cmath>
#include <stdexcept>

#include <QApplication>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QImage>
#include <QMenu>
#include <QMouseEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QPointer>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

#include "application/analysis_service.h"
#include "domain/column_extract.h"
#include "infrastructure/project_repository.h"
#include "ui/analysis_chart_widget.h"

namespace datalab::acceptance {
namespace {

void require(bool ok, const char* description)
{
    if (!ok) throw std::runtime_error(description);
}

void flush_widgets()
{
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

domain::OutputPage analyze_in_background(const domain::DataTable& table)
{
    QEventLoop loop;
    QFutureWatcher<domain::OutputPage> watcher;
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([&table] {
        domain::AnalysisConfiguration config;
        config.variable_columns = {1};
        return application::AnalysisService::descriptive(table, config);
    }));
    if (!watcher.isFinished()) loop.exec();
    return watcher.future().takeResult();
}

bool has_content(const QImage& image)
{
    if (image.isNull()) return false;
    const int left = image.width() / 8;
    const int top = image.height() / 8;
    const QRgb first = image.pixel(left, top);
    for (int y = top; y < image.height() - top; y += 3) {
        for (int x = left; x < image.width() - left; x += 3) {
            if (image.pixel(x, y) != first) return true;
        }
    }
    return false;
}

}  // namespace

DesktopSession::DesktopSession()
{
    proxy_.setSourceModel(&model_);
    sheet_.setModel(&proxy_);
    window_.addWidget(&sheet_);
    window_.addWidget(&output_);
    window_.resize(1280, 800);
    window_.setSizes({420, 860});
    window_.show();
    flush_widgets();
}

void DesktopSession::present(const domain::DataTable& table, const domain::OutputPage& page)
{
    require(!output_.has_pages() && output_.count() == 0, "旧项目仍有结果页。");
    model_.set_table(table);
    const int last = static_cast<int>(table.rows.size()) - 1;
    QMenu sort;
    sheet_.add_sort_actions(sort, 0);
    require(sort.actions().size() >= 3, "工作表缺少排序操作。");
    sort.actions().at(1)->trigger();
    const QModelIndex first = proxy_.index(0, 0);
    require(proxy_.mapToSource(first).row() == last, "排序后末行映射错误。");
    sheet_.setCurrentIndex(first);
    sheet_.scroll_source_rows_into_view(&proxy_, {0});
    require(proxy_.mapToSource(sheet_.currentIndex()).row() == 0, "滚动后工作表定位错误。");
    proxy_.set_column_filter(0, QString::number(last + 1));
    require(proxy_.rowCount() == 1 && proxy_.mapToSource(proxy_.index(0, 0)).row() == last,
            "筛选后项目数据或行号不符。");
    proxy_.set_column_filter(0, {});
    QMenu restore;
    sheet_.add_sort_actions(restore, 0);
    require(restore.actions().size() >= 3 && restore.actions().at(2)->isEnabled(),
            "排序后无法恢复导入顺序。");
    restore.actions().at(2)->trigger();
    require(proxy_.mapToSource(proxy_.index(0, 0)).row() == 0
                && proxy_.index(0, 1).data().toString().toStdString() == table.rows[0][1],
            "恢复导入顺序失败。");

    output_.add_page(page);
    output_.show_page(QString::fromStdString(page.id));
    flush_widgets();
    require(output_.count() == 1 && output_.currentIndex() == 0, "结果页未激活。");
    const auto charts = output_.currentWidget()->findChildren<AnalysisChartWidget*>();
    require(!charts.empty() && static_cast<std::size_t>(charts.size()) == page.plots.size(),
            "图表数量与保存的结果页不一致。");
    for (auto* chart : charts) {
        auto* surface = chart->findChild<QWidget*>(QStringLiteral("chart_surface"));
        require(surface && has_content(surface->grab().toImage()), "图表绘图区域为空。");
    }
    require(has_content(sheet_.viewport()->grab().toImage()), "工作表绘制为空。");
}

void DesktopSession::release()
{
    QPointer<QWidget> previous(output_.currentWidget());
    output_.clear_pages();
    model_.set_table({});
    flush_widgets();
    require(previous.isNull() && !output_.has_pages() && output_.count() == 0
                && output_.findChildren<AnalysisChartWidget*>().empty()
                && model_.table().rows.empty(), "切换项目后旧页面、图表或数据仍未释放。");
}

void DesktopSession::exercise(const domain::DataTable& table, const domain::OutputPage& page)
{
    // Re-run the loaded data on a worker, then compare it to the persisted facts.
    const auto recalculated = analyze_in_background(table);
    require(recalculated.facts.descriptive && page.facts.descriptive, "缺少统计结果。");
    const auto& actual = *recalculated.facts.descriptive;
    const auto& saved = *page.facts.descriptive;
    require(actual.n == saved.n && actual.missing_count == saved.missing_count,
            "后台重算的有效样本量或缺失值数不匹配。");
    require(actual.mean && saved.mean && actual.standard_deviation && saved.standard_deviation,
            "后台重算或重开项目后缺少均值或标准差。");
    if (*actual.mean != *saved.mean || *actual.standard_deviation != *saved.standard_deviation) {
        qInfo("Recomputed mean %.17g sd %.17g, reloaded mean %.17g sd %.17g",
              *actual.mean, *actual.standard_deviation, *saved.mean, *saved.standard_deviation);
    }
    require(std::abs(*actual.mean - *saved.mean) <= 1e-12
                && std::abs(*actual.standard_deviation - *saved.standard_deviation) <= 1e-12,
            "后台分析与重新打开的结果不一致。");
    present(table, page);

    // Switch to a different, independently saved project in the same session.
    QTemporaryDir dir;
    require(dir.isValid(), "无法创建切换项目目录。");
    const QString file = dir.filePath(QStringLiteral("另一批次.dlab"));
    domain::DataTable second;
    second.columns = {"id", "value"};
    second.rows = {{"1", "101"}, {"2", "102"}, {"3", "103"}, {"4", "104"}, {"5", "105"}};
    domain::populate_data_table_contract(second);
    const auto other = analyze_in_background(second);
    const infrastructure::ProjectRepository repository;
    require(repository.save(file, second, {}, {other}), "第二个项目保存失败。");
    release();
    domain::DataTable loaded;
    std::vector<domain::CleaningOperation> operations;
    std::vector<domain::OutputPage> pages;
    require(repository.load(file, &loaded, &operations, &pages) && operations.empty()
                && loaded.rows == second.rows && pages.size() == 1
                && pages[0].facts.descriptive && pages[0].facts.descriptive->mean == 103.0,
            "第二个项目内容不符。");
    present(loaded, pages.front());
    release();
    // Run both nested selection modes on an independent grouped fixture.
    // Keep its size constant so the main worksheet can still scale to 1M rows.
    domain::DataTable training;
    training.columns = {"id", "Temperature", "Pressure", "Strength", "Batch"};
    for (int i = 0; i < 1200; ++i) {
        const int x = (i * 13) % 71;
        const int z = (i * 17) % 53;
        training.rows.push_back({std::to_string(i + 1), std::to_string(x), std::to_string(z),
            std::to_string(100 + 2 * x - z + i % 3), std::to_string(i / 10)});
    }
    domain::populate_data_table_contract(training);
    domain::AnalysisConfiguration config;
    auto& reg = config.regularized_regression;
    reg.response_column = 3;
    reg.predictor_columns = {1, 2};
    reg.batch_column = 4;
    reg.folds = 5;
    reg.method = "elastic_net";
    for (const std::string mode : {"auto", "compare"}) {
        reg.tuning = mode;
        const auto fit = application::AnalysisService::regularized_regression(training, config);
        const auto& facts = fit.facts.regularized_regression;
        require(facts && facts->n == 1200 && facts->batches == 120 && facts->fitted_model
                    && facts->fitted_model->valid() && facts->validation_rmse > 0.80
                    && facts->validation_rmse < 0.85, "批次验证误差或模型异常。");
        require(fit.tables.size() == 5 && fit.tables[1].rows.size() == (mode == "auto" ? 1u : 3u)
                    && fit.tables[2].rows.size() == 6 && fit.plots.size() == 1,
                "模型对比或选参记录不完整。");
        if (mode == "auto") continue;
        present(training, fit);
        auto* surface = output_.currentWidget()->findChild<QWidget*>(QStringLiteral("chart_surface"));
        require(surface, "未找到折外预测图。");
        const QPoint pos(15, 8);
        QMouseEvent edit(QEvent::MouseButtonDblClick, QPointF(pos), QPointF(surface->mapToGlobal(pos)),
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(surface, &edit);
        flush_widgets();
        const auto button = [&](const char* name) {
            return output_.currentWidget()->findChild<QPushButton*>(QString::fromLatin1(name));
        };
        auto* title = output_.currentWidget()->findChild<QLineEdit*>(QStringLiteral("chart_title"));
        require(title && title->isVisible() && button("apply_changes") && button("undo_chart")
                    && button("redo_chart") && button("close_panel"), "未能打开图形编辑面板。");
        title->setText(QStringLiteral("批次验证"));
        button("apply_changes")->click();
        require(output_.pages().front().plots.front().title == "批次验证", "图形修改未回写。");
        button("undo_chart")->click();
        require(output_.pages().front().plots.front().title == fit.plots.front().title, "图形撤销失败。");
        button("redo_chart")->click();
        button("close_panel")->click();
        const auto edited = output_.pages();
        const auto model_path = dir.filePath(QStringLiteral("模型与图表.dlab"));
        require(repository.save(model_path, training, {}, edited), "图形与模型保存失败。");
        release();
        pages.clear();
        require(repository.load(model_path, &loaded, &operations, &pages) && pages.size() == 1
                    && pages.front().plots.size() == 1 && pages.front().plots.front().title == "批次验证"
                    && pages.front().plots.front().values == fit.plots.front().values
                    && pages.front().facts.regularized_regression
                    && pages.front().facts.regularized_regression->fitted_model
                    && pages.front().facts.regularized_regression->fitted_model->valid(),
                "重新打开后图表、预测值或模型不一致。");
    }
    require(dir.remove(), "切换后项目仍被占用。");
}

}  // namespace datalab::acceptance
