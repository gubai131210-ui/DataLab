#include "batch_query_page.h"

#include "mes/mes_batch_result_builder.h"
#include "mes/xlsx_exporter.h"
#include "ui/table_copy.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIntValidator>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <utility>

BatchQueryPage::BatchQueryPage(MesApiService* service, PresetRepository* repository,
                               QWidget* parent)
    : QWidget(parent)
    , service_(service)
    , repository_(repository)
    , batch_runner_(service, this)
    , batch_table_model_(new MesBatchTableModel(this)) {
    auto* batch_root = new QVBoxLayout(this);
    batch_root->setContentsMargins(0, 0, 0, 0);

    batch_api_selector_ = new QComboBox(this);
    batch_api_selector_->addItem(QStringLiteral("查询序号信息（GetSnInfo）"),
                                 QStringLiteral("GetSnInfo"));
    batch_api_selector_->addItem(QStringLiteral("查询灵活关联（QueryFlexibleLink）"),
                                 QStringLiteral("QueryFlexibleLink"));
    batch_api_selector_->addItem(QStringLiteral("查询测试值（TestValueQuery）"),
                                 QStringLiteral("TestValueQuery"));
    batch_api_selector_->addItem(QStringLiteral("时间范围查询测试值"),
                                 QStringLiteral("TimeRangeTestValueQuery"));

    batch_input_ = new QTextEdit(this);
    batch_input_->setPlaceholderText(QStringLiteral(
        "请粘贴 Excel 第一列内容，每行一条：\nSN001\nSN002\nSN003"));
    batch_input_->setMinimumHeight(90);
    batch_input_->setMaximumHeight(110);
    batch_input_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    batch_wip_group_ = new QLineEdit(this);
    batch_wip_group_->setObjectName(QStringLiteral("batchWipGroup"));
    batch_wip_group_->setPlaceholderText(QStringLiteral("例如：M13_RNS"));
    batch_wip_group_->setMinimumHeight(26);

    batch_flexible_group_ = new QLineEdit(this);
    batch_flexible_group_->setPlaceholderText(QStringLiteral("LinkGroup，可为空"));
    batch_flexible_group_->setMinimumHeight(26);
    batch_use_internal_sn_direct_ = new QCheckBox(
        QStringLiteral("是否使用内部序号直接查询"), this);
    batch_use_internal_sn_direct_->setChecked(true);

    batch_route_start_label_ = new QLabel(QStringLiteral("开始时间"), this);
    batch_route_end_label_ = new QLabel(QStringLiteral("结束时间"), this);
    batch_route_start_time_ = new QDateTimeEdit(this);
    batch_route_end_time_ = new QDateTimeEdit(this);
    const QString time_display = QStringLiteral("yyyy-MM-dd HH:mm:ss");
    batch_route_start_time_->setDisplayFormat(time_display);
    batch_route_end_time_->setDisplayFormat(time_display);
    batch_route_start_time_->setCalendarPopup(true);
    batch_route_end_time_->setCalendarPopup(true);
    batch_route_start_time_->setFixedWidth(158);
    batch_route_end_time_->setFixedWidth(158);
    batch_route_start_time_->setFixedHeight(24);
    batch_route_end_time_->setFixedHeight(24);
    const QDate today = QDate::currentDate();
    batch_route_start_time_->setDateTime(QDateTime(today, QTime(0, 0, 0)));
    batch_route_end_time_->setDateTime(QDateTime(today, QTime(23, 59, 59)));

    batch_internal_sn_row_widget_ = new QWidget(this);
    auto* internal_sn_row = new QHBoxLayout(batch_internal_sn_row_widget_);
    internal_sn_row->setContentsMargins(0, 0, 0, 0);
    internal_sn_row->setSpacing(8);
    internal_sn_row->addWidget(batch_use_internal_sn_direct_);
    internal_sn_row->addWidget(batch_route_start_label_);
    internal_sn_row->addWidget(batch_route_start_time_);
    internal_sn_row->addStretch(1);

    batch_test_value_wide_output_ = new QCheckBox(
        QStringLiteral("宽表输出（TestItem 按列展开）"), this);
    batch_test_value_wide_output_->setToolTip(
        QStringLiteral("每个 SN 一行，每个 TestItem 占值/上限/下限/状态四列。"));

    batch_wide_output_row_widget_ = new QWidget(this);
    auto* wide_output_row = new QHBoxLayout(batch_wide_output_row_widget_);
    wide_output_row->setContentsMargins(0, 0, 0, 0);
    wide_output_row->setSpacing(8);
    wide_output_row->addWidget(batch_test_value_wide_output_);
    wide_output_row->addWidget(batch_route_end_label_);
    wide_output_row->addWidget(batch_route_end_time_);
    wide_output_row->addStretch(1);

    batch_internal_sn_row_widget_->setVisible(false);
    batch_wide_output_row_widget_->setVisible(false);

    batch_concurrency_ = new QLineEdit(this);
    batch_concurrency_->setObjectName(QStringLiteral("batchConcurrency"));
    batch_concurrency_->setText(QStringLiteral("3"));
    batch_concurrency_->setFixedWidth(44);
    batch_concurrency_->setMaxLength(2);
    batch_concurrency_->setAlignment(Qt::AlignCenter);
    batch_concurrency_->setValidator(new QIntValidator(1, 10, batch_concurrency_));
    batch_concurrency_->setToolTip(QStringLiteral("同时发起的 MES 请求数量（1–10）"));
    connect(batch_concurrency_, &QLineEdit::editingFinished, this, [this]() {
        bool ok = false;
        int value = batch_concurrency_->text().trimmed().toInt(&ok);
        if (!ok || value < 1) {
            value = 1;
        } else if (value > 10) {
            value = 10;
        }
        batch_concurrency_->setText(QString::number(value));
    });

    batch_test_item_button_ = new QPushButton(
        QStringLiteral("选择 TestItem/TestSpec XLSX（两列）"), this);
    batch_preset_import_button_ = new QPushButton(QStringLiteral("从测试项库导入"), this);
    batch_flexible_preset_import_button_ = new QPushButton(
        QStringLiteral("从测试项库导入 Group"), this);
    batch_test_item_file_label_ = new QLabel(QStringLiteral("未选择 TestItem/TestSpec 文件"), this);

    batch_test_item_row_widget_ = new QWidget(this);
    auto* batch_test_item_row = new QHBoxLayout(batch_test_item_row_widget_);
    batch_test_item_row->setContentsMargins(0, 0, 0, 0);
    batch_test_item_row->addWidget(batch_test_item_button_);
    batch_test_item_row->addWidget(batch_preset_import_button_);
    batch_test_item_row->addWidget(batch_test_item_file_label_, 1);

    batch_start_button_ = new QPushButton(QStringLiteral("开始查询"), this);
    batch_stop_button_ = new QPushButton(QStringLiteral("停止"), this);
    batch_clear_button_ = new QPushButton(QStringLiteral("清空输入和结果"), this);
    batch_export_button_ = new QPushButton(QStringLiteral("导出 XLSX"), this);
    batch_import_button_ = new QPushButton(QStringLiteral("导入到 DataLab 工作区"), this);
    batch_retry_button_ = new QPushButton(this);
    batch_retry_button_->setToolTip(
        QStringLiteral("只重新查询失败或被停止的行，已成功的结果保持不变。"));
    batch_stop_button_->setEnabled(false);
    batch_export_button_->setEnabled(false);
    batch_import_button_->setEnabled(false);

    auto* batch_toolbar = new QWidget(this);
    auto* batch_buttons = new QHBoxLayout(batch_toolbar);
    batch_buttons->setContentsMargins(0, 6, 0, 6);
    auto* batch_concurrency_label = new QLabel(QStringLiteral("并发"), batch_toolbar);
    batch_buttons->addWidget(batch_concurrency_label);
    batch_buttons->addWidget(batch_concurrency_);
    batch_buttons->addSpacing(8);
    batch_buttons->addWidget(batch_start_button_);
    batch_buttons->addWidget(batch_stop_button_);
    batch_buttons->addWidget(batch_retry_button_);
    batch_buttons->addWidget(batch_clear_button_);
    batch_buttons->addWidget(batch_export_button_);
    batch_buttons->addWidget(batch_import_button_);
    batch_buttons->addStretch(1);

    batch_progress_ = new QProgressBar(this);
    batch_progress_->setVisible(false);
    batch_status_ = new QLabel(QStringLiteral("尚未开始"), this);

    batch_table_ = new QTableView(this);
    batch_table_->setModel(batch_table_model_);
    batch_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    install_table_copy(batch_table_);
    batch_table_->setAlternatingRowColors(true);
    batch_table_->horizontalHeader()->setStretchLastSection(true);
    batch_table_->setMinimumHeight(190);

    batch_table_refresh_timer_ = new QTimer(this);
    batch_table_refresh_timer_->setSingleShot(true);
    batch_table_refresh_timer_->setInterval(150);

    batch_root->addWidget(new QLabel(QStringLiteral("查询接口"), this));
    batch_root->addWidget(batch_api_selector_);
    batch_root->addWidget(new QLabel(QStringLiteral("批量输入"), this));
    batch_root->addWidget(batch_input_);
    batch_input_count_label_ = new QLabel(this);
    batch_input_count_label_->setStyleSheet(QStringLiteral("color:#666666;"));
    batch_root->addWidget(batch_input_count_label_);
    batch_wip_group_label_ = new QLabel(
        QStringLiteral("TestValueQuery 的 WipGroup（必填）"), this);
    batch_root->addWidget(batch_wip_group_label_);
    batch_root->addWidget(batch_wip_group_);
    batch_flexible_group_label_ = new QLabel(
        QStringLiteral("QueryFlexibleLink 的 Group（可选）"), this);
    batch_root->addWidget(batch_flexible_group_label_);
    batch_root->addWidget(batch_flexible_group_);
    batch_root->addWidget(batch_flexible_preset_import_button_);
    batch_root->addWidget(batch_internal_sn_row_widget_);
    batch_root->addWidget(batch_wide_output_row_widget_);
    batch_test_item_label_ = new QLabel(
        QStringLiteral("TestValueQuery：XLSX 第一列 TestItem，第二列 TestSpec"), this);
    batch_root->addWidget(batch_test_item_label_);
    batch_root->addWidget(batch_test_item_row_widget_);
    batch_root->addWidget(batch_progress_);
    batch_root->addWidget(batch_status_);
    batch_root->addWidget(batch_toolbar);
    batch_root->addWidget(batch_table_, 1);

    connect(batch_start_button_, &QPushButton::clicked, this, &BatchQueryPage::start_batch_query);
    connect(batch_stop_button_, &QPushButton::clicked, this, [this]() {
        // A small batch can finish synchronously. The finished slot owns the final text.
        batch_stop_button_->setEnabled(false);
        batch_status_->setText(QStringLiteral("正在停止查询…"));
        batch_runner_.request_stop();
    });
    connect(batch_table_refresh_timer_, &QTimer::timeout, this,
            &BatchQueryPage::flush_batch_table_updates);
    connect(&batch_runner_, &MesBatchRunner::taskCompleted, this,
            &BatchQueryPage::on_batch_task_completed);
    connect(&batch_runner_, &MesBatchRunner::progressChanged, this,
            &BatchQueryPage::on_batch_progress);
    connect(&batch_runner_, &MesBatchRunner::finished, this, &BatchQueryPage::on_batch_finished);
    connect(&batch_runner_, &MesBatchRunner::routeFilterCompleted, this,
            &BatchQueryPage::on_route_filter_completed);
    connect(batch_clear_button_, &QPushButton::clicked, this, &BatchQueryPage::clear_batch);
    connect(batch_retry_button_, &QPushButton::clicked, this,
            &BatchQueryPage::retry_failed_batch);
    connect(batch_input_, &QTextEdit::textChanged, this,
            &BatchQueryPage::update_input_count_label);
    connect(batch_export_button_, &QPushButton::clicked, this, &BatchQueryPage::export_batch);
    connect(batch_import_button_, &QPushButton::clicked, this,
            &BatchQueryPage::import_to_workspace_requested);
    connect(batch_api_selector_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { update_batch_page_ui(); });
    connect(batch_use_internal_sn_direct_, &QCheckBox::toggled, this,
            [this]() { update_batch_page_ui(); });
    connect(batch_test_value_wide_output_, &QCheckBox::toggled, this, [this]() {
        if (!batch_rows_.isEmpty() && !batch_running_) {
            reset_batch_table_view();
        }
    });
    connect(batch_test_item_button_, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择 TestItem XLSX 文件"), {},
            QStringLiteral("Excel 文件 (*.xlsx)"));
        if (path.isEmpty()) {
            return;
        }
        QString error;
        const QVector<TestValueInput> items = read_test_value_inputs(path, &error);
        if (items.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("TestItem 文件无效"), error);
            return;
        }
        batch_test_items_ = items;
        batch_test_item_file_ = path;
        batch_test_item_file_label_->setText(
            QStringLiteral("%1（%2 项）").arg(QFileInfo(path).fileName()).arg(items.size()));
    });
    connect(batch_preset_import_button_, &QPushButton::clicked, this, [this]() {
        open_preset_import(PresetImportMode::BatchTestValue);
    });
    connect(batch_flexible_preset_import_button_, &QPushButton::clicked, this, [this]() {
        open_preset_import(PresetImportMode::BatchFlexibleLink);
    });

    update_batch_page_ui();
    update_input_count_label();
}

