#include "ui/randomization_test_dialog.h"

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

RandomizationTestDialog::RandomizationTestDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("随机化检验（两样本均值差）"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    first_combo_ = new QComboBox(p1_body);
    second_combo_ = new QComboBox(p1_body);
    populate_column_combo(first_combo_, 0);
    populate_column_combo(second_combo_, column_labels.size() > 1 ? 1 : 0);
    p1_form->addRow(QStringLiteral("样本 1"), first_combo_);
    p1_form->addRow(QStringLiteral("样本 2"), second_combo_);
    stack_->addWidget(make_page(QStringLiteral("两样本列"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_layout = new QVBoxLayout(p2_body);
    auto* p2_info = new QLabel(
        QStringLiteral(
            "检验统计量 D₀ = X̄₁ − X̄₂。\n"
            "在合并样本中重新分配组标签，重复 B 次得 D*。\n"
            "蒙特卡洛：双侧 P = (#{|D*| ≥ |D₀|} + 1) / (B + 1)。\n"
            "精确枚举：B 为全部分组数，双侧 P = #{|D*| ≥ |D₀|} / B。\n"
            "本方法为标签置换，非 bootstrap 重抽样。"),
        p2_body);
    p2_info->setWordWrap(true);
    p2_layout->addWidget(p2_info);
    stack_->addWidget(make_page(QStringLiteral("检验说明"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    permutations_spin_ = new QSpinBox(p3_body);
    permutations_spin_->setRange(50, 50000);
    permutations_spin_->setValue(4999);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(1);
    exact_checkbox_ = new QCheckBox(QStringLiteral("小样本精确枚举全部标签置换"), p3_body);
    p3_form->addRow(QStringLiteral("置换次数 B"), permutations_spin_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    p3_form->addRow(QStringLiteral("精确模式"), exact_checkbox_);
    stack_->addWidget(make_page(QStringLiteral("置换与种子"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &RandomizationTestDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &RandomizationTestDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &RandomizationTestDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(exact_checkbox_, &QCheckBox::toggled, this, [this](bool checked) {
        permutations_spin_->setEnabled(!checked);
    });
    update_nav();
}

void RandomizationTestDialog::populate_column_combo(QComboBox* combo, int select)
{
    combo->clear();
    for (int i = 0; i < column_labels_.size(); ++i) {
        combo->addItem(column_labels_[i], i);
    }
    if (select >= 0 && select < column_labels_.size()) {
        combo->setCurrentIndex(select);
    }
}

datalab::domain::RandomizationTestConfiguration RandomizationTestDialog::configuration() const
{
    datalab::domain::RandomizationTestConfiguration config;
    config.first_column = static_cast<std::size_t>(first_combo_->currentData().toInt());
    config.second_column = static_cast<std::size_t>(second_combo_->currentData().toInt());
    config.permutations = static_cast<std::size_t>(permutations_spin_->value());
    config.seed = static_cast<std::uint32_t>(seed_spin_->value());
    config.exact_enumeration = exact_checkbox_->isChecked();
    return config;
}

bool RandomizationTestDialog::validate_options(QString* error) const
{
    if (column_labels_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("工作表没有可用列。");
        }
        return false;
    }
    if (first_combo_->currentData().toInt() == second_combo_->currentData().toInt()) {
        if (error != nullptr) {
            *error = QStringLiteral("两个样本列必须不同。");
        }
        return false;
    }
    return true;
}

void RandomizationTestDialog::rebuild_preview()
{
    const auto config = configuration();
    preview_->setPlainText(
        QStringLiteral("样本 1: %1\n样本 2: %2\n精确枚举: %3\nB: %4\n种子: %5")
            .arg(column_labels_[static_cast<int>(*config.first_column)])
            .arg(column_labels_[static_cast<int>(*config.second_column)])
            .arg(config.exact_enumeration ? QStringLiteral("是") : QStringLiteral("否"))
            .arg(static_cast<int>(config.permutations))
            .arg(static_cast<int>(config.seed)));
}

void RandomizationTestDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void RandomizationTestDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void RandomizationTestDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_options(&error)) {
            QMessageBox::warning(this, QStringLiteral("列无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void RandomizationTestDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "randomization_test_dialog.moc"
