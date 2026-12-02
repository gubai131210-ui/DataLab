#include "cross_station_page.h"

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

CrossStationPage::CrossStationPage(MesApiService* service, PresetRepository* repository,
                                   QWidget* parent)
    : QWidget(parent)
    , service_(service)
    , repository_(repository)
    , runner_(service, this) {
    auto* root = new QVBoxLayout(this);

    auto* title = new QLabel(QStringLiteral("跨站别查询"), this);
    title->setStyleSheet(QStringLiteral("font-size:18px;font-weight:600;"));
    root->addWidget(title);

    auto* toolbar = new QHBoxLayout();
    toolbar->addWidget(new QLabel(QStringLiteral("SN："), this));
    sn_input_ = new QLineEdit(this);
    sn_input_->setPlaceholderText(QStringLiteral("输入 SN / MAC / CASE / SHIPPING"));
    sn_input_->setMinimumWidth(260);
    toolbar->addWidget(sn_input_, 1);
    start_button_ = new QPushButton(QStringLiteral("开始查询"), this);
    stop_button_ = new QPushButton(QStringLiteral("停止"), this);
    export_button_ = new QPushButton(QStringLiteral("导出 Excel"), this);
    toolbar->addWidget(start_button_);
    toolbar->addWidget(stop_button_);
    toolbar->addWidget(export_button_);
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
    configure_result_table_layout();
    result_layout->addWidget(result_table_, 1);

    splitter->addWidget(task_panel);
    splitter->addWidget(result_panel);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    connect(import_button_, &QPushButton::clicked, this, &CrossStationPage::open_import_dialog);
    connect(open_profile_button_, &QPushButton::clicked, this, &CrossStationPage::open_profile_dialog);
    connect(import_profile_button_, &QPushButton::clicked, this, &CrossStationPage::import_profile_dialog);
    connect(save_profile_button_, &QPushButton::clicked, this, &CrossStationPage::save_profile);
    connect(save_profile_as_button_, &QPushButton::clicked, this, &CrossStationPage::save_profile_as);
    connect(clear_tasks_button_, &QPushButton::clicked, this, &CrossStationPage::clear_tasks);
    connect(start_button_, &QPushButton::clicked, this, &CrossStationPage::start_query);
    connect(stop_button_, &QPushButton::clicked, this, &CrossStationPage::stop_query);
    connect(export_button_, &QPushButton::clicked, this, &CrossStationPage::export_results);
    connect(&runner_, &CrossStationRunner::rowUpdated, this, &CrossStationPage::on_row_updated);
    connect(&runner_, &CrossStationRunner::progressChanged, this,
            &CrossStationPage::on_progress_changed);
    connect(&runner_, &CrossStationRunner::finished, this, &CrossStationPage::on_finished);

    set_busy(false);
    status_label_->setText(QStringLiteral("请先添加任务清单，再输入 SN 开始查询。"));
    register_mesxq_file_association();
}

QString CrossStationPage::current_profile_path() const {
    return current_profile_path_;
}

QString CrossStationPage::profile_dialog_dir() const {
    QSettings settings;
    const QString saved = settings.value(QStringLiteral("cross_station/last_profile_dir")).toString();
    if (!saved.isEmpty() && QFileInfo::exists(saved)) {
        return saved;
    }
    QString error;
    const QString profiles = ensure_cross_station_profiles_dir(&error);
    return profiles.isEmpty() ? QCoreApplication::applicationDirPath() : profiles;
}

