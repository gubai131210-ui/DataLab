#include "batch_cross_station_page.h"

#include "cross_station_import_dialog.h"
#include "cross_station_tables.h"
#include "cross_station_profile.h"
#include "cross_station_result_builder.h"
#include "file_association_win.h"
#include "mes_batch_types.h"
#include "table_copy.h"
#include "xlsx_exporter.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QSignalBlocker>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QVBoxLayout>
#include <QCoreApplication>

#include <limits>
#include <new>
#include <utility>

BatchCrossStationPage::BatchCrossStationPage(MesApiService* service, PresetRepository* repository,
                                             QWidget* parent)
    : QWidget(parent)
    , service_(service)
    , repository_(repository)
    , runner_(service, this) {
    auto* root = new QVBoxLayout(this);

    auto* title = new QLabel(QStringLiteral("批量跨站查询"), this);
    title->setStyleSheet(QStringLiteral("font-size:18px;font-weight:600;"));
    root->addWidget(title);

    auto* sn_label = new QLabel(QStringLiteral("SN 列表（每行一个 SN，支持从 Excel 粘贴，取首列）"),
                                this);
    sn_label->setWordWrap(true);
    root->addWidget(sn_label);

    sn_input_ = new QTextEdit(this);
    sn_input_->setPlaceholderText(QStringLiteral("每行一个 SN / MAC / CASE / SHIPPING"));
    sn_input_->setMinimumHeight(80);
    sn_input_->setMaximumHeight(120);
    root->addWidget(sn_input_);

    sn_count_label_ = new QLabel(this);
    sn_count_label_->setStyleSheet(QStringLiteral("color:#666666;"));
    root->addWidget(sn_count_label_);

    auto* toolbar = new QHBoxLayout();
    concurrency_input_ = new QSpinBox(this);
    concurrency_input_->setRange(1, 10);
    concurrency_input_->setValue(BatchCrossStationJobConfig{}.max_concurrency);
    concurrency_input_->setToolTip(
        QStringLiteral("批次的并发查询槽数（1–10）。多个 SN 会共享这些查询槽。"));
    toolbar->addWidget(new QLabel(QStringLiteral("并发"), this));
    toolbar->addWidget(concurrency_input_);
    toolbar->addSpacing(8);
    start_button_ = new QPushButton(QStringLiteral("开始查询"), this);
    stop_button_ = new QPushButton(QStringLiteral("停止"), this);
    retry_button_ = new QPushButton(this);
    retry_button_->setToolTip(
        QStringLiteral("只重新查询失败或未查到的行，已成功的结果保持不变。"));
    export_button_ = new QPushButton(QStringLiteral("导出 Excel"), this);
    workspace_import_button_ = new QPushButton(QStringLiteral("导入到 DataLab 工作区"), this);
    workspace_import_button_->setVisible(false);
    wide_output_checkbox_ = new QCheckBox(
        QStringLiteral("宽表输出（一行一 SN）"), this);
    wide_output_checkbox_->setToolTip(
        QStringLiteral("按 SN 透视：每个任务列名为 LineName/WipGroup/TestItem/TestSpec。"));
    toolbar->addWidget(start_button_);
    toolbar->addWidget(stop_button_);
    toolbar->addWidget(retry_button_);
    toolbar->addWidget(export_button_);
    toolbar->addWidget(workspace_import_button_);
    toolbar->addWidget(wide_output_checkbox_);
    toolbar->addStretch(1);
    root->addLayout(toolbar);

    status_label_ = new QLabel(this);
    status_label_->setWordWrap(true);
    root->addWidget(status_label_);

    progress_bar_ = new QProgressBar(this);
    progress_bar_->setVisible(false);
    root->addWidget(progress_bar_);

    auto* splitter = new QSplitter(Qt::Vertical, this);

    auto* task_panel = new QWidget(splitter);
    auto* task_layout = new QVBoxLayout(task_panel);
    task_layout->setContentsMargins(0, 0, 0, 0);
    auto* task_header = new QHBoxLayout();
    task_count_label_ = new QLabel(QStringLiteral("任务清单 (0 项)"), task_panel);
    import_button_ = new QPushButton(QStringLiteral("从测试项库添加…"), task_panel);
    open_profile_button_ = new QPushButton(QStringLiteral("打开方案…"), task_panel);
    import_profile_button_ = new QPushButton(QStringLiteral("导入方案…"), task_panel);
    save_profile_button_ = new QPushButton(QStringLiteral("保存方案"), task_panel);
    save_profile_as_button_ = new QPushButton(QStringLiteral("另存为…"), task_panel);
    clear_tasks_button_ = new QPushButton(QStringLiteral("清空"), task_panel);
    task_header->addWidget(task_count_label_);
    task_header->addStretch(1);
    task_header->addWidget(import_button_);
    task_header->addWidget(open_profile_button_);
    task_header->addWidget(import_profile_button_);
    task_header->addWidget(save_profile_button_);
    task_header->addWidget(save_profile_as_button_);
    task_header->addWidget(clear_tasks_button_);
    task_layout->addLayout(task_header);
    task_table_ = new CrossStationTaskTable(task_panel);
    connect(task_table_, &CrossStationTaskTable::removeRequested, this, &BatchCrossStationPage::remove_task_row);
    task_layout->addWidget(task_table_, 1);

    auto* result_panel = new QWidget(splitter);
    auto* result_layout = new QVBoxLayout(result_panel);
    result_layout->setContentsMargins(0, 0, 0, 0);
    result_layout->addWidget(new QLabel(QStringLiteral("查询结果"), result_panel));
    result_table_ = new QTableView(result_panel);
    result_model_ = new CrossStationResultModel(results_, result_table_);
    result_table_->setModel(result_model_);
    install_table_copy(result_table_);
    result_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    result_table_->setAlternatingRowColors(true);
    refresh_result_table();
    result_layout->addWidget(result_table_, 1);

    splitter->addWidget(task_panel);
    splitter->addWidget(result_panel);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    connect(import_button_, &QPushButton::clicked, this, &BatchCrossStationPage::open_import_dialog);
    connect(open_profile_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::open_profile_dialog);
    connect(import_profile_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::import_profile_dialog);
    connect(save_profile_button_, &QPushButton::clicked, this, &BatchCrossStationPage::save_profile);
    connect(save_profile_as_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::save_profile_as);
    connect(clear_tasks_button_, &QPushButton::clicked, this, &BatchCrossStationPage::clear_tasks);
    connect(start_button_, &QPushButton::clicked, this, &BatchCrossStationPage::start_query);
    connect(stop_button_, &QPushButton::clicked, this, &BatchCrossStationPage::stop_query);
    connect(retry_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::retry_unfinished);
    connect(sn_input_, &QTextEdit::textChanged, this,
            &BatchCrossStationPage::update_sn_count_label);
    connect(export_button_, &QPushButton::clicked, this, &BatchCrossStationPage::export_results);
    connect(workspace_import_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::import_to_workspace_requested);
    connect(wide_output_checkbox_, &QCheckBox::toggled, this, [this]() {
        refresh_result_table();
    });
    connect(&runner_, &BatchCrossStationRunner::rowUpdated, this,
            &BatchCrossStationPage::on_row_updated);
    connect(&runner_, &BatchCrossStationRunner::progressChanged, this,
            &BatchCrossStationPage::on_progress_changed);
    connect(&runner_, &BatchCrossStationRunner::finished, this, &BatchCrossStationPage::on_finished);

    set_busy(false);
    update_sn_count_label();
    status_label_->setText(QStringLiteral("请先添加任务清单，再粘贴 SN 开始查询。"));
    register_mesxq_file_association();
}

