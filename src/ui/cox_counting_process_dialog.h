#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>

class CoxCountingProcessDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CoxCountingProcessDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::CoxCountingProcessConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void rebuild_preview();
    bool validate_options(QString* error) const;
    void populate_column_combo(QComboBox* combo, int select = -1);

    QStackedWidget* stack_ = nullptr;
    QComboBox* start_combo_ = nullptr;
    QComboBox* end_combo_ = nullptr;
    QComboBox* event_combo_ = nullptr;
    QComboBox* case_id_combo_ = nullptr;
    QListWidget* covariate_list_ = nullptr;
    QComboBox* ties_combo_ = nullptr;
    QCheckBox* robust_check_ = nullptr;
    QDoubleSpinBox* confidence_spin_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
