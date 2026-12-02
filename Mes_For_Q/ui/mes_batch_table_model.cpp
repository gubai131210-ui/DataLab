#include "mes_batch_table_model.h"

#include "mes/mes_batch_result_builder.h"

#include <QBrush>
#include <QColor>
#include <algorithm>

namespace {

constexpr QLatin1StringView kOutOfRangeColor{"#FFD6D6"};

}  // namespace

MesBatchTableModel::MesBatchTableModel(QObject* parent)
    : QAbstractTableModel(parent) {}

int MesBatchTableModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return rows_.size();
}

int MesBatchTableModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return headers_.size();
}

QVariant MesBatchTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size()
        || index.column() < 0 || index.column() >= headers_.size()) {
        return {};
    }

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        const QStringList& row = rows_.at(index.row());
        return index.column() < row.size() ? row.at(index.column()) : QString{};
    }

    if (role == Qt::BackgroundRole) {
        const QColor color = background_for_cell(index.row(), index.column());
        if (color.isValid()) {
            return QBrush(color);
        }
    }

    return {};
}

QVariant MesBatchTableModel::headerData(int section, Qt::Orientation orientation,
                                        int role) const {
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal) {
        return {};
    }
    if (section < 0 || section >= headers_.size()) {
        return {};
    }
    return headers_.at(section);
}

Qt::ItemFlags MesBatchTableModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

void MesBatchTableModel::reset_task_view(const QString& api_name, const QStringList& headers,
                                         int task_count) {
    beginResetModel();
    mode_ = MesBatchTableMode::TaskRows;
    api_name_ = api_name;
    headers_ = headers;
    rows_.clear();
    rows_.resize(task_count);
    cell_out_of_range_.clear();
    cell_out_of_range_.resize(task_count);
    dirty_rows_.clear();
    wide_items_.clear();
    endResetModel();
}

void MesBatchTableModel::reset_wide_view(const QStringList& input_sns,
                                         const QVector<TestValueInput>& items,
                                         bool include_route_time) {
    beginResetModel();
    mode_ = MesBatchTableMode::WideTestValue;
    api_name_.clear();
    wide_items_ = items;
    wide_include_route_time_ = include_route_time;
    headers_ = batch_headers_test_value_wide(items, include_route_time);
    rows_.clear();
    cell_out_of_range_.clear();
    dirty_rows_.clear();
    rows_.reserve(input_sns.size());
    cell_out_of_range_.reserve(input_sns.size());
    for (const QString& sn : input_sns) {
        QStringList row(headers_.size(), QString{});
        if (!row.isEmpty()) {
            row[0] = sn;
        }
        rows_.append(row);
        cell_out_of_range_.append(QVector<bool>(headers_.size(), false));
    }
    endResetModel();
}

void MesBatchTableModel::clear_table() {
    beginResetModel();
    mode_ = MesBatchTableMode::TaskRows;
    api_name_.clear();
    headers_.clear();
    rows_.clear();
    cell_out_of_range_.clear();
    dirty_rows_.clear();
    wide_items_.clear();
    wide_include_route_time_ = false;
    endResetModel();
}

void MesBatchTableModel::update_task_row(int task_index, const BatchRow& row) {
    if (task_index < 0) {
        return;
    }

    if (mode_ == MesBatchTableMode::WideTestValue) {
        apply_task_to_wide_row(task_index, row);
        const int items_per_sn = qMax(1, wide_items_.size());
        mark_dirty(task_index / items_per_sn);
        return;
    }

    if (task_index >= rows_.size()) {
        return;
    }
    rows_[task_index] = row.values;
    while (rows_[task_index].size() < headers_.size()) {
        rows_[task_index].append(QString{});
    }
    if (task_index >= cell_out_of_range_.size()) {
        cell_out_of_range_.resize(rows_.size());
    }
    cell_out_of_range_[task_index] = QVector<bool>{row.out_of_range};
    mark_dirty(task_index);
}