void CrossStationPage::append_tasks(const QVector<CrossStationTask>& incoming) {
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

bool CrossStationPage::apply_profile_tasks(const QVector<CrossStationTask>& incoming, bool merge) {
    if (!merge) {
        tasks_ = incoming;
        results_.clear();
        refresh_result_table();
        refresh_task_table();
        return true;
    }
    append_tasks(incoming);
    return true;
}

bool CrossStationPage::open_profile_file(const QString& path, bool merge, QString* error) {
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

void CrossStationPage::open_profile_dialog() {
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

void CrossStationPage::import_profile_dialog() {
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

void CrossStationPage::save_profile() {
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

void CrossStationPage::save_profile_as() {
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
    status_label_->setText(
        QStringLiteral("方案已保存：%1").arg(QFileInfo(path).fileName()));
}

void CrossStationPage::configure_result_table_layout() {
    result_table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    result_table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    result_table_->horizontalHeader()->setStretchLastSection(false);
    result_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
}

void CrossStationPage::open_import_dialog() {
    CrossStationImportDialog dialog(repository_, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QVector<CrossStationTask> imported = dialog.tasks();
    append_tasks(imported);
}

void CrossStationPage::clear_tasks() {
    if (runner_.is_running()) {
        return;
    }
    tasks_.clear();
    results_.clear();
    current_profile_path_.clear();
    refresh_task_table();
    refresh_result_table();
    status_label_->setText(QStringLiteral("任务清单已清空。"));
}

void CrossStationPage::remove_task_row(int row) {
    if (runner_.is_running() || row < 0 || row >= tasks_.size()) {
        return;
    }
    tasks_.removeAt(row);
    refresh_task_table();
}

void CrossStationPage::refresh_task_table() {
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

void CrossStationPage::refresh_result_table() {
    result_table_->setUpdatesEnabled(false);
    result_table_->setRowCount(0);
    result_table_->setRowCount(results_.size());
    for (int row = 0; row < results_.size(); ++row) {
        update_result_row(row, results_.at(row));
    }
    static const int kDefaults[] = {120, 150, 100, 100, 120, 120, 100, 80, 80, 90, 120, 100, 160};
    const int column_count = result_table_->columnCount();
    for (int column = 0; column < column_count
         && column < static_cast<int>(sizeof(kDefaults) / sizeof(kDefaults[0]));
         ++column) {
        result_table_->setColumnWidth(column, kDefaults[column]);
    }
    result_table_->setUpdatesEnabled(true);
}

void CrossStationPage::update_result_row(int index, const CrossStationResultRow& row) {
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

void CrossStationPage::start_query() {
    if (runner_.is_running()) {
        return;
    }
    const QString sn = sn_input_->text().trimmed();
    if (sn.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请输入 SN。"));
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
    results_.reserve(tasks_.size());
    for (int index = 0; index < tasks_.size(); ++index) {
        results_.append(make_cross_station_pending_row(tasks_.at(index), sn, index));
    }
    refresh_result_table();
    set_busy(true);
    status_label_->setText(QStringLiteral("正在查询…"));

    CrossStationJobConfig config;
    config.input_sn = sn;
    config.tasks = tasks_;
    runner_.start(config);
}

void CrossStationPage::stop_query() {
    runner_.request_stop();
    status_label_->setText(QStringLiteral("正在停止查询…"));
}

void CrossStationPage::export_results() {
    if (results_.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("导出"), QStringLiteral("没有可导出的结果。"));
        return;
    }
    const QString default_name = QStringLiteral("CrossStation_%1.xlsx")
                                     .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString file_path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 Excel"), default_name,
        QStringLiteral("Excel 文件 (*.xlsx)"));
    if (file_path.isEmpty()) {
        return;
    }
    QString error;
    const bool ok = XlsxExporter::write(file_path, cross_station_result_headers(),
                                        cross_station_export_rows(results_), &error);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), error);
        return;
    }
    status_label_->setText(QStringLiteral("已导出到 %1").arg(file_path));
}

void CrossStationPage::on_row_updated(int index, const CrossStationResultRow& row) {
    if (index < 0 || index >= results_.size()) {
        return;
    }
    results_[index] = row;
    update_result_row(index, row);
}

void CrossStationPage::on_progress_changed(int completed, int total, const QString& status) {
    status_label_->setText(QStringLiteral("%1（%2/%3）").arg(status).arg(completed).arg(total));
}

void CrossStationPage::on_finished(const CrossStationJobStats& stats) {
    set_busy(false);
    // Keep Interactive; avoid full ResizeToContents freeze risk on larger task lists.
    status_label_->setText(
        QStringLiteral("查询完成：成功 %1，失败 %2，共 %3 项。")
            .arg(stats.succeeded)
            .arg(stats.failed)
            .arg(stats.total));
}

void CrossStationPage::set_busy(bool busy) {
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
}
