#include "mes_tool_dialog.h"

#include "application/mes/mes_table_adapter.h"
#include "ui/batch_cross_station_page.h"
#include "ui/batch_query_page.h"
#include "ui/mes_shell_widget.h"

#include <QHBoxLayout>
#include <QFutureWatcher>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <new>
#include <utility>

namespace datalab::ui {

MesToolDialog::MesToolDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("MES 工具"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/Q_MES.ico")));
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    resize(1180, 780);
    setMinimumSize(960, 640);

    auto* layout = new QVBoxLayout(this);
    shell_ = new MesShellWidget(this);
    layout->addWidget(shell_, 1);

    auto* footer = new QWidget(this);
    auto* footer_layout = new QHBoxLayout(footer);
    footer_layout->setContentsMargins(0, 8, 0, 0);
    close_button_ = new QPushButton(QStringLiteral("关闭"), footer);
    import_status_ = new QLabel(footer);
    footer_layout->addWidget(import_status_, 1);
    footer_layout->addWidget(close_button_);
    layout->addWidget(footer);

    close_button_->setAutoDefault(false);
    connect(close_button_, &QPushButton::clicked, this, &MesToolDialog::reject);

    if (BatchQueryPage* batch = shell_->batch_page()) {
        connect(batch, &BatchQueryPage::running_changed, this,
                &MesToolDialog::on_batch_running_changed);
        connect(batch, &BatchQueryPage::import_to_workspace_requested, this,
                &MesToolDialog::import_to_workspace);
    }
    if (BatchCrossStationPage* cross_station = shell_->batch_cross_station_page()) {
        cross_station->set_workspace_import_enabled(true);
        connect(cross_station, &BatchCrossStationPage::import_to_workspace_requested, this,
                &MesToolDialog::import_cross_station_to_workspace);
    }
}

MesToolDialog::~MesToolDialog() {
    if (cancel_import_)
        cancel_import_->store(true);
}

void MesToolDialog::showEvent(QShowEvent* event) {
    close_button_->setToolTip(isModal()
        ? QStringLiteral("关闭后将结束当前窗口中的查询。")
        : QStringLiteral("收起窗口并保留输入和结果，正在进行的查询也会继续。"));
    QDialog::showEvent(event);
}

void MesToolDialog::reject() {
    if (isModal() && shell_->has_running_query()) {
        const auto choice = QMessageBox::question(
            this, QStringLiteral("关闭 MES 工具"),
            QStringLiteral("仍有查询或导入正在进行。关闭将停止查询并丢弃尚未导入的结果，确定关闭吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (choice != QMessageBox::Yes)
            return;
    }
    if (isModal() && cancel_import_)
        cancel_import_->store(true);
    QDialog::reject();
}

std::optional<datalab::domain::DataTable> MesToolDialog::imported_table() {
    return std::exchange(modal_result_, std::nullopt);
}

void MesToolDialog::on_batch_running_changed(bool running) {
    setWindowTitle(running ? QStringLiteral("MES 工具（批量查询进行中…）")
                           : QStringLiteral("MES 工具"));
}

void MesToolDialog::import_to_workspace() {
    BatchQueryPage* batch = shell_ != nullptr ? shell_->batch_page() : nullptr;
    if (batch == nullptr) {
        return;
    }
    if (!batch->has_importable_results()) {
        QMessageBox::information(this, QStringLiteral("导入"),
                                 QStringLiteral("没有可导入的批量查询结果。"));
        return;
    }

    import_result_table(batch->result_headers(), batch->capture_result_rows(),
                        batch->current_api_name());
}

void MesToolDialog::import_cross_station_to_workspace() {
    BatchCrossStationPage* cross_station =
        shell_ != nullptr ? shell_->batch_cross_station_page() : nullptr;
    if (cross_station == nullptr) {
        return;
    }
    if (!cross_station->has_importable_results()) {
        QMessageBox::information(this, QStringLiteral("导入"),
                                 QStringLiteral("没有可导入的批量跨站查询结果。"));
        return;
    }
    const int previous = cross_station->previous_measurement_count();
    if (previous && QMessageBox::question(
            this, QStringLiteral("核对上次读数"),
            QStringLiteral("本次重试有 %1 项未取得新测量值，保留了上次读数。"
                           "导入的精简表不含失败原因，是否仍要导入这些结果？").arg(previous),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    import_result_table(cross_station->result_headers(), cross_station->capture_result_rows(),
                        QStringLiteral("BatchCrossStationQuery"));
}

void MesToolDialog::import_result_table(const QStringList& headers,
                                        MesResultRows source,
                                       const QString& api_name) {
    if (import_running_) {
        return;
    }
    if (isModal() && shell_->has_running_query()) {
        import_status_->setText(QStringLiteral("其他页面仍在查询，请等查询结束或停止后再导入。"));
        return;
    }
    if (isModal()) {
        // Accepting a modal import destroys the window and all its other pages.
        shell_->setEnabled(false);
        close_button_->setText(QStringLiteral("取消导入"));
    }
    import_running_ = true;
    cancel_import_ = std::make_shared<std::atomic_bool>(false);
    import_status_->setText(QStringLiteral("正在准备工作表…"));
    using Result = application::MesTableImportResult;
    auto* watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        auto converted = watcher->future().takeResult();
        watcher->deleteLater();
        import_running_ = false;
        if (isModal()) {
            shell_->setEnabled(true);
            close_button_->setText(QStringLiteral("关闭"));
        }
        import_status_->clear();
        if (cancel_import_->load())
            return;
        if (!converted.table.has_value()) {
            QMessageBox::warning(this, QStringLiteral("导入失败"),
                                 QString::fromStdString(converted.error_message));
            return;
        }
        if (isModal()) {
            modal_result_ = std::move(converted.table);
            accept();
            return;
        }
        emit table_import_requested(*converted.table);
    });
    watcher->setFuture(QtConcurrent::run([headers, api_name, source = std::move(source),
                                          cancelled = cancel_import_]() -> Result {
        try {
            std::vector<std::string> names;
            names.reserve(headers.size());
            for (const auto& header : headers)
                names.push_back(header.toStdString());
            return application::read_mes_batch_table(
                names, api_name.toStdString(), source.count,
                [&source](std::size_t index, const std::vector<std::size_t>& columns,
                          std::vector<std::string>& cells) {
                    const auto values = source.row_at(static_cast<qsizetype>(index));
                    if (values.isEmpty())
                        return false;
                    for (const auto column : columns)
                        cells.push_back(values.value(static_cast<qsizetype>(column)).toStdString());
                    return true;
                }, true, cancelled.get());
        } catch (const std::bad_alloc&) {
            return {std::nullopt, "内存不足，请分批导入。"};
        } catch (...) {
            return {std::nullopt, "准备 MES 工作表时发生错误。"};
        }
    }));
}

}  // namespace datalab::ui
