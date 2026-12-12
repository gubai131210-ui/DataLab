#include "ui/bootstrap_two_sample_dialog.h"

#include "ui/input_option_catalog.h"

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

BootstrapTwoSampleDialog::BootstrapTwoSampleDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("Bootstrap 双样本均值差 CI"));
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
    auto* p2_form = new QFormLayout(p2_body);
    method_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("bootstrap_ci_method"),
        QStringLiteral("percentile"),
        p2_body);
    Q_ASSERT(method_combo_ != nullptr);
    p2_form->addRow(QStringLiteral("区间方法"), method_combo_);
    stack_->addWidget(make_page(QStringLiteral("区间方法"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    replicates_spin_ = new QSpinBox(p3_body);
    replicates_spin_->setRange(50, 50000);
    replicates_spin_->setValue(2000);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(1);
    confidence_spin_ = new QDoubleSpinBox(p3_body);
    confidence_spin_->setRange(0.5, 0.999);
    confidence_spin_->setSingleStep(0.01);
    confidence_spin_->setValue(0.95);
    p3_form->addRow(QStringLiteral("重抽样次数 B"), replicates_spin_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    p3_form->addRow(QStringLiteral("置信水平"), confidence_spin_);
    stack_->addWidget(make_page(QStringLiteral("重抽样与置信水平"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &BootstrapTwoSampleDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &BootstrapTwoSampleDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &BootstrapTwoSampleDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void BootstrapTwoSampleDialog::populate_column_combo(QComboBox* combo, int select)
{
    combo->clear();
    for (int i = 0; i < column_labels_.size(); ++i) {
        combo->addItem(column_labels_[i], i);
    }
    if (select >= 0 && select < column_labels_.size()) {
        combo->setCurrentIndex(select);
    }
}

datalab::domain::BootstrapTwoSampleConfiguration BootstrapTwoSampleDialog::configuration() const
{
    datalab::domain::BootstrapTwoSampleConfiguration config;
    config.first_column = static_cast<std::size_t>(first_combo_->currentData().toInt());
    config.second_column = static_cast<std::size_t>(second_combo_->currentData().toInt());
    config.method = method_combo_->currentData().toString().toStdString();
    config.replicates = static_cast<std::size_t>(replicates_spin_->value());
    config.seed = static_cast<std::uint32_t>(seed_spin_->value());
    config.confidence_level = confidence_spin_->value();
    return config;
}

bool BootstrapTwoSampleDialog::validate_options(QString* error) const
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

void BootstrapTwoSampleDialog::rebuild_preview()
{
    const auto config = configuration();
    preview_->setPlainText(
        QStringLiteral("样本 1: %1\n样本 2: %2\n方法: %3\nB: %4\n种子: %5\n置信: %6")
            .arg(column_labels_[static_cast<int>(*config.first_column)])
            .arg(column_labels_[static_cast<int>(*config.second_column)])
            .arg(QString::fromStdString(config.method))
            .arg(static_cast<int>(config.replicates))
            .arg(static_cast<int>(config.seed))
            .arg(config.confidence_level));
}

void BootstrapTwoSampleDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void BootstrapTwoSampleDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void BootstrapTwoSampleDialog::on_next()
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

void BootstrapTwoSampleDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "bootstrap_two_sample_dialog.moc"