void BatchQueryPage::update_input_count_label() {
    int repeated = 0;
    const QStringList unique = dedupe_sn_list(batch_input_values(), &repeated);
    batch_input_count_label_->setText(
        repeated > 0
            ? QStringLiteral("共 %1 条（另有 %2 条重复，查询时自动去掉）")
                  .arg(unique.size())
                  .arg(repeated)
            : QStringLiteral("共 %1 条").arg(unique.size()));
}

void BatchQueryPage::count_batch_row(const BatchRow& row, int delta) {
    if (!row.filled) {
        return;
    }
    if (is_failed_batch_row(row)) {
        failed_count_ += delta;
    } else {
        succeeded_count_ += delta;
    }
}

void BatchQueryPage::update_retry_button() {
    batch_retry_button_->setText(failed_count_ > 0
                                     ? QStringLiteral("重试失败项（%1）").arg(failed_count_)
                                     : QStringLiteral("重试失败项"));
    // Results belong to the interface they were queried with; after switching interface
    // the old rows can no longer be re-queried consistently.
    batch_retry_button_->setEnabled(
        !batch_running_ && failed_count_ > 0 && !last_tasks_.isEmpty()
        && batch_api_selector_->currentData().toString() == last_config_.api_name);
}

bool BatchQueryPage::read_concurrency(int* concurrency) {
    bool ok = false;
    *concurrency = batch_concurrency_->text().trimmed().toInt(&ok);
    if (!ok || *concurrency < 1 || *concurrency > 10) {
        batch_status_->setText(QStringLiteral("并发数请输入 1–10 的整数。"));
        return false;
    }
    return true;
}

