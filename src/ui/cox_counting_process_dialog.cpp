#include "ui/cox_counting_process_dialog.h"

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

CoxCountingProcessDialog::CoxCountingProcessDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("Cox 计数过程"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_form = new QFormLayout(p1_body);
    start_combo_ = new QComboBox(p1_body);
    end_combo_ = new QComboBox(p1_body);
    populate_column_combo(start_combo_, 0);
    populate_column_combo(end_combo_, column_labels.size() > 1 ? 1 : 0);
    p1_form->addRow(QStringLiteral("Start 时间列"), start_combo_);
    p1_form->addRow(QStringLiteral("End 时间列"), end_combo_);
    stack_->addWidget(make_page(QStringLiteral("区间时间列"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_form = new QFormLayout(p2_body);
    event_combo_ = new QComboBox(p2_body);
    case_id_combo_ = new QComboBox(p2_body);
    populate_column_combo(event_combo_, column_labels.size() > 2 ? 2 : 0);
    populate_column_combo(case_id_combo_, column_labels.size() > 3 ? 3 : 0);
    p2_form->addRow(QStringLiteral("Event 列"), event_combo_);
    p2_form->addRow(QStringLiteral("Case ID 列"), case_id_combo_);
    stack_->addWidget(make_page(QStringLiteral("事件与受试者"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    covariate_list_ = new QListWidget(p3_body);
    covariate_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        covariate_list_->addItem(column_labels[i]);
    }
    ties_combo_ = InputOptionCatalogLoader::make_choice_combo(
        InputOptionCatalogLoader::instance(),
        QStringLiteral("cox_ties_method"),
        QStringLiteral("efron"),
        p3_body);
    Q_ASSERT(ties_combo_ != nullptr);
    robust_check_ = new QCheckBox(QStringLiteral("Lin–Wei 稳健方差"), p3_body);
    robust_check_->setChecked(true);
    confidence_spin_ = new QDoubleSpinBox(p3_body);
    confidence_spin_->setRange(0.5, 0.999);
    confidence_spin_->setSingleStep(0.01);
    confidence_spin_->setValue(0.95);
    p3_form->addRow(QStringLiteral("协变量"), covariate_list_);
    p3_form->addRow(QStringLiteral("Ties 方法"), ties_combo_);
    p3_form->addRow(robust_check_);
    p3_form->addRow(QStringLiteral("置信水平"), confidence_spin_);
    stack_->addWidget(make_page(QStringLiteral("协变量与分析选项"), p3_body, stack_));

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

    connect(back_button_, &QPushButton::clicked, this, &CoxCountingProcessDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &CoxCountingProcessDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &CoxCountingProcessDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void CoxCountingProcessDialog::populate_column_combo(QComboBox* combo, int select)
{
    combo->clear();
    for (int i = 0; i < column_labels_.size(); ++i) {
        combo->addItem(column_labels_[i], i);
    }
    if (select >= 0 && select < column_labels_.size()) {
        combo->setCurrentIndex(select);
    }
}

datalab::domain::CoxCountingProcessConfiguration CoxCountingProcessDialog::configuration() const
{
    datalab::domain::CoxCountingProcessConfiguration config;
    config.start_column = static_cast<std::size_t>(start_combo_->currentData().toInt());
    config.end_column = static_cast<std::size_t>(end_combo_->currentData().toInt());
    config.event_column = static_cast<std::size_t>(event_combo_->currentData().toInt());
    config.case_id_column = static_cast<std::size_t>(case_id_combo_->currentData().toInt());
    for (const auto* item : covariate_list_->selectedItems()) {
        const int row = covariate_list_->row(item);
        config.covariate_columns.push_back(static_cast<std::size_t>(row));
    }
    config.confidence_level = confidence_spin_->value();
    config.ties_method = ties_combo_->currentData().toString().toStdString();
    config.robust_variance = robust_check_->isChecked();
    return config;
}

void CoxCountingProcessDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
    }
    update_nav();
}

void CoxCountingProcessDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        if (start_combo_->currentIndex() < 0 || end_combo_->currentIndex() < 0) {
            QMessageBox::warning(this, QStringLiteral("参数不足"),
                                 QStringLiteral("请选择 Start 与 End 列。"));
            return;
        }
    }
    if (stack_->currentIndex() == 1) {
        if (event_combo_->currentIndex() < 0 || case_id_combo_->currentIndex() < 0) {
            QMessageBox::warning(this, QStringLiteral("参数不足"),
                                 QStringLiteral("请选择 Event 与 Case ID 列。"));
            return;
        }
    }
    if (stack_->currentIndex() == 2) {
        QString error;
        if (!validate_options(&error)) {
            QMessageBox::warning(this, QStringLiteral("参数不足"), error);
            return;
        }
        rebuild_preview();
    }
    if (stack_->currentIndex() < stack_->count() - 1) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
    }
    update_nav();
}

void CoxCountingProcessDialog::on_accept()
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

void CoxCountingProcessDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setVisible(index < stack_->count() - 1);
    run_button_->setVisible(index == stack_->count() - 1);
}

void CoxCountingProcessDialog::rebuild_preview()
{
    const auto config = configuration();
    QString text;
    text += QStringLiteral("Start: %1\n").arg(column_labels_[static_cast<int>(*config.start_column)]);
    text += QStringLiteral("End: %1\n").arg(column_labels_[static_cast<int>(*config.end_column)]);
    text += QStringLiteral("Event: %1\n").arg(column_labels_[static_cast<int>(*config.event_column)]);
    text += QStringLiteral("Case ID: %1\n").arg(column_labels_[static_cast<int>(*config.case_id_column)]);
    text += QStringLiteral("协变量数: %1\n").arg(config.covariate_columns.size());
    text += QStringLiteral("Ties: %1\n").arg(QString::fromStdString(config.ties_method));
    text += QStringLiteral("稳健 VC: %1\n").arg(config.robust_variance ? QStringLiteral("是")
                                                                       : QStringLiteral("否"));
    text += QStringLiteral("置信水平: %1").arg(config.confidence_level);
    preview_->setPlainText(text);
}

bool CoxCountingProcessDialog::validate_options(QString* error) const
{
    if (start_combo_->currentIndex() < 0 || end_combo_->currentIndex() < 0
        || event_combo_->currentIndex() < 0 || case_id_combo_->currentIndex() < 0) {
        if (error) {
            *error = QStringLiteral("请选择 Start、End、Event 与 Case ID 列。");
        }
        return false;
    }
    if (covariate_list_->selectedItems().isEmpty()) {
        if (error) {
            *error = QStringLiteral("请至少选择一个协变量列。");
        }
        return false;
    }
    return true;
}
