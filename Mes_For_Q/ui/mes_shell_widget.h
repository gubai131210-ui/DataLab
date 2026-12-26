#pragma once

#include "mes/mes_api_service.h"
#include "mes/preset_repository.h"
#include "ui/preset_import_dialog.h"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QComboBox>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

#include <functional>

class BatchQueryPage;
class BatchCrossStationPage;
class CrossStationPage;

class MesShellWidget final : public QWidget {
    Q_OBJECT

public:
    explicit MesShellWidget(QWidget* parent = nullptr);
    ~MesShellWidget() override;

    BatchQueryPage* batch_page() const { return batch_page_; }
    BatchCrossStationPage* batch_cross_station_page() const { return batch_cross_station_page_; }
    bool is_batch_page_active() const;
    bool has_running_query() const;
    void open_cross_station_profile(const QString& path);

    struct ApiPage {
        QString english_name;
        QWidget* widget = nullptr;
        bool is_batch_page = false;
        bool is_preset_page = false;
        bool is_cross_station_page = false;
        bool is_batch_cross_station_page = false;
        QStringList names;
        QVector<QLineEdit*> fields;
        QTextEdit* json_editor = nullptr;
    };

signals:
    void navigation_changed();

private:
    ApiPage* create_api_page(const QString& chinese_name, const QString& english_name,
                             const QString& description, const QStringList& field_names,
                             bool json_editor = false, bool use_two_columns = false);
    const ApiPage& current_page() const;
    void select_api(int index);
    void invoke_selected_api();
    void invoke_with_sn_info(const QString& sn,
                             const std::function<void(const SnInfo&)>& action);
    void fetch_station_qty_sn_info();
    void show_result(const ApiResult& result,
                     const QString& api_override = QString());
    void populate_result_table(const QString& api_name, const ApiResult& result);
    void set_busy(bool busy);
    void set_raw_json_expanded(bool expanded);
    bool is_privileged_machine() const;
    void open_preset_import(PresetImportMode mode);
    ApiPage* find_page(const QString& english_name);
    void select_page_by_english_name(const QString& english_name);
    int page_index_by_english_name(const QString& english_name) const;
    void on_batch_running_changed(bool running);

    MesConfig config_;
    bool single_request_running_ = false;
    MesApiService service_;
    PresetRepository preset_repository_;
    QListWidget* api_list_ = nullptr;
    QStackedWidget* page_stack_ = nullptr;
    QVector<ApiPage> pages_;
    QPushButton* invoke_button_ = nullptr;
    QPushButton* fetch_sn_info_button_ = nullptr;
    QLabel* status_label_ = nullptr;
    QTableWidget* result_table_ = nullptr;
    QToolButton* json_toggle_button_ = nullptr;
    QWidget* json_panel_ = nullptr;
    QTextEdit* result_view_ = nullptr;
    QSplitter* result_splitter_ = nullptr;
    QVBoxLayout* right_panel_layout_ = nullptr;
    BatchQueryPage* batch_page_ = nullptr;
    CrossStationPage* cross_station_page_ = nullptr;
    BatchCrossStationPage* batch_cross_station_page_ = nullptr;
};
