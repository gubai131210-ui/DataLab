#include "ui/pls_regression_dialog.h"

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

PlsRegressionDialog::PlsRegressionDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("偏最小二乘回归"));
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
    p1_form->addRow(QStringLiteral("预测列（2～20）"), predictor_list_);
    stack_->addWidget(make_titled_page(QStringLiteral("响应与预测"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    multi_response_check_ = new QCheckBox(QStringLiteral("启用多响应 PLS2（2～4 列）"), p2_body);
    multi_response_list_ = new QListWidget(p2_body);
    multi_response_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    multi_response_list_->setEnabled(false);
    for (int i = 0; i < column_labels.size(); ++i) {
        auto* item = new QListWidgetItem(column_labels[i], multi_response_list_);
        item->setData(Qt::UserRole, i);
    }
    p2_form->addRow(multi_response_check_);
    p2_form->addRow(QStringLiteral("多响应列"), multi_response_list_);
    stack_->addWidget(make_titled_page(QStringLiteral("多响应 PLS2"), p2_body, stack_));
    connect(multi_response_check_, &QCheckBox::toggled, multi_response_list_, &QWidget::setEnabled);

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    min_components_spin_ = new QSpinBox(p3_body);
    min_components_spin_->setRange(1, 10);
    min_components_spin_->setValue(1);
    max_components_spin_ = new QSpinBox(p3_body);
    max_components_spin_->setRange(0, 10);
    max_components_spin_->setValue(0);
    max_components_spin_->setSpecialValueText(QStringLiteral("自动"));
    cv_check_ = new QCheckBox(QStringLiteral("留一交叉验证"), p3_body);
    cv_check_->setChecked(true);
    p3_form->addRow(QStringLiteral("最小成分数"), min_components_spin_);
    p3_form->addRow(QStringLiteral("最大成分数"), max_components_spin_);
    p3_form->addRow(cv_check_);
    stack_->addWidget(make_titled_page(QStringLiteral("成分数与 CV"), p3_body, stack_));

    output_note_ = new QPlainTextEdit(stack_);
    output_note_->setReadOnly(true);
    output_note_->setPlainText(QStringLiteral(
        "NIPALS 迭代提取成分；输出 Model Selection 与 Coefficients。\n"
        "与线性/逐步回归对话框独立。"));
    stack_->addWidget(make_titled_page(QStringLiteral("输出选项"), output_note_, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &PlsRegressionDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &PlsRegressionDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &PlsRegressionDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::PlsRegressionConfiguration PlsRegressionDialog::configuration() const
{
    datalab::domain::PlsRegressionConfiguration cfg;
    if (multi_response_check_->isChecked()) {
        for (auto* item : multi_response_list_->selectedItems()) {
            cfg.response_columns.push_back(
                static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
        }
        if (!cfg.response_columns.empty()) {
            cfg.response_column = cfg.response_columns.front();
        }
    } else {
        cfg.response_column = static_cast<std::size_t>(response_combo_->currentData().toInt());
    }
    for (auto* item : predictor_list_->selectedItems()) {
        cfg.predictor_columns.push_back(static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    cfg.min_components = static_cast<std::size_t>(min_components_spin_->value());
    cfg.max_components = static_cast<std::size_t>(max_components_spin_->value());
    cfg.use_cross_validation = cv_check_->isChecked();
    return cfg;
}

bool PlsRegressionDialog::validate_columns(QString* error) const
{
    const int predictors = predictor_list_->selectedItems().size();
    if (multi_response_check_->isChecked()) {
        const int responses = multi_response_list_->selectedItems().size();
        if (responses < 2 || responses > 4) {
            if (error != nullptr) {
                *error = QStringLiteral("多响应 PLS2 须选择 2～4 个响应列。");
            }
            return false;
        }
    } else if (response_combo_->currentData().toInt() < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择响应列。");
        }
        return false;
    }
    if (predictors < 2 || predictors > 20) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 2～20 个预测列。");
        }
        return false;
    }
    return true;
}

void PlsRegressionDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("Y=%1 多响应=%2 预测=%3 成分=%4-%5 CV=%6")
            .arg(cfg.response_column.value_or(0))
            .arg(cfg.response_columns.size())
            .arg(cfg.predictor_columns.size())
            .arg(cfg.min_components)
            .arg(cfg.max_components)
            .arg(cfg.use_cross_validation ? QStringLiteral("是") : QStringLiteral("否")));
}

void PlsRegressionDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void PlsRegressionDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void PlsRegressionDialog::on_next()
{
    if (stack_->currentIndex() == 0 || stack_->currentIndex() == 1) {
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

void PlsRegressionDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "pls_regression_dialog.moc"
