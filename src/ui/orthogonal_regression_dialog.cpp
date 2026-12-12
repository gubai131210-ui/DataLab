#include "ui/orthogonal_regression_dialog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QVBoxLayout>

namespace {

QWidget* make_page(const QString& title, QWidget* body, QWidget* parent)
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

OrthogonalRegressionDialog::OrthogonalRegressionDialog(
    const QStringList& column_labels,
    QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("正交回归"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    x_column_combo_ = new QComboBox(p1_body);
    y_column_combo_ = new QComboBox(p1_body);
    populate_column_combo(x_column_combo_, 0);
    populate_column_combo(y_column_combo_, column_labels_.size() > 1 ? 1 : 0);
    p1_form->addRow(QStringLiteral("X 列（预测/自变量）"), x_column_combo_);
    p1_form->addRow(QStringLiteral("Y 列（响应）"), y_column_combo_);
    stack_->addWidget(make_page(QStringLiteral("变量"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    intercept_check_ = new QCheckBox(QStringLiteral("拟合截距"), p2_body);
    intercept_check_->setChecked(true);
    p2_form->addRow(intercept_check_);
    stack_->addWidget(make_page(QStringLiteral("模型"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    confidence_spin_ = new QDoubleSpinBox(p3_body);
    confidence_spin_->setRange(0.5, 0.999);
    confidence_spin_->setSingleStep(0.01);
    confidence_spin_->setValue(0.95);
    p3_form->addRow(QStringLiteral("斜率置信水平"), confidence_spin_);
    stack_->addWidget(make_page(QStringLiteral("推断"), p3_body, stack_));

    scope_note_ = new QPlainTextEdit(stack_);
    scope_note_->setReadOnly(true);
    scope_note_->setPlainText(QStringLiteral(
        "等方差正交回归 MLE 斜率；X 与 Y 均有测量误差。\n"
        "斜率 CI 为 delta 法近似；非 OLS、非 Deming 方差比可调。\n"
        "与线性/逐步回归对话框独立。"));
    stack_->addWidget(make_page(QStringLiteral("范围说明"), scope_note_, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_page(QStringLiteral("预览配置"), preview_, stack_));

    root->addWidget(stack_, 1);
    auto* nav = new QHBoxLayout();
    back_button_ = new QPushButton(QStringLiteral("上一步"), this);
    next_button_ = new QPushButton(QStringLiteral("下一步"), this);
    run_button_ = new QPushButton(QStringLiteral("运行分析"), this);
    auto* cancel = new QPushButton(QStringLiteral("取消"), this);
    nav->addWidget(back_button_);
    nav->addStretch(1);
    nav->addWidget(next_button_);
    nav->addWidget(run_button_);
    nav->addWidget(cancel);
    root->addLayout(nav);

    connect(back_button_, &QPushButton::clicked, this, &OrthogonalRegressionDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &OrthogonalRegressionDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &OrthogonalRegressionDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void OrthogonalRegressionDialog::populate_column_combo(QComboBox* combo, int select)
{
    combo->clear();
    for (int i = 0; i < column_labels_.size(); ++i) {
        combo->addItem(column_labels_[i], i);
    }
    if (select >= 0 && select < column_labels_.size()) {
        combo->setCurrentIndex(select);
    }
}

datalab::domain::OrthogonalRegressionConfiguration OrthogonalRegressionDialog::configuration() const
{
    datalab::domain::OrthogonalRegressionConfiguration config;
    config.x_column = static_cast<std::size_t>(x_column_combo_->currentData().toInt());
    config.y_column = static_cast<std::size_t>(y_column_combo_->currentData().toInt());
    config.fit_intercept = intercept_check_->isChecked();
    config.confidence_level = confidence_spin_->value();
    return config;
}

void OrthogonalRegressionDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
    }
    update_nav();
}

void OrthogonalRegressionDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_options(&error)) {
            QMessageBox::warning(this, QStringLiteral("参数不足"), error);
            return;
        }
    }
    if (stack_->currentIndex() >= stack_->count() - 2) {
        rebuild_preview();
    }
    if (stack_->currentIndex() < stack_->count() - 1) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
    }
    update_nav();
}

void OrthogonalRegressionDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("参数不足"), error);
        return;
    }
    rebuild_preview();
    accepted_valid_ = true;
    accept();
}

void OrthogonalRegressionDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setVisible(index < stack_->count() - 1);
    run_button_->setVisible(index == stack_->count() - 1);
}

void OrthogonalRegressionDialog::rebuild_preview()
{
    const auto config = configuration();
    QString text;
    text += QStringLiteral("X: %1\n")
                .arg(column_labels_[static_cast<int>(*config.x_column)]);
    text += QStringLiteral("Y: %1\n")
                .arg(column_labels_[static_cast<int>(*config.y_column)]);
    text += QStringLiteral("截距: %1\n")
                .arg(config.fit_intercept ? QStringLiteral("是") : QStringLiteral("否（过原点）"));
    text += QStringLiteral("置信水平: %1").arg(config.confidence_level);
    preview_->setPlainText(text);
}

bool OrthogonalRegressionDialog::validate_options(QString* error) const
{
    if (x_column_combo_->currentIndex() < 0 || y_column_combo_->currentIndex() < 0) {
        if (error) {
            *error = QStringLiteral("请选择 X 与 Y 数值列。");
        }
        return false;
    }
    if (x_column_combo_->currentData().toInt() == y_column_combo_->currentData().toInt()) {
        if (error) {
            *error = QStringLiteral("X 与 Y 不能为同一列。");
        }
        return false;
    }
    return true;
}
