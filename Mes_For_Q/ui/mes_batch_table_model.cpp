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
        if (api_name_ == QLatin1String("QueryFlexibleLink") && row.size() >= 3) {
            // The two trailing fields always belong under status/error, even when a
            // later response adds link columns. Never pad every stored row.
            if (index.column() >= headers_.size() - 2)
                return row.at(row.size() - headers_.size() + index.column());
            if (index.column() >= row.size() - 2)
                return QString{};
        }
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
    wide_status_ = {};
    headers_ = api_name == QLatin1String("QueryFlexibleLink") && headers.size() < 3
        ? flexible_link_headers(0) : headers;
    rows_ = QVector<QStringList>();
    rows_.resize(task_count);
    cell_out_of_range_ = QVector<QVector<bool>>();
    row_out_of_range_.fill(false, task_count);
    link_counts_.clear();
    dirty_rows_.clear();
    wide_items_.clear();
    endResetModel();
}

void MesBatchTableModel::reset_wide_view(const QStringList& input_sns,
                                         const QVector<TestValueInput>& items,
                                         bool include_route_time) {
    beginResetModel();
    mode_ = MesBatchTableMode::WideTestValue;
    wide_status_ = {};
    api_name_.clear();
    link_counts_.clear();
    row_out_of_range_.clear();
    wide_items_ = items;
    wide_include_route_time_ = include_route_time;
    headers_ = batch_headers_test_value_wide(items, include_route_time);
    rows_ = QVector<QStringList>();
    cell_out_of_range_ = QVector<QVector<bool>>();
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
    wide_status_ = {};
    mode_ = MesBatchTableMode::TaskRows;
    api_name_.clear();
    link_counts_.clear();
    row_out_of_range_.clear();
    headers_.clear();
    rows_ = QVector<QStringList>();
    cell_out_of_range_ = QVector<QVector<bool>>();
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
    if (api_name_ == QLatin1String("QueryFlexibleLink")) {
        const auto old_size = rows_.at(task_index).size();
        if (old_size >= 3) {
            auto count = link_counts_.find(static_cast<int>((old_size - 3) / 4));
            if (count != link_counts_.end() && --count.value() == 0)
                link_counts_.erase(count);
        }
        if (row.values.size() >= 3)
            ++link_counts_[static_cast<int>((row.values.size() - 3) / 4)];
    }
    rows_[task_index] = row.values;
    row_out_of_range_.setBit(task_index, row.out_of_range);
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
        target[base_col + 3] = wide_status_.format(source.value(status_column),
                                                    source.value(error_column));
    }
    if (base_col < flags.size()) {
        flags[base_col] = row.out_of_range;
    }
}

void MesBatchTableModel::sync_flexible_headers() {
    if (api_name_ != QLatin1String("QueryFlexibleLink"))
        return;
    const int links = link_counts_.isEmpty() ? 0 : link_counts_.lastKey();
    const int previous = columnCount();
    const int width = 3 + 4 * links;
    if (width == previous)
        return;
    // Change the link region, keeping existing status/error column indexes valid.
    if (width > previous) {
        beginInsertColumns({}, previous - 2, width - 3);
        headers_ = flexible_link_headers(links);
        endInsertColumns();
    } else {
        beginRemoveColumns({}, width - 2, previous - 3);
        headers_ = flexible_link_headers(links);
        endRemoveColumns();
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

XlsxExporter::RowSource MesBatchTableModel::capture_xlsx_rows() const {
    // Implicitly shared snapshots own the data even if a new query resets the model.
    return [rows = rows_, flags = cell_out_of_range_, red = row_out_of_range_,
            flexible = api_name_ == QLatin1String("QueryFlexibleLink")](qsizetype index) {
        return XlsxRow{rows.at(index), index < red.size() && red.testBit(index),
                       flags.value(index), flexible ? 2 : 0};
    };
}

QVector<QStringList> MesBatchTableModel::export_rows() const {
    if (api_name_ != QLatin1String("QueryFlexibleLink"))
        return rows_;
    QVector<QStringList> aligned;
    aligned.reserve(rows_.size());
    for (const auto& row : rows_)
        aligned.append(aligned_flexible_values(row, headers_.size()));
    return aligned;
}

bool MesBatchTableModel::has_filled_rows() const {
    return !rows_.isEmpty() && !headers_.isEmpty();
}

MesBatchTableMode MesBatchTableModel::mode() const {
    return mode_;
}

QColor MesBatchTableModel::background_for_cell(int row, int column) const {
    if (row < 0 || row >= rows_.size()) {
        return {};
    }
    if (mode_ == MesBatchTableMode::TaskRows) {
        if (row_out_of_range_.testBit(row)) {
            return QColor(QString(kOutOfRangeColor));
        }
        return {};
    }
    const auto& flags = cell_out_of_range_.at(row);
    if (column >= 0 && column < flags.size() && flags.at(column)) {
        return QColor(QString(kOutOfRangeColor));
    }
    return {};
}
