#include "ui/regularized_prediction_dialog.h"

#include <QAbstractTableModel>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <utility>

#include "infrastructure/regularized_model_io.h"

namespace datalab::ui {
namespace {

QString model_title(const domain::FittedRegularizedModel& model)
{
    const auto method = model.method == "ridge" ? QStringLiteral("岭回归")
        : model.method == "lasso" ? QStringLiteral("Lasso") : QStringLiteral("弹性网络");
    const QString ratio = model.method == "elastic_net"
        ? QStringLiteral(" · L1 %1").arg(model.l1_ratio, 0, 'g', 12) : QString();
    return QStringLiteral("%1 · %2 · λ %3%4 · 训练 %5 行")
        .arg(QString::fromStdString(model.response), method)
        .arg(model.penalty, 0, 'g', 12).arg(ratio).arg(model.training_rows);
}

QString column_text(const domain::DataTable& table, std::size_t index)
{
    return QStringLiteral("C%1  %2").arg(index + 1).arg(QString::fromStdString(table.columns[index]));
}

QString choose_path(QWidget* parent, const QString& title, const QString& suffix,
                    const QString& initial)
{
    QFileDialog dialog(parent, title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilter(QStringLiteral("%1 (*.%2)").arg(suffix.toUpper(), suffix));
    dialog.setDefaultSuffix(suffix);
    dialog.selectFile(initial);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return {};
    }
    return dialog.selectedFiles().front();
}

}  // namespace

void export_regularized_model(const domain::FittedRegularizedModel& model, QWidget* parent)
{
    const QString path = choose_path(parent, QStringLiteral("导出全量拟合模型"),
                                     QStringLiteral("json"), QStringLiteral("DataLab-model.json"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!infrastructure::save_regularized_model(path, model, error)) {
        QMessageBox::warning(parent, QStringLiteral("模型未保存"), error);
    }
}

// Virtualize the full output instead of constructing one widget per cell.
class PredictionPreview final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;

    void replace(std::vector<domain::PredictionRow> rows)
    {
        beginResetModel();
        rows_ = std::move(rows);
        endResetModel();
    }

    const std::vector<domain::PredictionRow>& rows() const { return rows_; }

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }

    int columnCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : 4;
    }

    QVariant headerData(int index, Qt::Orientation orientation, int role) const override
    {
        static const QStringList headers{QStringLiteral("工作表位置"), QStringLiteral("行号"),
                                         QStringLiteral("预测值"), QStringLiteral("状态")};
        if (role == Qt::DisplayRole && orientation == Qt::Horizontal) {
            return headers.value(index);
        }
        return {};
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() >= rowCount() || role != Qt::DisplayRole) {
            return {};
        }
        const auto& row = rows_[static_cast<std::size_t>(index.row())];
        switch (index.column()) {
        case 0: return index.row() + 1;
        case 1: return QString::number(static_cast<qulonglong>(row.label));
        case 2:
            return row.status == domain::PredictionStatus::predicted
                ? QString::number(row.prediction, 'g', 17) : QString();
        case 3: return QString::fromUtf8(domain::prediction_status_text(row.status));
        default: return {};
        }
    }

private:
    std::vector<domain::PredictionRow> rows_;
};

