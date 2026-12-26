#include "ui/rolling_analysis_dialog.h"

#include "domain/data_ops/expression.h"
#include "domain/data_ops/rolling_median.h"
#include "ui/app_ui_tr.h"
#include "ui/worksheet_model.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLabel>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSpinBox>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace datalab::ui {
namespace {

using domain::data_ops::ExpressionResult;
using Cells = std::vector<std::string>;

class AppendResult final : public QUndoCommand {
public:
    AppendResult(WorksheetModel& model, std::string name, Cells values)
        : QUndoCommand(ui_tr("局部异常筛查")), model_(model), name_(std::move(name)),
          values_(std::move(values)), index_(static_cast<int>(model.table().columns.size()))
    {
    }

    void redo() override
    {
        if (!model_.append_numeric_column(name_, values_)) {
            setObsolete(true);
        }
    }

    void undo() override
    {
        const auto& columns = model_.table().columns;
        if (columns.size() == static_cast<std::size_t>(index_ + 1) && columns.back() == name_) {
            model_.remove_columns({index_});
        }
    }

private:
    WorksheetModel& model_;
    std::string name_;
    Cells values_;
    int index_;
};

std::string result_name(const Cells& names, int index, const std::string& function)
{
    const auto prefix = names.at(index) + "_" + function;
    std::string name = prefix;
    for (int suffix = 2; std::find(names.begin(), names.end(), name) != names.end(); ++suffix) {
        name = prefix + "_" + std::to_string(suffix);
    }
    return name;
}

ExpressionResult calculate(Cells values, const std::vector<std::size_t>& excluded,
                           const std::string& expression)
{
    domain::DataTable input;
    input.columns = {"x"};
    input.rows.reserve(values.size());
    for (auto& value : values) {
        input.rows.emplace_back().emplace_back(std::move(value));
    }
    return domain::data_ops::evaluate_expression(input, expression, excluded);
}

}  // namespace

RollingAnalysisDialog::RollingAnalysisDialog(WorksheetModel& model, QUndoStack& undo,
                                             std::vector<std::size_t> excluded, int initial_column,
                                             QWidget* parent)
    : QDialog(parent), model_(model), undo_(undo), excluded_(std::move(excluded))
{
    setWindowTitle(ui_tr("局部异常筛查"));
    setMinimumWidth(420);
    build_form(initial_column);
    connect(&model_, &QAbstractItemModel::modelReset, this, &RollingAnalysisDialog::invalidate_input);
    connect(&model_, &QAbstractItemModel::dataChanged, this, &RollingAnalysisDialog::invalidate_input);
    connect(&model_, &QAbstractItemModel::headerDataChanged, this, &RollingAnalysisDialog::invalidate_input);
    connect(this, &QDialog::finished, this, [this] { valid_ = false; });
    connect(buttons_, &QDialogButtonBox::accepted, this, &RollingAnalysisDialog::run);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(output_, &QComboBox::currentIndexChanged, this, [this] {
        threshold_->setEnabled(output_->currentData() != "movmedian");
    });
    if (model_.table().rows.empty() || column_->count() == 0) {
        valid_ = false;
        message_->setText(ui_tr("请先导入测量数据。"));
    } else if (column_->count() >= WorksheetModel::kMaxColumns) {
        valid_ = false;
        message_->setText(ui_tr("工作表列数已到上限。"));
    }
    set_running(false);
}