void BatchQueryPage::enter_running_state(int progress_total) {
    batch_running_ = true;
    batch_api_selector_->setEnabled(false);
    batch_test_item_row_widget_->setEnabled(false);
    batch_wide_output_row_widget_->setEnabled(false);
    batch_start_button_->setEnabled(false);
    batch_stop_button_->setEnabled(true);
    batch_clear_button_->setEnabled(false);
    batch_export_button_->setEnabled(false);
    batch_import_button_->setEnabled(false);
    update_retry_button();
    batch_progress_->setVisible(true);
    batch_progress_->setRange(0, progress_total);
    batch_progress_->setValue(0);
    emit running_changed(true);
}

void BatchQueryPage::retry_failed_batch() {
    if (batch_running_ || batch_runner_.is_running()) {
        return;
    }
    QVector<BatchTask> tasks;
    QVector<int> row_indices;
    for (const BatchTask& task : std::as_const(last_tasks_)) {
        if (task.index < 0 || task.index >= batch_rows_.size()
            || !is_failed_batch_row(batch_rows_.at(task.index))) {
            continue;
        }
        // The runner addresses its results by task index, so the subset is renumbered.
        BatchTask retry_task = task;
        retry_task.index = tasks.size();
        row_indices.append(task.index);
        tasks.append(retry_task);
    }
    if (tasks.isEmpty()) {
        return;
    }
    BatchJobConfig config = last_config_;
    config.tasks = tasks;
    // A partial retry belongs to the same SN/time snapshot as its successful siblings.
    config.reuse_route_times = true;
    config.route_filter_input_sns.clear();
    if (!read_concurrency(&config.max_concurrency)) {
        return;
    }
    retry_row_indices_ = row_indices;
    enter_running_state(tasks.size());
    batch_status_->setText(QStringLiteral("正在重试 %1 项…").arg(tasks.size()));
    batch_runner_.start(config);
}

