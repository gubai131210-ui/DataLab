#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>

class AnalyzeDefinitiveScreeningDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AnalyzeDefinitiveScreeningDialog(const QStringList& column_labels,
                                              QWidget* parent = nullptr);

    datalab::domain::AnalyzeDefinitiveScreeningConfiguration configuration() const;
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
    QListWidget* factor_list_ = nullptr;
    QCheckBox* heredity_check_ = nullptr;
    QComboBox* stage1_combo_ = nullptr;
    QComboBox* stage2_combo_ = nullptr;
    QPlainTextEdit* output_note_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
