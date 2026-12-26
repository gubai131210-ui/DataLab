#pragma once

#include "mes/mes_result_rows.h"

#include "batch_cross_station_runner.h"
#include "cross_station_types.h"
#include "mes/mes_api_service.h"
#include "mes/preset_repository.h"

#include <QLabel>
#include <QCheckBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QTextEdit>
#include <QVector>
#include <QWidget>

#include <functional>

class CrossStationResultModel;
class CrossStationTaskTable;
class QTableView;

class BatchCrossStationPage final : public QWidget {
    Q_OBJECT

public:
    explicit BatchCrossStationPage(MesApiService* service, PresetRepository* repository,
                                   QWidget* parent = nullptr);

    bool open_profile_file(const QString& path, bool merge, QString* error = nullptr);
    QString current_profile_path() const;
    bool is_running() const { return runner_.is_running(); }

    // Exposes the current result view for the host application's workspace import.
    QStringList result_headers() const;
    QVector<QStringList> result_rows() const;
    MesResultRows capture_result_rows() const;
    bool has_importable_results() const;
    int previous_measurement_count() const { return previous_count_; }
    void set_workspace_import_enabled(bool enabled);

signals:
    void import_to_workspace_requested();

public slots:
    void open_profile_dialog();
    void import_profile_dialog();
    void save_profile();
    void save_profile_as();

private slots:
    void open_import_dialog();
    void clear_tasks();
    void remove_task_row(int row);
    void start_query();
    void retry_unfinished();
    void stop_query();
    void update_sn_count_label();
    void export_results();
    void on_row_updated(int index, const CrossStationResultRow& row);
    void on_progress_changed(int completed, int total, const QString& status);
    void on_finished(const CrossStationJobStats& stats);

private:
    const QVector<CrossStationTask>& result_tasks() const;
    void update_workspace_import_button();
    void refresh_task_table();
    void refresh_result_table();
    void configure_result_table_layout(bool wide_mode);
    void apply_result_table_default_widths();
    bool use_wide_output() const;
    void set_busy(bool busy);
    bool append_tasks(const QVector<CrossStationTask>& tasks);
    bool apply_profile_tasks(const QVector<CrossStationTask>& tasks, bool merge);
    QString profile_dialog_dir() const;
    QStringList batch_sn_values() const;
    void run_query(const QSet<int>& only_flat_indices);
    void discard_results();
    void count_row(const CrossStationResultRow& row, int delta);
    void recount_results();
    int unfinished_count() const;
    void update_retry_button();
    QString result_summary() const;

    MesApiService* service_ = nullptr;
    PresetRepository* repository_ = nullptr;
    BatchCrossStationRunner runner_;
    QTextEdit* sn_input_ = nullptr;
    QLabel* sn_count_label_ = nullptr;
    QSpinBox* concurrency_input_ = nullptr;
    QProgressBar* progress_bar_ = nullptr;
    QPushButton* retry_button_ = nullptr;
    QPushButton* start_button_ = nullptr;
    QPushButton* stop_button_ = nullptr;
    QPushButton* export_button_ = nullptr;
    QPushButton* workspace_import_button_ = nullptr;
    QCheckBox* wide_output_checkbox_ = nullptr;
    QPushButton* import_button_ = nullptr;
    QPushButton* open_profile_button_ = nullptr;
    QPushButton* import_profile_button_ = nullptr;
    QPushButton* save_profile_button_ = nullptr;
    QPushButton* save_profile_as_button_ = nullptr;
    QPushButton* clear_tasks_button_ = nullptr;
    QLabel* status_label_ = nullptr;
    QLabel* task_count_label_ = nullptr;
    CrossStationTaskTable* task_table_ = nullptr;
    QTableView* result_table_ = nullptr;
    CrossStationResultModel* result_model_ = nullptr;
    QVector<CrossStationTask> tasks_;
    QVector<CrossStationResultRow> results_;
    QStringList last_query_sns_;
    QVector<CrossStationTask> last_query_tasks_;
    int previous_count_ = 0;
    int succeeded_count_ = 0;
    int failed_count_ = 0;
    bool export_running_ = false;
    QString current_profile_path_;
};