QStringList BatchQueryPage::result_headers() const {
    return batch_table_model_->headers();
}

QVector<QStringList> BatchQueryPage::result_rows() const {
    return capture_result_rows()();
}

MesResultRows BatchQueryPage::capture_result_rows() const {
    if (batch_use_wide_table()) {
        auto rows = batch_table_model_->export_rows();
        return {rows.size(), [rows](qsizetype index) { return rows.at(index); }};
    }
    return {batch_rows_.size(),
            [rows = batch_rows_, width = result_headers().size(),
             flexible = current_api_name() == QLatin1String("QueryFlexibleLink")](qsizetype index) {
                const BatchRow& row = rows.at(index);
                if (!row.filled)
                    return QStringList{};
                return flexible ? aligned_flexible_values(row.values, width) : row.values;
            }};
}

bool BatchQueryPage::has_importable_results() const {
    return !batch_running_ && has_filled_batch_rows();
}

QString BatchQueryPage::current_api_name() const {
    return batch_rows_.isEmpty() ? batch_api_selector_->currentData().toString()
                                 : last_config_.api_name;
}

bool BatchQueryPage::is_running() const {
    return batch_running_ || batch_runner_.is_running();
}

bool BatchQueryPage::has_filled_batch_rows() const {
    return succeeded_count_ + failed_count_ > 0;
}

