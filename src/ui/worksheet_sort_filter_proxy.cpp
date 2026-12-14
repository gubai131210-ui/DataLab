#include "ui/worksheet_sort_filter_proxy.h"

#include "domain/column_extract.h"
#include "ui/worksheet_model.h"
#include "ui/report_table_model.h"

#include <algorithm>
#include <unordered_set>

#include <QScopedValueRollback>

namespace datalab::ui {

WorksheetSortFilterProxyModel::WorksheetSortFilterProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void WorksheetSortFilterProxyModel::set_sortable_columns(const std::set<int>& columns)
{
    sortable_columns_ = columns;
}

void WorksheetSortFilterProxyModel::set_text_filter(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (global_filter_ == trimmed) {
        return;
    }
    global_filter_ = trimmed;
    invalidateFilter();
}

bool WorksheetSortFilterProxyModel::set_column_filter(int column, const QString& text)
{
    if (column < 0) {
        return false;
    }
    const QString trimmed = text.trimmed();
    if (column_filters_.value(column) == trimmed) {
        return true;
    }
    if (trimmed.isEmpty()) {
        column_filters_.remove(column);
    } else {
        column_filters_.insert(column, trimmed);
    }
    invalidateFilter();
    return true;
}

void WorksheetSortFilterProxyModel::clear_sort()
{
    sort(-1, Qt::AscendingOrder);
}

void WorksheetSortFilterProxyModel::sort(int column, Qt::SortOrder order)
{
    if (column >= 0 && (!sourceModel() || column >= sourceModel()->columnCount()
        || (!sortable_columns_.empty() && !sortable_columns_.count(column)))) {
        return;
    }
    // Keep parsed values for this explicit sort only. Edits, model resets and
    // subsequent dynamic re-sorts must always see the latest cell contents.
    SortCache cache{sourceModel(), column, {}};
    if (column >= 0 && cache.model
        && (qobject_cast<const WorksheetModel*>(cache.model)
            || qobject_cast<const ReportTableModel*>(cache.model))) {
        cache.keys.resize(static_cast<std::size_t>(cache.model->rowCount()));
    }
    QScopedValueRollback<SortCache*> scope(active_sort_, &cache);
    QSortFilterProxyModel::sort(column, order);
}

WorksheetSortFilterProxyModel::SortKey WorksheetSortFilterProxyModel::numeric_key(
    const QModelIndex& index) const
{
    SortKey uncached;
    SortKey* key = &uncached;
    const auto row = static_cast<std::size_t>(index.row());
    if (active_sort_ && active_sort_->model == index.model()
        && active_sort_->column == index.column() && row < active_sort_->keys.size()) {
        key = &active_sort_->keys[row];
    }
    if (key->kind != SortKey::Kind::unread) {
        return *key;
    }
    if (const auto* sheet = qobject_cast<const WorksheetModel*>(index.model())) {
        if (row >= sheet->table().rows.size()) {
            key->kind = SortKey::Kind::slack;
            return *key;
        }
        if (index.data(CellStateRole).toInt() == static_cast<int>(domain::CellState::missing)) {
            key->kind = SortKey::Kind::missing;
            return *key;
        }
    }
    const QVariant number = index.data(ReportNumericSortRole);
    if (number.isValid()) {
        *key = {SortKey::Kind::number, number.toDouble()};
    } else {
        const QVariant type = index.data(ColumnTypeRole);
        const bool numeric = type.isValid()
            && type.toInt() == static_cast<int>(datalab::domain::ColumnType::numeric)
            && datalab::domain::parse_finite_number(
                index.data(Qt::EditRole).toString().toStdString(), key->value);
        key->kind = numeric ? SortKey::Kind::number : SortKey::Kind::text;
    }
    return *key;
}

bool WorksheetSortFilterProxyModel::lessThan(
    const QModelIndex& left,
    const QModelIndex& right) const
{
    if (!sortable_columns_.empty()
        && sortable_columns_.count(left.column()) == 0) {
        return left.row() < right.row();
    }
    const SortKey a = numeric_key(left);
    const SortKey b = numeric_key(right);
    if (a.kind != b.kind) {
        // Qt swaps the two arguments when descending. Keep missing values and
        // non-numeric labels after the numeric block in either direction.
        return (a.kind < b.kind) == (sortOrder() == Qt::AscendingOrder);
    }
    if (a.kind == SortKey::Kind::slack) {
        return (sortOrder() == Qt::AscendingOrder) ? left.row() < right.row()
                                                   : left.row() > right.row();
    }
    if (a.kind == SortKey::Kind::number) {
        return a.value < b.value;
    }
    return QSortFilterProxyModel::lessThan(left, right);
}

bool WorksheetSortFilterProxyModel::filterAcceptsRow(
    int source_row,
    const QModelIndex& source_parent) const
{
    if (sourceModel() == nullptr) {
        return true;
    }
    if (!global_filter_.isEmpty()) {
        bool matched = false;
        int columns = sourceModel()->columnCount(source_parent);
        // Worksheet slack is display-only. No nonempty filter can match it.
        if (const auto* sheet = qobject_cast<const WorksheetModel*>(sourceModel())) {
            const auto row = static_cast<std::size_t>(source_row);
            if (row >= sheet->table().rows.size()) {
                return false;
            }
            columns = static_cast<int>(std::min<std::size_t>(
                columns, sheet->table().rows[row].size()));
        }
        for (int column = 0; column < columns; ++column) {
            const QModelIndex index = sourceModel()->index(source_row, column, source_parent);
            if (sourceModel()->data(index, Qt::DisplayRole).toString()
                    .contains(global_filter_, Qt::CaseInsensitive)) {
                matched = true;
                break;
            }
        }
        if (!matched) {
            return false;
        }
    }
    for (auto it = column_filters_.constBegin(); it != column_filters_.constEnd(); ++it) {
        const QModelIndex index =
            sourceModel()->index(source_row, it.key(), source_parent);
        if (!sourceModel()->data(index, Qt::DisplayRole).toString()
                 .contains(it.value(), Qt::CaseInsensitive)) {
            return false;
        }
    }
    return true;
}

std::vector<std::size_t> source_rows_of(const QModelIndexList& view_indexes)
{
    std::vector<std::size_t> rows;
    std::unordered_set<std::size_t> seen;
    for (QModelIndex index : view_indexes) {
        while (const auto* proxy = qobject_cast<const QAbstractProxyModel*>(index.model())) {
            index = proxy->mapToSource(index);
        }
        if (!index.isValid()) {
            continue;
        }
        const std::size_t row = static_cast<std::size_t>(index.row());
        if (seen.insert(row).second) {
            rows.push_back(row);
        }
    }
    return rows;
}

int WorksheetSortFilterProxyModel::paste_source_row(int view_row) const
{
    if (!sourceModel() || view_row < 0) return -1;
    if (view_row >= rowCount()) {
        return global_filter_.isEmpty() && column_filters_.isEmpty() ? view_row : -1;
    }
    return mapToSource(index(view_row, 0)).row();
}

std::vector<std::size_t> selected_worksheet_rows(const QItemSelection& selection)
{
    std::vector<std::size_t> rows;
    std::unordered_set<std::size_t> seen;
    for (const auto& range : selection) {
        if (!range.isValid()) continue;
        for (int row = range.top(); row <= range.bottom(); ++row) {
            QModelIndex item = range.model()->index(row, range.left());
            while (const auto* proxy = qobject_cast<const QAbstractProxyModel*>(item.model())) {
                item = proxy->mapToSource(item);
            }
            const auto* sheet = qobject_cast<const WorksheetModel*>(item.model());
            const auto source = static_cast<std::size_t>(item.row());
            if (sheet && source < sheet->table().rows.size() && seen.insert(source).second) {
                rows.push_back(source);
            }
        }
    }
    return rows;
}

namespace {

QString clipboard_field(QString value, bool single_column)
{
    // The clipboard parser trims record terminators. Make an empty single
    // column record explicit, including the final cell of a selection.
    if (single_column && value.isEmpty()) return QStringLiteral("\"\"");
    if (value.contains(QLatin1Char('\t')) || value.contains(QLatin1Char('\n'))
        || value.contains(QLatin1Char('\r')) || value.contains(QLatin1Char('"'))
        || value.contains(QLatin1Char(','))) {
        value.replace(QStringLiteral("\""), QStringLiteral("\"\""));
        return QLatin1Char('"') + value + QLatin1Char('"');
    }
    return value;
}

}  // namespace

QString worksheet_selection_tsv(const QItemSelection& selection, bool include_headers)
{
    if (selection.isEmpty() || !selection.first().isValid()) return {};
    const auto* model = selection.first().model();
    int left = selection.first().left();
    int right = selection.first().right();
    for (const auto& range : selection) {
        if (!range.isValid() || range.model() != model) return {};
        left = std::min(left, range.left());
        right = std::max(right, range.right());
    }
    const auto encoded_cell = [single = left == right](const QVariant& cell) {
        return clipboard_field(cell.toString(), single);
    };
    QString text;
    if (include_headers) {
        for (int column = left; column <= right; ++column) {
            if (column > left) text += QLatin1Char('\t');
            text += encoded_cell(model->headerData(column, Qt::Horizontal, Qt::EditRole));
        }
    }
    // Preserve the visible order. Never fill gaps with unselected source rows.
    if (selection.size() == 1) {
        const auto& range = selection.first();
        for (int row = range.top(); row <= range.bottom(); ++row) {
            if (include_headers || row > range.top()) text += QLatin1Char('\n');
            for (int column = left; column <= right; ++column) {
                if (column > left) text += QLatin1Char('\t');
                text += encoded_cell(model->index(row, column).data());
            }
        }
        return text;
    }
    auto cells = selection.indexes();
    std::sort(cells.begin(), cells.end(), [](const QModelIndex& a, const QModelIndex& b) {
        return a.row() == b.row() ? a.column() < b.column() : a.row() < b.row();
    });
    for (auto it = cells.cbegin(); it != cells.cend();) {
        if (include_headers || it != cells.cbegin()) text += QLatin1Char('\n');
        const int row = it->row();
        for (int column = left; column <= right; ++column) {
            if (column > left) text += QLatin1Char('\t');
            if (it != cells.cend() && it->row() == row && it->column() == column) {
                text += encoded_cell(it->data());
                do { ++it; }
                while (it != cells.cend() && it->row() == row && it->column() == column);
            }
        }
    }
    return text;
}

}  // namespace datalab::ui
