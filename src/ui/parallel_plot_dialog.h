#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>

class ParallelPlotDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ParallelPlotDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::GraphConfiguration configuration() const;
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
    QListWidget* variable_list_ = nullptr;
    QComboBox* layout_combo_ = nullptr;
    QComboBox* group_combo_ = nullptr;
    QComboBox* scale_combo_ = nullptr;
    QCheckBox* sort_variation_check_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
