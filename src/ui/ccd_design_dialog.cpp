#include "ui/ccd_design_dialog.h"

#include "domain/statistics/response_surface_design.h"
#include "ui/input_option_catalog.h"

#include <QAbstractItemView>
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

CcdDesignDialog::CcdDesignDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("中心复合设计 CCD"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    factor_spin_ = new QSpinBox(p1_body);
    factor_spin_->setRange(2, 4);
    factor_spin_->setValue(2);
    factor_table_ = new QTableWidget(2, 3, p1_body);
    factor_table_->setHorizontalHeaderLabels(
        {QStringLiteral("名称"), QStringLiteral("下界"), QStringLiteral("上界")});
    factor_table_->setEditTriggers(QAbstractItemView::AllEditTriggers);
    for (int r = 0; r < 2; ++r) {
        factor_table_->setItem(r, 0, new QTableWidgetItem(QString("F%1").arg(r + 1)));
        factor_table_->setItem(r, 1, new QTableWidgetItem(QStringLiteral("-1")));
        factor_table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("1")));
    }
    p1_form->addRow(QStringLiteral("因子数"), factor_spin_);
    p1_form->addRow(QStringLiteral("因子与界"), factor_table_);
    connect(factor_spin_, &QSpinBox::valueChanged, this, &CcdDesignDialog::sync_factor_table);
    stack_->addWidget(make_page(QStringLiteral("因子与上下界"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    variant_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("ccd_variant"),
        QStringLiteral("ccf"),
        p2_body);
    Q_ASSERT(variant_combo_ != nullptr);
    alpha_override_check_ = new QCheckBox(QStringLiteral("覆盖 α"), p2_body);
    alpha_spin_ = new QDoubleSpinBox(p2_body);
    alpha_spin_->setRange(0.1, 5.0);
    alpha_spin_->setValue(1.0);
    p2_form->addRow(QStringLiteral("变体"), variant_combo_);
    p2_form->addRow(alpha_override_check_);
    p2_form->addRow(QStringLiteral("α"), alpha_spin_);
    stack_->addWidget(make_page(QStringLiteral("变体与 α"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    center_spin_ = new QSpinBox(p3_body);
    center_spin_->setRange(1, 6);
    center_spin_->setValue(1);
    randomize_check_ = new QCheckBox(QStringLiteral("随机化 RunOrder"), p3_body);
    randomize_check_->setChecked(true);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(42);
    p3_form->addRow(QStringLiteral("中心点数"), center_spin_);
    p3_form->addRow(randomize_check_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    stack_->addWidget(make_page(QStringLiteral("中心点与随机化"), p3_body, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_page(QStringLiteral("预览矩阵"), preview_, stack_));

    root->addWidget(stack_, 1);
    auto* nav = new QHBoxLayout();
    back_button_ = new QPushButton(QStringLiteral("上一步"), this);
    next_button_ = new QPushButton(QStringLiteral("下一步"), this);
    run_button_ = new QPushButton(QStringLiteral("生成并写入"), this);
    auto* cancel = new QPushButton(QStringLiteral("取消"), this);
    nav->addWidget(back_button_);
    nav->addStretch(1);
    nav->addWidget(next_button_);
    nav->addWidget(run_button_);
    nav->addWidget(cancel);
    root->addLayout(nav);

    connect(back_button_, &QPushButton::clicked, this, &CcdDesignDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &CcdDesignDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &CcdDesignDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void CcdDesignDialog::sync_factor_table()
{
    factor_table_->setRowCount(factor_spin_->value());
    for (int r = 0; r < factor_spin_->value(); ++r) {
        if (factor_table_->item(r, 0) == nullptr) {
            factor_table_->setItem(r, 0, new QTableWidgetItem(QString("F%1").arg(r + 1)));
            factor_table_->setItem(r, 1, new QTableWidgetItem(QStringLiteral("-1")));
            factor_table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("1")));
        }
    }
}

datalab::domain::ResponseSurfaceDesignConfiguration CcdDesignDialog::configuration() const
{
    datalab::domain::ResponseSurfaceDesignConfiguration cfg;
    cfg.design_kind = "ccd";
    cfg.ccd_variant = variant_combo_->currentData().toString().toStdString();
    const int n = factor_spin_->value();
    for (int r = 0; r < n; ++r) {
        const QString name = factor_table_->item(r, 0)->text().trimmed();
        cfg.factor_ids.push_back(name.toStdString());
        cfg.factor_names.push_back(name.toStdString());
        cfg.low_levels.push_back(factor_table_->item(r, 1)->text().toDouble());
        cfg.high_levels.push_back(factor_table_->item(r, 2)->text().toDouble());
    }
    cfg.center_point_count = static_cast<std::size_t>(center_spin_->value());
    cfg.randomize = randomize_check_->isChecked();
    cfg.random_seed = static_cast<std::uint64_t>(seed_spin_->value());
    if (alpha_override_check_->isChecked()) {
        cfg.alpha_override = alpha_spin_->value();
    }
    return cfg;
}

bool CcdDesignDialog::validate_options(QString* error) const
{
    const int n = factor_spin_->value();
    if (n < 2 || n > 4) {
        if (error != nullptr) {
            *error = QStringLiteral("CCD 因子数须为 2～4。");
        }
        return false;
    }
    return true;
}

void CcdDesignDialog::rebuild_preview()
{
    const auto cfg = configuration();
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::ccd;
    const QString variant = QString::fromStdString(cfg.ccd_variant);
    if (variant == QLatin1String("cci")) {
        options.ccd_variant = datalab::domain::statistics::CcdVariant::cci;
    } else {
        options.ccd_variant = datalab::domain::statistics::CcdVariant::ccf;
    }
    options.center_point_count = cfg.center_point_count;
    options.randomize = cfg.randomize;
    options.random_seed = cfg.random_seed;
    options.alpha_override = cfg.alpha_override;
    for (std::size_t i = 0; i < cfg.factor_names.size(); ++i) {
        datalab::domain::statistics::ResponseSurfaceFactor factor;
        factor.id = i < cfg.factor_ids.size() ? cfg.factor_ids[i] : cfg.factor_names[i];
        factor.name = cfg.factor_names[i];
        factor.low = i < cfg.low_levels.size() ? cfg.low_levels[i] : -1.0;
        factor.high = i < cfg.high_levels.size() ? cfg.high_levels[i] : 1.0;
        options.factors.push_back(std::move(factor));
    }
    const auto design = datalab::domain::statistics::generate_ccd(options);
    preview_->setPlainText(
        QStringLiteral("因子=%1 runs=%2 α=%3 variant=%4")
            .arg(design.factor_count)
            .arg(design.run_count)
            .arg(design.alpha)
            .arg(QString::fromStdString(design.ccd_variant_id)));
}

void CcdDesignDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void CcdDesignDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void CcdDesignDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_options(&error)) {
            QMessageBox::warning(this, QStringLiteral("选项无效"), error);
            return;
        }
        sync_factor_table();
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void CcdDesignDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "ccd_design_dialog.moc"
