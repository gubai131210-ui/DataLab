#include "ui/definitive_screening_design_dialog.h"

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

}  // namespace

DefinitiveScreeningDesignDialog::DefinitiveScreeningDesignDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("确定性筛选设计"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    factor_count_spin_ = new QSpinBox(p1_body);
    factor_count_spin_->setRange(4, 12);
    factor_count_spin_->setValue(4);
    p1_form->addRow(QStringLiteral("因子数"), factor_count_spin_);
    const char* default_names[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L"};
    for (int i = 0; i < 12; ++i) {
        factor_name_edits_[i] = new QLineEdit(QString::fromLatin1(default_names[i]), p1_body);
        p1_form->addRow(QStringLiteral("因子 %1").arg(i + 1), factor_name_edits_[i]);
    }
    stack_->addWidget(make_titled_page(QStringLiteral("因子数与名称"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    center_spin_ = new QSpinBox(p2_body);
    center_spin_->setRange(0, 4);
    center_spin_->setValue(0);
    p2_form->addRow(QStringLiteral("额外中心复制"), center_spin_);
    stack_->addWidget(make_titled_page(QStringLiteral("中心点"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    randomize_check_ = new QCheckBox(QStringLiteral("随机化运行顺序"), p3_body);
    randomize_check_->setChecked(true);
    p3_form->addRow(randomize_check_);
    stack_->addWidget(make_titled_page(QStringLiteral("随机化"), p3_body, stack_));

    design_note_ = new QPlainTextEdit(stack_);
    design_note_->setReadOnly(true);
    design_note_->setPlainText(QStringLiteral(
        "会议矩阵 D=[C;-C;0]；3 水平编码 -1/0/+1。\n"
        "与析因/裂区设计对话框独立。"));
    stack_->addWidget(make_titled_page(QStringLiteral("设计说明"), design_note_, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_titled_page(QStringLiteral("预览矩阵"), preview_, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &DefinitiveScreeningDesignDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &DefinitiveScreeningDesignDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &DefinitiveScreeningDesignDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::DefinitiveScreeningDesignConfiguration
DefinitiveScreeningDesignDialog::configuration() const
{
    datalab::domain::DefinitiveScreeningDesignConfiguration cfg;
    const int count = factor_count_spin_->value();
    for (int i = 0; i < count; ++i) {
        cfg.factor_names.push_back(factor_name_edits_[i]->text().toStdString());
        cfg.low_levels.push_back("-1");
        cfg.center_levels.push_back("0");
        cfg.high_levels.push_back("+1");
    }
    cfg.center_replicates = static_cast<std::size_t>(center_spin_->value());
    cfg.randomize = randomize_check_->isChecked();
    return cfg;
}

bool DefinitiveScreeningDesignDialog::validate_input(QString* error) const
{
    const int count = factor_count_spin_->value();
    if (count < 4 || count > 12) {
        if (error != nullptr) {
            *error = QStringLiteral("因子数须在 4～12。");
        }
        return false;
    }
    for (int i = 0; i < count; ++i) {
        if (factor_name_edits_[i]->text().trimmed().isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("因子名称不能为空。");
            }
            return false;
        }
    }
    return true;
}

void DefinitiveScreeningDesignDialog::rebuild_preview()
{
    const auto cfg = configuration();
    QString names;
    for (const auto& name : cfg.factor_names) {
        if (!names.isEmpty()) {
            names += QLatin1Char(',');
        }
        names += QString::fromStdString(name);
    }
    preview_->setPlainText(
        QStringLiteral("因子=%1 (%2) 中心复制=%3 随机=%4")
            .arg(cfg.factor_names.size())
            .arg(names)
            .arg(cfg.center_replicates)
            .arg(cfg.randomize ? QStringLiteral("是") : QStringLiteral("否")));
}

void DefinitiveScreeningDesignDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void DefinitiveScreeningDesignDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void DefinitiveScreeningDesignDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_input(&error)) {
            QMessageBox::warning(this, QStringLiteral("输入无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void DefinitiveScreeningDesignDialog::on_accept()
{
    QString error;
    if (!validate_input(&error)) {
        QMessageBox::warning(this, QStringLiteral("输入无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "definitive_screening_design_dialog.moc"
