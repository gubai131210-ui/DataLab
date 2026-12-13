#include "ui/trend_analysis_dialog.h"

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

TrendAnalysisDialog::TrendAnalysisDialog(const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("趋势分析"));
    setMinimumSize(420, 250);
    resize(540, 320);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    time_column_combo_ = new QComboBox(p1_body);
    time_column_combo_->setObjectName(QStringLiteral("time"));
    time_column_combo_->addItem(QStringLiteral("（使用序号 1..N）"), -1);
    populate_column_combo(time_column_combo_, -1);
    p1_form->addRow(QStringLiteral("时间列（可选）"), time_column_combo_);
    stack_->addWidget(make_page(QStringLiteral("时间列"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    value_column_combo_ = new QComboBox(p2_body);
    value_column_combo_->setObjectName(QStringLiteral("value"));
    populate_column_combo(value_column_combo_, 0);
    p2_form->addRow(QStringLiteral("数值列"), value_column_combo_);
    stack_->addWidget(make_page(QStringLiteral("数值列"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    mann_kendall_check_ = new QCheckBox(QStringLiteral("计算 Mann-Kendall 趋势检验"), p3_body);
    mann_kendall_check_->setChecked(false);
    p3_form->addRow(QStringLiteral("趋势方法"), mann_kendall_check_);
    auto* explanation = new QLabel(
        QStringLiteral("默认输出线性 OLS 趋势。勾选后还会给出 Mann-Kendall S 与正态近似 P。"),
        p3_body);
    explanation->setWordWrap(true);
    p3_form->addRow(explanation);
    stack_->addWidget(make_page(QStringLiteral("方法"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &TrendAnalysisDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &TrendAnalysisDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &TrendAnalysisDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void TrendAnalysisDialog::populate_column_combo(QComboBox* combo, int select)
{
    for (int index = 0; index < column_labels_.size(); ++index) {
        combo->addItem(column_labels_[index], index);
    }
    combo->setCurrentIndex(combo->findData(select));
}

datalab::domain::TrendAnalysisConfiguration TrendAnalysisDialog::configuration() const
{
    datalab::domain::TrendAnalysisConfiguration config;
    const int time_index = time_column_combo_->currentData().toInt();
    if (time_index >= 0) {
        config.time_column = static_cast<std::size_t>(time_index);
    }
    if (value_column_combo_->currentIndex() >= 0) {
        config.value_column = static_cast<std::size_t>(value_column_combo_->currentData().toInt());
    }
    config.include_mann_kendall = mann_kendall_check_->isChecked();
    return config;
}

void TrendAnalysisDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
    }
    update_nav();
}

void TrendAnalysisDialog::on_next()
{
    if (stack_->currentIndex() == 0 && value_column_combo_->count() > 1
        && time_column_combo_->currentData() == value_column_combo_->currentData()) {
        value_column_combo_->setCurrentIndex(value_column_combo_->currentIndex() == 0 ? 1 : 0);
    }
    QString error;
    if (stack_->currentIndex() == 1 && !validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("参数不足"), error);
        return;
    }
    if (stack_->currentIndex() == 2) {
        rebuild_preview();
    }
    if (stack_->currentIndex() < stack_->count() - 1) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
    }
    update_nav();
}

void TrendAnalysisDialog::on_accept()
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

void TrendAnalysisDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setVisible(index < stack_->count() - 1);
    run_button_->setVisible(index == stack_->count() - 1);
}

void TrendAnalysisDialog::rebuild_preview()
{
    const auto config = configuration();
    QString text;
    if (config.time_column.has_value()) {
        text += QStringLiteral("时间列: %1\n")
                    .arg(column_labels_[static_cast<int>(*config.time_column)]);
    } else {
        text += QStringLiteral("时间列: 序号 1..N\n");
    }
    text += QStringLiteral("数值列: %1\n")
                .arg(column_labels_[static_cast<int>(*config.value_column)]);
    text += QStringLiteral("Mann-Kendall: %1\n")
                .arg(config.include_mann_kendall ? QStringLiteral("是")
                                                 : QStringLiteral("否（仅线性 OLS）"));
    preview_->setPlainText(text);
}

bool TrendAnalysisDialog::validate_options(QString* error) const
{
    if (value_column_combo_->currentIndex() < 0) {
        if (error) {
            *error = QStringLiteral("请选择数值列。");
        }
        return false;
    }
    const int time_index = time_column_combo_->currentData().toInt();
    const int value_index = value_column_combo_->currentData().toInt();
    if (time_index >= 0 && time_index == value_index) {
        if (error) {
            *error = QStringLiteral("时间列与数值列不能相同。");
        }
        return false;
    }
    return true;
}