void BatchCrossStationPage::update_sn_count_label() {
    int repeated = 0;
    const QStringList unique = dedupe_sn_list(batch_sn_values(), &repeated);
    sn_count_label_->setText(
        repeated > 0
            ? QStringLiteral("共 %1 个 SN（另有 %2 个重复，查询时自动去掉）")
                  .arg(unique.size())
                  .arg(repeated)
            : QStringLiteral("共 %1 个 SN").arg(unique.size()));
}

void BatchCrossStationPage::count_row(const CrossStationResultRow& row, int delta) {
    if (!row.filled) {
        return;
    }
    if (row.previous_measurement)
        previous_count_ += delta;
    if (row.status == CrossStationRowStatus::Succeeded) {
        succeeded_count_ += delta;
    } else if (row.status == CrossStationRowStatus::Failed) {
        failed_count_ += delta;
    }
}

void BatchCrossStationPage::recount_results() {
    succeeded_count_ = 0;
    failed_count_ = 0;
    previous_count_ = 0;
    for (const CrossStationResultRow& row : std::as_const(results_)) {
        count_row(row, 1);
    }
}

int BatchCrossStationPage::unfinished_count() const {
    return results_.size() - succeeded_count_;
}

void BatchCrossStationPage::update_retry_button() {
    const int unfinished = unfinished_count();
    retry_button_->setText(unfinished > 0
                               ? QStringLiteral("重试失败/未完成项（%1）").arg(unfinished)
                               : QStringLiteral("重试失败/未完成项"));
    retry_button_->setEnabled(!runner_.is_running() && unfinished > 0);
}

