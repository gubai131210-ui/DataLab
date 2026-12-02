#pragma once

#include "batch_cross_station_runner.h"
#include "cross_station_types.h"
#include "mes/mes_api_service.h"
#include "mes/preset_repository.h"

#include <QLabel>
#include <QCheckBox>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTextEdit>
#include <QVector>
#include <QWidget>

class BatchCrossStationPage final : public QWidget {
    Q_OBJECT

public:
    explicit BatchCrossStationPage(MesApiService* service, PresetRepository* repository,
                                   QWidget* parent = nullptr);

    bool open_profile_file(const QString& path, bool merge, QString* error = nullptr);
    QString current_profile_path() const;

    // Exposes the current result view for the host application's workspace import.
    QStringList result_headers() const;
    QVector<QStringList> result_rows() const;
    bool has_importable_results() const;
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
    void stop_query();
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
    void reset_result_table_headers();
    void update_wide_result_row(int sn_index);
    void set_busy(bool busy);
    void update_result_row(int index, const CrossStationResultRow& row);
    void append_tasks(const QVector<CrossStationTask>& tasks);
    bool apply_profile_tasks(const QVector<CrossStationTask>& tasks, bool merge);
    QString profile_dialog_dir() const;
    QStringList batch_sn_values() const;

    MesApiService* service_ = nullptr;
    PresetRepository* repository_ = nullptr;
    BatchCrossStationRunner runner_;
    QTextEdit* sn_input_ = nullptr;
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
    QTableWidget* task_table_ = nullptr;
    QTableWidget* result_table_ = nullptr;
    QVector<CrossStationTask> tasks_;
    QVector<CrossStationResultRow> results_;
    QStringList last_query_sns_;
    QVector<CrossStationTask> last_query_tasks_;
    QString current_profile_path_;
};
