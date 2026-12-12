#include "ui/mixture_extreme_vertices_design_dialog.h"

#include "domain/statistics/mixture_extreme_vertices_design.h"

#include <QAbstractItemView>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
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

MixtureExtremeVerticesDesignDialog::MixtureExtremeVerticesDesignDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("极端顶点混料设计"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    q_spin_ = new QSpinBox(p1_body);
    q_spin_->setRange(3, 5);
    q_spin_->setValue(3);
    names_edit_ = new QLineEdit(QStringLiteral("x1,x2,x3"), p1_body);
    bounds_table_ = new QTableWidget(3, 3, p1_body);
    bounds_table_->setHorizontalHeaderLabels(
        {QStringLiteral("分量"), QStringLiteral("下界"), QStringLiteral("上界")});
    bounds_table_->setEditTriggers(QAbstractItemView::AllEditTriggers);
    for (int r = 0; r < 3; ++r) {
        bounds_table_->setItem(r, 0, new QTableWidgetItem(QString("x%1").arg(r + 1)));
        bounds_table_->setItem(r, 1, new QTableWidgetItem(QStringLiteral("0")));
        bounds_table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("1")));
    }
    p1_form->addRow(QStringLiteral("分量数 q"), q_spin_);
    p1_form->addRow(QStringLiteral("名称（逗号）"), names_edit_);
    p1_form->addRow(QStringLiteral("上下界"), bounds_table_);
    stack_->addWidget(make_page(QStringLiteral("分量与界"), p1_body, stack_));

    constraints_table_ = new QTableWidget(0, 5, stack_);
    constraints_table_->setHorizontalHeaderLabels(
        {QStringLiteral("a1"), QStringLiteral("a2"), QStringLiteral("a3"),
         QStringLiteral("下界"), QStringLiteral("上界")});
    constraints_table_->horizontalHeader()->setStretchLastSection(true);
    stack_->addWidget(make_page(QStringLiteral("线性约束（0～3）"), constraints_table_, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    degree_spin_ = new QSpinBox(p3_body);
    degree_spin_->setRange(1, 3);
    degree_spin_->setValue(2);
    randomize_check_ = new QCheckBox(QStringLiteral("随机化 RunOrder"), p3_body);
    seed_spin_ = new QSpinBox(p3_body);
    seed_spin_->setRange(1, 1000000);
    seed_spin_->setValue(1);
    p3_form->addRow(QStringLiteral("Degree"), degree_spin_);
    p3_form->addRow(randomize_check_);
    p3_form->addRow(QStringLiteral("随机种子"), seed_spin_);
    stack_->addWidget(make_page(QStringLiteral("Degree 与随机化"), p3_body, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_page(QStringLiteral("预览"), preview_, stack_));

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

    connect(back_button_, &QPushButton::clicked, this,
            &MixtureExtremeVerticesDesignDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this,
            &MixtureExtremeVerticesDesignDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this,
            &MixtureExtremeVerticesDesignDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::MixtureExtremeVerticesDesignConfiguration
MixtureExtremeVerticesDesignDialog::configuration() const
{
    datalab::domain::MixtureExtremeVerticesDesignConfiguration cfg;
    cfg.component_count = static_cast<std::size_t>(q_spin_->value());
    const QStringList names =
        names_edit_->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& name : names) {
        cfg.component_names.push_back(name.trimmed().toStdString());
    }
    const int q = q_spin_->value();
    bounds_table_->setRowCount(q);
    for (int r = 0; r < q; ++r) {
        cfg.lower_bounds.push_back(bounds_table_->item(r, 1)->text().toDouble());
        cfg.upper_bounds.push_back(bounds_table_->item(r, 2)->text().toDouble());
    }
    for (int r = 0; r < constraints_table_->rowCount(); ++r) {
        std::vector<double> coef;
        for (int c = 0; c < q; ++c) {
            auto* item = constraints_table_->item(r, c);
            coef.push_back(item != nullptr ? item->text().toDouble() : 0.0);
        }
        cfg.constraint_coefficients.push_back(coef);
        auto* lo = constraints_table_->item(r, q);
        auto* hi = constraints_table_->item(r, q + 1);
        cfg.constraint_lower.push_back(lo != nullptr ? lo->text().toDouble() : 0.0);
        cfg.constraint_upper.push_back(hi != nullptr ? hi->text().toDouble() : 1.0);
    }
    cfg.degree = static_cast<std::size_t>(degree_spin_->value());
    cfg.randomize = randomize_check_->isChecked();
    cfg.random_seed = static_cast<std::uint64_t>(seed_spin_->value());
    return cfg;
}

bool MixtureExtremeVerticesDesignDialog::validate_options(QString* error) const
{
    const int q = q_spin_->value();
    if (q < 3 || q > 5) {
        if (error != nullptr) {
            *error = QStringLiteral("q 仅支持 3～5。");
        }
        return false;
    }
    if (constraints_table_->rowCount() > 3) {
        if (error != nullptr) {
            *error = QStringLiteral("线性约束最多 3 条。");
        }
        return false;
    }
    return true;
}

void MixtureExtremeVerticesDesignDialog::rebuild_preview()
{
    const auto cfg = configuration();
    datalab::domain::statistics::MixtureExtremeVerticesDesignOptions options;
    options.component_count = cfg.component_count;
    options.component_names = cfg.component_names;
    options.lower_bounds = cfg.lower_bounds;
    options.upper_bounds = cfg.upper_bounds;
    for (std::size_t i = 0; i < cfg.constraint_coefficients.size(); ++i) {
        datalab::domain::statistics::MixtureLinearConstraint c;
        c.coefficients = cfg.constraint_coefficients[i];
        c.lower = i < cfg.constraint_lower.size() ? cfg.constraint_lower[i] : 0.0;
        c.upper = i < cfg.constraint_upper.size() ? cfg.constraint_upper[i] : 1.0;
        options.linear_constraints.push_back(c);
    }
    options.degree = cfg.degree;
    options.randomize = cfg.randomize;
    options.random_seed = cfg.random_seed;
    const auto design =
        datalab::domain::statistics::generate_mixture_extreme_vertices_design(options);
    preview_->setPlainText(QStringLiteral("q=%1 顶点=%2 runs=%3 degree=%4")
                               .arg(design.component_count)
                               .arg(design.vertex_count)
                               .arg(design.run_count)
                               .arg(design.degree));
}

void MixtureExtremeVerticesDesignDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void MixtureExtremeVerticesDesignDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void MixtureExtremeVerticesDesignDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_options(&error)) {
            QMessageBox::warning(this, QStringLiteral("选项无效"), error);
            return;
        }
        bounds_table_->setRowCount(q_spin_->value());
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void MixtureExtremeVerticesDesignDialog::on_accept()
{
    QString error;
    if (!validate_options(&error)) {
        QMessageBox::warning(this, QStringLiteral("选项无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "mixture_extreme_vertices_design_dialog.moc"