QString BatchCrossStationPage::result_summary() const {
    const int not_queried = results_.size() - succeeded_count_ - failed_count_;
    QString summary = QStringLiteral("成功 %1，失败 %2").arg(succeeded_count_).arg(failed_count_);
    if (not_queried > 0) {
        summary += QStringLiteral("，未查询 %1").arg(not_queried);
    }
    if (previous_count_)
        summary += QStringLiteral("，其中 %1 项保留上次读数").arg(previous_count_);
    return summary + QStringLiteral("，共 %1 项").arg(results_.size());
}

void BatchCrossStationPage::discard_results() {
    results_.clear();
    last_query_sns_.clear();
    last_query_tasks_.clear();
    recount_results();
    update_retry_button();
}

QStringList BatchCrossStationPage::result_headers() const {
    return use_wide_output() ? cross_station_headers_wide(result_tasks())
                             : cross_station_result_headers();
}

QVector<QStringList> BatchCrossStationPage::result_rows() const {
    return capture_result_rows()();
}

MesResultRows BatchCrossStationPage::capture_result_rows() const {
    if (!use_wide_output()) {
        return {results_.size(), [rows = results_](qsizetype index) {
            const auto& row = rows.at(index);
            return row.filled ? cross_station_row_values(row) : QStringList{};
        }};
    }
    return {last_query_sns_.size(),
            [rows = results_, tasks = last_query_tasks_, sns = last_query_sns_](qsizetype sn) {
                if (!has_filled_cross_station_task(rows, sn, tasks.size()))
                    return QStringList{};
                return pivot_cross_station_wide_row(sns.at(sn), sn, tasks, rows, nullptr);
            }};
}

bool BatchCrossStationPage::has_importable_results() const {
    if (runner_.is_running()) {
        return false;
    }
    for (const CrossStationResultRow& row : results_) {
        if (row.filled) {
            return true;
        }
    }
    return false;
}

void BatchCrossStationPage::set_workspace_import_enabled(bool enabled) {
    workspace_import_button_->setVisible(enabled);
    update_workspace_import_button();
}

const QVector<CrossStationTask>& BatchCrossStationPage::result_tasks() const {
    return results_.isEmpty() ? tasks_ : last_query_tasks_;
}

