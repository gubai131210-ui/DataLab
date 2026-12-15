#include "ui/graph_properties_panel.h"
#include "ui/chart_axis_bound_editor.h"
#include "reporting/chart_series_contract.h"
#include "reporting/chart_plot_context.h"

#include <cmath>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QSpinBox>
#include <QTimer>
#include <QTabBar>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWidget>

#include <cstddef>

namespace {

std::optional<ChartAppearance> copied_appearance;

class AxisBoundSpin final : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;

protected:
    QString textFromValue(double value) const override
    {
        auto text = QDoubleSpinBox::textFromValue(value);
        const auto decimal = locale().decimalPoint();
        if (text.contains(decimal)) {
            while (text.endsWith(QLatin1Char('0'))) text.chop(1);
            if (text.endsWith(decimal)) text.chop(decimal.size());
        }
        return text;
    }
};

void set_color_button(QPushButton* button, const QString& color)
{
    const QColor configured(color);
    const QColor safe = configured.isValid() ? configured : QColor("#455a64");
    button->setProperty("chartColor", safe.name(QColor::HexArgb));
    button->setText(safe.name().toUpper());
    button->setStyleSheet(QStringLiteral("background-color:%1; color:%2;").arg(
        safe.name(), safe.lightness() < 140 ? QStringLiteral("white") : QStringLiteral("#112634")));
}

QString color_from_button(const QPushButton* button)
{
    if (button == nullptr) {
        return QStringLiteral("#455a64");
    }
    const QString color = button->property("chartColor").toString();
    return QColor(color).isValid() ? color : QStringLiteral("#455a64");
}

QString line_style_name(const ChartLineStyle style)
{
    switch (style) {
    case ChartLineStyle::Dash: return QStringLiteral("虚线");
    case ChartLineStyle::Dot: return QStringLiteral("点线");
    case ChartLineStyle::DashDot: return QStringLiteral("点划线");
    case ChartLineStyle::Solid:
    default: return QStringLiteral("实线");
    }
}

QString point_style_name(const ChartPointStyle style)
{
    switch (style) {
    case ChartPointStyle::Circle: return QStringLiteral("圆形");
    case ChartPointStyle::Square: return QStringLiteral("方形");
    case ChartPointStyle::Triangle: return QStringLiteral("三角形");
    case ChartPointStyle::Cross: return QStringLiteral("十字");
    case ChartPointStyle::None:
    default: return QStringLiteral("无");
    }
}

ChartLineStyle line_style_from_index(const int index)
{
    switch (index) {
    case 1: return ChartLineStyle::Dash;
    case 2: return ChartLineStyle::Dot;
    case 3: return ChartLineStyle::DashDot;
    case 0:
    default: return ChartLineStyle::Solid;
    }
}

ChartPointStyle point_style_from_index(const int index)
{
    switch (index) {
    case 1: return ChartPointStyle::Circle;
    case 2: return ChartPointStyle::Square;
    case 3: return ChartPointStyle::Triangle;
    case 4: return ChartPointStyle::Cross;
    case 0:
    default: return ChartPointStyle::None;
    }
}

void fill_line_style_combo(QComboBox* combo)
{
    combo->clear();
    for (int index = 0; index < 4; ++index) {
        combo->addItem(line_style_name(line_style_from_index(index)));
    }
}

void fill_point_style_combo(QComboBox* combo)
{
    combo->clear();
    for (int index = 0; index < 5; ++index) {
        combo->addItem(point_style_name(point_style_from_index(index)));
    }
}

}  // namespace