void MesBatchTableModel::apply_task_to_wide_row(int task_index, const BatchRow& row) {
    if (wide_items_.isEmpty() || task_index < 0) {
        return;
    }
    const int sn_index = task_index / wide_items_.size();
    const int item_index = task_index % wide_items_.size();
    if (sn_index < 0 || sn_index >= rows_.size()) {
        return;
    }

    const int sn_columns = wide_include_route_time_ ? 2 : 1;
    const int value_column = wide_include_route_time_ ? 3 : 2;
    const int status_column = value_column + 3;
    const int error_column = value_column + 4;
    const int base_col = sn_columns + item_index * 4;

    QStringList& target = rows_[sn_index];
    QVector<bool>& flags = cell_out_of_range_[sn_index];
    while (target.size() < headers_.size()) {
        target.append(QString{});
    }
    while (flags.size() < headers_.size()) {
        flags.append(false);
    }

    const QStringList& source = row.values;
    if (wide_include_route_time_ && target.size() > 1 && source.size() > 1) {
        target[1] = source.at(1);
    }
    if (base_col < target.size()) {
        target[base_col] = source.value(value_column);
    }
    if (base_col + 1 < target.size()) {
        target[base_col + 1] = source.value(value_column + 1);
    }
    if (base_col + 2 < target.size()) {
        target[base_col + 2] = source.value(value_column + 2);
    }
    if (base_col + 3 < target.size()) {
        QString status_text = source.value(status_column);
        const QString error_text = source.value(error_column);
        if (status_text == QStringLiteral("失败") && !error_text.isEmpty()) {
            status_text = QStringLiteral("失败: %1").arg(error_text);
        }
        target[base_col + 3] = status_text;
    }
    if (base_col < flags.size()) {
        flags[base_col] = row.out_of_range;
    }
}

void MesBatchTableModel::sync_flexible_headers(const QVector<BatchRow>& rows) {
    if (api_name_ != QLatin1String("QueryFlexibleLink")) {
        return;
    }
    const QStringList next_headers = batch_headers_for_api(api_name_, rows);
    if (next_headers == headers_) {
        return;
    }

    const int old_columns = headers_.size();
    headers_ = next_headers;
    for (QStringList& row : rows_) {
        while (row.size() < headers_.size()) {
            row.append(QString{});
        }
    }
    for (QVector<bool>& flags : cell_out_of_range_) {
        while (flags.size() < headers_.size()) {
            flags.append(false);
        }
    }

    if (headers_.size() > old_columns) {
        emit headerDataChanged(Qt::Horizontal, old_columns, headers_.size() - 1);
        emit dataChanged(index(0, old_columns), index(rowCount() - 1, headers_.size() - 1));
    } else {
        emit headerDataChanged(Qt::Horizontal, 0, headers_.size() - 1);
    }
}

void MesBatchTableModel::mark_dirty(int row) {
    if (row >= 0 && row < rows_.size()) {
        dirty_rows_.insert(row);
    }
}

void MesBatchTableModel::flush_dirty_rows() {
    if (dirty_rows_.isEmpty() || rows_.isEmpty() || headers_.isEmpty()) {
        dirty_rows_.clear();
        return;
    }

    QList<int> rows = dirty_rows_.values();
    dirty_rows_.clear();
    std::sort(rows.begin(), rows.end());

    int range_start = rows.first();
    int range_end = rows.first();
    const auto flush_range = [this](int start, int end) {
        if (start > end || start < 0 || end >= rowCount()) {
            return;
        }
        emit dataChanged(index(start, 0), index(end, columnCount() - 1),
                         {Qt::DisplayRole, Qt::BackgroundRole});
    };

    for (int index = 1; index < rows.size(); ++index) {
        if (rows.at(index) == range_end + 1) {
            range_end = rows.at(index);
            continue;
        }
        flush_range(range_start, range_end);
        range_start = rows.at(index);
        range_end = rows.at(index);
    }
    flush_range(range_start, range_end);
}

QStringList MesBatchTableModel::headers() const {
    return headers_;
}

QVector<QStringList> MesBatchTableModel::export_rows() const {
    return rows_;
}

bool MesBatchTableModel::has_filled_rows() const {
    return !rows_.isEmpty() && !headers_.isEmpty();
}

MesBatchTableMode MesBatchTableModel::mode() const {
    return mode_;
}

QColor MesBatchTableModel::background_for_cell(int row, int column) const {
    if (row < 0 || row >= cell_out_of_range_.size()) {
        return {};
    }
    const QVector<bool>& flags = cell_out_of_range_.at(row);
    if (mode_ == MesBatchTableMode::TaskRows) {
        if (!flags.isEmpty() && flags.constFirst()) {
            return QColor(QString(kOutOfRangeColor));
        }
        return {};
    }
    if (column >= 0 && column < flags.size() && flags.at(column)) {
        return QColor(QString(kOutOfRangeColor));
    }
    return {};
}
