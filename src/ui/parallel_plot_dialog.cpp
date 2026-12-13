#include "ui/parallel_plot_dialog.h"

#include "ui/input_option_catalog.h"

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

ParallelPlotDialog::ParallelPlotDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("平行坐标图"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    variable_list_ = new QListWidget(stack_);
    variable_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        auto* item = new QListWidgetItem(column_labels[i], variable_list_);
        item->setData(Qt::UserRole, i);
    }
    stack_->addWidget(make_titled_page(QStringLiteral("数值变量（2～8）"), variable_list_, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    layout_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("parallel_plot_layout"),
        QStringLiteral("individual"),
        p2_body);
    group_combo_ = make_optional_column_combo(column_labels, p2_body);
    p2_form->addRow(QStringLiteral("布局"), layout_combo_);
    p2_form->addRow(QStringLiteral("分组列"), group_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("布局与分组"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    scale_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("parallel_plot_scale"),
        QStringLiteral("percent_range"),
        p3_body);
    sort_variation_check_ = new QCheckBox(QStringLiteral("按变异排序变量"), p3_body);
    p3_form->addRow(QStringLiteral("Y 尺度"), scale_combo_);
    auto* scale_help = new QLabel(p3_body);
    scale_help->setWordWrap(true);
    const auto describe_scale = [this, scale_help] {
        const auto mode = scale_combo_->currentData().toString();
        if (mode == QStringLiteral("percent_range")) {
            scale_help->setText(QStringLiteral("每列最小值位于底部，最大值位于顶部。常量列显示在中间。"));
        } else if (mode == QStringLiteral("standard_units")) {
            scale_help->setText(QStringLiteral("各列按样本标准差换算为 Z 分数，再用同一刻度比较相对位置。常量列按 0 显示。"));
        } else {
            scale_help->setText(QStringLiteral("所有列共用原始数据的最小值和最大值，适合同单位的变量。"));
        }
    };
    connect(scale_combo_, &QComboBox::currentIndexChanged, this, describe_scale);
    describe_scale();
    p3_form->addRow(QString(), scale_help);
    p3_form->addRow(sort_variation_check_);
    stack_->addWidget(make_titled_page(QStringLiteral("尺度与排序"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &ParallelPlotDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &ParallelPlotDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &ParallelPlotDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::GraphConfiguration ParallelPlotDialog::configuration() const
{
    datalab::domain::GraphConfiguration cfg;
    cfg.graph_kind = "parallel";
    for (auto* item : variable_list_->selectedItems()) {
        cfg.variable_columns.push_back(static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    cfg.parallel_layout = layout_combo_->currentData().toString().toStdString();
    const int group = group_combo_->currentData().toInt();
    if (group >= 0) {
        cfg.by_column = static_cast<std::size_t>(group);
    }
    cfg.y_scale_mode = scale_combo_->currentData().toString().toStdString();
    cfg.sort_by_variation = sort_variation_check_->isChecked();
    return cfg;
}

bool ParallelPlotDialog::validate_columns(QString* error) const
{
    const int count = variable_list_->selectedItems().size();
    if (count < 2 || count > 8) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 2～8 个数值变量。");
        }
        return false;
    }
    if (layout_combo_->currentData().toString() == QStringLiteral("individual_by_group")
        && group_combo_->currentData().toInt() < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("按组布局需要选择分组列。");
        }
        return false;
    }
    return true;
}

void ParallelPlotDialog::rebuild_preview()
{
    QStringList names;
    for (const auto* item : variable_list_->selectedItems()) {
        names << item->text();
    }
    preview_->setPlainText(QStringLiteral("数值变量（%1）  %2\n布局  %3\n分组列  %4\nY 尺度  %5\n按变异排序  %6")
        .arg(names.size())
        .arg(names.join(QStringLiteral("、")), layout_combo_->currentText(),
             group_combo_->currentText(), scale_combo_->currentText(),
             sort_variation_check_->isChecked() ? QStringLiteral("是") : QStringLiteral("否")));
}

void ParallelPlotDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void ParallelPlotDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void ParallelPlotDialog::on_next()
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

void ParallelPlotDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "parallel_plot_dialog.moc"
