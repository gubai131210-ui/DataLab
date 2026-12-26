#pragma once

#include "mes/mes_batch_types.h"
#include "mes/test_value_input.h"
#include "mes/xlsx_exporter.h"

#include <QAbstractTableModel>
#include <QBitArray>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVector>

enum class MesBatchTableMode {
    TaskRows,
    WideTestValue,
};

class MesBatchTableModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    explicit MesBatchTableModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    void reset_task_view(const QString& api_name, const QStringList& headers, int task_count);
    void reset_wide_view(const QStringList& input_sns, const QVector<TestValueInput>& items,
                         bool include_route_time = false);
    void clear_table();

    void update_task_row(int task_index, const BatchRow& row);
    void sync_flexible_headers();

    void mark_dirty(int row);
    void flush_dirty_rows();

    QStringList headers() const;
    QVector<QStringList> export_rows() const;
    XlsxExporter::RowSource capture_xlsx_rows() const;
    bool has_filled_rows() const;
    MesBatchTableMode mode() const;

private:
    void apply_task_to_wide_row(int task_index, const BatchRow& row);
    QColor background_for_cell(int row, int column) const;

    MesBatchTableMode mode_ = MesBatchTableMode::TaskRows;
    QString api_name_;
    QStringList headers_;
    QVector<QStringList> rows_;
    QVector<QVector<bool>> cell_out_of_range_;
    QBitArray row_out_of_range_;
    QMap<int, int> link_counts_;
    QSet<int> dirty_rows_;
    QVector<TestValueInput> wide_items_;
    BatchStatusText wide_status_;
    bool wide_include_route_time_ = false;
};
