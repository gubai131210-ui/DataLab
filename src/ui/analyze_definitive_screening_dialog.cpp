#include "ui/analyze_definitive_screening_dialog.h"

#include "ui/input_option_catalog.h"

#include <QAbstractItemView>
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

QComboBox* make_column_combo(const QStringList& labels, QWidget* parent)
{
    auto* combo = new QComboBox(parent);
    for (int i = 0; i < labels.size(); ++i) {
        combo->addItem(labels[i], i);
    }
    return combo;
}

}  // namespace

AnalyzeDefinitiveScreeningDialog::AnalyzeDefinitiveScreeningDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("分析确定性筛选设计"));
    setMinimumSize(720, 520);
    resize(820, 580);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    response_combo_ = make_column_combo(column_labels, p1_body);
    factor_list_ = new QListWidget(p1_body);
    factor_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        auto* item = new QListWidgetItem(column_labels[i], factor_list_);
        item->setData(Qt::UserRole, i);
    }
    p1_form->addRow(QStringLiteral("响应列"), response_combo_);
    p1_form->addRow(QStringLiteral("因子列（4～12）"), factor_list_);
    stack_->addWidget(make_titled_page(QStringLiteral("响应与因子"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    heredity_check_ = new QCheckBox(QStringLiteral("强 heredity（二阶项）"), p2_body);
    heredity_check_->setChecked(true);
    stage1_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("definitive_screening_stage"),
        QStringLiteral("aicc"),
        p2_body);
    stage2_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("definitive_screening_stage"),
        QStringLiteral("aicc"),
        p2_body);
    p2_form->addRow(heredity_check_);
    p2_form->addRow(QStringLiteral("Stage 1（YME 主效应）"), stage1_combo_);
    p2_form->addRow(QStringLiteral("Stage 2（Y2nd 二阶）"), stage2_combo_);
    stack_->addWidget(make_titled_page(QStringLiteral("模型与逐步"), p2_body, stack_));

    output_note_ = new QPlainTextEdit(stack_);
    output_note_->setReadOnly(true);
    output_note_->setPlainText(QStringLiteral(
        "输出表：\n"
        "• YME/Y2nd 正交拆分摘要\n"
        "• Stage 1 主效应逐步表（AICc）\n"
        "• Stage 2 交互/二次项表（强 heredity）"));
    stack_->addWidget(make_titled_page(QStringLiteral("输出选项"), output_note_, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_titled_page(QStringLiteral("预览"), preview_, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &AnalyzeDefinitiveScreeningDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &AnalyzeDefinitiveScreeningDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &AnalyzeDefinitiveScreeningDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

datalab::domain::AnalyzeDefinitiveScreeningConfiguration
AnalyzeDefinitiveScreeningDialog::configuration() const
{
    datalab::domain::AnalyzeDefinitiveScreeningConfiguration cfg;
    cfg.response_column = static_cast<std::size_t>(response_combo_->currentData().toInt());
    for (auto* item : factor_list_->selectedItems()) {
        cfg.factor_columns.push_back(static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    cfg.strong_heredity = heredity_check_->isChecked();
    cfg.stage1_criterion = stage1_combo_->currentData().toString().toStdString();
    cfg.stage2_criterion = stage2_combo_->currentData().toString().toStdString();
    return cfg;
}

bool AnalyzeDefinitiveScreeningDialog::validate_columns(QString* error) const
{
    const int factor_count = factor_list_->selectedItems().size();
    if (factor_count < 4 || factor_count > 12) {
        if (error != nullptr) {
            *error = QStringLiteral("请选择 4～12 个因子列。");
        }
        return false;
    }
    const int response = response_combo_->currentData().toInt();
    for (auto* item : factor_list_->selectedItems()) {
        if (item->data(Qt::UserRole).toInt() == response) {
            if (error != nullptr) {
                *error = QStringLiteral("响应列不能与因子列重复。");
            }
            return false;
        }
    }
    return true;
}

void AnalyzeDefinitiveScreeningDialog::rebuild_preview()
{
    const auto cfg = configuration();
    preview_->setPlainText(
        QStringLiteral("响应=%1 因子=%2 heredity=%3 stage1=%4")
            .arg(cfg.response_column.has_value() ? static_cast<int>(*cfg.response_column) : -1)
            .arg(cfg.factor_columns.size())
            .arg(cfg.strong_heredity ? QStringLiteral("是") : QStringLiteral("否"))
            .arg(QString::fromStdString(cfg.stage1_criterion)));
}

void AnalyzeDefinitiveScreeningDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void AnalyzeDefinitiveScreeningDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void AnalyzeDefinitiveScreeningDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_columns(&error)) {
            QMessageBox::warning(this, QStringLiteral("列无效"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void AnalyzeDefinitiveScreeningDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列无效"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "analyze_definitive_screening_dialog.moc"
