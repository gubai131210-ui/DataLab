#pragma once

#include "domain/quality_types.h"

#include <QComboBox>
#include <QDialog>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class BestSubsetsRegressionDialog final : public QDialog {
    Q_OBJECT

public:
    explicit BestSubsetsRegressionDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::BestSubsetsRegressionConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void rebuild_preview();
    bool validate_columns(QString* error) const;

    QStackedWidget* stack_ = nullptr;
    QComboBox* response_combo_ = nullptr;
    QListWidget* predictor_list_ = nullptr;
    QSpinBox* min_predictors_spin_ = nullptr;
    QSpinBox* max_predictors_spin_ = nullptr;
    QSpinBox* models_per_size_spin_ = nullptr;
    QPlainTextEdit* criteria_note_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
