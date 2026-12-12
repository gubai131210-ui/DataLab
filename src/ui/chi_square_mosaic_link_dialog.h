#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class ChiSquareMosaicLinkDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ChiSquareMosaicLinkDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::ChiSquareMosaicLinkConfiguration configuration() const;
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
    QComboBox* row_combo_ = nullptr;
    QComboBox* column_combo_ = nullptr;
    QComboBox* third_combo_ = nullptr;
    QComboBox* table_mode_combo_ = nullptr;
    QCheckBox* percent_tables_check_ = nullptr;
    QCheckBox* cell_statistics_check_ = nullptr;
    QCheckBox* residual_heatmap_check_ = nullptr;
    QComboBox* measure_combo_ = nullptr;
    QComboBox* sort_combo_ = nullptr;
    QSpinBox* max_combo_spin_ = nullptr;
    QCheckBox* mosaic_plot_check_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
