#pragma once

#include "mes/preset_repository.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTextEdit>
#include <QWidget>

class PresetLibraryPage final : public QWidget {
    Q_OBJECT

public:
    explicit PresetLibraryPage(PresetRepository* repository, QWidget* parent = nullptr);

private slots:
    void reload_lines();
    void on_line_selection_changed();
    void on_group_selection_changed();
    void add_line();
    void rename_line();
    void delete_line();
    void move_line_up();
    void add_group();
    void rename_group();
    void delete_group();
    void move_group_up();
    void add_item_row();
    void delete_selected_items();
    void move_item_up();
    void move_item_down();
    void parse_and_append();
    void parse_and_append_groups();
    void save_items();

private:
    void refresh_groups();
    void refresh_items();
    QVector<PresetTestItem> items_from_table() const;
    void show_error(const QString& message);
    qint64 selected_line_id() const;
    qint64 selected_group_id() const;

    PresetRepository* repository_ = nullptr;
    QListWidget* line_list_ = nullptr;
    QListWidget* group_list_ = nullptr;
    QTableWidget* item_table_ = nullptr;
    QTextEdit* test_item_paste_edit_ = nullptr;
    QTextEdit* test_spec_paste_edit_ = nullptr;
    QTextEdit* group_paste_edit_ = nullptr;
    QLabel* status_label_ = nullptr;
};
