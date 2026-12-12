#pragma once

#include "domain/quality_types.h"

#include <QComboBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class BubblePlotDialog final : public QDialog {
    Q_OBJECT

public:
    explicit BubblePlotDialog(const QStringList& column_labels, QWidget* parent = nullptr);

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
    QComboBox* x_combo_ = nullptr;
    QComboBox* y_combo_ = nullptr;
    QComboBox* size_combo_ = nullptr;
    QComboBox* group_combo_ = nullptr;
    QComboBox* facet_combo_ = nullptr;
    QComboBox* size_mode_combo_ = nullptr;
    QSpinBox* facet_max_spin_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    bool accepted_valid_ = false;
};