void BatchCrossStationPage::update_workspace_import_button() {
    workspace_import_button_->setEnabled(has_importable_results());
}

QString BatchCrossStationPage::current_profile_path() const {
    return current_profile_path_;
}

QString BatchCrossStationPage::profile_dialog_dir() const {
    QSettings settings;
    const QString saved = settings.value(QStringLiteral("cross_station/last_profile_dir")).toString();
    if (!saved.isEmpty() && QFileInfo::exists(saved)) {
        return saved;
    }
    QString error;
    const QString profiles = ensure_cross_station_profiles_dir(&error);
    return profiles.isEmpty() ? QCoreApplication::applicationDirPath() : profiles;
}

QStringList BatchCrossStationPage::batch_sn_values() const {
    return parse_batch_sn_lines(sn_input_->toPlainText());
}

bool BatchCrossStationPage::append_tasks(const QVector<CrossStationTask>& incoming) {
    const int added = append_unique_cross_station_tasks(tasks_, incoming);
    if (added < 0) {
        status_label_->setText(QStringLiteral("合并后任务数超过单批限制，请分批导入。"));
        return false;
    }
    refresh_task_table();
    status_label_->setText(QStringLiteral("已追加 %1 项任务。").arg(added));
    return true;
}

bool BatchCrossStationPage::apply_profile_tasks(const QVector<CrossStationTask>& incoming,
                                                bool merge) {
    if (!merge) {
        tasks_ = incoming;
        discard_results();
        refresh_result_table();
        update_workspace_import_button();
        refresh_task_table();
        return true;
    }
    return append_tasks(incoming);
}

bool BatchCrossStationPage::open_profile_file(const QString& path, bool merge, QString* error) {
    if (runner_.is_running()) {
        if (error != nullptr) {
            *error = QStringLiteral("查询进行中，无法加载方案。");
        }
        return false;
    }
    CrossStationProfile profile;
    if (!load_cross_station_profile(path, &profile, error)) {
        return false;
    }
    if (!apply_profile_tasks(profile.tasks, merge)) {
        if (error)
            *error = status_label_->text();
        return false;
    }
    if (!merge)
        current_profile_path_ = QFileInfo(path).absoluteFilePath();
    QSettings settings;
    settings.setValue(QStringLiteral("cross_station/last_profile_dir"),
                      QFileInfo(path).absolutePath());
    const QString action = merge ? QStringLiteral("已导入方案") : QStringLiteral("已打开方案");
    status_label_->setText(QStringLiteral("%1：%2，共 %3 项。")
                               .arg(action, QFileInfo(path).fileName())
                               .arg(tasks_.size()));
    register_mesxq_file_association();
    return true;
}

void BatchCrossStationPage::open_profile_dialog() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开跨站别查询方案"), profile_dialog_dir(),
        cross_station_profile_filter());
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!open_profile_file(path, false, &error)) {
        QMessageBox::warning(this, QStringLiteral("打开失败"), error);
    }
}

void BatchCrossStationPage::import_profile_dialog() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入跨站别查询方案"), profile_dialog_dir(),
        cross_station_profile_filter());
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!open_profile_file(path, true, &error)) {
        QMessageBox::warning(this, QStringLiteral("导入失败"), error);
    }
}

void BatchCrossStationPage::save_profile() {
    if (tasks_.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("保存方案"),
                                 QStringLiteral("任务清单为空，无法保存。"));
        return;
    }
    if (current_profile_path_.isEmpty()) {
        save_profile_as();
        return;
    }
    CrossStationProfile profile;
    profile.tasks = tasks_;
    QString error;
    if (!save_cross_station_profile(current_profile_path_, profile, &error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), error);
        return;
    }
    register_mesxq_file_association();
    status_label_->setText(
        QStringLiteral("方案已保存：%1").arg(QFileInfo(current_profile_path_).fileName()));
}