void RollingAnalysisDialog::build_form(int initial_column)
{
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    column_ = new QComboBox(this);
    column_->setObjectName("rollingColumn");
    for (const auto& name : model_.table().columns) {
        column_->addItem(QString::fromStdString(name));
    }
    if (initial_column >= 0 && initial_column < column_->count())
        column_->setCurrentIndex(initial_column);
    output_ = new QComboBox(this);
    output_->setObjectName("rollingOutput");
    output_->addItem(ui_tr("Hampel 标记（异常为 1，正常为 0）"), "hampel");
    output_->addItem(ui_tr("用局部中位数替换异常值"), "hampelfilter");
    output_->addItem(ui_tr("滑动中位数"), "movmedian");
    radius_ = new QSpinBox(this);
    radius_->setObjectName("rollingRadius");
    radius_->setRange(1, domain::data_ops::detail::kMaxWindowRadius);
    radius_->setValue(3);
    threshold_ = new QDoubleSpinBox(this);
    threshold_->setRange(0.01, 1000);
    threshold_->setValue(3);
    form->addRow(ui_tr("测量列"), column_);
    form->addRow(ui_tr("输出"), output_);
    form->addRow(ui_tr("每侧行数"), radius_);
    form->addRow(ui_tr("阈值倍数"), threshold_);
    layout->addLayout(form);
    message_ = new QLabel(ui_tr("按工作表原始行序计算，临时排序不改变窗口。排除行和缺测值不参与参考统计。Hampel 判定至少需要 3 个有效值。"), this);
    message_->setWordWrap(true);
    layout->addWidget(message_);
    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->button(QDialogButtonBox::Ok)->setText(ui_tr("新增结果列"));
    layout->addWidget(buttons_);
}

void RollingAnalysisDialog::set_running(bool busy)
{
    const bool enabled = !busy && valid_;
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(enabled);
    column_->setEnabled(enabled);
    output_->setEnabled(enabled);
    radius_->setEnabled(enabled);
    threshold_->setEnabled(enabled && output_->currentData() != "movmedian");
}

void RollingAnalysisDialog::invalidate_input()
{
    if (writing_)
        return;
    valid_ = false;
    message_->setText(ui_tr("工作表已更改，请重新打开筛查窗口。"));
    set_running(false);
}

void RollingAnalysisDialog::run()
{
    if (!valid_ || !buttons_->button(QDialogButtonBox::Ok)->isEnabled())
        return;
    const auto index = static_cast<std::size_t>(column_->currentIndex());
    const auto method = output_->currentData().toString();
    const auto formula = method + "(x," + QString::number(radius_->value())
        + (method == "movmedian" ? QString{} : "," + QString::number(threshold_->value())) + ")";
    set_running(true);
    message_->setText(ui_tr("正在计算局部统计量…"));
    auto* watcher = new QFutureWatcher<ExpressionResult>(this);
    connect(watcher, &QFutureWatcher<ExpressionResult>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (!valid_)
            return;
        try {
            auto result = watcher->future().takeResult();
            if (result.ok) {
                save_column(std::move(result.cells), result.missing_count);
                return;
            }
            message_->setText(QString::fromStdString(result.error));
        } catch (...) {
            message_->setText(ui_tr("计算失败，请减少数据量后重试。"));
        }
        set_running(false);
    });
    // Capture the selected source column only. The worker never accesses Qt widgets.
    try {
        Cells values;
        values.reserve(model_.table().rows.size());
        for (const auto& row : model_.table().rows)
            values.push_back(row.at(index));
        watcher->setFuture(QtConcurrent::run(calculate, std::move(values), excluded_, formula.toStdString()));
    } catch (...) {
        watcher->deleteLater();
        message_->setText(ui_tr("计算失败，请减少数据量后重试。"));
        set_running(false);
    }
}

void RollingAnalysisDialog::save_column(Cells values, std::size_t missing)
{
    if (missing == values.size()) {
        message_->setText(ui_tr("没有可计算的数值，请检查测量列或调整窗口。"));
        set_running(false);
        return;
    }
    const auto& names = model_.table().columns;
    const auto method = output_->currentData().toString();
    const auto name = result_name(names, column_->currentIndex(), method.toStdString());
    const auto previous = names.size();
    summary_ = ui_tr("已新增 %1，有效 %2 行，缺失 %3 行。")
        .arg(QString::fromStdString(name)).arg(values.size() - missing).arg(missing);
    if (method == "hampel")
        summary_ += ui_tr(" 标记异常 %1 行。").arg(std::count(values.begin(), values.end(), "1"));
    QScopedValueRollback<bool> guard(writing_, true);
    undo_.push(new AppendResult(model_, name, std::move(values)));
    if (names.size() != previous + 1) {
        message_->setText(ui_tr("计算失败，请减少数据量后重试。"));
        set_running(false);
        return;
    }
    accept();
}

}  // namespace datalab::ui
