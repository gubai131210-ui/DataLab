#pragma once

#include "mes/preset_repository.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSplitter>
#include <QTableWidget>
#include <QVector>

class QShowEvent;

enum class PresetImportMode {
    BatchTestValue,
    SingleTestValue,
    BatchFlexibleLink,
};

class PresetImportDialog final : public QDialog {
    Q_OBJECT

public:
    explicit PresetImportDialog(PresetRepository* repository, PresetImportMode mode,
                                QWidget* parent = nullptr);

    bool has_selection() const;
    PresetImportSelection selection() const;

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
    void update_breadcrumb();
    void accept_import();

private:
    void fit_to_available_screen();
    void refresh_groups();
    void refresh_items();
    void apply_row_highlight(int row, bool checked);
    void set_item_row_visible(int row, bool visible);
    int visible_item_count() const;
    QTableWidgetItem* check_item_at(int row) const;
    bool row_is_checked(int row) const;
    void set_row_checked(int row, bool checked);

    PresetRepository* repository_ = nullptr;
    PresetImportMode mode_ = PresetImportMode::BatchTestValue;
    QLabel* breadcrumb_label_ = nullptr;
    QLineEdit* line_filter_ = nullptr;
    QLineEdit* group_filter_ = nullptr;
    QLineEdit* item_filter_ = nullptr;
    QListWidget* line_list_ = nullptr;
    QListWidget* group_list_ = nullptr;
    QTableWidget* item_table_ = nullptr;
    QWidget* item_panel_ = nullptr;
    QSplitter* splitter_ = nullptr;
    QVector<PresetTestItem> current_items_;
    PresetImportSelection selection_;
    bool initial_geometry_applied_ = false;
};