void BatchCrossStationPage::save_profile_as() {
    if (tasks_.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("另存为"),
                                 QStringLiteral("任务清单为空，无法保存。"));
        return;
    }
    QString error;
    const QString profiles_dir = ensure_cross_station_profiles_dir(&error);
    if (profiles_dir.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("另存为"), error);
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("另存为跨站别查询方案"), profiles_dir + QStringLiteral("/方案.mesxq"),
        cross_station_profile_filter());
    if (path.isEmpty()) {
        return;
    }
    CrossStationProfile profile;
    profile.tasks = tasks_;
    if (!save_cross_station_profile(path, profile, &error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), error);
        return;
    }
    current_profile_path_ = QFileInfo(path).absoluteFilePath();
    QSettings settings;
    settings.setValue(QStringLiteral("cross_station/last_profile_dir"),
                      QFileInfo(path).absolutePath());
    register_mesxq_file_association();
    status_label_->setText(QStringLiteral("方案已保存：%1").arg(QFileInfo(path).fileName()));
}

void BatchCrossStationPage::configure_result_table_layout(bool wide_mode) {
    Q_UNUSED(wide_mode);
    result_table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    result_table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    result_table_->horizontalHeader()->setStretchLastSection(false);
    // Long and wide both Interactive: permanent ResizeToContents freezes on large fills.
    result_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
}

bool BatchCrossStationPage::use_wide_output() const {
    return wide_output_checkbox_->isChecked() && mes_wide_fits(result_tasks().size(), true);
}

void BatchCrossStationPage::apply_result_table_default_widths() {
    const int column_count = result_model_->columnCount();
    if (use_wide_output()) {
        result_table_->horizontalHeader()->setDefaultSectionSize(100);
        if (column_count > 0) {
            result_table_->setColumnWidth(0, 120);
        }
        return;
    }
    static const int kDefaults[] = {120, 150, 100, 100, 120, 120, 100, 80, 80, 90, 120, 100, 160};
    for (int column = 0; column < column_count
         && column < static_cast<int>(sizeof(kDefaults) / sizeof(kDefaults[0]));
         ++column) {
        result_table_->setColumnWidth(column, kDefaults[column]);
    }
}