void BatchQueryPage::open_preset_import(PresetImportMode mode) {
    PresetImportDialog dialog(repository_, mode, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.has_selection()) {
        return;
    }
    const PresetImportSelection selected = dialog.selection();
    switch (mode) {
    case PresetImportMode::BatchTestValue:
        batch_wip_group_->setText(selected.group.name);
        batch_test_items_.clear();
        for (const PresetTestItem& item : selected.items) {
            batch_test_items_.append({item.test_item, item.test_spec});
        }
        batch_test_item_file_.clear();
        batch_test_item_file_label_->setText(
            QStringLiteral("来自测试项库：%1 / %2（%3 项）")
                .arg(selected.line.name, selected.group.name)
                .arg(batch_test_items_.size()));
        batch_status_->setText(
            QStringLiteral("已从测试项库导入 %1 项 TestItem。").arg(batch_test_items_.size()));
        break;
    case PresetImportMode::BatchFlexibleLink:
        batch_flexible_group_->setText(selected.group.name);
        batch_status_->setText(
            QStringLiteral("已从测试项库导入 Group：%1").arg(selected.group.name));
        break;
    default:
        break;
    }
}

QStringList BatchQueryPage::batch_input_values() const {
    QStringList inputs;
    const QStringList lines = batch_input_->toPlainText().split(
        QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const QString value = line.split(QLatin1Char('\t')).value(0).trimmed();
        if (!value.isEmpty()) {
            inputs.append(value);
        }
    }
    return inputs;
}

void BatchQueryPage::update_batch_page_ui() {
    const QString api_name = batch_api_selector_->currentData().toString();
    const bool is_test_value = api_name == QLatin1String("TestValueQuery");
    const bool is_time_range = api_name == QLatin1String("TimeRangeTestValueQuery");
    const bool is_test_value_mode = is_test_value || is_time_range;
    const bool is_flexible_link = api_name == QLatin1String("QueryFlexibleLink");

    configure_batch_table_layout(batch_use_wide_table());

    batch_wip_group_label_->setVisible(is_test_value_mode);
    batch_wip_group_->setVisible(is_test_value_mode);
    batch_internal_sn_row_widget_->setVisible(is_test_value_mode);
    batch_wide_output_row_widget_->setVisible(is_test_value_mode);
    batch_route_start_label_->setVisible(is_time_range);
    batch_route_start_time_->setVisible(is_time_range);
    batch_route_end_label_->setVisible(is_time_range);
    batch_route_end_time_->setVisible(is_time_range);
    batch_test_item_label_->setVisible(is_test_value_mode);
    batch_test_item_row_widget_->setVisible(is_test_value_mode);
    batch_test_item_button_->setVisible(is_test_value_mode);
    batch_test_item_file_label_->setVisible(is_test_value_mode);
    batch_flexible_group_label_->setVisible(is_flexible_link);
    batch_flexible_group_->setVisible(is_flexible_link);
    batch_flexible_preset_import_button_->setVisible(is_flexible_link);
    batch_preset_import_button_->setVisible(is_test_value_mode);
    if (is_time_range) {
        batch_wip_group_label_->setText(
            QStringLiteral("TimeRangeTestValueQuery 的 WipGroup（必填）"));
    } else if (is_test_value) {
        batch_wip_group_label_->setText(
            QStringLiteral("TestValueQuery 的 WipGroup（必填）"));
    }
    update_retry_button();
}

