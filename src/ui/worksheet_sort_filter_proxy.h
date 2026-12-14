#pragma once

#include <QHash>
#include <QItemSelectionModel>
#include <QSortFilterProxyModel>

#include <cstddef>
#include <set>
#include <vector>

namespace datalab::ui {

// Sorting is restricted to a whitelist of column indices (never free-form SQL).
class WorksheetSortFilterProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT

public:
    explicit WorksheetSortFilterProxyModel(QObject* parent = nullptr);

    void set_sortable_columns(const std::set<int>& columns);
    void set_text_filter(const QString& text);
    bool set_column_filter(int column, const QString& text);
    void clear_sort();
    // Map each displayed paste target independently. A negative value rejects
    // a paste extending beyond the filtered rows without changing the sheet.
    int paste_source_row(int view_row) const;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

protected:
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
    bool filterAcceptsRow(int source_row, const QModelIndex& source_parent) const override;

private:
    struct SortKey {
        enum class Kind { unread, number, text, missing, slack };
        Kind kind = Kind::unread;
        double value = 0.0;
    };
    struct SortCache {
        const QAbstractItemModel* model;
        int column;
        std::vector<SortKey> keys;
    };
    SortKey numeric_key(const QModelIndex& index) const;
    SortCache* active_sort_ = nullptr;
    std::set<int> sortable_columns_;
    QString global_filter_;
    QHash<int, QString> column_filters_;
};

// 把视图里选中的索引换算成源模型（工作表数据）的行号，去重并保持选择顺序。
// 排序或筛选后视图行号与数据行号不再一致，凡是要把“选中行”写回数据层
// （排除行、隐藏行等）的地方都必须经过这个换算。
std::vector<std::size_t> source_rows_of(const QModelIndexList& view_indexes);

// Operate on selection ranges, avoiding a QModelIndex per cell for large blocks.
std::vector<std::size_t> selected_worksheet_rows(const QItemSelection& selection);
QString worksheet_selection_tsv(const QItemSelection& selection, bool include_headers);

}  // namespace datalab::ui
