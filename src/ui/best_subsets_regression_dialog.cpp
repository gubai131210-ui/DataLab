#include "ui/best_subsets_regression_dialog.h"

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

QComboBox* make_column_combo(const QStringList& labels, QWidget* parent)
{
    auto* combo = new QComboBox(parent);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

}  // namespace

BestSubsetsRegressionDialog::BestSubsetsRegressionDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Best Subsets 回归"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    response_combo_ = make_column_combo(column_labels, p1_body);
    predictor_list_ = new QListWidget(p1_body);
    predictor_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        auto* item = new QListWidgetItem(column_labels[i], predictor_list_);
        item->setData(Qt::UserRole, i);
    }
    p1_form->addRow(QStringLiteral("响应列"), response_combo_);
    p1_form->addRow(QStringLiteral("候选预测列"), predictor_list_);
    stack_->addWidget(make_titled_page(QStringLiteral("响应与预测"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    min_predictors_spin_ = new QSpinBox(p2_body);
    min_predictors_spin_->setRange(1, 15);
    min_predictors_spin_->setValue(1);
    max_predictors_spin_ = new QSpinBox(p2_body);
    max_predictors_spin_->setRange(0, 15);
    max_predictors_spin_->setValue(0);
    max_predictors_spin_->setSpecialValueText(QStringLiteral("全部"));
    models_per_size_spin_ = new QSpinBox(p2_body);
    models_per_size_spin_->setRange(1, 5);
    models_per_size_spin_->setValue(1);
    p2_form->addRow(QStringLiteral("最小预测变量数"), min_predictors_spin_);
    p2_form->addRow(QStringLiteral("最大预测变量数"), max_predictors_spin_);
    p2_form->addRow(QStringLiteral("每规模模型数"), models_per_size_spin_);
    stack_->addWidget(make_titled_page(QStringLiteral("子集范围"), p2_body, stack_));

    criteria_note_ = new QPlainTextEdit(stack_);
    criteria_note_->setReadOnly(true);
    criteria_note_->setPlainText(QStringLiteral(
        "输出 R²、adj R²、Mallows Cp、s 表。\n"
        "p≤15 门禁；与逐步回归对话框独立。"));
    stack_->addWidget(make_titled_page(QStringLiteral("准则与输出"), criteria_note_, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &BestSubsetsRegressionDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &BestSubsetsRegressionDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &BestSubsetsRegressionDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::BestSubsetsRegressionConfiguration BestSubsetsRegressionDialog::configuration() const
{
    datalab::domain::BestSubsetsRegressionConfiguration cfg;
    cfg.response_column = static_cast<std::size_t>(response_combo_->currentData().toInt());
    for (auto* item : predictor_list_->selectedItems()) {
        cfg.predictor_columns.push_back(static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    cfg.min_predictors = static_cast<std::size_t>(min_predictors_spin_->value());
    cfg.max_predictors = static_cast<std::size_t>(max_predictors_spin_->value());
    cfg.models_per_size = static_cast<std::size_t>(models_per_size_spin_->value());
    return cfg;
}

bool BestSubsetsRegressionDialog::validate_columns(QString* error) const
{
    const int predictors = predictor_list_->selectedItems().size();
    if (response_combo_->currentData().toInt() < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择响应列。");
        }
        return false;
    }
    if (predictors < 1 || predictors > 15) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 1～15 个候选预测列。");
        }
        return false;
    }
    return true;
}

void BestSubsetsRegressionDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("Y=%1 候选=%2 min=%3 max=%4 topN=%5")
            .arg(cfg.response_column.value_or(0))
            .arg(cfg.predictor_columns.size())
            .arg(cfg.min_predictors)
            .arg(cfg.max_predictors)
            .arg(cfg.models_per_size));
}

void BestSubsetsRegressionDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void BestSubsetsRegressionDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void BestSubsetsRegressionDialog::on_next()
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

void BestSubsetsRegressionDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "best_subsets_regression_dialog.moc"