bool BatchQueryPage::batch_use_wide_table() const {
    const QString api_name = current_api_name();
    return (api_name == QLatin1String("TestValueQuery")
            || api_name == QLatin1String("TimeRangeTestValueQuery"))
        && batch_test_value_wide_output_->isChecked()
        && mes_wide_fits(last_config_.test_items.size(), false);
}

bool BatchQueryPage::batch_include_route_time_in_wide() const {
    const QString api_name = current_api_name();
    return api_name == QLatin1String("TestValueQuery")
        || api_name == QLatin1String("TimeRangeTestValueQuery");
}

void BatchQueryPage::configure_batch_table_layout(bool wide_mode) {
    if (wide_mode) {
        batch_table_->horizontalHeader()->setStretchLastSection(false);
        batch_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    } else {
        batch_table_->horizontalHeader()->setStretchLastSection(true);
        batch_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    }
}

QStringList BatchQueryPage::batch_headers() const {
    const QString api_name = current_api_name();
    if (batch_use_wide_table()) {
        return batch_headers_test_value_wide(last_config_.test_items,
                                             batch_include_route_time_in_wide());
    }
    return batch_headers_for_api(api_name, batch_rows_);
}
void BatchQueryPage::reset_batch_table_view() {
    const bool fits = mes_wide_fits(last_config_.test_items.size(), false);
    if (!fits) {
        const QSignalBlocker blocker(batch_test_value_wide_output_);
        batch_test_value_wide_output_->setChecked(false);
    }
    batch_test_value_wide_output_->setEnabled(fits);
    batch_test_value_wide_output_->setText(fits
        ? QStringLiteral("宽表输出（TestItem 按列展开）")
        : QStringLiteral("宽表超过 16384 列，本批使用长表"));
    if (batch_rows_.isEmpty()) {
        // The time filter has not determined the actual SN x item count yet.
        batch_table_model_->clear_table();
        return;
    }
    configure_batch_table_layout(batch_use_wide_table());
    if (batch_use_wide_table()) {
        batch_table_model_->reset_wide_view(batch_inputs_, last_config_.test_items,
                                             batch_include_route_time_in_wide());
        for (int index = 0; index < batch_rows_.size(); ++index) {
            if (batch_rows_.at(index).filled) {
                batch_table_model_->update_task_row(index, batch_rows_.at(index));
            }
        }
        batch_table_model_->flush_dirty_rows();
        return;
    }

    batch_table_model_->reset_task_view(current_api_name(), batch_headers(), batch_rows_.size());
    for (int index = 0; index < batch_rows_.size(); ++index) {
        if (batch_rows_.at(index).filled) {
            batch_table_model_->update_task_row(index, batch_rows_.at(index));
        }
    }
    batch_table_model_->sync_flexible_headers();
    batch_table_model_->flush_dirty_rows();
}

void BatchQueryPage::start_batch_query() {
    if (batch_running_ || batch_runner_.is_running()) {
        return;
    }
    // Kept local until every check passes: batch_inputs_ describes the rows on screen.
    const QStringList inputs = dedupe_sn_list(batch_input_values());
    if (inputs.isEmpty()) {
        batch_status_->setText(QStringLiteral("请输入至少一条查询内容。"));
        return;
    }
    const QString api_name = batch_api_selector_->currentData().toString();
    const bool is_test_value = api_name == QLatin1String("TestValueQuery");
    const bool is_time_range = api_name == QLatin1String("TimeRangeTestValueQuery");
    if ((is_test_value || is_time_range) && batch_test_items_.isEmpty()) {
        batch_status_->setText(QStringLiteral("请先选择两列 TestItem/TestSpec 的 XLSX 文件。"));
        return;
    }
    if ((is_test_value || is_time_range)
        && batch_wip_group_->text().trimmed().isEmpty()) {
        batch_status_->setText(QStringLiteral("请填写 WipGroup。"));
        return;
    }
    if (is_time_range) {
        const QDateTime start_time = batch_route_start_time_->dateTime();
        const QDateTime end_time = batch_route_end_time_->dateTime();
        if (!start_time.isValid() || !end_time.isValid()) {
            batch_status_->setText(QStringLiteral("请填写有效的开始与结束时间。"));
            return;
        }
        if (start_time > end_time) {
            batch_status_->setText(QStringLiteral("开始时间不能晚于结束时间。"));
            return;
        }
    }

    if (inputs.size() > kMesMaxBatchRows
        || (is_test_value && !mes_batch_fits(inputs.size(), batch_test_items_.size()))) {
        batch_status_->setText(QStringLiteral("单批最多 %1 行，请减少 SN 或测试项后分批查询。")
                                   .arg(kMesMaxBatchRows));
        return;
    }

    QVector<BatchTask> tasks;
    if (is_test_value) {
        tasks = expand_test_value_batch_tasks(inputs, batch_test_items_);
    } else if (!is_time_range) {
        tasks = expand_sn_batch_tasks(inputs);
    }

    BatchJobConfig config;
    config.api_name = api_name;
    config.tasks = tasks;
    config.wip_group = batch_wip_group_->text().trimmed();
    config.flexible_link_group = batch_flexible_group_->text().trimmed();
    config.use_internal_sn_direct = batch_use_internal_sn_direct_->isChecked();
    config.test_items = batch_test_items_;
    if (is_time_range) {
        config.route_filter_input_sns = inputs;
        config.route_start_time = batch_route_start_time_->dateTime();
        config.route_end_time = batch_route_end_time_->dateTime();
    }
    if (!read_concurrency(&config.max_concurrency)) {
        return;
    }

    batch_inputs_ = inputs;
    batch_rows_ = QVector<BatchRow>();
    if (!is_time_range) {
        batch_rows_.resize(tasks.size());
    }
    last_config_ = config;
    last_config_.tasks = QVector<BatchTask>();
    last_config_.route_filter_input_sns = QStringList();
    last_tasks_ = QVector<BatchTask>();
    retry_row_indices_.clear();
    succeeded_count_ = 0;
    failed_count_ = 0;
    enter_running_state(is_time_range ? inputs.size() : tasks.size());
    reset_batch_table_view();
    batch_runner_.start(config);
}

