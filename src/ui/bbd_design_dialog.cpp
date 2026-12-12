#include "ui/bbd_design_dialog.h"

#include "domain/statistics/response_surface_design.h"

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

BbdDesignDialog::BbdDesignDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Box-Behnken 设计"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    factor_spin_ = new QSpinBox(p1_body);
    factor_spin_->setRange(3, 4);
    factor_spin_->setValue(3);
    factor_table_ = new QTableWidget(3, 3, p1_body);
    factor_table_->setHorizontalHeaderLabels(
        {QStringLiteral("名称"), QStringLiteral("下界"), QStringLiteral("上界")});
    factor_table_->setEditTriggers(QAbstractItemView::AllEditTriggers);
    for (int r = 0; r < 3; ++r) {
        factor_table_->setItem(r, 0, new QTableWidgetItem(QString("F%1").arg(r + 1)));
        factor_table_->setItem(r, 1, new QTableWidgetItem(QStringLiteral("-1")));
        factor_table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("1")));
    }
    p1_form->addRow(QStringLiteral("因子数"), factor_spin_);
    p1_form->addRow(QStringLiteral("因子与界"), factor_table_);
    connect(factor_spin_, &QSpinBox::valueChanged, this, &BbdDesignDialog::sync_factor_table);
    stack_->addWidget(make_page(QStringLiteral("因子与上下界"), p1_body, stack_));

    note_edit_ = new QPlainTextEdit(stack_);
    note_edit_->setReadOnly(true);
    note_edit_->setPlainText(QStringLiteral(
        "Box-Behnken：因子对边中点 ±1 编码；不含全因子极端角点。\n"
        "运行数少于同因子 CCD；不适合序贯实验。\n"
        "与 CCD 对话框独立文件。"));
    stack_->addWidget(make_page(QStringLiteral("BBD 说明"), note_edit_, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    randomize_check_ = new QCheckBox(QStringLiteral("随机化 RunOrder"), p3_body);
    randomize_check_->setChecked(true);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(42);
    p3_form->addRow(randomize_check_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    stack_->addWidget(make_page(QStringLiteral("随机化"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &BbdDesignDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &BbdDesignDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &BbdDesignDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void BbdDesignDialog::sync_factor_table()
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

datalab::domain::ResponseSurfaceDesignConfiguration BbdDesignDialog::configuration() const
{
    datalab::domain::ResponseSurfaceDesignConfiguration cfg;
    cfg.design_kind = "bbd";
    const int n = factor_spin_->value();
    for (int r = 0; r < n; ++r) {
        const QString name = factor_table_->item(r, 0)->text().trimmed();
        cfg.factor_ids.push_back(name.toStdString());
        cfg.factor_names.push_back(name.toStdString());
        cfg.low_levels.push_back(factor_table_->item(r, 1)->text().toDouble());
        cfg.high_levels.push_back(factor_table_->item(r, 2)->text().toDouble());
    }
    cfg.randomize = randomize_check_->isChecked();
    cfg.random_seed = static_cast<std::uint64_t>(seed_spin_->value());
    return cfg;
}

bool BbdDesignDialog::validate_options(QString* error) const
{
    const int n = factor_spin_->value();
    if (n < 3 || n > 4) {
        if (error != nullptr) {
            *error = QStringLiteral("BBD 因子数须为 3～4。");
        }
        return false;
    }
    return true;
}

void BbdDesignDialog::rebuild_preview()
{
    const auto cfg = configuration();
    datalab::domain::statistics::ResponseSurfaceDesignOptions options;
    options.design_kind = datalab::domain::statistics::ResponseSurfaceDesignKind::bbd;
    options.randomize = cfg.randomize;
    options.random_seed = cfg.random_seed;
    for (std::size_t i = 0; i < cfg.factor_names.size(); ++i) {
        datalab::domain::statistics::ResponseSurfaceFactor factor;
        factor.id = i < cfg.factor_ids.size() ? cfg.factor_ids[i] : cfg.factor_names[i];
        factor.name = cfg.factor_names[i];
        factor.low = i < cfg.low_levels.size() ? cfg.low_levels[i] : -1.0;
        factor.high = i < cfg.high_levels.size() ? cfg.high_levels[i] : 1.0;
        options.factors.push_back(std::move(factor));
    }
    const auto design = datalab::domain::statistics::generate_bbd(options);
    preview_->setPlainText(
        QStringLiteral("因子=%1 runs=%2 edge=%3")
            .arg(design.factor_count)
            .arg(design.run_count)
            .arg(design.edge_count));
}

void BbdDesignDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void BbdDesignDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void BbdDesignDialog::on_next()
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

void BbdDesignDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "bbd_design_dialog.moc"
