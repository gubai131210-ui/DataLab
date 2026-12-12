#include "ui/simplex_design_plot_dialog.h"

#include "ui/input_option_catalog.h"

#include "domain/statistics/graph_visuals.h"

#include <QAbstractItemView>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QVBoxLayout>

namespace {

QWidget* make_titled_page(const QString& title, QWidget* body, QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    auto* heading = new QLabel(title, page);
    heading->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700;"));
    layout->addWidget(heading);
    layout->addWidget(body, 1);
    return page;
}

QComboBox* make_optional_column_combo(const QStringList& labels, QWidget* parent)
{
    auto* combo = new QComboBox(parent);
    combo->addItem(QStringLiteral("（无）"), -1);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

}  // namespace

SimplexDesignPlotDialog::SimplexDesignPlotDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("混料三角图"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    component_list_ = new QListWidget(stack_);
    component_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        component_list_->addItem(column_labels[i]);
    }
    stack_->addWidget(make_titled_page(QStringLiteral("分量列（选 3～4 列）"), component_list_, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    layout_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("simplex_plot_layout"),
        QStringLiteral("single"),
        p2_body);
    p2_form->addRow(QStringLiteral("布局"), layout_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("布局"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    unit_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("simplex_plot_unit"),
        QStringLiteral("proportions"),
        p3_body);
    label_mode_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("simplex_label_mode"),
        QStringLiteral("none"),
        p3_body);
    label_column_combo_ = make_optional_column_combo(column_labels, p3_body);
    p3_form->addRow(QStringLiteral("单位"), unit_combo_);
    p3_form->addRow(QStringLiteral("点标签"), label_mode_combo_);
    p3_form->addRow(QStringLiteral("标签列"), label_column_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("标签与单位"), p3_body, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_titled_page(QStringLiteral("预览"), preview_, stack_));

    root->addWidget(stack_, 1);
    auto* nav = new QHBoxLayout();
    back_button_ = new QPushButton(QStringLiteral("上一步"), this);
    next_button_ = new QPushButton(QStringLiteral("下一步"), this);
    run_button_ = new QPushButton(QStringLiteral("运行"), this);
    auto* cancel = new QPushButton(QStringLiteral("取消"), this);
    nav->addWidget(back_button_);
    nav->addStretch(1);
    nav->addWidget(next_button_);
    nav->addWidget(run_button_);
    nav->addWidget(cancel);
    root->addLayout(nav);

    connect(back_button_, &QPushButton::clicked, this, &SimplexDesignPlotDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &SimplexDesignPlotDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &SimplexDesignPlotDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::GraphConfiguration SimplexDesignPlotDialog::configuration() const
{
    datalab::domain::GraphConfiguration cfg;
    cfg.graph_kind = "simplex";
    for (const auto* item : component_list_->selectedItems()) {
        const int row = component_list_->row(item);
        cfg.variable_columns.push_back(static_cast<std::size_t>(row));
    }
    cfg.simplex_layout_mode = layout_combo_->currentData().toString().toStdString();
    cfg.simplex_unit_mode = unit_combo_->currentData().toString().toStdString();
    cfg.simplex_label_mode = label_mode_combo_->currentData().toString().toStdString();
    const int label_col = label_column_combo_->currentData().toInt();
    if (label_col >= 0) {
        cfg.label_column = static_cast<std::size_t>(label_col);
    }
    return cfg;
}

bool SimplexDesignPlotDialog::validate_columns(QString* error) const
{
    const int selected = component_list_->selectedItems().size();
    if (selected < 3 || selected > 4) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 3～4 个分量列。");
        }
        return false;
    }
  if (label_mode_combo_->currentData().toString() == QLatin1String("label_column")
        && label_column_combo_->currentData().toInt() < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("标签模式为标签列时须选择列。");
        }
        return false;
    }
    return true;
}

void SimplexDesignPlotDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("components=%1 layout=%2 unit=%3 label=%4")
            .arg(static_cast<int>(cfg.variable_columns.size()))
            .arg(QString::fromStdString(cfg.simplex_layout_mode))
            .arg(QString::fromStdString(cfg.simplex_unit_mode))
            .arg(QString::fromStdString(cfg.simplex_label_mode)));
}

void SimplexDesignPlotDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void SimplexDesignPlotDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void SimplexDesignPlotDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_columns(&error)) {
            QMessageBox::warning(this, QStringLiteral("列无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void SimplexDesignPlotDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "simplex_design_plot_dialog.moc"
