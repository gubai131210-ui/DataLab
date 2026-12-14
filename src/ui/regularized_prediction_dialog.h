#pragma once

#include <QDialog>

#include "application/regularized_prediction.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTableView;
class QTableWidget;
class QTimer;

namespace datalab::ui {

class PredictionPreview;

void export_regularized_model(const domain::FittedRegularizedModel& model, QWidget* parent);

class RegularizedPredictionDialog final : public QDialog {
public:
    RegularizedPredictionDialog(const domain::DataTable& table,
                                const std::vector<std::size_t>& excluded,
                                std::vector<domain::FittedRegularizedModel> models,
                                QWidget* parent = nullptr);

private:
    void load_file();
    void select_model();
    void choose_column(int row);
    void show_mapping();
    void update_mapping();
    void start_prediction();
    void process_block();
    void export_results();

    const domain::DataTable& table_;
    std::vector<bool> excluded_;
    std::vector<domain::FittedRegularizedModel> models_;
    application::PredictionColumns columns_;
    std::vector<domain::PredictionRow> pending_;
    std::size_t predicted_ = 0;
    std::size_t excluded_count_ = 0;
    QComboBox* selector_ = nullptr;
    QTableWidget* mapping_ = nullptr;
    QTableView* results_ = nullptr;
    PredictionPreview* preview_ = nullptr;
    QPushButton* open_ = nullptr;
    QPushButton* match_ = nullptr;
    QPushButton* run_ = nullptr;
    QPushButton* back_ = nullptr;
    QPushButton* save_ = nullptr;
    QLabel* message_ = nullptr;
    QTimer* timer_ = nullptr;
};

}  // namespace datalab::ui
