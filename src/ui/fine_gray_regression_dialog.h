#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>

class FineGrayRegressionDialog final : public QDialog {
    Q_OBJECT

public:
    explicit FineGrayRegressionDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::FineGrayRegressionConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_back();
    void on_next();
    void on_accept();
    void on_covariate_mode_changed();

private:
    void update_nav();
    void rebuild_preview();
    bool validate_options(QString* error) const;
    void populate_column_combo(QComboBox* combo, int select = -1);
    void update_covariate_page_visibility();

    QStackedWidget* stack_ = nullptr;
    QComboBox* time_combo_ = nullptr;
    QComboBox* event_combo_ = nullptr;
    QComboBox* failure_mode_combo_ = nullptr;
    QLineEdit* target_mode_edit_ = nullptr;
    QComboBox* covariate_mode_combo_ = nullptr;
    QComboBox* group_combo_ = nullptr;
    QComboBox* continuous_covariate_combo_ = nullptr;
    QListWidget* multi_covariate_list_ = nullptr;
    QWidget* group_row_widget_ = nullptr;
    QWidget* continuous_row_widget_ = nullptr;
    QWidget* multi_row_widget_ = nullptr;
    QCheckBox* ipcw_info_check_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
