#include "batch_cross_station_page.h"

#include "cross_station_import_dialog.h"
#include "cross_station_profile.h"
#include "cross_station_result_builder.h"
#include "file_association_win.h"
#include "xlsx_exporter.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <QCoreApplication>

namespace {

constexpr auto kOutOfRangeColor = "#FFD6D6";

}  // namespace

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

    auto* toolbar = new QHBoxLayout();
    start_button_ = new QPushButton(QStringLiteral("开始查询"), this);
    stop_button_ = new QPushButton(QStringLiteral("停止"), this);
    export_button_ = new QPushButton(QStringLiteral("导出 Excel"), this);
    workspace_import_button_ = new QPushButton(QStringLiteral("导入到 DataLab 工作区"), this);
    workspace_import_button_->setVisible(false);
    wide_output_checkbox_ = new QCheckBox(
        QStringLiteral("宽表输出（一行一 SN）"), this);
    wide_output_checkbox_->setToolTip(
        QStringLiteral("按 SN 透视：每个任务列名为 LineName/WipGroup/TestItem/TestSpec。"));
    toolbar->addWidget(start_button_);
    toolbar->addWidget(stop_button_);
    toolbar->addWidget(export_button_);
    toolbar->addWidget(workspace_import_button_);
    toolbar->addWidget(wide_output_checkbox_);
    toolbar->addStretch(1);
    root->addLayout(toolbar);

    status_label_ = new QLabel(this);
    status_label_->setWordWrap(true);
    root->addWidget(status_label_);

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
    task_table_ = new QTableWidget(0, 5, task_panel);
    task_table_->setHorizontalHeaderLabels(
        {QStringLiteral("LineName"), QStringLiteral("WipGroup"), QStringLiteral("TestItem"),
         QStringLiteral("TestSpec"), QStringLiteral("操作")});
    task_table_->horizontalHeader()->setStretchLastSection(false);
    task_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    task_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    task_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    task_layout->addWidget(task_table_, 1);

    auto* result_panel = new QWidget(splitter);
    auto* result_layout = new QVBoxLayout(result_panel);
    result_layout->setContentsMargins(0, 0, 0, 0);
    result_layout->addWidget(new QLabel(QStringLiteral("查询结果"), result_panel));
    result_table_ = new QTableWidget(0, cross_station_result_headers().size(), result_panel);
    result_table_->setHorizontalHeaderLabels(cross_station_result_headers());
    result_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    result_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    result_table_->setAlternatingRowColors(true);
    reset_result_table_headers();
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
    connect(export_button_, &QPushButton::clicked, this, &BatchCrossStationPage::export_results);
    connect(workspace_import_button_, &QPushButton::clicked, this,
            &BatchCrossStationPage::import_to_workspace_requested);
    connect(wide_output_checkbox_, &QCheckBox::toggled, this, [this]() {
        reset_result_table_headers();
        refresh_result_table();
    });
    connect(&runner_, &BatchCrossStationRunner::rowUpdated, this,
            &BatchCrossStationPage::on_row_updated);
    connect(&runner_, &BatchCrossStationRunner::progressChanged, this,
            &BatchCrossStationPage::on_progress_changed);
    connect(&runner_, &BatchCrossStationRunner::finished, this, &BatchCrossStationPage::on_finished);

    set_busy(false);
    status_label_->setText(QStringLiteral("请先添加任务清单，再粘贴 SN 开始查询。"));
    register_mesxq_file_association();
}

QStringList BatchCrossStationPage::result_headers() const {
    return use_wide_output() ? cross_station_headers_wide(result_tasks())
                             : cross_station_result_headers();
}