GraphPropertiesPanel::GraphPropertiesPanel(const ChartModel& model, QWidget* parent)
    : QWidget(parent), defaults_(model), model_(model), original_(model)
{
    setObjectName(QStringLiteral("graph_properties_panel"));
    setMinimumWidth(300);
    setMaximumWidth(385);
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral(
        "QWidget#graph_properties_panel {background:#f5f9fb; border:1px solid #dae5ea; border-radius:8px;}"
        "QScrollArea, QScrollArea > QWidget > QWidget {background:transparent;}"
        "QTabBar::tab {background:#e7eff3; color:#385571; min-height:28px; border-bottom:2px solid transparent;}"
        "QTabBar::tab:selected {background:#fff; color:#08676d; font-weight:600; border-bottom:2px solid #10838b;}"
        "QTabBar::tab:hover:!selected {background:#d9edf0;}"
        "QLineEdit, QComboBox, QAbstractSpinBox {min-height:22px;}"
        "QPushButton {min-height:24px;}"
        "QPushButton#close_panel {background:#0d737a; color:white; border-radius:4px;}"
        "QPushButton#close_panel:hover {background:#085b60;}"
        "QGroupBox {background:#ffffff; font-weight: 600; border: 1px solid #d6e1e5; "
        "border-radius: 6px; margin-top: 8px; padding: 8px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
        "QListWidget::item { padding: 6px; }"
        "QListWidget::item:selected { background: #dcefed; color: #176e73; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(7, 5, 7, 5);
    root->setSpacing(4);

    auto* heading = new QHBoxLayout;
    auto* caption = new QLabel(QStringLiteral("图形编辑"), this);
    caption->setStyleSheet(QStringLiteral("font-size:14px; font-weight:600; color:#16485a;"));
    heading->addWidget(caption);
    heading->addStretch();
    undo_ = new QPushButton(QStringLiteral("撤销"), this);
    redo_ = new QPushButton(QStringLiteral("重做"), this);
    auto* advanced = new QPushButton(QStringLiteral("完整属性…"), this);
    undo_->setObjectName(QStringLiteral("undo_chart"));
    redo_->setObjectName(QStringLiteral("redo_chart"));
    advanced->setObjectName(QStringLiteral("advanced_chart"));
    for (auto* button : {undo_, redo_, advanced}) {
        button->setFlat(true);
        heading->addWidget(button);
    }
    set_history_available(false, false);
    connect(undo_, &QPushButton::clicked, this, [this]() {
        if (flush_pending()) emit undo_requested();
    });
    connect(redo_, &QPushButton::clicked, this, [this]() {
        if (flush_pending()) emit redo_requested();
    });
    connect(advanced, &QPushButton::clicked, this, [this]() {
        if (flush_pending()) emit advanced_requested();
    });
    root->addLayout(heading);
    sections_ = new QTabBar(this);
    sections_->setObjectName(QStringLiteral("chart_sections"));
    sections_->setExpanding(true);
    sections_->setDrawBase(false);
    sections_->addTab(QStringLiteral("图形"));
    sections_->addTab(QStringLiteral("坐标轴"));
    sections_->addTab(QStringLiteral("数据"));
    sections_->addTab(QStringLiteral("控制线"));
    root->addWidget(sections_);

    selection_path_ = new QLabel(QStringLiteral("图形"), this);
    selection_path_->setObjectName(QStringLiteral("selection_path"));
    selection_path_->setTextFormat(Qt::PlainText);
    selection_path_->setWordWrap(true);
    selection_path_->setStyleSheet(QStringLiteral("color:#39777b;"));
    root->addWidget(selection_path_);

    visibility_banner_ = new QLabel(this);
    visibility_banner_->setObjectName(QStringLiteral("row_visibility_banner"));
    visibility_banner_->setWordWrap(true);
    visibility_banner_->setStyleSheet(QStringLiteral("color:#385571; padding:2px;"));
    refresh_visibility_banner();

    auto* scroll = new QScrollArea(this);
    scroll_ = scroll;
    scroll->setObjectName(QStringLiteral("graph_properties_scroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget(scroll);
    auto* content_layout = new QVBoxLayout(content);
    content_layout->setContentsMargins(0, 0, 0, 0);

    object_group_ = new QWidget(content);
    auto* object_layout = new QVBoxLayout(object_group_);
    object_layout->setContentsMargins(0, 0, 0, 0);
    object_list_ = new QListWidget(object_group_);
    object_list_->setObjectName(QStringLiteral("graph_object_list"));
    object_list_->setMaximumHeight(104);
    object_list_->setMinimumHeight(58);
    object_layout->addWidget(visibility_banner_);
    object_layout->addWidget(object_list_);
    content_layout->addWidget(object_group_);

    auto* general_group = new QGroupBox(QStringLiteral("标题"), content);
    general_group_ = general_group;
    auto* general_form = new QFormLayout(general_group);
    title_ = new QLineEdit(general_group);
    subtitle_ = new QLineEdit(general_group);
    x_axis_title_ = new QLineEdit(general_group);
    y_axis_title_ = new QLineEdit(general_group);
    general_form->addRow(QStringLiteral("标题"), title_);
    general_form->addRow(QStringLiteral("副标题"), subtitle_);
    content_layout->addWidget(general_group);

    auto* appearance_group = new QGroupBox(QStringLiteral("外观"), content);
    appearance_group_ = appearance_group;
    auto* appearance_form = new QFormLayout(appearance_group);
    grid_ = new QCheckBox(QStringLiteral("显示网格"), appearance_group);
    legend_ = new QCheckBox(QStringLiteral("显示图例"), appearance_group);
    line_width_ = new QDoubleSpinBox(appearance_group);
    line_width_->setObjectName(QStringLiteral("default_line_width"));
    line_width_->setRange(0.0, 8.0);
    line_width_->setSingleStep(0.5);
    theme_ = new QComboBox(appearance_group);
    theme_->addItem(QStringLiteral("默认"), QStringLiteral("default"));
    theme_->addItem(QStringLiteral("打印"), QStringLiteral("print"));
    theme_->addItem(QStringLiteral("深色"), QStringLiteral("dark"));
    appearance_form->addRow(grid_);
    appearance_form->addRow(legend_);
    appearance_form->addRow(QStringLiteral("主线宽度"), line_width_);
    appearance_form->addRow(QStringLiteral("主题"), theme_);
    content_layout->addWidget(appearance_group);

    auto* scale_group = new QGroupBox(QStringLiteral("轴标题与显示范围"), content);
    scale_group_ = scale_group;
    auto* scale_form = new QFormLayout(scale_group);
    x_min_auto_ = new QCheckBox(QStringLiteral("自动 X 最小值"), scale_group);
    x_max_auto_ = new QCheckBox(QStringLiteral("自动 X 最大值"), scale_group);
    y_min_auto_ = new QCheckBox(QStringLiteral("自动 Y 最小值"), scale_group);
    y_max_auto_ = new QCheckBox(QStringLiteral("自动 Y 最大值"), scale_group);
    x_min_auto_->setObjectName(QStringLiteral("x_min_auto"));
    x_max_auto_->setObjectName(QStringLiteral("x_max_auto"));
    y_min_auto_->setObjectName(QStringLiteral("y_min_auto"));
    y_max_auto_->setObjectName(QStringLiteral("y_max_auto"));
    x_min_ = new AxisBoundSpin(scale_group);
    x_max_ = new AxisBoundSpin(scale_group);
    y_min_ = new AxisBoundSpin(scale_group);
    y_max_ = new AxisBoundSpin(scale_group);
    x_min_->setObjectName(QStringLiteral("x_min"));
    x_max_->setObjectName(QStringLiteral("x_max"));
    y_min_->setObjectName(QStringLiteral("y_min"));
    y_max_->setObjectName(QStringLiteral("y_max"));
    for (auto* spin : {x_min_, x_max_, y_min_, y_max_}) {
        spin->setRange(-1.0e12, 1.0e12);
        spin->setDecimals(10);
    }
    title_font_size_ = new QSpinBox(scale_group);
    axis_font_size_ = new QSpinBox(scale_group);
    legend_font_size_ = new QSpinBox(scale_group);
    title_font_size_->setObjectName(QStringLiteral("title_font_size"));
    axis_font_size_->setObjectName(QStringLiteral("axis_font_size"));
    legend_font_size_->setObjectName(QStringLiteral("legend_font_size"));
    title_font_size_->setRange(8, 32);
    axis_font_size_->setRange(6, 24);
    legend_font_size_->setRange(6, 24);
    title_->setObjectName(QStringLiteral("chart_title"));
    subtitle_->setObjectName(QStringLiteral("chart_subtitle"));
    x_axis_title_->setObjectName(QStringLiteral("x_axis_title"));
    y_axis_title_->setObjectName(QStringLiteral("y_axis_title"));
    general_form->addRow(QStringLiteral("标题字号"), title_font_size_);
    appearance_form->addRow(QStringLiteral("图例字号"), legend_font_size_);
    auto* styles = new QHBoxLayout;
    auto* copy = new QPushButton(QStringLiteral("复制样式"), appearance_group);
    auto* paste = new QPushButton(QStringLiteral("套用样式"), appearance_group);
    copy->setObjectName(QStringLiteral("copy_chart_format"));
    paste->setObjectName(QStringLiteral("paste_chart_format"));
    const QString scope = QStringLiteral("在图形之间复用主题、字号、网格、图例和主数据样式。保留数据、系列、标题、轴范围和控制线。");
    copy->setToolTip(scope);
    paste->setToolTip(scope);
    connect(copy, &QPushButton::clicked, this, &GraphPropertiesPanel::copy_format);
    connect(paste, &QPushButton::clicked, this, &GraphPropertiesPanel::paste_format);
    styles->addWidget(copy);
    styles->addWidget(paste);
    appearance_form->addRow(styles);
    scale_form->addRow(QStringLiteral("X 轴标题"), x_axis_title_);
    scale_form->addRow(QStringLiteral("Y 轴标题"), y_axis_title_);
    scale_form->addRow(QStringLiteral("轴字号"), axis_font_size_);
    const auto add_bound = [scale_form](const QString& label, QCheckBox* automatic,
                                       QDoubleSpinBox* spin) {
        auto* row = new QHBoxLayout;
        automatic->setText(QStringLiteral("自动"));
        automatic->setAccessibleName(label + QStringLiteral("自动"));
        spin->setKeyboardTracking(false);
        row->addWidget(automatic);
        row->addWidget(spin, 1);
        scale_form->addRow(label, row);
    };
    add_bound(QStringLiteral("X 下限"), x_min_auto_, x_min_);
    add_bound(QStringLiteral("X 上限"), x_max_auto_, x_max_);
    add_bound(QStringLiteral("Y 下限"), y_min_auto_, y_min_);
    add_bound(QStringLiteral("Y 上限"), y_max_auto_, y_max_);
    auto* reset = new QPushButton(QStringLiteral("两轴恢复自动范围"), scale_group);
    reset->setObjectName(QStringLiteral("automatic_axes"));
    scale_form->addRow(reset);
    connect(reset, &QPushButton::clicked, this, &GraphPropertiesPanel::reset_axes);
    content_layout->addWidget(scale_group);

    series_group_ = new QGroupBox(QStringLiteral("选中系列"), content);
    auto* series_form = new QFormLayout(series_group_);
    series_color_ = new QPushButton(series_group_);
    series_color_->setObjectName(QStringLiteral("series_color"));
    set_color_button(series_color_, QStringLiteral("#455a64"));
    series_line_width_ = new QDoubleSpinBox(series_group_);
    series_line_width_->setObjectName(QStringLiteral("series_line_width"));
    series_line_width_->setRange(0.0, 8.0);
    series_line_width_->setSingleStep(0.5);
    series_form->addRow(QStringLiteral("系列颜色"), series_color_);
    series_line_style_ = new QComboBox(series_group_);
    series_line_style_->setObjectName(QStringLiteral("series_line_style"));
    fill_line_style_combo(series_line_style_);
    series_point_style_ = new QComboBox(series_group_);
    series_point_style_->setObjectName(QStringLiteral("series_point_style"));
    fill_point_style_combo(series_point_style_);
    series_form->addRow(QStringLiteral("系列线型"), series_line_style_);
    series_form->addRow(QStringLiteral("系列点型"), series_point_style_);
    series_form->addRow(QStringLiteral("系列线宽"), series_line_width_);
    series_group_->setVisible(false);
    content_layout->addWidget(series_group_);

    point_size_ = new QDoubleSpinBox(series_group_);
    point_size_->setObjectName(QStringLiteral("series_point_size"));
    point_size_->setRange(1.0, 12.0);
    point_size_->setSingleStep(0.5);
    series_visible_ = new QCheckBox(QStringLiteral("显示该系列"), series_group_);
    series_visible_->setObjectName(QStringLiteral("series_visible"));
    series_form->addRow(QStringLiteral("点大小"), point_size_);
    series_form->addRow(series_visible_);

    reference_group_ = new QGroupBox(QStringLiteral("控制线显示"), content);
    auto* reference_form = new QFormLayout(reference_group_);
    center_visible_ = new QCheckBox(QStringLiteral("显示中心线 CL"), reference_group_);
    lower_visible_ = new QCheckBox(QStringLiteral("显示控制下限 LCL"), reference_group_);
    upper_visible_ = new QCheckBox(QStringLiteral("显示控制上限 UCL"), reference_group_);
    reference_form->addRow(center_visible_);
    reference_form->addRow(lower_visible_);
    reference_form->addRow(upper_visible_);
    auto* warning = new QLabel(QStringLiteral("隐藏控制线只影响图形显示，判异仍使用原始控制限。"), reference_group_);
    warning->setWordWrap(true);
    reference_form->addRow(warning);
    content_layout->addWidget(reference_group_);
    content_layout->addStretch(1);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    feedback_ = new QLabel(this);
    feedback_->setObjectName(QStringLiteral("chart_feedback"));
    feedback_->setWordWrap(true);
    feedback_->setStyleSheet(QStringLiteral("color:#914514;"));
    feedback_->hide();
    root->addWidget(feedback_);
    auto* buttons = new QHBoxLayout();
    close_button_ = new QPushButton(QStringLiteral("完成"), this);
    auto* restore = new QPushButton(QStringLiteral("初始样式"), this);
    auto* revert = new QPushButton(QStringLiteral("还原本次"), this);
    auto* apply = new QPushButton(QStringLiteral("应用"), this);
    close_button_->setObjectName(QStringLiteral("close_panel"));
    restore->setObjectName(QStringLiteral("restore_defaults"));
    apply->setObjectName(QStringLiteral("apply_changes"));
    buttons->addWidget(restore, 1);
    buttons->addWidget(revert, 1);
    buttons->addWidget(apply, 1);
    buttons->addWidget(close_button_, 1);
    root->addLayout(buttons);
    connect(close_button_, &QPushButton::clicked, this, [this]() {
        if (flush_pending()) emit close_requested();
    });
    connect(sections_, &QTabBar::currentChanged, this, &GraphPropertiesPanel::select_section);
    connect(restore, &QPushButton::clicked, this, &GraphPropertiesPanel::restore_defaults);
    connect(revert, &QPushButton::clicked, this, &GraphPropertiesPanel::revert_changes);
    connect(apply, &QPushButton::clicked, this, [this]() {
        // A title can already have been committed by editingFinished or the timer.
        // An idle Apply must not duplicate the undo step or discard a redo.
        if (sections_->currentIndex() == 2) {
            const auto index = selected_series_index();
            const auto& style = index ? model_.series[*index].style : model_.value_style;
            if (QColor(color_from_button(series_color_)) != QColor(style.color)) {
                series_dirty_ = true;
                apply_changes();
                return;
            }
        }
        flush_pending();
    });
    connect(object_list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!refreshing_ && row >= 0) select_row(row);
    });
    const auto series_edit = [this]() {
        if (!refreshing_) {
            series_dirty_ = true;
            apply_changes();
        }
    };
    connect(series_visible_, &QCheckBox::toggled, this, series_edit);
    connect(point_size_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, series_edit);
    connect(series_color_, &QPushButton::clicked, this, [this]() {
        const QColor selected = QColorDialog::getColor(
            QColor(color_from_button(series_color_)), this, QStringLiteral("系列颜色"));
        if (!selected.isValid()) {
            return;
        }
        set_color_button(series_color_, selected.name(QColor::HexArgb));
        series_dirty_ = true;
        apply_changes();
    });
    connect(series_line_width_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            series_edit);
    connect(series_line_style_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            series_edit);
    connect(series_point_style_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            series_edit);

    set_model(model);
    connect(title_, &QLineEdit::textChanged, this,
            [this]() { schedule_apply(); });
    connect(subtitle_, &QLineEdit::textChanged, this,
            [this]() { schedule_apply(); });
    connect(x_axis_title_, &QLineEdit::textChanged, this,
            [this]() { schedule_apply(); });
    connect(y_axis_title_, &QLineEdit::textChanged, this,
            [this]() { schedule_apply(); });
    connect(grid_, &QCheckBox::toggled, this,
            [this]() { schedule_apply(); });
    connect(legend_, &QCheckBox::toggled, this,
            [this]() { schedule_apply(); });
    connect(line_width_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() {
        if (refreshing_) return;
        model_.line_width = line_width_->value();
        if (!line_width_->isHidden()) model_.value_style.line_width = model_.line_width;
        schedule_apply();
    });
    connect(theme_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this]() { apply_changes(); });
    connect(x_min_auto_, &QCheckBox::toggled, this, [this](bool checked) {
        x_min_->setEnabled(!checked);
        schedule_apply();
    });
    connect(x_max_auto_, &QCheckBox::toggled, this, [this](bool checked) {
        x_max_->setEnabled(!checked);
        schedule_apply();
    });
    connect(y_min_auto_, &QCheckBox::toggled, this, [this](bool checked) {
        y_min_->setEnabled(!checked);
        schedule_apply();
    });
    connect(y_max_auto_, &QCheckBox::toggled, this, [this](bool checked) {
        y_max_->setEnabled(!checked);
        schedule_apply();
    });
    connect(x_min_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(x_max_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(y_min_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(y_max_, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(title_font_size_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(axis_font_size_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    connect(legend_font_size_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this]() { schedule_apply(); });
    {
        connect(center_visible_, &QCheckBox::toggled, this,
                [this]() { schedule_apply(); });
        connect(lower_visible_, &QCheckBox::toggled, this,
                [this]() { schedule_apply(); });
        connect(upper_visible_, &QCheckBox::toggled, this,
                [this]() { schedule_apply(); });
    }
    apply_debounce_timer_ = new QTimer(this);
    apply_debounce_timer_->setSingleShot(true);
    apply_debounce_timer_->setInterval(180);
    connect(apply_debounce_timer_, &QTimer::timeout, this, [this]() {
        apply_changes();
    });
    for (auto* field : {title_, subtitle_, x_axis_title_, y_axis_title_}) {
        connect(field, &QLineEdit::editingFinished, this, [this]() { flush_pending(); });
    }
}

void GraphPropertiesPanel::schedule_apply()
{
    if (refreshing_) {
        return;
    }
    if (!isVisible() || !apply_debounce_timer_) {
        apply_changes();
        return;
    }
    apply_debounce_timer_->start();
}

ChartModel GraphPropertiesPanel::model() const
{
    return model_;
}

void GraphPropertiesPanel::reset_for_chart(const ChartModel& model)
{
    defaults_ = ChartPresentation(model);
    const QSignalBlocker guard(sections_);
    sections_->setCurrentIndex(0);
    set_model(model);
}

void GraphPropertiesPanel::set_model(const ChartModel& model)
{
    original_ = ChartPresentation(model);
    refresh_model(model);
}

void GraphPropertiesPanel::load_axis_bounds()
{
    // When switching off automatic bounds start at the plotted extent.
    // The checkboxes control whether a value becomes part of the saved model_.
    const auto range = build_chart_plot_context(model_, QRectF(0, 0, 800, 520));
    const auto load = [&](QDoubleSpinBox* spin, std::optional<double> bound, double current) {
        const QSignalBlocker guard(spin);
        if (!bound && range.valid && std::isfinite(current)) bound = current;
        chart_axis_bound_editor::load(spin, bound, 0.0);
    };
    load(x_min_, model_.x_min, range.mapper.x_min());
    load(x_max_, model_.x_max, range.mapper.x_max());
    load(y_min_, model_.y_min, range.mapper.y_min());
    load(y_max_, model_.y_max, range.mapper.y_max());
}

void GraphPropertiesPanel::refresh_model(const ChartModel& model)
{
    const QScopedValueRollback<bool> refresh_guard(refreshing_, true);
    if (apply_debounce_timer_ != nullptr) {
        apply_debounce_timer_->stop();
    }
    invalid_range_ = false;
    series_dirty_ = false;
    feedback_->hide();
    model_ = model;
    title_->setText(model.title);
    subtitle_->setText(model.subtitle);
    x_axis_title_->setText(model.x_axis_title);
    y_axis_title_->setText(model.y_axis_title);
    grid_->setChecked(model.show_grid);
    legend_->setChecked(model.show_legend);
    const bool primary_line = model.kind == ChartKind::Control || model.kind == ChartKind::TimeSeries;
    const bool scatter = model.kind == ChartKind::Scatter || model.kind == ChartKind::TimeSeries;
    const bool primary = (primary_line || scatter || model.kind == ChartKind::Probability)
        && !model.values.empty() && !datalab::reporting::chart_primary_mirrors_series(model);
    const bool series = (scatter || model.kind == ChartKind::Control) && !model.series.empty();
    const bool legends = model.kind == ChartKind::Control || model.kind == ChartKind::Histogram
        || model.kind == ChartKind::Pareto || model.kind == ChartKind::Bar || (scatter && series);
    auto* form = static_cast<QFormLayout*>(appearance_group_->layout());
    form->setRowVisible(line_width_, primary_line && primary);
    form->setRowVisible(legend_, legends);
    form->setRowVisible(legend_font_size_, legends && model.kind != ChartKind::Pareto && model.kind != ChartKind::Bar);
    line_width_->setValue(primary_line && primary ? model.value_style.line_width : model.line_width);
    const int theme_index = theme_->findData(model.theme_preset);
    theme_->setCurrentIndex(theme_index >= 0 ? theme_index : 0);
    const QSignalBlocker x_min_auto_blocker(x_min_auto_);
    const QSignalBlocker x_max_auto_blocker(x_max_auto_);
    const QSignalBlocker y_min_auto_blocker(y_min_auto_);
    const QSignalBlocker y_max_auto_blocker(y_max_auto_);
    const QSignalBlocker x_min_blocker(x_min_);
    const QSignalBlocker x_max_blocker(x_max_);
    const QSignalBlocker y_min_blocker(y_min_);
    const QSignalBlocker y_max_blocker(y_max_);
    const QSignalBlocker title_font_blocker(title_font_size_);
    const QSignalBlocker axis_font_blocker(axis_font_size_);
    const QSignalBlocker legend_font_blocker(legend_font_size_);
    x_min_auto_->setChecked(!model.x_min.has_value());
    x_max_auto_->setChecked(!model.x_max.has_value());
    y_min_auto_->setChecked(!model.y_min.has_value());
    y_max_auto_->setChecked(!model.y_max.has_value());
    load_axis_bounds();
    const bool numeric_axes = model.kind != ChartKind::Pie && model.kind != ChartKind::Matrix
        && model.kind != ChartKind::Correlation && model.kind != ChartKind::Heatmap;
    for (auto* control : {x_min_auto_, x_max_auto_, y_min_auto_, y_max_auto_}) control->setEnabled(numeric_axes);
    x_min_->setEnabled(numeric_axes && !x_min_auto_->isChecked());
    x_max_->setEnabled(numeric_axes && !x_max_auto_->isChecked());
    y_min_->setEnabled(numeric_axes && !y_min_auto_->isChecked());
    y_max_->setEnabled(numeric_axes && !y_max_auto_->isChecked());
    title_font_size_->setValue(model.title_font_size);
    axis_font_size_->setValue(model.axis_font_size);
    legend_font_size_->setValue(model.legend_font_size);
    if (center_visible_ != nullptr) {
        center_visible_->setChecked(model.center_style.visible);
        lower_visible_->setChecked(model.lower_style.visible);
        upper_visible_->setChecked(model.upper_style.visible);
    }
    sections_->setTabVisible(3, model.kind == ChartKind::Control);
    sections_->setTabVisible(2, primary || series);
    rebuild_object_list();
    object_list_->item(1)->setHidden(!primary);
    if (!primary && series && object_list_->currentRow() == 1) object_list_->setCurrentRow(2);
    refresh_reference_visibility();
    load_object();
}

bool GraphPropertiesPanel::flush_pending()
{
    if (apply_debounce_timer_ && apply_debounce_timer_->isActive()) {
        apply_changes();
    }
    return !invalid_range_;
}

void GraphPropertiesPanel::set_history_available(bool undo, bool redo)
{
    undo_->setEnabled(undo);
    redo_->setEnabled(redo);
}

void GraphPropertiesPanel::select_section(int section)
{
    if (refreshing_) return;
    if (!flush_pending()) {
        const QSignalBlocker guard(sections_);
        sections_->setCurrentIndex(1);
        return;
    }
    if (section == 2 && (editing_row_ == 0 || editing_row_ > static_cast<int>(model_.series.size()) + 1)) {
        select_row(object_list_->item(1)->isHidden() ? 2 : 1);
    } else {
        load_object();
    }
    scroll_->verticalScrollBar()->setValue(0);
}

void GraphPropertiesPanel::select_row(int row)
{
    const QSignalBlocker guard(object_list_);
    if (!flush_pending()) {
        object_list_->setCurrentRow(editing_row_);
        return;
    }
    if (row == 1 && object_list_->item(1)->isHidden()) row = model_.series.empty() ? 0 : 2;
    if (row > 0 && row <= static_cast<int>(model_.series.size()) + 1 && !sections_->isTabVisible(2)) row = 0;
    object_list_->setCurrentRow(row);
    const QSignalBlocker tabs(sections_);
    const bool reference = row > static_cast<int>(model_.series.size()) + 1;
    sections_->setCurrentIndex(row == 0 ? 0 : reference ? 3 : 2);
    load_object();
}

void GraphPropertiesPanel::load_object()
{
    const int section = sections_->currentIndex();
    editing_row_ = object_list_->currentRow();
    const auto* item = object_list_->currentItem();
    selection_path_->setText((section == 2 || (section == 3
        && editing_row_ > static_cast<int>(model_.series.size()) + 1)) && item
        ? item->text() : sections_->tabText(section));
    general_group_->setVisible(section == 0);
    appearance_group_->setVisible(section == 0);
    scale_group_->setVisible(section == 1);
    object_group_->setVisible(section == 2);
    reference_group_->setVisible(section == 3);
    load_series_editors();
}

void GraphPropertiesPanel::set_selected_path(const QString& path)
{
    if (!flush_pending()) return;
    if (path == QStringLiteral("坐标轴")) {
        sections_->setCurrentIndex(1);
        return;
    }
    int matched = path.startsWith(QStringLiteral("图形 > ")) ? 1 : 0;
    for (int row = 0; row < object_list_->count(); ++row) {
        const auto* item = object_list_->item(row);
        const auto text = item->text();
        if (path == text || path == QStringLiteral("图形 > ") + text
            || (item->data(Qt::UserRole).isValid()
                && path == QStringLiteral("图形 > 数据系列 > ") + text.mid(QStringLiteral("数据系列 / ").size()))) {
            matched = row;
            break;
        }
    }
    select_row(matched);
    if (!path.isEmpty()) selection_path_->setText(path);
}

void GraphPropertiesPanel::set_selected_series(std::size_t index)
{
    if (index < model_.series.size()) select_row(static_cast<int>(index) + 2);
}

void GraphPropertiesPanel::copy_format()
{
    if (!flush_pending()) return;
    copied_appearance.emplace(model_);
    feedback_->setText(QStringLiteral("已复制样式。打开另一张图，点击“套用样式”。"));
    feedback_->show();
}

void GraphPropertiesPanel::paste_format()
{
    if (!flush_pending()) return;
    if (!copied_appearance) {
        feedback_->setText(QStringLiteral("请先在来源图上点击“复制样式”。"));
        feedback_->show();
        return;
    }
    const auto previous = model_.value_style;
    copied_appearance->apply(model_);
    // A line-only theme must not erase the points of a scatter plot.
    if (model_.kind == ChartKind::Scatter && model_.value_style.point_style == ChartPointStyle::None) {
        model_.value_style.point_style = previous.point_style;
    }
    model_.value_style.opacity = previous.opacity;
    refresh_model(model_);
    emit model_changed(model_);
}

void GraphPropertiesPanel::reset_axes()
{
    const QScopedValueRollback<bool> fitting(resetting_axes_, true);
    {
        const QScopedValueRollback<bool> guard(refreshing_, true);
        for (auto* box : {x_min_auto_, x_max_auto_, y_min_auto_, y_max_auto_}) {
            box->setChecked(true);
        }
    }
    apply_changes();
}

void GraphPropertiesPanel::set_row_visibility_summary(
    const std::size_t excluded_count,
    const std::size_t hidden_count,
    const std::size_t analysis_n,
    const std::size_t display_n)
{
    excluded_count_ = excluded_count;
    hidden_count_ = hidden_count;
    analysis_n_ = analysis_n;
    display_n_ = display_n;
    refresh_visibility_banner();
}

void GraphPropertiesPanel::refresh_visibility_banner()
{
    if (visibility_banner_ == nullptr) {
        return;
    }
    visibility_banner_->setVisible(excluded_count_ || hidden_count_ || analysis_n_ || display_n_);
    visibility_banner_->setText(
        QStringLiteral("排除 %1 行 · 隐藏 %2 行\n分析 %3 行 · 显示 %4 行")
            .arg(static_cast<qulonglong>(excluded_count_))
            .arg(static_cast<qulonglong>(hidden_count_))
            .arg(static_cast<qulonglong>(analysis_n_))
            .arg(static_cast<qulonglong>(display_n_)));
}

void GraphPropertiesPanel::apply_changes()
{
    if (refreshing_) {
        return;
    }
    if (apply_debounce_timer_) apply_debounce_timer_->stop();
    const auto bound = [](const QCheckBox* automatic, QDoubleSpinBox* spin) -> std::optional<double> {
        if (automatic->isChecked()) return std::nullopt;
        return chart_axis_bound_editor::read(spin);
    };
    const auto xmin = bound(x_min_auto_, x_min_);
    const auto xmax = bound(x_max_auto_, x_max_);
    const auto ymin = bound(y_min_auto_, y_min_);
    const auto ymax = bound(y_max_auto_, y_max_);
    bool bad_x = xmin && xmax && *xmin >= *xmax;
    bool bad_y = ymin && ymax && *ymin >= *ymax;
    const bool refit = resetting_axes_ || model_.x_min != xmin || model_.x_max != xmax
        || model_.y_min != ymin || model_.y_max != ymax;
    if (refit && (xmin.has_value() != xmax.has_value() || ymin.has_value() != ymax.has_value())) {
        // Inspect the other end before overwriting the last valid bounds.
        // Roll back just the view and four scalars, never copy the samples.
        QScopedValueRollback x0(model_.x_min, std::optional<double>{});
        QScopedValueRollback x1(model_.x_max, std::optional<double>{});
        QScopedValueRollback y0(model_.y_min, std::optional<double>{});
        QScopedValueRollback y1(model_.y_max, std::optional<double>{});
        QScopedValueRollback zoom(model_.view.zoom_factor, 1.0);
        QScopedValueRollback pan(model_.view.pan_offset, QPointF{});
        const auto range = build_chart_plot_context(model_, QRectF(0, 0, 800, 520));
        if (range.valid) {
            bad_x = xmin.value_or(range.mapper.x_min()) >= xmax.value_or(range.mapper.x_max());
            bad_y = ymin.value_or(range.mapper.y_min()) >= ymax.value_or(range.mapper.y_max());
        }
    }
    invalid_range_ = bad_x || bad_y;
    if (invalid_range_) {
        feedback_->setText(bad_x ? QStringLiteral("X 轴下限须小于上限，当前范围未应用。")
                                 : QStringLiteral("Y 轴下限须小于上限，当前范围未应用。"));
        feedback_->show();
        return;
    }
    feedback_->hide();
    model_.x_min = xmin;
    model_.x_max = xmax;
    model_.y_min = ymin;
    model_.y_max = ymax;
    if (refit) {
        model_.view.zoom_factor = 1.0;
        model_.view.pan_offset = {};
        model_.view.pan_reference_size = {};
        load_axis_bounds();
    }
    model_.title = title_->text();
    model_.subtitle = subtitle_->text();
    model_.x_axis_title = x_axis_title_->text();
    model_.y_axis_title = y_axis_title_->text();
    model_.show_grid = grid_->isChecked();
    model_.show_legend = legend_->isChecked();
    model_.theme_preset = theme_->currentData().toString();
    model_.title_font_size = title_font_size_->value();
    model_.axis_font_size = axis_font_size_->value();
    model_.legend_font_size = legend_font_size_->value();
    if (sections_->currentIndex() == 2 && series_dirty_) {
        const auto which = selected_series_index();
        auto* series = which ? &model_.series[*which] : nullptr;
        auto& style = series ? series->style : model_.value_style;
        style.color = color_from_button(series_color_);
        if (sender() == series_line_width_) {
            style.line_width = series_line_width_->value();
            if (series) series->line_width = style.line_width;
            else {
                const QSignalBlocker guard(line_width_);
                model_.line_width = style.line_width;
                line_width_->setValue(style.line_width);
            }
        }
        if (sender() == series_line_style_) {
            style.line_style = line_style_from_index(series_line_style_->currentIndex());
        }
        if (sender() == series_point_style_) {
            style.point_style = point_style_from_index(series_point_style_->currentIndex());
            if (series) series->show_points = style.point_style != ChartPointStyle::None;
        }
        if (sender() == point_size_) style.point_size = point_size_->value();
        style.visible = series_visible_->isChecked();
        series_dirty_ = false;
    }
    if (center_visible_ != nullptr) {
        model_.center_style.visible = center_visible_->isChecked();
        model_.lower_style.visible = lower_visible_->isChecked();
        model_.upper_style.visible = upper_visible_->isChecked();
    }
    emit model_changed(model_);
}

void GraphPropertiesPanel::restore_defaults()
{
    defaults_.apply(model_);
    refresh_model(model_);
    emit model_changed(model_);
}

void GraphPropertiesPanel::revert_changes()
{
    original_.apply(model_);
    refresh_model(model_);
    emit model_changed(model_);
}

void GraphPropertiesPanel::rebuild_object_list()
{
    if (object_list_ == nullptr) {
        return;
    }
    const auto previous_series = selected_series_index();
    const QString previous =
        object_list_->currentItem() != nullptr ? object_list_->currentItem()->text()
                                               : QString();
    object_list_->clear();
    object_list_->addItem(QStringLiteral("图形"));
    object_list_->addItem(QStringLiteral("数据区 / 观测值"));
    for (std::size_t index = 0; index < model_.series.size(); ++index) {
        const QString label = model_.series[index].label.isEmpty()
            ? QStringLiteral("系列 %1").arg(static_cast<qulonglong>(index + 1))
            : model_.series[index].label;
        object_list_->addItem(QStringLiteral("数据系列 / ") + label);
        object_list_->item(object_list_->count() - 1)->setData(Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(index)));
    }
    if (model_.kind == ChartKind::Control) {
        object_list_->addItem(QStringLiteral("控制线 / CL"));
        object_list_->addItem(QStringLiteral("控制线 / LCL"));
        object_list_->addItem(QStringLiteral("控制线 / UCL"));
    }
    int row = 0;
    for (int index = 0; index < object_list_->count(); ++index) {
        const auto data = object_list_->item(index)->data(Qt::UserRole);
        if ((previous_series.has_value() && data.isValid() && data.toULongLong() == *previous_series)
            || (!previous_series.has_value() && object_list_->item(index)->text() == previous)) {
            row = index;
            break;
        }
    }
    for (int i = 0; i < object_list_->count(); ++i) {
        object_list_->item(i)->setHidden(i == 0 || i > static_cast<int>(model_.series.size()) + 1);
    }
    if (sections_->currentIndex() == 2 && row == 0) row = 1;
    object_list_->setCurrentRow(row);
}

std::optional<std::size_t> GraphPropertiesPanel::selected_series_index() const
{
    if (object_list_ == nullptr || object_list_->currentItem() == nullptr) {
        return std::nullopt;
    }
    const auto data = object_list_->currentItem()->data(Qt::UserRole);
    if (data.isValid() && data.toULongLong() < model_.series.size()) return static_cast<std::size_t>(data.toULongLong());
    return std::nullopt;
}

void GraphPropertiesPanel::load_series_editors()
{
    const auto index = selected_series_index();
    const bool primary = object_list_->currentRow() == 1;
    const bool active = sections_->currentIndex() == 2 && (primary || index);
    series_group_->setVisible(active);
    if (!active) return;
    const QScopedValueRollback<bool> guard(refreshing_, true);
    const auto& style = primary ? model_.value_style : model_.series[*index].style;
    auto* form = static_cast<QFormLayout*>(series_group_->layout());
    const bool point_only = primary
        && (model_.kind == ChartKind::Scatter || model_.kind == ChartKind::Probability);
    form->setRowVisible(series_line_width_, !point_only);
    form->setRowVisible(series_line_style_, !point_only);
    series_group_->setTitle(primary ? QStringLiteral("主数据") : QStringLiteral("选中系列"));
    set_color_button(series_color_, style.color);
    series_line_width_->setValue(style.line_width);
    series_line_style_->setCurrentIndex(static_cast<int>(style.line_style));
    const bool points_hidden = index && !model_.series[*index].show_points;
    series_point_style_->setCurrentIndex(points_hidden ? 0 : static_cast<int>(style.point_style));
    point_size_->setValue(style.point_size);
    series_visible_->setChecked(style.visible);
}

void GraphPropertiesPanel::refresh_reference_visibility()
{
    if (center_visible_ == nullptr) {
        return;
    }
    center_visible_->setEnabled(!model_.center.empty());
    lower_visible_->setEnabled(!model_.lower.empty());
    upper_visible_->setEnabled(!model_.upper.empty());
}
