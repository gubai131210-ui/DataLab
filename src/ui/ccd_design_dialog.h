#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>

class CcdDesignDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CcdDesignDialog(QWidget* parent = nullptr);

    datalab::domain::ResponseSurfaceDesignConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void rebuild_preview();
    bool validate_options(QString* error) const;
    void sync_factor_table();

    QStackedWidget* stack_ = nullptr;
    QSpinBox* factor_spin_ = nullptr;
    QTableWidget* factor_table_ = nullptr;
    QComboBox* variant_combo_ = nullptr;
    QDoubleSpinBox* alpha_spin_ = nullptr;
    QCheckBox* alpha_override_check_ = nullptr;
    QSpinBox* center_spin_ = nullptr;
    QCheckBox* randomize_check_ = nullptr;
    QSpinBox* seed_spin_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
