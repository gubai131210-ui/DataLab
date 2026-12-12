#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QLineEdit>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>

class MixtureExtremeVerticesDesignDialog final : public QDialog {
    Q_OBJECT

public:
    explicit MixtureExtremeVerticesDesignDialog(QWidget* parent = nullptr);

    datalab::domain::MixtureExtremeVerticesDesignConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void rebuild_preview();
    bool validate_options(QString* error) const;

    QStackedWidget* stack_ = nullptr;
    QSpinBox* q_spin_ = nullptr;
    QLineEdit* names_edit_ = nullptr;
    QTableWidget* bounds_table_ = nullptr;
    QTableWidget* constraints_table_ = nullptr;
    QSpinBox* degree_spin_ = nullptr;
    QCheckBox* randomize_check_ = nullptr;
    QSpinBox* seed_spin_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