void BatchQueryPage::remember_retry_route(int retry_index, int index) {
    if (retry_index >= batch_runner_.tasks().size() || index < 0 || index >= last_tasks_.size())
        return;
    const auto& retry = batch_runner_.tasks().at(retry_index);
    if (!retry.route_checked || last_tasks_.at(index).route_checked)
        return;
    // The full task list is expanded in SN order. Visit each group at most
    // once, including successful siblings that were not part of the retry.
    int first = index;
    while (first > 0 && last_tasks_.at(first - 1).input_sn == retry.input_sn)
        --first;
    for (int i = first; i < last_tasks_.size() && last_tasks_.at(i).input_sn == retry.input_sn; ++i) {
        auto& task = last_tasks_[i];
        task.route_pass_time = retry.route_pass_time;
        task.route_checked = true;
        if (i >= batch_rows_.size() || batch_rows_.at(i).values.size() < 2
            || batch_rows_.at(i).values.at(1) == task.route_pass_time)
            continue;
        batch_rows_[i].values[1] = task.route_pass_time;
        batch_table_model_->update_task_row(i, batch_rows_.at(i));
    }
    schedule_batch_table_refresh();
}

void BatchQueryPage::on_batch_task_completed(int index, const BatchRow& row) {
    if (!retry_row_indices_.isEmpty()) {
        if (index < 0 || index >= retry_row_indices_.size()) {
            return;
        }
        const int retry_index = index;
        index = retry_row_indices_.at(retry_index);
        remember_retry_route(retry_index, index);
        // A retry stopped before it reached this row: keep the earlier failure text.
        if (row.cancelled)
            return;
    }
    if (index >= batch_rows_.size()) {
        batch_rows_.resize(index + 1);
    }
    if (index >= 0 && index < batch_rows_.size()) {
        count_batch_row(batch_rows_.at(index), -1);
        batch_rows_[index] = row;
        count_batch_row(row, 1);
        batch_table_model_->update_task_row(index, row);
    }
    schedule_batch_table_refresh();
}

void BatchQueryPage::on_batch_progress(int completed, int total, const QString& status) {
    batch_progress_->setRange(0, qMax(total, 1));
    batch_progress_->setValue(completed);
    batch_status_->setText(succeeded_count_ + failed_count_ > 0
                               ? QStringLiteral("%1｜累计成功 %2，失败 %3")
                                     .arg(status)
                                     .arg(succeeded_count_)
                                     .arg(failed_count_)
                               : status);
}

void BatchQueryPage::on_route_filter_completed(int total_input, int passed_count,
                                               const QStringList& passed_sns) {
    batch_inputs_ = passed_sns;
    batch_rows_.resize(passed_count * last_config_.test_items.size());
    batch_progress_->setRange(0, batch_rows_.size());
    batch_status_->setText(
        QStringLiteral("输入 %1 条，途程筛选通过 %2 条，开始查询测试值…")
            .arg(total_input)
            .arg(passed_count));
    reset_batch_table_view();
}

