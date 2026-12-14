#include "desktop_session.h"

#include <cmath>
#include <stdexcept>

#include <QApplication>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QImage>
#include <QMenu>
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
    require(dir.remove(), "切换后第二个项目仍被占用。");
}

}  // namespace datalab::acceptance