QVector<QStringList> BatchCrossStationPage::result_rows() const {
    QVector<QStringList> rows;
    if (use_wide_output()) {
        const int task_count = last_query_tasks_.size();
        if (task_count == 0) {
            return rows;
        }
        rows.reserve(last_query_sns_.size());
        for (int sn_index = 0; sn_index < last_query_sns_.size(); ++sn_index) {
            bool has_filled_row = false;
            for (int task_index = 0; task_index < task_count; ++task_index) {
                const int index = batch_cross_station_flat_index(sn_index, task_count, task_index);
                if (index < results_.size() && results_.at(index).filled) {
                    has_filled_row = true;
                    break;
                }
            }
            // A stopped query must not import SNs that were never queried.
            if (has_filled_row) {
                rows.append(pivot_cross_station_wide_row(
                    last_query_sns_.at(sn_index), sn_index, last_query_tasks_, results_, nullptr));
            }
        }
        return rows;
    }
    rows.reserve(results_.size());
    for (const CrossStationResultRow& row : results_) {
        if (row.filled) {
            rows.append(cross_station_row_values(row));
        }
    }
    return rows;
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

void BatchCrossStationPage::append_tasks(const QVector<CrossStationTask>& incoming) {
    int added = 0;
    for (const CrossStationTask& task : incoming) {
        bool exists = false;
        for (const CrossStationTask& existing : tasks_) {
            if (cross_station_task_key_equal(existing, task)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            tasks_.append(task);
            ++added;
        }
    }
    refresh_task_table();
    if (added > 0) {
        status_label_->setText(QStringLiteral("已追加 %1 项任务。").arg(added));
    }
}

bool BatchCrossStationPage::apply_profile_tasks(const QVector<CrossStationTask>& incoming,
                                                bool merge) {
    if (!merge) {
        tasks_ = incoming;
        results_.clear();
        last_query_sns_.clear();
        last_query_tasks_.clear();
        reset_result_table_headers();
        refresh_result_table();
        update_workspace_import_button();
        refresh_task_table();
        return true;
    }
    append_tasks(incoming);
    return true;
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
    apply_profile_tasks(profile.tasks, merge);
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
    return wide_output_checkbox_->isChecked();
}

void BatchCrossStationPage::apply_result_table_default_widths() {
    const int column_count = result_table_->columnCount();
    if (use_wide_output()) {
        if (column_count > 0) {
            result_table_->setColumnWidth(0, 120);
        }
        for (int column = 1; column < column_count; ++column) {
            result_table_->setColumnWidth(column, 100);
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

void BatchCrossStationPage::reset_result_table_headers() {
    const QStringList headers = result_headers();
    result_table_->setColumnCount(headers.size());
    result_table_->setHorizontalHeaderLabels(headers);
    configure_result_table_layout(use_wide_output());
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
    results_.clear();
    last_query_sns_.clear();
    last_query_tasks_.clear();
    reset_result_table_headers();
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
    task_table_->setRowCount(0);
    task_table_->setRowCount(tasks_.size());
    for (int row = 0; row < tasks_.size(); ++row) {
        const CrossStationTask& task = tasks_.at(row);
        task_table_->setItem(row, 0, new QTableWidgetItem(task.line_name));
        task_table_->setItem(row, 1, new QTableWidgetItem(task.wip_group));
        task_table_->setItem(row, 2, new QTableWidgetItem(task.test_item));
        task_table_->setItem(row, 3, new QTableWidgetItem(task.test_spec));
        auto* remove_button = new QPushButton(QStringLiteral("删除"), task_table_);
        task_table_->setCellWidget(row, 4, remove_button);
        connect(remove_button, &QPushButton::clicked, this, [this]() {
            auto* button = qobject_cast<QPushButton*>(sender());
            if (button == nullptr) {
                return;
            }
            for (int index = 0; index < task_table_->rowCount(); ++index) {
                if (task_table_->cellWidget(index, 4) == button) {
                    remove_task_row(index);
                    return;
                }
            }
        });
    }
    task_table_->resizeColumnsToContents();
    task_count_label_->setText(QStringLiteral("任务清单 (%1 项)").arg(tasks_.size()));
}

void BatchCrossStationPage::refresh_result_table() {
    const bool wide = use_wide_output();
    const QStringList sns = last_query_sns_.isEmpty() ? batch_sn_values() : last_query_sns_;
    const int estimated_rows = wide ? sns.size() : results_.size();
    const QString previous_status = status_label_->text();
    const bool show_switching = estimated_rows >= 100;
    if (show_switching) {
        status_label_->setText(QStringLiteral("正在切换视图…"));
    }

    result_table_->setUpdatesEnabled(false);
    result_table_->setRowCount(0);

    if (wide) {
        result_table_->setRowCount(sns.size());
        for (int row = 0; row < sns.size(); ++row) {
            QVector<bool> flags;
            const QStringList values =
                pivot_cross_station_wide_row(sns.at(row), row, result_tasks(), results_, &flags);
            for (int column = 0; column < values.size(); ++column) {
                auto* item = new QTableWidgetItem(values.at(column));
                if (column < flags.size() && flags.at(column)) {
                    item->setBackground(QColor(kOutOfRangeColor));
                }
                result_table_->setItem(row, column, item);
            }
        }
    } else {
        result_table_->setRowCount(results_.size());
        for (int row = 0; row < results_.size(); ++row) {
            update_result_row(row, results_.at(row));
        }
    }

    apply_result_table_default_widths();
    result_table_->setUpdatesEnabled(true);

    if (show_switching && !previous_status.isEmpty()
        && previous_status != QStringLiteral("正在切换视图…")) {
        status_label_->setText(previous_status);
    }
}

void BatchCrossStationPage::update_wide_result_row(int sn_index) {
    if (!use_wide_output() || sn_index < 0 || sn_index >= last_query_sns_.size()) {
        return;
    }
    QVector<bool> flags;
    const QStringList values = pivot_cross_station_wide_row(
        last_query_sns_.at(sn_index), sn_index, last_query_tasks_, results_, &flags);
    for (int column = 0; column < values.size(); ++column) {
        QTableWidgetItem* item = result_table_->item(sn_index, column);
        if (item == nullptr) {
            item = new QTableWidgetItem();
            result_table_->setItem(sn_index, column, item);
        }
        item->setText(values.at(column));
        if (column < flags.size() && flags.at(column)) {
            item->setBackground(QColor(kOutOfRangeColor));
        } else {
            item->setData(Qt::BackgroundRole, QVariant());
        }
    }
}

void BatchCrossStationPage::update_result_row(int index, const CrossStationResultRow& row) {
    if (index < 0 || index >= result_table_->rowCount()) {
        return;
    }
    const QStringList values = cross_station_row_values(row);
    for (int column = 0; column < values.size(); ++column) {
        QTableWidgetItem* item = result_table_->item(index, column);
        if (item == nullptr) {
            item = new QTableWidgetItem();
            result_table_->setItem(index, column, item);
        }
        item->setText(values.at(column));
        if (row.out_of_range && column == 6) {
            item->setBackground(QColor(kOutOfRangeColor));
        } else {
            item->setData(Qt::BackgroundRole, QVariant());
        }
    }
}

void BatchCrossStationPage::start_query() {
    if (runner_.is_running()) {
        return;
    }
    const QStringList sns = batch_sn_values();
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

    results_.clear();
    results_.reserve(sns.size() * tasks_.size());
    last_query_sns_ = sns;
    last_query_tasks_ = tasks_;
    for (const QString& sn : sns) {
        for (int task_index = 0; task_index < tasks_.size(); ++task_index) {
            results_.append(make_cross_station_pending_row(tasks_.at(task_index), sn, task_index));
        }
    }
    reset_result_table_headers();
    refresh_result_table();
    set_busy(true);
    status_label_->setText(QStringLiteral("正在查询…"));

    BatchCrossStationJobConfig config;
    config.input_sns = sns;
    config.tasks = tasks_;
    runner_.start(config);
}

void BatchCrossStationPage::stop_query() {
    runner_.request_stop();
    status_label_->setText(QStringLiteral("正在停止查询…"));
}

void BatchCrossStationPage::export_results() {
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
    QString error;
    const bool ok = use_wide_output()
        ? XlsxExporter::write(file_path, result_headers(),
                              cross_station_export_rows_wide(
                                  pivot_cross_station_wide(last_query_sns_, last_query_tasks_,
                                                           results_)),
                              &error)
        : XlsxExporter::write(file_path, cross_station_result_headers(),
                              cross_station_export_rows(results_), &error);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), error);
        return;
    }
    status_label_->setText(QStringLiteral("已导出到 %1").arg(file_path));
}

void BatchCrossStationPage::on_row_updated(int index, const CrossStationResultRow& row) {
    if (index < 0 || index >= results_.size()) {
        return;
    }
    results_[index] = row;
    if (use_wide_output() && !last_query_tasks_.isEmpty()) {
        const int sn_index = index / last_query_tasks_.size();
        update_wide_result_row(sn_index);
        return;
    }
    update_result_row(index, row);
}

void BatchCrossStationPage::on_progress_changed(int completed, int total, const QString& status) {
    status_label_->setText(QStringLiteral("%1（%2/%3）").arg(status).arg(completed).arg(total));
}

void BatchCrossStationPage::on_finished(const CrossStationJobStats& stats) {
    set_busy(false);
    // Keep Interactive; full ResizeToContents on ~1000-row tables freezes the UI.
    if (runner_.was_stopped()) {
        status_label_->setText(
            QStringLiteral("查询已停止：成功 %1，失败 %2，共 %3 项。")
                .arg(stats.succeeded)
                .arg(stats.failed)
                .arg(stats.total));
        return;
    }
    status_label_->setText(
        QStringLiteral("查询完成：成功 %1，失败 %2，共 %3 项。")
            .arg(stats.succeeded)
            .arg(stats.failed)
            .arg(stats.total));
}

void BatchCrossStationPage::set_busy(bool busy) {
    start_button_->setEnabled(!busy);
    import_button_->setEnabled(!busy);
    open_profile_button_->setEnabled(!busy);
    import_profile_button_->setEnabled(!busy);
    save_profile_button_->setEnabled(!busy);
    save_profile_as_button_->setEnabled(!busy);
    clear_tasks_button_->setEnabled(!busy);
    sn_input_->setEnabled(!busy);
    stop_button_->setEnabled(busy);
    export_button_->setEnabled(!busy || !results_.isEmpty());
    workspace_import_button_->setEnabled(!busy && has_importable_results());
}