void BatchQueryPage::on_batch_finished(const BatchJobStats& stats) {
    batch_running_ = false;
    batch_api_selector_->setEnabled(true);
    batch_test_item_row_widget_->setEnabled(true);
    batch_wide_output_row_widget_->setEnabled(true);
    batch_start_button_->setEnabled(true);
    batch_stop_button_->setEnabled(false);
    batch_clear_button_->setEnabled(true);
    // After a full job the runner holds the tasks a later retry needs; a retry job only
    // holds its own subset, so it must not replace them.
    if (retry_row_indices_.isEmpty()) {
        last_tasks_ = batch_runner_.tasks();
    }
    batch_runner_.release_finished_tasks();
    retry_row_indices_.clear();
    batch_export_button_->setEnabled(!export_running_ && !batch_rows_.isEmpty());
    batch_progress_->setVisible(false);
    QString message = (stats.stopped
        ? QStringLiteral("查询已停止：共 %1 条，成功 %2 条，失败或未完成 %3 条。")
        : QStringLiteral("查询完成：共 %1 条，成功 %2 条，失败 %3 条。"))
        .arg(batch_rows_.size()).arg(succeeded_count_).arg(failed_count_);
    if (stats.route_failures)
        message += QStringLiteral(" %1 个 SN 途程查询失败，请重新核对过站时间。")
                       .arg(stats.route_failures);
    batch_status_->setText(stats.error.isEmpty() ? message : stats.error);
    update_retry_button();
    batch_table_refresh_timer_->stop();
    flush_batch_table_updates();
    emit running_changed(false);
    // Header stays Interactive; full ResizeToContents on large long tables freezes UI.
}

void BatchQueryPage::update_import_button_state() {
    batch_import_button_->setEnabled(has_importable_results());
}

void BatchQueryPage::schedule_batch_table_refresh() {
    if (!batch_table_refresh_timer_->isActive()) {
        batch_table_refresh_timer_->start();
    }
}

void BatchQueryPage::flush_batch_table_updates() {
    batch_table_model_->sync_flexible_headers();
    batch_table_model_->flush_dirty_rows();
    update_import_button_state();
}

void BatchQueryPage::clear_batch() {
    if (batch_running_ || batch_runner_.is_running()) {
        return;
    }
    batch_inputs_.clear();
    batch_test_items_.clear();
    batch_test_item_file_.clear();
    batch_rows_ = QVector<BatchRow>();
    last_config_ = {};
    last_tasks_ = QVector<BatchTask>();
    succeeded_count_ = 0;
    failed_count_ = 0;
    update_retry_button();
    batch_input_->clear();
    reset_batch_table_view();
    batch_export_button_->setEnabled(false);
    batch_import_button_->setEnabled(false);
    batch_test_item_file_label_->setText(QStringLiteral("未选择 TestItem 文件"));
    batch_status_->setText(QStringLiteral("尚未开始"));
}

void BatchQueryPage::export_batch() {
    if (export_running_ || batch_running_ || batch_rows_.isEmpty()) {
        return;
    }
    const QString api_name = current_api_name();
    const QString default_name = QStringLiteral("%1_%2.xlsx").arg(
        api_name, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString file_path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出批量查询结果"), default_name,
        QStringLiteral("Excel 文件 (*.xlsx)"));
    if (file_path.isEmpty())
        return;
    const auto headers = result_headers();
    const auto count = batch_table_model_->rowCount();
    const auto source = batch_table_model_->capture_xlsx_rows();
    export_running_ = true;
    batch_export_button_->setEnabled(false);
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, file_path] {
        watcher->deleteLater();
        export_running_ = false;
        batch_export_button_->setEnabled(!batch_running_ && !batch_rows_.isEmpty());
        const auto error = watcher->result();
        if (error.isEmpty())
            QMessageBox::information(this, QStringLiteral("导出完成"), file_path);
        else
            QMessageBox::warning(this, QStringLiteral("导出失败"), error);
    });
    watcher->setFuture(QtConcurrent::run([file_path, headers, count, source]() -> QString {
        try {
            QString error;
            XlsxExporter::write_rows(file_path, headers, count, source, &error);
            return error;
        } catch (...) {
            return QStringLiteral("生成 Excel 数据失败，请分批导出。");
        }
    }));
}
