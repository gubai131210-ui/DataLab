#include "ui/response_optimization_dialog.h"

#include "ui/input_option_catalog.h"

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

std::optional<double> optional_cell_text(const QTableWidgetItem* item)
{
    if (item == nullptr) {
        return std::nullopt;
    }
    const QString text = item->text().trimmed();
    if (text.isEmpty()) {
        return std::nullopt;
    }
    bool ok = false;
    const double value = text.toDouble(&ok);
    return ok ? std::optional<double>(value) : std::nullopt;
}

}  // namespace

ResponseOptimizationDialog::ResponseOptimizationDialog(
    const QStringList& column_labels, QWidget* parent)
    : QDialog(parent)
    , column_labels_(column_labels)
{
    setWindowTitle(QStringLiteral("DOE 响应优化"));
    setMinimumSize(720, 520);
    resize(860, 600);

    auto* root = new QVBoxLayout(this);
    stack_ = new QStackedWidget(this);

    auto* p1_body = new QWidget(stack_);
    auto* p1_layout = new QHBoxLayout(p1_body);
    factor_list_ = new QListWidget(p1_body);
    factor_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    response_list_ = new QListWidget(p1_body);
    response_list_->setSelectionMode(QAbstractItemView::MultiSelection);
    for (int i = 0; i < column_labels.size(); ++i) {
        auto* factor_item = new QListWidgetItem(column_labels[i], factor_list_);
        factor_item->setData(Qt::UserRole, i);
        auto* response_item = new QListWidgetItem(column_labels[i], response_list_);
        response_item->setData(Qt::UserRole, i);
    }
    auto* factor_wrap = new QVBoxLayout();
    factor_wrap->addWidget(new QLabel(QStringLiteral("已导入因子列"), p1_body));
    factor_wrap->addWidget(factor_list_, 1);
    auto* response_wrap = new QVBoxLayout();
    response_wrap->addWidget(new QLabel(QStringLiteral("响应列（可多选）"), p1_body));
    response_wrap->addWidget(response_list_, 1);
    p1_layout->addLayout(factor_wrap, 1);
    p1_layout->addLayout(response_wrap, 1);
    stack_->addWidget(make_page(QStringLiteral("因子与响应列"), p1_body, stack_));

    auto* p2_body = new QWidget(stack_);
    auto* p2_layout = new QVBoxLayout(p2_body);
    objective_table_ = new QTableWidget(0, 6, p2_body);
    objective_table_->setHorizontalHeaderLabels(
        {QStringLiteral("响应"), QStringLiteral("目标"), QStringLiteral("下限"),
         QStringLiteral("上限"), QStringLiteral("目标值"), QStringLiteral("权重")});
    objective_table_->horizontalHeader()->setStretchLastSection(true);
    p2_layout->addWidget(objective_table_, 1);
    stack_->addWidget(make_page(QStringLiteral("优化目标"), p2_body, stack_));

    auto* p3_body = new QWidget(stack_);
    auto* p3_form = new QFormLayout(p3_body);
    bounds_table_ = new QTableWidget(0, 3, p3_body);
    bounds_table_->setHorizontalHeaderLabels(
        {QStringLiteral("因子"), QStringLiteral("低水平"), QStringLiteral("高水平")});
    bounds_table_->horizontalHeader()->setStretchLastSection(true);
    confidence_spin_ = new QDoubleSpinBox(p3_body);
    confidence_spin_->setRange(0.5, 0.999);
    confidence_spin_->setSingleStep(0.01);
    confidence_spin_->setValue(0.95);
    contour_x_combo_ = new QComboBox(p3_body);
    contour_y_combo_ = new QComboBox(p3_body);
    p3_form->addRow(QStringLiteral("因子搜索界"), bounds_table_);
    p3_form->addRow(QStringLiteral("置信水平"), confidence_spin_);
    p3_form->addRow(QStringLiteral("等高线 X 因子"), contour_x_combo_);
    p3_form->addRow(QStringLiteral("等高线 Y 因子"), contour_y_combo_);
    stack_->addWidget(make_page(QStringLiteral("搜索范围"), p3_body, stack_));

    preview_ = new QPlainTextEdit(stack_);
    preview_->setReadOnly(true);
    stack_->addWidget(make_page(QStringLiteral("预览"), preview_, stack_));

    root->addWidget(stack_, 1);
    auto* nav = new QHBoxLayout();
    back_button_ = new QPushButton(QStringLiteral("上一步"), this);
    next_button_ = new QPushButton(QStringLiteral("下一步"), this);
    run_button_ = new QPushButton(QStringLiteral("运行优化"), this);
    auto* cancel = new QPushButton(QStringLiteral("取消"), this);
    nav->addWidget(back_button_);
    nav->addStretch(1);
    nav->addWidget(next_button_);
    nav->addWidget(run_button_);
    nav->addWidget(cancel);
    root->addLayout(nav);

    connect(back_button_, &QPushButton::clicked, this, &ResponseOptimizationDialog::on_back);
    connect(next_button_, &QPushButton::clicked, this, &ResponseOptimizationDialog::on_next);
    connect(run_button_, &QPushButton::clicked, this, &ResponseOptimizationDialog::on_accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    update_nav();
}

void ResponseOptimizationDialog::sync_objective_table()
{
    const QList<QListWidgetItem*> responses = response_list_->selectedItems();
    objective_table_->setRowCount(responses.size());
    for (int row = 0; row < responses.size(); ++row) {
        const QString label = responses[row]->text();
        if (objective_table_->item(row, 0) == nullptr) {
            auto* name_item = new QTableWidgetItem(label);
            name_item->setFlags(name_item->flags() & ~Qt::ItemIsEditable);
            objective_table_->setItem(row, 0, name_item);
        } else {
            objective_table_->item(row, 0)->setText(label);
        }
        if (objective_table_->cellWidget(row, 1) == nullptr) {
            auto* goal_combo = InputOptionCatalogLoader::make_choice_combo(
                InputOptionCatalogLoader::instance(),
                QStringLiteral("doe_optimization_goal"),
                QStringLiteral("maximize"),
                objective_table_);
            Q_ASSERT(goal_combo != nullptr);
            objective_table_->setCellWidget(row, 1, goal_combo);
        }
        for (int col = 2; col <= 5; ++col) {
            if (objective_table_->item(row, col) == nullptr) {
                objective_table_->setItem(row, col, new QTableWidgetItem(
                    col == 5 ? QStringLiteral("1") : QString()));
            }
        }
    }
}

void ResponseOptimizationDialog::sync_bounds_table()
{
    const QList<QListWidgetItem*> factors = factor_list_->selectedItems();
    bounds_table_->setRowCount(factors.size());
    contour_x_combo_->clear();
    contour_y_combo_->clear();
    for (int row = 0; row < factors.size(); ++row) {
        const QString label = factors[row]->text();
        if (bounds_table_->item(row, 0) == nullptr) {
            auto* name_item = new QTableWidgetItem(label);
            name_item->setFlags(name_item->flags() & ~Qt::ItemIsEditable);
            bounds_table_->setItem(row, 0, name_item);
            bounds_table_->setItem(row, 1, new QTableWidgetItem(QStringLiteral("-1")));
            bounds_table_->setItem(row, 2, new QTableWidgetItem(QStringLiteral("1")));
        } else {
            bounds_table_->item(row, 0)->setText(label);
        }
        contour_x_combo_->addItem(label);
        contour_y_combo_->addItem(label);
    }
    if (contour_x_combo_->count() > 0) {
        contour_x_combo_->setCurrentIndex(0);
    }
    if (contour_y_combo_->count() > 1) {
        contour_y_combo_->setCurrentIndex(1);
    }
}

bool ResponseOptimizationDialog::validate_columns(QString* error) const
{
    if (factor_list_->selectedItems().isEmpty()
        || response_list_->selectedItems().isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("请至少选择一个因子列与一个响应列。");
        }
        return false;
    }
    return true;
}

