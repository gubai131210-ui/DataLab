#include "ui/chi_square_mosaic_link_dialog.h"

#include "ui/input_option_catalog.h"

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

QComboBox* make_column_combo(const QStringList& labels, QWidget* parent, bool allow_none = false)
{
    auto* combo = new QComboBox(parent);
    if (allow_none) {
        combo->addItem(QStringLiteral("（无）"), -1);
    }
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

}  // namespace

ChiSquareMosaicLinkDialog::ChiSquareMosaicLinkDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("卡方–马赛克联动"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    row_combo_ = make_column_combo(column_labels, p1_body);
    column_combo_ = make_column_combo(column_labels, p1_body);
    third_combo_ = make_column_combo(column_labels, p1_body, true);
    p1_form->addRow(QStringLiteral("行分类列"), row_combo_);
    p1_form->addRow(QStringLiteral("列分类列"), column_combo_);
    p1_form->addRow(QStringLiteral("第三分类列（马赛克，可选）"), third_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("分类列"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    table_mode_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("chi_square_table_mode"),
        QStringLiteral("association"),
        p2_body);
    percent_tables_check_ = new QCheckBox(QStringLiteral("输出行/列/合计百分比表"), p2_body);
    percent_tables_check_->setChecked(true);
    cell_statistics_check_ = new QCheckBox(QStringLiteral("输出单元格统计（含调整残差）"), p2_body);
    cell_statistics_check_->setChecked(true);
    residual_heatmap_check_ = new QCheckBox(QStringLiteral("输出观察频数与调整残差热图"), p2_body);
    residual_heatmap_check_->setChecked(true);
    p2_form->addRow(QStringLiteral("表类型"), table_mode_combo_);
    p2_form->addRow(percent_tables_check_);
    p2_form->addRow(cell_statistics_check_);
    p2_form->addRow(residual_heatmap_check_);
    stack_->addWidget(make_titled_page(QStringLiteral("表类型与残差"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    measure_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("mosaic_measure"),
        QStringLiteral("count"),
        p3_body);
    sort_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("mosaic_sort"),
        QStringLiteral("decreasing"),
        p3_body);
    max_combo_spin_ = new QSpinBox(p3_body);
    max_combo_spin_->setRange(5, 30);
    max_combo_spin_->setValue(30);
    mosaic_plot_check_ = new QCheckBox(QStringLiteral("输出马赛克图"), p3_body);
    mosaic_plot_check_->setChecked(true);
    p3_form->addRow(QStringLiteral("马赛克度量"), measure_combo_);
    p3_form->addRow(QStringLiteral("排序"), sort_combo_);
    p3_form->addRow(QStringLiteral("组合上限"), max_combo_spin_);
    p3_form->addRow(mosaic_plot_check_);
    stack_->addWidget(make_titled_page(QStringLiteral("图选项"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &ChiSquareMosaicLinkDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &ChiSquareMosaicLinkDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &ChiSquareMosaicLinkDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::ChiSquareMosaicLinkConfiguration ChiSquareMosaicLinkDialog::configuration() const
{
    datalab::domain::ChiSquareMosaicLinkConfiguration cfg;
    cfg.row_category_column = static_cast<std::size_t>(row_combo_->currentData().toInt());
    cfg.column_category_column = static_cast<std::size_t>(column_combo_->currentData().toInt());
    const int third = third_combo_->currentData().toInt();
    if (third >= 0) {
        cfg.third_category_column = static_cast<std::size_t>(third);
    }
    cfg.table_mode = table_mode_combo_->currentData().toString().toStdString();
    cfg.include_percent_tables = percent_tables_check_->isChecked();
    cfg.include_cell_statistics = cell_statistics_check_->isChecked();
    cfg.include_adjusted_residual_heatmap = residual_heatmap_check_->isChecked();
    cfg.include_mosaic_plot = mosaic_plot_check_->isChecked();
    cfg.mosaic_measure_mode = measure_combo_->currentData().toString().toStdString();
    cfg.mosaic_sort_mode = sort_combo_->currentData().toString().toStdString();
    cfg.mosaic_max_combinations = max_combo_spin_->value();
    return cfg;
}

bool ChiSquareMosaicLinkDialog::validate_columns(QString* error) const
{
    const int row = row_combo_->currentData().toInt();
    const int column = column_combo_->currentData().toInt();
    const int third = third_combo_->currentData().toInt();
    if (row < 0 || column < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择行分类列与列分类列。");
        }
        return false;
    }
    if (row == column) {
        if (error != nullptr) {
            *error = QStringLiteral("行分类列与列分类列必须不同。");
        }
        return false;
    }
    if (third >= 0 && (third == row || third == column)) {
        if (error != nullptr) {
            *error = QStringLiteral("第三分类列不能与行/列分类列重复。");
        }
        return false;
    }
    return true;
}

void ChiSquareMosaicLinkDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("row=%1 col=%2 third=%3 mode=%4 pct=%5 cell=%6 heat=%7 mosaic=%8 measure=%9")
            .arg(static_cast<int>(*cfg.row_category_column))
            .arg(static_cast<int>(*cfg.column_category_column))
            .arg(cfg.third_category_column.has_value()
                     ? static_cast<int>(*cfg.third_category_column) : -1)
            .arg(QString::fromStdString(cfg.table_mode))
            .arg(cfg.include_percent_tables)
            .arg(cfg.include_cell_statistics)
            .arg(cfg.include_adjusted_residual_heatmap)
            .arg(cfg.include_mosaic_plot)
            .arg(QString::fromStdString(cfg.mosaic_measure_mode)));
}

void ChiSquareMosaicLinkDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void ChiSquareMosaicLinkDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void ChiSquareMosaicLinkDialog::on_next()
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

void ChiSquareMosaicLinkDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "chi_square_mosaic_link_dialog.moc"
