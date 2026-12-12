#include "ui/anom_attribute_dialog.h"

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

AnomAttributeDialog::AnomAttributeDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("属性 ANOM（二项/泊松）"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    distribution_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("anom_attribute_distribution"),
        QStringLiteral("binomial"),
        p1_body);
    Q_ASSERT(distribution_combo_ != nullptr);
    p1_form->addRow(QStringLiteral("分布"), distribution_combo_);
    auto* p1_note = new QLabel(
        QStringLiteral("二项：缺陷比例 + 等样本量；泊松：非负计数。"), p1_body);
    p1_note->setWordWrap(true);
    p1_form->addRow(QString(), p1_note);
    stack_->addWidget(make_page(QStringLiteral("分布"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    factor_combo_ = new QComboBox(p2_body);
    response_combo_ = new QComboBox(p2_body);
    sample_size_combo_ = new QComboBox(p2_body);
    use_constant_n_check_ = new QCheckBox(QStringLiteral("使用常数检验数"), p2_body);
    constant_n_spin_ = new QSpinBox(p2_body);
    constant_n_spin_->setRange(1, 1000000);
    constant_n_spin_->setValue(100);
    populate_column_combo(factor_combo_, -1, true);
    populate_column_combo(response_combo_, 0);
    populate_column_combo(sample_size_combo_, column_labels.size() > 1 ? 1 : 0, true);
    p2_form->addRow(QStringLiteral("因子/分组列（可选）"), factor_combo_);
    p2_form->addRow(QStringLiteral("响应列"), response_combo_);
    p2_form->addRow(QStringLiteral("样本量列"), sample_size_combo_);
    p2_form->addRow(QString(), use_constant_n_check_);
    p2_form->addRow(QStringLiteral("常数检验数 n"), constant_n_spin_);
    stack_->addWidget(make_page(QStringLiteral("数据列"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    alpha_spin_ = new QDoubleSpinBox(p3_body);
    alpha_spin_->setRange(0.001, 0.5);
    alpha_spin_->setSingleStep(0.01);
    alpha_spin_->setDecimals(3);
    alpha_spin_->setValue(0.05);
    diagnostics_edit_ = new QPlainTextEdit(p3_body);
    diagnostics_edit_->setReadOnly(true);
    diagnostics_edit_->setMaximumHeight(160);
    p3_form->addRow(QStringLiteral("族误差率 α"), alpha_spin_);
    p3_form->addRow(QStringLiteral("分布诊断"), diagnostics_edit_);
    stack_->addWidget(make_page(QStringLiteral("α 与分布诊断"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &AnomAttributeDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &AnomAttributeDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &AnomAttributeDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(distribution_combo_, &QComboBox::currentIndexChanged,
            this, &AnomAttributeDialog::on_distribution_changed);
    connect(use_constant_n_check_, &QCheckBox::toggled, this,
            &AnomAttributeDialog::update_data_page_visibility);
    update_data_page_visibility();
    update_nav();
}

void AnomAttributeDialog::populate_column_combo(
    QComboBox* combo, int select, bool allow_none)
{
    combo->clear();
    if (allow_none) {
        combo->addItem(QStringLiteral("（无）"), -1);
    }
    for (int i = 0; i < column_labels_.size(); ++i) {
        combo->addItem(column_labels_[i], i);
    }
    if (select >= 0 && select < column_labels_.size()) {
        combo->setCurrentIndex(allow_none ? select + 1 : select);
    }
}

void AnomAttributeDialog::on_distribution_changed()
{
    update_data_page_visibility();
    const bool poisson = distribution_combo_->currentData().toString() == QStringLiteral("poisson");
    diagnostics_edit_->setPlainText(
        poisson
            ? QStringLiteral("泊松：λ̄ ≥ 5 时正态近似较可靠；λ̄ < 5 将发出警告。")
            : QStringLiteral("二项：要求各组样本量相等；np > 5 且 n(1−p) > 5 时正态近似较可靠。"));
}

void AnomAttributeDialog::update_data_page_visibility()
{
    const bool poisson = distribution_combo_->currentData().toString() == QStringLiteral("poisson");
    const bool use_constant = use_constant_n_check_->isChecked();
    sample_size_combo_->setEnabled(!poisson && !use_constant);
    constant_n_spin_->setEnabled(!poisson && use_constant);
    use_constant_n_check_->setEnabled(!poisson);
}

datalab::domain::AnomAttributeConfiguration AnomAttributeDialog::configuration() const
{
    datalab::domain::AnomAttributeConfiguration config;
    config.distribution = distribution_combo_->currentData().toString().toStdString();
    const int factor = factor_combo_->currentData().toInt();
    const int response = response_combo_->currentData().toInt();
    const int sample_size = sample_size_combo_->currentData().toInt();
    if (factor >= 0) {
        config.factor_column = static_cast<std::size_t>(factor);
    }
    if (response >= 0) {
        config.response_column = static_cast<std::size_t>(response);
    }
    if (config.distribution == "binomial") {
        if (use_constant_n_check_->isChecked()) {
            config.inspected_constant = static_cast<std::size_t>(constant_n_spin_->value());
        } else if (sample_size >= 0) {
            config.sample_size_column = static_cast<std::size_t>(sample_size);
        }
    }
    config.alpha = alpha_spin_->value();
    return config;
}

bool AnomAttributeDialog::validate_options(QString* error) const
{
    if (column_labels_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("工作表没有可用列。");
        }
        return false;
    }
    if (response_combo_->currentData().toInt() < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择响应列。");
        }
        return false;
    }
    const bool poisson = distribution_combo_->currentData().toString() == QStringLiteral("poisson");
    if (!poisson) {
        if (!use_constant_n_check_->isChecked()
            && sample_size_combo_->currentData().toInt() < 0) {
            if (error != nullptr) {
                *error = QStringLiteral("二项 ANOM 需要样本量列或常数检验数。");
            }
            return false;
        }
        if (use_constant_n_check_->isChecked() && constant_n_spin_->value() < 1) {
            if (error != nullptr) {
                *error = QStringLiteral("常数检验数必须 ≥ 1。");
            }
            return false;
        }
    }
    return true;
}

void AnomAttributeDialog::rebuild_preview()
{
    const auto config = configuration();
    QString factor_text = QStringLiteral("（每行一组）");
    if (config.factor_column.has_value()) {
        factor_text = column_labels_[static_cast<int>(*config.factor_column)];
    }
    QString sample_text = QStringLiteral("—");
    if (config.distribution == "binomial") {
        if (config.inspected_constant.has_value()) {
            sample_text = QStringLiteral("常数 n = %1").arg(static_cast<int>(*config.inspected_constant));
        } else if (config.sample_size_column.has_value()) {
            sample_text = column_labels_[static_cast<int>(*config.sample_size_column)];
        }
    }
    preview_->setPlainText(
        QStringLiteral("分布: %1\n因子: %2\n响应: %3\n样本量: %4\nα: %5")
            .arg(QString::fromStdString(config.distribution))
            .arg(factor_text)
            .arg(column_labels_[static_cast<int>(*config.response_column)])
            .arg(sample_text)
            .arg(config.alpha));
}

void AnomAttributeDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == 1) {
        on_distribution_changed();
    }
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void AnomAttributeDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void AnomAttributeDialog::on_next()
{
    if (stack_->currentIndex() == 1) {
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

void AnomAttributeDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "anom_attribute_dialog.moc"