void BatchCrossStationPage::open_import_dialog() {
    CrossStationImportDialog dialog(repository_, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QVector<CrossStationTask> imported = dialog.tasks();
    append_tasks(imported);
}

void BatchCrossStationPage::clear_tasks() {
    if (runner_.is_running()) {
        return;
    }
    tasks_.clear();
    discard_results();
    update_workspace_import_button();
    current_profile_path_.clear();
    refresh_task_table();
    refresh_result_table();
    status_label_->setText(QStringLiteral("任务清单已清空。"));
}

void BatchCrossStationPage::remove_task_row(int row) {
    if (runner_.is_running() || row < 0 || row >= tasks_.size()) {
        return;
    }
    tasks_.removeAt(row);
    refresh_task_table();
}

void BatchCrossStationPage::refresh_task_table() {
    task_table_->set_tasks(tasks_);
    task_count_label_->setText(QStringLiteral("任务清单 (%1 项)").arg(tasks_.size()));
}

void BatchCrossStationPage::refresh_result_table() {
    const bool fits = mes_wide_fits(result_tasks().size(), true);
    if (!fits) {
        const QSignalBlocker blocker(wide_output_checkbox_);
        wide_output_checkbox_->setChecked(false);
    }
    wide_output_checkbox_->setEnabled(fits);
    wide_output_checkbox_->setText(fits
        ? QStringLiteral("宽表输出（一行一 SN）")
        : QStringLiteral("宽表超过 16384 列，本批使用长表"));
    const bool wide = use_wide_output();
    const QStringList sns = wide && last_query_sns_.isEmpty() ? batch_sn_values() : last_query_sns_;
    result_model_->set_view(result_headers(), sns, static_cast<int>(result_tasks().size()), wide);
    configure_result_table_layout(wide);
    apply_result_table_default_widths();
}

void BatchCrossStationPage::start_query() {
    if (runner_.is_running()) {
        return;
    }
    int repeated = 0;
    const QStringList sns = dedupe_sn_list(batch_sn_values(), &repeated);
    if (sns.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请粘贴至少一个 SN。"));
        return;
    }
    if (tasks_.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"),
                             QStringLiteral("请先添加至少一个测试项任务。"));
        return;
    }
    for (const CrossStationTask& task : tasks_) {
        // TestItem / TestSpec 允许其中之一为空，两个都为空才拦截。
        if (task.test_item.trimmed().isEmpty() && task.test_spec.trimmed().isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("提示"),
                                 QStringLiteral("每个任务至少需要填写 TestItem 或 TestSpec 之一。"));
            return;
        }
    }

    if (!mes_batch_fits(sns.size(), tasks_.size())) {
        status_label_->setText(QStringLiteral("单批最多 %1 行，请分批查询。").arg(kMesMaxBatchRows));
        return;
    }
    QVector<CrossStationResultRow> pending;
    try {
        pending.reserve(sns.size() * tasks_.size());
        for (const QString& sn : sns) {
            for (int task_index = 0; task_index < tasks_.size(); ++task_index) {
                pending.append(make_cross_station_pending_row(tasks_.at(task_index), sn, task_index));
            }
        }
    } catch (const std::bad_alloc&) {
        status_label_->setText(QStringLiteral("查询结果所需内存不足，请分批查询。"));
        return;
    }
    results_ = std::move(pending);
    last_query_sns_ = sns;
    last_query_tasks_ = tasks_;
    recount_results();
    refresh_result_table();
    run_query({});
    status_label_->setText(repeated > 0
                               ? QStringLiteral("已去掉 %1 个重复 SN，正在查询…").arg(repeated)
                               : QStringLiteral("正在查询…"));
}

void BatchCrossStationPage::retry_unfinished() {
    if (runner_.is_running() || last_query_tasks_.isEmpty()) {
        return;
    }
    const int count = unfinished_count();
    if (!count)
        return;
    QSet<int> indices;
    // An empty selection already means all rows. A dense retry needs neither
    // a million indices nor a second copy of all previous result records.
    const bool subset = count < results_.size();
    if (subset)
        indices.reserve(count);
    const auto previous = previous_count_;
    for (int index = 0; index < results_.size(); ++index) {
        const auto& row = results_.at(index);
        if (!cross_station_row_needs_retry(row))
            continue;
        if (subset)
            indices.insert(index);
        // Mark readings before dispatch. Stop can leave an entire SN unstarted.
        if (row.filled && row.query_path != CrossStationQueryPath::None && !row.previous_measurement) {
            results_[index].previous_measurement = true;
            ++previous_count_;
        }
    }
    if (previous != previous_count_)
        refresh_result_table();
    run_query(indices);
    if (runner_.is_running())
        status_label_->setText(QStringLiteral("正在重试 %1 项…").arg(count));
}

void BatchCrossStationPage::run_query(const QSet<int>& only_flat_indices) {
    BatchCrossStationJobConfig config;
    config.input_sns = last_query_sns_;
    config.tasks = last_query_tasks_;
    config.max_concurrency = concurrency_input_->value();
    config.only_flat_indices = only_flat_indices;
    progress_bar_->setRange(0, only_flat_indices.isEmpty() ? results_.size()
                                                           : only_flat_indices.size());
    progress_bar_->setValue(0);
    runner_.start(config);
    set_busy(runner_.is_running());
}

void BatchCrossStationPage::stop_query() {
    // The runner may finish a small batch synchronously.
    status_label_->setText(QStringLiteral("正在停止查询…"));
    runner_.request_stop();
}