RegularizedPredictionDialog::RegularizedPredictionDialog(
    const domain::DataTable& table, const std::vector<std::size_t>& excluded,
    std::vector<domain::FittedRegularizedModel> models, QWidget* parent)
    : QDialog(parent), table_(table), excluded_(table.rows.size()), models_(std::move(models))
{
    for (const auto row : excluded) {
        if (row < excluded_.size() && !excluded_[row]) {
            excluded_[row] = true;
            ++excluded_count_;
        }
    }
    setWindowTitle(QStringLiteral("使用回归模型批量预测"));
    resize(760, 500);
    auto* layout = new QVBoxLayout(this);
    auto* source = new QHBoxLayout;
    selector_ = new QComboBox(this);
    selector_->setObjectName(QStringLiteral("prediction_model"));
    selector_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    selector_->setMinimumContentsLength(18);
    for (std::size_t i = 0; i < models_.size(); ++i) {
        selector_->addItem(QStringLiteral("项目 %1 · ").arg(i + 1) + model_title(models_[i]));
    }
    selector_->setCurrentIndex(selector_->count() - 1);
    open_ = new QPushButton(QStringLiteral("从文件打开…"), this);
    source->addWidget(selector_, 1);
    source->addWidget(open_);
    layout->addLayout(source);
    auto* note = new QLabel(QStringLiteral("当前工作表  %1    %2 行，已排除 %3 行。按原始行序预测，隐藏和筛选不排除记录。")
        .arg(QString::fromStdString(table.name)).arg(table.rows.size()).arg(excluded_count_), this);
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    layout->addWidget(note);

    mapping_ = new QTableWidget(0, 2, this);
    mapping_->setObjectName(QStringLiteral("prediction_mapping"));
    mapping_->setHorizontalHeaderLabels({QStringLiteral("模型变量"), QStringLiteral("当前工作表列")});
    mapping_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    mapping_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    mapping_->setSelectionBehavior(QAbstractItemView::SelectRows);
    mapping_->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(mapping_, 1);
    results_ = new QTableView(this);
    results_->setObjectName(QStringLiteral("prediction_results"));
    preview_ = new PredictionPreview(results_);
    results_->setModel(preview_);
    results_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    results_->verticalHeader()->hide();
    results_->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(results_, 1);
    message_ = new QLabel(this);
    message_->setWordWrap(true);
    message_->setTextFormat(Qt::PlainText);
    layout->addWidget(message_);

    auto* actions = new QHBoxLayout;
    match_ = new QPushButton(QStringLiteral("修改选中列…"), this);
    run_ = new QPushButton(QStringLiteral("批量预测"), this);
    run_->setObjectName(QStringLiteral("run_prediction"));
    back_ = new QPushButton(this);
    back_->setObjectName(QStringLiteral("back_to_mapping"));
    save_ = new QPushButton(QStringLiteral("导出全部 CSV…"), this);
    save_->setObjectName(QStringLiteral("save_predictions"));
    auto* close = new QPushButton(QStringLiteral("关闭"), this);
    actions->addWidget(match_);
    actions->addWidget(back_);
    actions->addStretch();
    actions->addWidget(run_);
    actions->addWidget(save_);
    actions->addWidget(close);
    layout->addLayout(actions);
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &RegularizedPredictionDialog::process_block);
    connect(open_, &QPushButton::clicked, this, &RegularizedPredictionDialog::load_file);
    connect(selector_, &QComboBox::currentIndexChanged, this, &RegularizedPredictionDialog::select_model);
    connect(match_, &QPushButton::clicked, this, [this] { choose_column(mapping_->currentRow()); });
    connect(mapping_, &QTableWidget::cellDoubleClicked, this, &RegularizedPredictionDialog::choose_column);
    connect(run_, &QPushButton::clicked, this, &RegularizedPredictionDialog::start_prediction);
    connect(back_, &QPushButton::clicked, this, &RegularizedPredictionDialog::show_mapping);
    connect(save_, &QPushButton::clicked, this, &RegularizedPredictionDialog::export_results);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(this, &QDialog::finished, timer_, &QTimer::stop);
    select_model();
}

