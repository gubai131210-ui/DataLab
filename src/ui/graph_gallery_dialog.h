#pragma once

#include "domain/quality_types.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

class GraphGalleryDialog final : public QDialog {
    Q_OBJECT

public:
    explicit GraphGalleryDialog(const QStringList& column_labels, QWidget* parent = nullptr);

    datalab::domain::GraphGalleryConfiguration configuration() const;
    bool accepted_valid() const { return accepted_valid_; }

private slots:
    void on_gallery_kind_changed();
    void on_back();
    void on_next();
    void on_accept();

private:
    void update_nav();
    void update_options_page();
    void rebuild_preview();
    bool validate_columns(QString* error) const;
    QString current_gallery_kind() const;

    QStackedWidget* stack_ = nullptr;
    QComboBox* x_combo_ = nullptr;
    QListWidget* y_list_ = nullptr;
    QComboBox* category_combo_ = nullptr;
    QComboBox* by_combo_ = nullptr;
    QListWidget* gallery_kind_list_ = nullptr;
    QStackedWidget* options_stack_ = nullptr;
    QComboBox* weight_combo_ = nullptr;
    QSpinBox* bin_count_spin_ = nullptr;
    QComboBox* dotplot_layout_combo_ = nullptr;
    QCheckBox* dotplot_jitter_check_ = nullptr;
    QPlainTextEdit* preview_ = nullptr;
    QPushButton* back_button_ = nullptr;
    QPushButton* next_button_ = nullptr;
    QPushButton* run_button_ = nullptr;
    QStringList column_labels_;
    bool accepted_valid_ = false;
};