void BatchCrossStationPage::export_results() {
    if (export_running_ || runner_.is_running()) {
        return;
    }
    if (results_.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("导出"), QStringLiteral("没有可导出的结果。"));
        return;
    }
    const QString default_name = QStringLiteral("BatchCrossStation_%1.xlsx")
                                     .arg(QDateTime::currentDateTime().toString(
                                         QStringLiteral("yyyyMMdd_HHmmss")));
    const QString file_path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 Excel"), default_name,
        QStringLiteral("Excel 文件 (*.xlsx)"));
    if (file_path.isEmpty()) {
        return;
    }
    export_running_ = true;
    export_button_->setEnabled(false);
    status_label_->setText(QStringLiteral("正在导出 Excel…"));
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, file_path] {
        const QString error = watcher->result();
        watcher->deleteLater();
        export_running_ = false;
        export_button_->setEnabled(!runner_.is_running() && !results_.isEmpty());
        if (error.isEmpty()) {
            status_label_->setText(QStringLiteral("已导出到 %1").arg(file_path));
        } else {
            QMessageBox::warning(this, QStringLiteral("导出失败"), error);
        }
    });
    watcher->setFuture(export_cross_station_table(file_path, result_headers(), results_,
                                                   use_wide_output(), last_query_sns_, last_query_tasks_));
}

void BatchCrossStationPage::on_row_updated(int index, const CrossStationResultRow& row) {
    if (index < 0 || index >= results_.size()) {
        return;
    }
    // Keep the last completed record visible until the retry produces a final
    // result. In particular, a stop after measurement still owns a new reading.
    const auto& before = results_.at(index);
    const bool no_value = row.query_path == CrossStationQueryPath::None;
    if (before.filled && (!row.filled || (row.cancelled && no_value)))
        return;
    auto next = row;
    if (no_value && row.filled && before.filled && before.query_path != CrossStationQueryPath::None) {
        next = before;
        next.cancelled = false;
        next.previous_measurement = true;
        next.status = CrossStationRowStatus::Failed;
        next.error_message = row.error_message;
        next.link_error = row.link_error;
    }
    count_row(before, -1);
    results_[index] = std::move(next);
    count_row(results_.at(index), 1);
    result_model_->result_changed(index);
}

void BatchCrossStationPage::on_progress_changed(int completed, int total, const QString& status) {
    progress_bar_->setRange(0, total);
    progress_bar_->setValue(completed);
    status_label_->setText(QStringLiteral("%1｜本次 %2/%3｜累计成功 %4，失败 %5")
                               .arg(status)
                               .arg(completed)
                               .arg(total)
                               .arg(succeeded_count_)
                               .arg(failed_count_));
}

void BatchCrossStationPage::on_finished(const CrossStationJobStats& stats) {
    set_busy(false);
    if (!stats.error.isEmpty()) {
        status_label_->setText(stats.error);
        return;
    }
    // Keep Interactive; full ResizeToContents on ~1000-row tables freezes the UI.
    status_label_->setText((runner_.was_stopped() ? QStringLiteral("查询已停止：")
                                                  : QStringLiteral("查询完成："))
                           + result_summary() + QStringLiteral("。"));
}

void BatchCrossStationPage::set_busy(bool busy) {
    progress_bar_->setVisible(busy);
    concurrency_input_->setEnabled(!busy);
    update_retry_button();
    start_button_->setEnabled(!busy);
    import_button_->setEnabled(!busy);
    open_profile_button_->setEnabled(!busy);
    import_profile_button_->setEnabled(!busy);
    save_profile_button_->setEnabled(!busy);
    save_profile_as_button_->setEnabled(!busy);
    clear_tasks_button_->setEnabled(!busy);
    sn_input_->setEnabled(!busy);
    stop_button_->setEnabled(busy);
    export_button_->setEnabled(!busy && !export_running_ && !results_.isEmpty());
    workspace_import_button_->setEnabled(!busy && has_importable_results());
}