bool ResponseOptimizationDialog::validate_objectives(QString* error) const
{
    for (int row = 0; row < objective_table_->rowCount(); ++row) {
        const auto* goal_combo = qobject_cast<QComboBox*>(objective_table_->cellWidget(row, 1));
        if (goal_combo == nullptr) {
            continue;
        }
        if (goal_combo->currentData().toString() == QStringLiteral("target")) {
            const auto* target_item = objective_table_->item(row, 4);
            if (target_item == nullptr || target_item->text().trimmed().isEmpty()) {
                if (error != nullptr) {
                    *error = QStringLiteral("目标值优化须填写目标值。");
                }
                return false;
            }
        }
    }
    return true;
}

datalab::domain::AnalysisConfiguration ResponseOptimizationDialog::configuration() const
{
    datalab::domain::AnalysisConfiguration configuration;
    configuration.analysis_name = "DOE 响应优化";
    configuration.chart_type = "response_optimization";

    for (const QListWidgetItem* item : factor_list_->selectedItems()) {
        configuration.doe.factor_columns.push_back(
            static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    for (const QListWidgetItem* item : response_list_->selectedItems()) {
        configuration.doe.response_columns.push_back(
            static_cast<std::size_t>(item->data(Qt::UserRole).toInt()));
    }
    if (!configuration.doe.response_columns.empty()) {
        configuration.doe.response_column = configuration.doe.response_columns.front();
    }

    for (int row = 0; row < objective_table_->rowCount(); ++row) {
        datalab::domain::DoeResponseObjectiveConfig objective;
        const auto* goal_combo = qobject_cast<QComboBox*>(objective_table_->cellWidget(row, 1));
        if (goal_combo != nullptr) {
            objective.goal = goal_combo->currentData().toString().toStdString();
        } else {
            objective.goal = "maximize";
        }
        objective.lower = optional_cell_text(objective_table_->item(row, 2));
        objective.upper = optional_cell_text(objective_table_->item(row, 3));
        objective.target = optional_cell_text(objective_table_->item(row, 4));
        objective.weight = optional_cell_text(objective_table_->item(row, 5)).value_or(1.0);
        configuration.doe.optimization_objectives.push_back(objective);
    }
    if (!configuration.doe.optimization_objectives.empty()) {
        const auto& shared = configuration.doe.optimization_objectives.front();
        configuration.doe.optimization_goal = shared.goal;
        configuration.doe.optimization_lower = shared.lower;
        configuration.doe.optimization_upper = shared.upper;
        configuration.doe.optimization_target = shared.target;
        configuration.doe.optimization_weight = shared.weight;
    }
    configuration.doe.optimization_confidence = confidence_spin_->value();

    for (int row = 0; row < bounds_table_->rowCount(); ++row) {
        const QTableWidgetItem* low_item = bounds_table_->item(row, 1);
        const QTableWidgetItem* high_item = bounds_table_->item(row, 2);
        configuration.doe.low_levels.push_back(
            low_item != nullptr ? low_item->text().trimmed().toStdString() : "-1");
        configuration.doe.high_levels.push_back(
            high_item != nullptr ? high_item->text().trimmed().toStdString() : "1");
    }
    if (contour_x_combo_->currentIndex() >= 0) {
        configuration.doe.contour_x_factor =
            contour_x_combo_->currentText().toStdString();
    }
    if (contour_y_combo_->currentIndex() >= 0) {
        configuration.doe.contour_y_factor =
            contour_y_combo_->currentText().toStdString();
    }
    return configuration;
}

void ResponseOptimizationDialog::rebuild_preview()
{
    const auto configuration = this->configuration();
    QString text;
    text += QStringLiteral("因子列数：%1\n")
                .arg(configuration.doe.factor_columns.size());
    text += QStringLiteral("响应列数：%1\n")
                .arg(configuration.doe.response_columns.size());
    text += QStringLiteral("置信水平：%1\n\n")
                .arg(configuration.doe.optimization_confidence);
    for (std::size_t i = 0; i < configuration.doe.optimization_objectives.size(); ++i) {
        const auto& objective = configuration.doe.optimization_objectives[i];
        text += QStringLiteral("响应 %1：目标=%2，权重=%3\n")
                    .arg(static_cast<int>(i) + 1)
                    .arg(QString::fromStdString(objective.goal))
                    .arg(objective.weight);
    }
    text += QStringLiteral("\n搜索界：");
    for (std::size_t i = 0; i < configuration.doe.low_levels.size(); ++i) {
        if (i > 0) {
            text += QStringLiteral("；");
        }
        const std::string high = i < configuration.doe.high_levels.size()
            ? configuration.doe.high_levels[i] : "1";
        text += QStringLiteral("[%1, %2]")
                    .arg(QString::fromStdString(configuration.doe.low_levels[i]))
                    .arg(QString::fromStdString(high));
    }
    text += QStringLiteral("\n\n将调用 domain optimize_response_desirability 枚举编码组合并排序。");
    text += QStringLiteral("\n输出：最佳组合、候选组合、响应预测与 Desirability 图。");
    preview_->setPlainText(text);
}

void ResponseOptimizationDialog::update_nav()
{
    const int index = stack_->currentIndex();
    back_button_->setEnabled(index > 0);
    next_button_->setEnabled(index + 1 < stack_->count());
    run_button_->setVisible(index + 1 == stack_->count());
    if (index == stack_->count() - 1) {
        rebuild_preview();
    }
}

void ResponseOptimizationDialog::on_back()
{
    if (stack_->currentIndex() > 0) {
        stack_->setCurrentIndex(stack_->currentIndex() - 1);
        update_nav();
    }
}

void ResponseOptimizationDialog::on_next()
{
    if (stack_->currentIndex() == 0) {
        QString error;
        if (!validate_columns(&error)) {
            QMessageBox::warning(this, QStringLiteral("列不足"), error);
            return;
        }
        sync_objective_table();
        sync_bounds_table();
    }
    if (stack_->currentIndex() == 1) {
        QString error;
        if (!validate_objectives(&error)) {
            QMessageBox::warning(this, QStringLiteral("目标不足"), error);
            return;
        }
    }
    if (stack_->currentIndex() + 1 < stack_->count()) {
        stack_->setCurrentIndex(stack_->currentIndex() + 1);
        update_nav();
    }
}

void ResponseOptimizationDialog::on_accept()
{
    QString error;
    if (!validate_columns(&error)) {
        QMessageBox::warning(this, QStringLiteral("列不足"), error);
        return;
    }
    if (!validate_objectives(&error)) {
        QMessageBox::warning(this, QStringLiteral("目标不足"), error);
        return;
    }
    accepted_valid_ = true;
    accept();
}

#include "response_optimization_dialog.moc"
