#include "ui/mosaic_plot_dialog.h"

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

}  // namespace

MosaicPlotDialog::MosaicPlotDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("马赛克图"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    category_list_ = new QListWidget(stack_);
    category_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        category_list_->addItem(column_labels[i]);
    }
    stack_->addWidget(make_titled_page(QStringLiteral("分类列（2～3 列）"), category_list_, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    measure_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("mosaic_measure"),
        QStringLiteral("count"),
        p2_body);
    Q_ASSERT(measure_combo_ != nullptr);
    p2_form->addRow(QStringLiteral("度量"), measure_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("度量"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    sort_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("mosaic_sort"),
        QStringLiteral("decreasing"),
        p3_body);
    Q_ASSERT(sort_combo_ != nullptr);
    max_combo_spin_ = new QSpinBox(p3_body);
    max_combo_spin_->setRange(5, 30);
    max_combo_spin_->setValue(30);
    p3_form->addRow(QStringLiteral("排序"), sort_combo_);
    p3_form->addRow(QStringLiteral("组合上限"), max_combo_spin_);
    stack_->addWidget(make_titled_page(QStringLiteral("显示与上限"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &MosaicPlotDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &MosaicPlotDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &MosaicPlotDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::GraphConfiguration MosaicPlotDialog::configuration() const
{
    datalab::domain::GraphConfiguration cfg;
    cfg.graph_kind = "mosaic";
    for (const auto* item : category_list_->selectedItems()) {
        const int row = category_list_->row(item);
        cfg.variable_columns.push_back(static_cast<std::size_t>(row));
    }
    cfg.mosaic_measure_mode = measure_combo_->currentData().toString().toStdString();
    cfg.mosaic_sort_mode = sort_combo_->currentData().toString().toStdString();
    cfg.mosaic_max_combinations = max_combo_spin_->value();
    return cfg;
}

bool MosaicPlotDialog::validate_columns(QString* error) const
{
    const int selected = category_list_->selectedItems().size();
    if (selected < 2 || selected > 3) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 2～3 个分类列。");
        }
        return false;
    }
    return true;
}

void MosaicPlotDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("cols=%1 measure=%2 sort=%3 max=%4")
            .arg(static_cast<int>(cfg.variable_columns.size()))
            .arg(QString::fromStdString(cfg.mosaic_measure_mode))
            .arg(QString::fromStdString(cfg.mosaic_sort_mode))
            .arg(cfg.mosaic_max_combinations));
}

void MosaicPlotDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void MosaicPlotDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void MosaicPlotDialog::on_next()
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

void MosaicPlotDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "mosaic_plot_dialog.moc"
