#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class AnomAttributeDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AnomAttributeDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::AnomAttributeConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();
    void on_distribution_changed();

private:
    void update_nav();
    void rebuild_preview();
    void update_data_page_visibility();
    bool validate_options(QString* error) const;
    void populate_column_combo(QComboBox* combo, int select = -1, bool allow_none = false);

    QStackedWidget* stack_ = nullptr;
    QComboBox* distribution_combo_ = nullptr;
    QComboBox* factor_combo_ = nullptr;
    QComboBox* response_combo_ = nullptr;
    QComboBox* sample_size_combo_ = nullptr;
    QCheckBox* use_constant_n_check_ = nullptr;
    QSpinBox* constant_n_spin_ = nullptr;
    QDoubleSpinBox* alpha_spin_ = nullptr;
    QPlainTextEdit* diagnostics_edit_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
