#pragma once

#include "domain/quality_types.h"

#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>

class ResponseOptimizationDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ResponseOptimizationDialog(
        const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::AnalysisConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void rebuild_preview();
    void sync_objective_table();
    void sync_bounds_table();
    bool validate_columns(QString* error) const;
    bool validate_objectives(QString* error) const;

    QStackedWidget* stack_ = nullptr;
    QListWidget* factor_list_ = nullptr;
    QListWidget* response_list_ = nullptr;
    QTableWidget* objective_table_ = nullptr;
    QTableWidget* bounds_table_ = nullptr;
    QDoubleSpinBox* confidence_spin_ = nullptr;
    QComboBox* contour_x_combo_ = nullptr;
    QComboBox* contour_y_combo_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
