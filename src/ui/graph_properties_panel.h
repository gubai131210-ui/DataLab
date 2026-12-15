#pragma once

#include "ui/chart_presentation.h"

#include <QWidget>

#include <cstddef>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTimer;
class QTabBar;
class QScrollArea;

class GraphPropertiesPanel final : public QWidget {
    Q_OBJECT

public:
    explicit GraphPropertiesPanel(const ChartModel& model, QWidget* parent = nullptr);

    ChartModel model() const;
    bool flush_pending();
    void set_history_available(bool undo, bool redo);
    void set_model(const ChartModel& model);
    bool resetting_axes() const { return resetting_axes_; }
    void reset_for_chart(const ChartModel& model);
    // Refresh controls without replacing the current edit session's baseline.
    void refresh_model(const ChartModel& model);
    void set_selected_path(const QString& path);
    void set_selected_series(std::size_t index);
    // Presentation-only: excluded vs hidden counts (never merges into one flag).
    void set_row_visibility_summary(
        std::size_t excluded_count,
        std::size_t hidden_count,
        std::size_t analysis_n = 0,
        std::size_t display_n = 0);

signals:
    void model_changed(const ChartModel& model);
    void close_requested();
    void undo_requested();
    void redo_requested();
    void advanced_requested();

private:
    void apply_changes();
    void select_section(int section);
    void load_object();
    void select_row(int row);
    void copy_format();
    void paste_format();
    void reset_axes();
    void schedule_apply();
    void restore_defaults();
    void revert_changes();
    void refresh_reference_visibility();
    void rebuild_object_list();
    void load_series_editors();
    void load_axis_bounds();
    void refresh_visibility_banner();
    std::optional<std::size_t> selected_series_index() const;

    ChartPresentation defaults_;
    ChartModel model_;
    ChartPresentation original_;
    QTabBar* sections_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QGroupBox* general_group_ = nullptr;
    QGroupBox* appearance_group_ = nullptr;
    QGroupBox* scale_group_ = nullptr;
    QGroupBox* reference_group_ = nullptr;
    QWidget* object_group_ = nullptr;
    QLabel* feedback_ = nullptr;
    QPushButton* undo_ = nullptr;
    QPushButton* redo_ = nullptr;
    QDoubleSpinBox* point_size_ = nullptr;
    QCheckBox* series_visible_ = nullptr;
    int editing_row_ = 0;
    bool invalid_range_ = false;
    bool series_dirty_ = false;
    bool resetting_axes_ = false;
    bool refreshing_ = false;
    QLabel* selection_path_ = nullptr;
    QLabel* visibility_banner_ = nullptr;
    std::size_t excluded_count_ = 0;
    std::size_t hidden_count_ = 0;
    std::size_t analysis_n_ = 0;
    std::size_t display_n_ = 0;
    QListWidget* object_list_ = nullptr;
    QLineEdit* title_ = nullptr;
    QLineEdit* subtitle_ = nullptr;
    QLineEdit* x_axis_title_ = nullptr;
    QLineEdit* y_axis_title_ = nullptr;
    QCheckBox* grid_ = nullptr;
    QCheckBox* legend_ = nullptr;
    QDoubleSpinBox* line_width_ = nullptr;
    QComboBox* theme_ = nullptr;
    QCheckBox* x_min_auto_ = nullptr;
    QCheckBox* x_max_auto_ = nullptr;
    QCheckBox* y_min_auto_ = nullptr;
    QCheckBox* y_max_auto_ = nullptr;
    QDoubleSpinBox* x_min_ = nullptr;
    QDoubleSpinBox* x_max_ = nullptr;
    QDoubleSpinBox* y_min_ = nullptr;
    QDoubleSpinBox* y_max_ = nullptr;
    QSpinBox* title_font_size_ = nullptr;
    QSpinBox* axis_font_size_ = nullptr;
    QSpinBox* legend_font_size_ = nullptr;
    QCheckBox* center_visible_ = nullptr;
    QCheckBox* lower_visible_ = nullptr;
    QCheckBox* upper_visible_ = nullptr;
    QGroupBox* series_group_ = nullptr;
    QPushButton* series_color_ = nullptr;
    QDoubleSpinBox* series_line_width_ = nullptr;
    QComboBox* series_line_style_ = nullptr;
    QComboBox* series_point_style_ = nullptr;
    QPushButton* close_button_ = nullptr;
    QTimer* apply_debounce_timer_ = nullptr;
};
