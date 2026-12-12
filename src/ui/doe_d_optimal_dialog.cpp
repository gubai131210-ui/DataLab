#include "ui/doe_d_optimal_dialog.h"

#include "domain/statistics/doe_d_optimal.h"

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

DoeDOptimalDialog::DoeDOptimalDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("D-最优设计"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    factor_spin_ = new QSpinBox(p1_body);
    factor_spin_->setRange(2, 6);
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
    connect(factor_spin_, &QSpinBox::valueChanged, this, &DoeDOptimalDialog::sync_factor_table);
    stack_->addWidget(make_page(QStringLiteral("因子与上下界"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    interactions_check_ = new QCheckBox(QStringLiteral("包含二阶交互 (2FI)"), p2_body);
    auto* model_note = new QLabel(
        QStringLiteral("模型：截距 + 主效应 + 可选 2FI；候选集为 2^k 全因子。"), p2_body);
    model_note->setWordWrap(true);
    p2_form->addRow(interactions_check_);
    p2_form->addRow(model_note);
    stack_->addWidget(make_page(QStringLiteral("模型选项"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    run_count_spin_ = new QSpinBox(p3_body);
    run_count_spin_->setRange(3, 63);
    run_count_spin_->setValue(3);
    starts_spin_ = new QSpinBox(p3_body);
    starts_spin_->setRange(1, 100);
    starts_spin_->setValue(10);
    randomize_check_ = new QCheckBox(QStringLiteral("随机化 RunOrder"), p3_body);
    randomize_check_->setChecked(true);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(42);
    p3_form->addRow(QStringLiteral("运行数 n"), run_count_spin_);
    p3_form->addRow(QStringLiteral("随机起点数"), starts_spin_);
    p3_form->addRow(randomize_check_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    stack_->addWidget(make_page(QStringLiteral("运行数与随机化"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &DoeDOptimalDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &DoeDOptimalDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &DoeDOptimalDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void DoeDOptimalDialog::sync_factor_table()
{
    factor_table_->setRowCount(factor_spin_->value());
    for (int r = 0; r < factor_spin_->value(); ++r) {
        if (factor_table_->item(r, 0) == nullptr) {
            factor_table_->setItem(r, 0, new QTableWidgetItem(QString("F%1").arg(r + 1)));
            factor_table_->setItem(r, 1, new QTableWidgetItem(QStringLiteral("-1")));
            factor_table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("1")));
        }
    }
    const int k = factor_spin_->value();
    const int candidate_count = 1 << k;
    run_count_spin_->setMaximum(std::max(3, candidate_count - 1));
    if (run_count_spin_->value() >= candidate_count) {
        run_count_spin_->setValue(std::max(3, candidate_count - 1));
    }
}

datalab::domain::DoeDOptimalConfiguration DoeDOptimalDialog::configuration() const
{
    datalab::domain::DoeDOptimalConfiguration cfg;
    const int n = factor_spin_->value();
    for (int r = 0; r < n; ++r) {
        const QString name = factor_table_->item(r, 0)->text().trimmed();
        cfg.factor_ids.push_back(name.toStdString());
        cfg.factor_names.push_back(name.toStdString());
        cfg.low_levels.push_back(factor_table_->item(r, 1)->text().toDouble());
        cfg.high_levels.push_back(factor_table_->item(r, 2)->text().toDouble());
    }
    cfg.run_count = static_cast<std::size_t>(run_count_spin_->value());
    cfg.include_interactions = interactions_check_->isChecked();
    cfg.random_starts = static_cast<std::size_t>(starts_spin_->value());
    cfg.randomize = randomize_check_->isChecked();
    cfg.random_seed = static_cast<std::uint64_t>(seed_spin_->value());
    return cfg;
}

bool DoeDOptimalDialog::validate_options(QString* error) const
{
    const int k = factor_spin_->value();
    if (k < 2 || k > 6) {
        if (error != nullptr) {
            *error = QStringLiteral("D-optimal 因子数须为 2～6。");
        }
        return false;
    }
    const int candidate_count = 1 << k;
    const int terms = 1 + k + (interactions_check_->isChecked() ? k * (k - 1) / 2 : 0);
    if (run_count_spin_->value() < terms) {
        if (error != nullptr) {
            *error = QStringLiteral("运行数须不少于模型项数。");
        }
        return false;
    }
    if (run_count_spin_->value() >= candidate_count) {
        if (error != nullptr) {
            *error = QStringLiteral("运行数须小于 2^k 候选点数。");
        }
        return false;
    }
    return true;
}

void DoeDOptimalDialog::rebuild_preview()
{
    const auto cfg = configuration();
    datalab::domain::statistics::DoeDOptimalOptions options;
    options.run_count = cfg.run_count;
    options.include_interactions = cfg.include_interactions;
    options.random_starts = cfg.random_starts;
    options.randomize = cfg.randomize;
    options.random_seed = cfg.random_seed;
    options.low_levels = cfg.low_levels;
    options.high_levels = cfg.high_levels;
    for (std::size_t i = 0; i < cfg.factor_names.size(); ++i) {
        datalab::domain::statistics::DoeFactor factor;
        factor.name = i < cfg.factor_ids.size() ? cfg.factor_ids[i] : cfg.factor_names[i];
        factor.low_level = QString::number(cfg.low_levels[i]).toStdString();
        factor.high_level = QString::number(cfg.high_levels[i]).toStdString();
        options.factors.push_back(std::move(factor));
    }
    const auto design = datalab::domain::statistics::generate_d_optimal_design(options);
    QString text = QStringLiteral("因子=%1 候选=%2 runs=%3 log|det|=%4 交换=%5")
                       .arg(design.factor_count)
                       .arg(design.candidate_count)
                       .arg(design.run_count)
                       .arg(design.log_det, 0, 'g', 6)
                       .arg(design.exchange_iterations);
    for (const auto& run : design.runs) {
        text += QStringLiteral("\nStd=%1 Run=%2").arg(run.standard_order).arg(run.run_order);
        for (std::size_t i = 0; i < run.coded_levels.size(); ++i) {
            text += QStringLiteral(" %1").arg(run.coded_levels[i]);
        }
    }
    preview_->setPlainText(text);
}

void DoeDOptimalDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void DoeDOptimalDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void DoeDOptimalDialog::on_next()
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

void DoeDOptimalDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "doe_d_optimal_dialog.moc"
