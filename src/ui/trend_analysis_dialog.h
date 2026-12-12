#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>

class TrendAnalysisDialog final : public QDialog {
    Q_OBJECT

public:
    explicit TrendAnalysisDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::TrendAnalysisConfiguration configuration() const;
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
    QComboBox* time_column_combo_ = nullptr;
    QComboBox* value_column_combo_ = nullptr;
    QCheckBox* mann_kendall_check_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