void RegularizedPredictionDialog::load_file()
{
    const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("打开正则化回归模型"),
        {}, QStringLiteral("DataLab 模型 (*.json)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    auto model = infrastructure::load_regularized_model(path, error);
    if (!model) {
        QMessageBox::warning(this, QStringLiteral("无法载入模型"), error);
        return;
    }
    models_.push_back(std::move(*model));
    selector_->addItem(QFileInfo(path).fileName() + QStringLiteral(" · ") + model_title(models_.back()));
    selector_->setCurrentIndex(selector_->count() - 1);
}

void RegularizedPredictionDialog::select_model()
{
    mapping_->setRowCount(0);
    columns_.clear();
    const int index = selector_->currentIndex();
    if (index >= 0) {
        const auto& model = models_[static_cast<std::size_t>(index)];
        columns_ = application::match_prediction_columns(model, table_.columns);
        mapping_->setRowCount(static_cast<int>(columns_.size()));
        for (int i = 0; i < mapping_->rowCount(); ++i) {
            const auto j = static_cast<std::size_t>(i);
            const auto& name = model.features[j].name;
            mapping_->setItem(i, 0, new QTableWidgetItem(name.empty()
                ? QStringLiteral("未命名变量 %1").arg(i + 1) : QString::fromStdString(name)));
            mapping_->setItem(i, 1, new QTableWidgetItem(columns_[j]
                ? column_text(table_, *columns_[j]) : QStringLiteral("待匹配")));
        }
        const auto first = std::find(columns_.begin(), columns_.end(), std::nullopt);
        mapping_->setCurrentCell(first == columns_.end() ? 0 : static_cast<int>(first - columns_.begin()), 1);
    }
    show_mapping();
}

void RegularizedPredictionDialog::choose_column(int row)
{
    if (row < 0 || row >= mapping_->rowCount()) {
        return;
    }
    QStringList choices;
    for (std::size_t i = 0; i < table_.columns.size(); ++i) {
        choices.append(column_text(table_, i));
    }
    auto& target = columns_[static_cast<std::size_t>(row)];
    bool ok = false;
    const auto selected = QInputDialog::getItem(this, QStringLiteral("选择工作表列"),
        QStringLiteral("请确认测量单位与训练时一致。"), choices,
        static_cast<int>(target.value_or(0)), false, &ok);
    if (!ok) {
        return;
    }
    const auto col = choices.indexOf(selected);
    if (col >= 0) {
        target = static_cast<std::size_t>(col);
        mapping_->item(row, 1)->setText(selected);
        update_mapping();
    }
}

void RegularizedPredictionDialog::show_mapping()
{
    timer_->stop();
    pending_.clear();
    preview_->replace({});
    results_->hide();
    save_->hide();
    save_->setEnabled(false);
    back_->hide();
    selector_->setEnabled(!models_.empty());
    open_->setEnabled(true);
    mapping_->show();
    match_->show();
    run_->show();
    update_mapping();
}

void RegularizedPredictionDialog::update_mapping()
{
    QString error;
    const int index = selector_->currentIndex();
    if (index < 0) {
        error = QStringLiteral("请从文件打开模型，或先在项目中运行正则化回归。");
    } else if (table_.rows.empty()) {
        error = QStringLiteral("当前工作表没有可预测的行。");
    } else if (table_.rows.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        error = QStringLiteral("行数超出表格显示范围，请拆分工作表。");
    } else {
        error = QString::fromStdString(application::prediction_input_error(
            models_[static_cast<std::size_t>(index)], columns_, table_.columns.size()));
    }
    match_->setEnabled(index >= 0 && !table_.columns.empty());
    run_->setEnabled(error.isEmpty());
    message_->setText(error.isEmpty()
        ? QStringLiteral("按唯一同名列自动匹配。双击可更改，请核对变量含义和单位。预测不会重新训练或改写工作表。")
        : error);
}

void RegularizedPredictionDialog::start_prediction()
{
    update_mapping();
    if (!run_->isEnabled()) {
        return;
    }
    open_->setEnabled(false);
    selector_->setEnabled(false);
    mapping_->hide();
    match_->hide();
    run_->hide();
    results_->show();
    back_->setText(QStringLiteral("取消预测"));
    back_->show();
    pending_.clear();
    pending_.reserve(table_.rows.size());
    predicted_ = 0;
    message_->setText(QStringLiteral("正在预测…"));
    timer_->start(0);
}

void RegularizedPredictionDialog::process_block()
{
    // A modal dialog holds the current worksheet. Yield regularly to handle
    // cancellation without copying the entire worksheet to another thread.
    if (table_.rows.size() != excluded_.size()) {
        reject();
        return;
    }
    QElapsedTimer slice;
    slice.start();
    const auto& model = models_[static_cast<std::size_t>(selector_->currentIndex())];
    while (pending_.size() < table_.rows.size()) {
        const auto row = pending_.size();
        pending_.push_back(application::predict_regularized_row(
            model, columns_, table_, row, excluded_[row]));
        if (pending_.back().status == domain::PredictionStatus::predicted) {
            ++predicted_;
        }
        if (slice.elapsed() >= 12) {
            message_->setText(QStringLiteral("已处理 %1 / %2 行").arg(pending_.size()).arg(table_.rows.size()));
            return;
        }
    }
    timer_->stop();
    preview_->replace(std::move(pending_));
    message_->setText(QStringLiteral("已预测 %1 行，已排除 %2 行，数据异常 %3 行。未预测的行保留原行号并留空。")
        .arg(predicted_).arg(excluded_count_).arg(table_.rows.size() - predicted_ - excluded_count_));
    back_->setText(QStringLiteral("返回列匹配"));
    // Even a batch without a valid prediction has an auditable per-row status.
    save_->setText(predicted_ ? QStringLiteral("导出全部 CSV…") : QStringLiteral("导出状态 CSV…"));
    save_->setEnabled(true);
    save_->show();
}

void RegularizedPredictionDialog::export_results()
{
    if (preview_->rows().empty() || timer_->isActive()) {
        return;
    }
    const auto path = choose_path(this, QStringLiteral("导出全部预测结果"),
                                  QStringLiteral("csv"), QStringLiteral("predictions.csv"));
    if (path.isEmpty()) {
        return;
    }
    if (!table_.source_path.empty() && QFileInfo(path) == QFileInfo(QString::fromStdString(table_.source_path))) {
        QMessageBox::warning(this, QStringLiteral("请另存文件"), QStringLiteral("不能覆盖当前工作表的来源文件。"));
        return;
    }
    QString error;
    if (!infrastructure::save_prediction_csv(path, preview_->rows(), error)) {
        QMessageBox::warning(this, QStringLiteral("预测结果未保存"), error);
    } else {
        message_->setText(QStringLiteral("已导出 %1 行至 %2").arg(preview_->rows().size()).arg(path));
    }
}

}  // namespace datalab::ui
