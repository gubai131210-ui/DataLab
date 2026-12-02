#pragma once

#include "cross_station_types.h"
#include "mes/preset_repository.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSplitter>
#include <QTableWidget>
#include <QVector>

class QShowEvent;

class CrossStationImportDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CrossStationImportDialog(PresetRepository* repository, QWidget* parent = nullptr);

    QVector<CrossStationTask> tasks() const;

protected:
    void showEvent(QShowEvent* event) override;

private slots:
    void reload_lines();
    void on_line_selection_changed();
    void on_group_selection_changed();
    void filter_lines();
    void filter_groups();
    void filter_items();
    void select_all_items();
    void select_none_items();
    void invert_selection();
    void on_item_cell_clicked(int row, int column);
    void on_item_check_changed(QTableWidgetItem* item);
    void append_checked_items();
    void remove_staged_row(int row);
    void update_breadcrumb();

private:
    void fit_to_available_screen();
    void refresh_groups();
    void refresh_items();
    void refresh_staged_table();
    void apply_row_highlight(int row, bool checked);
    void set_item_row_visible(int row, bool visible);
    QTableWidgetItem* check_item_at(int row) const;
    bool row_is_checked(int row) const;
    void set_row_checked(int row, bool checked);
    bool contains_task(const CrossStationTask& task) const;

    PresetRepository* repository_ = nullptr;
    QLabel* breadcrumb_label_ = nullptr;
    QLineEdit* line_filter_ = nullptr;
    QLineEdit* group_filter_ = nullptr;
    QLineEdit* item_filter_ = nullptr;
    QListWidget* line_list_ = nullptr;
    QListWidget* group_list_ = nullptr;
    QTableWidget* item_table_ = nullptr;
    QTableWidget* staged_table_ = nullptr;
    QSplitter* splitter_ = nullptr;
    QVector<PresetTestItem> current_items_;
    QString current_line_name_;
    QString current_group_name_;
    QVector<CrossStationTask> staged_tasks_;
    bool initial_geometry_applied_ = false;
};
