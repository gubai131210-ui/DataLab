#include "cross_station_tables.h"
#include "cross_station_result_builder.h"
#include "xlsx_exporter.h"

#include <QApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QStyleOptionButton>
#include <QStyledItemDelegate>
#include <QtConcurrent/QtConcurrentRun>

namespace {

constexpr int kRemove = 4;

// One delegate paints only visible cells. No child widget per task.
class RemoveDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        QStyleOptionButton button;
        button.rect = option.rect.adjusted(3, 2, -3, -2);
        button.state = option.state;
        button.palette = option.palette;
        button.text = index.data().toString();
        const auto* style = option.widget ? option.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_PushButton, &button, painter, option.widget);
    }
};

}  // namespace

bool has_filled_cross_station_task(const QVector<CrossStationResultRow>& rows,
                                   qsizetype sn_index, qsizetype task_count) {
    if (sn_index < 0 || task_count <= 0 || sn_index > rows.size() / task_count)
        return false;
    const auto first = sn_index * task_count;
    const auto end = first + qMin(task_count, rows.size() - first);
    for (auto i = first; i < end; ++i) {
        if (rows.at(i).filled)
            return true;
    }
    return false;
}

QFuture<QString> export_cross_station_table(const QString& file_path, const QStringList& headers,
                                            const QVector<CrossStationResultRow>& rows,
                                            bool wide, const QStringList& sns,
                                            const QVector<CrossStationTask>& tasks) {
    // Capture implicitly shared values only. The window may close during the export.
    return QtConcurrent::run([file_path, headers, rows, wide, sns, tasks]() -> QString {
        try {
            QString error;
            QVector<int> selected;
            if (wide) {
                selected.reserve(sns.size());
                for (int i = 0; i < sns.size(); ++i) {
                    if (has_filled_cross_station_task(rows, i, tasks.size()))
                        selected.append(i);
                }
                XlsxExporter::write_rows(file_path, headers, selected.size(), [&](qsizetype index) {
                    const int i = selected.at(index);
                    XlsxRow row;
                    row.values = pivot_cross_station_wide_row(
                        sns.at(i), i, tasks, rows, &row.cell_out_of_range);
                    return row;
                }, &error);
            } else {
                selected.reserve(rows.size());
                for (int i = 0; i < rows.size(); ++i) {
                    if (rows.at(i).filled)
                        selected.append(i);
                }
                XlsxExporter::write_rows(file_path, headers, selected.size(), [&](qsizetype i) {
                    return cross_station_export_row(rows.at(selected.at(i)));
                }, &error);
            }
            return error;
        } catch (const std::bad_alloc&) {
            return QStringLiteral("内存不足，请分批导出。");
        } catch (...) {
            return QStringLiteral("Excel 导出意外失败。");
        }
    });
}

class CrossStationTaskModel final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    void replace(const QVector<CrossStationTask>& tasks) {
        beginResetModel();
        tasks_ = tasks;
        endResetModel();
    }

    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : static_cast<int>(tasks_.size());
    }

    int columnCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : kRemove + 1;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        static const QStringList titles{"LineName", "WipGroup", "TestItem", "TestSpec", "操作"};
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
            return titles.value(section);
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() >= tasks_.size()
            || (role != Qt::DisplayRole && role != Qt::ToolTipRole))
            return {};
        const auto& task = tasks_.at(index.row());
        switch (index.column()) {
        case 0: return task.line_name;
        case 1: return task.wip_group;
        case 2: return task.test_item;
        case 3: return task.test_spec;
        case kRemove: return QStringLiteral("删除");
        default: return {};
        }
    }

private:
    QVector<CrossStationTask> tasks_;
};

CrossStationTaskTable::CrossStationTaskTable(QWidget* parent)
    : QTableView(parent), tasks_(new CrossStationTaskModel(this)) {
    setModel(tasks_);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    horizontalHeader()->setResizeContentsPrecision(100);
    setItemDelegateForColumn(kRemove, new RemoveDelegate(this));
    setColumnWidth(kRemove, 72);
    connect(this, &QTableView::clicked, this, [this](const QModelIndex& index) {
        if (index.column() == kRemove)
            emit removeRequested(index.row());
    });
}

void CrossStationTaskTable::set_tasks(const QVector<CrossStationTask>& tasks) {
    const bool first_load = !tasks_->rowCount() && !tasks.isEmpty();
    tasks_->replace(tasks);
    if (first_load) {
        for (int col = 0; col < kRemove; ++col) {
            resizeColumnToContents(col);
            setColumnWidth(col, qBound(96, columnWidth(col) + 16, 360));
        }
    }
}

void CrossStationTaskTable::keyPressEvent(QKeyEvent* event) {
    const auto key = event->key();
    if (currentIndex().column() == kRemove && (key == Qt::Key_Space || key == Qt::Key_Return
                                               || key == Qt::Key_Enter)) {
        if (!event->isAutoRepeat())
            emit removeRequested(currentIndex().row());
        event->accept();
        return;
    }
    QTableView::keyPressEvent(event);
}

CrossStationResultModel::CrossStationResultModel(const QVector<CrossStationResultRow>& results, QObject* parent)
    : QAbstractTableModel(parent), results_(results) {}

void CrossStationResultModel::set_view(QStringList headers, QStringList sns, int task_count, bool wide) {
    beginResetModel();
    headers_ = std::move(headers);
    sns_ = std::move(sns);
    task_count_ = task_count;
    wide_ = wide;
    row_count_ = static_cast<int>(wide ? sns_.size() : results_.size());
    endResetModel();
}

int CrossStationResultModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : row_count_;
}

int CrossStationResultModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(headers_.size());
}

QVariant CrossStationResultModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
        return headers_.value(section);
    }
    return QAbstractTableModel::headerData(section, orientation, role);
}

QVariant CrossStationResultModel::data(const QModelIndex& cell, int role) const {
    if (!cell.isValid() || cell.row() >= row_count_ || cell.column() >= columnCount()
        || (role != Qt::DisplayRole && role != Qt::BackgroundRole)) {
        return {};
    }
    if (wide_ && cell.column() == 0) {
        return role == Qt::DisplayRole ? QVariant(sns_.value(cell.row())) : QVariant{};
    }
    const int task_column = wide_ ? (cell.column() - 1) % 5 : cell.column();
    const qsizetype flat = wide_
        ? static_cast<qsizetype>(cell.row()) * task_count_ + (cell.column() - 1) / 5
        : cell.row();
    if (flat < 0 || flat >= results_.size()) {
        return {};
    }
    const CrossStationResultRow& result = results_.at(flat);
    if (role == Qt::BackgroundRole) {
        const bool red = result.out_of_range && (wide_
            ? task_column == 1 && (result.filled || result.status == CrossStationRowStatus::Querying)
            : task_column == 6);
        return red ? QVariant(QColor(QStringLiteral("#FFD6D6"))) : QVariant{};
    }
    return wide_ ? cross_station_wide_task_values(&result).value(task_column)
                 : cross_station_row_values(result).value(task_column);
}

void CrossStationResultModel::result_changed(int flat) {
    if (flat < 0 || flat >= results_.size() || (wide_ && task_count_ < 1))
        return;
    const int row = wide_ ? flat / task_count_ : flat;
    const int first = wide_ ? 1 + flat % task_count_ * 5 : 0;
    const int last = wide_ ? first + 4 : columnCount() - 1;
    emit dataChanged(index(row, first), index(row, last));
}
