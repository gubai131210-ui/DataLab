#pragma once

#include "mes/mes_result_rows.h"

#include "mes/mes_api_service.h"
#include "mes/mes_batch_runner.h"
#include "mes/mes_batch_types.h"
#include "mes/preset_repository.h"
#include "mes/test_value_input.h"
#include "ui/mes_batch_table_model.h"
#include "ui/preset_import_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTableView>
#include <QTextEdit>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <functional>

class BatchQueryPage final : public QWidget {
    Q_OBJECT

public:
    explicit BatchQueryPage(MesApiService* service, PresetRepository* repository,
                            QWidget* parent = nullptr);

    QStringList result_headers() const;
    QVector<QStringList> result_rows() const;
    MesResultRows capture_result_rows() const;
    bool has_importable_results() const;
    QString current_api_name() const;
    bool is_running() const;

signals:
    void running_changed(bool running);
    void import_to_workspace_requested();

private slots:
    void start_batch_query();
    void retry_failed_batch();
    void update_input_count_label();
    void clear_batch();
    void export_batch();
    void flush_batch_table_updates();
    void schedule_batch_table_refresh();
    void update_batch_page_ui();
    void on_batch_task_completed(int index, const BatchRow& row);
    void on_batch_progress(int completed, int total, const QString& status);
    void on_batch_finished(const BatchJobStats& stats);
    void on_route_filter_completed(int total_input, int passed_count,
                                   const QStringList& passed_sns);
    void open_preset_import(PresetImportMode mode);
    void update_import_button_state();

private:
    void remember_retry_route(int retry_index, int index);
    QStringList batch_input_values() const;
    QStringList batch_headers() const;
    void configure_batch_table_layout(bool wide_mode);
    bool batch_use_wide_table() const;
    bool batch_include_route_time_in_wide() const;
    void reset_batch_table_view();
    bool has_filled_batch_rows() const;
    bool read_concurrency(int* concurrency);
    void enter_running_state(int progress_total);
    void count_batch_row(const BatchRow& row, int delta);
    void update_retry_button();

    MesApiService* service_ = nullptr;
    PresetRepository* repository_ = nullptr;
    MesBatchRunner batch_runner_;
    MesBatchTableModel* batch_table_model_ = nullptr;
    QComboBox* batch_api_selector_ = nullptr;
    QTextEdit* batch_input_ = nullptr;
    QLabel* batch_wip_group_label_ = nullptr;
    QLineEdit* batch_wip_group_ = nullptr;
    QLabel* batch_flexible_group_label_ = nullptr;
    QLineEdit* batch_flexible_group_ = nullptr;
    QCheckBox* batch_use_internal_sn_direct_ = nullptr;
    QWidget* batch_internal_sn_row_widget_ = nullptr;
    QWidget* batch_wide_output_row_widget_ = nullptr;
    QCheckBox* batch_test_value_wide_output_ = nullptr;
    QLabel* batch_test_item_label_ = nullptr;
    QWidget* batch_test_item_row_widget_ = nullptr;
    QLabel* batch_route_start_label_ = nullptr;
    QLabel* batch_route_end_label_ = nullptr;
    QDateTimeEdit* batch_route_start_time_ = nullptr;
    QDateTimeEdit* batch_route_end_time_ = nullptr;
    QLineEdit* batch_concurrency_ = nullptr;
    QProgressBar* batch_progress_ = nullptr;
    QLabel* batch_status_ = nullptr;
    QLabel* batch_test_item_file_label_ = nullptr;
    QPushButton* batch_test_item_button_ = nullptr;
    QPushButton* batch_preset_import_button_ = nullptr;
    QPushButton* batch_flexible_preset_import_button_ = nullptr;
    QTableView* batch_table_ = nullptr;
    QPushButton* batch_start_button_ = nullptr;
    QPushButton* batch_stop_button_ = nullptr;
    QPushButton* batch_clear_button_ = nullptr;
    QPushButton* batch_export_button_ = nullptr;
    QPushButton* batch_import_button_ = nullptr;
    QTimer* batch_table_refresh_timer_ = nullptr;
    QVector<BatchRow> batch_rows_;
    QStringList batch_inputs_;
    QVector<TestValueInput> batch_test_items_;
    QString batch_test_item_file_;
    QLabel* batch_input_count_label_ = nullptr;
    QPushButton* batch_retry_button_ = nullptr;
    // The last full job, kept so that failed rows can be queried again on their own.
    BatchJobConfig last_config_;
    QVector<BatchTask> last_tasks_;
    // While a retry runs: runner task index -> row index of the full job. Empty otherwise.
    QVector<int> retry_row_indices_;
    int succeeded_count_ = 0;
    int failed_count_ = 0;
    bool batch_running_ = false;
    bool export_running_ = false;
};
