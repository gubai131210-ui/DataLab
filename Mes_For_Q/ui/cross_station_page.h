#pragma once

#include "cross_station_runner.h"
#include "cross_station_types.h"
#include "mes/mes_api_service.h"
#include "mes/preset_repository.h"

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QVector>
#include <QWidget>

class QTableView;
class CrossStationTaskTable;
class CrossStationResultModel;

class CrossStationPage final : public QWidget {
    Q_OBJECT

public:
    explicit CrossStationPage(MesApiService* service, PresetRepository* repository,
                              QWidget* parent = nullptr);

    bool open_profile_file(const QString& path, bool merge, QString* error = nullptr);
    QString current_profile_path() const;
    bool is_running() const { return runner_.is_running(); }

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
    void refresh_task_table();
    void refresh_result_table();
    void configure_result_table_layout();
    void set_busy(bool busy);
    bool append_tasks(const QVector<CrossStationTask>& tasks);
    bool apply_profile_tasks(const QVector<CrossStationTask>& tasks, bool merge);
    QString profile_dialog_dir() const;

    MesApiService* service_ = nullptr;
    PresetRepository* repository_ = nullptr;
    CrossStationRunner runner_;
    QLineEdit* sn_input_ = nullptr;
    QPushButton* start_button_ = nullptr;
    QPushButton* stop_button_ = nullptr;
    QPushButton* export_button_ = nullptr;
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
    bool export_running_ = false;
    QVector<CrossStationTask> tasks_;
    QVector<CrossStationResultRow> results_;
    QString current_profile_path_;
};
