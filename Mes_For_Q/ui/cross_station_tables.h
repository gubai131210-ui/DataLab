#pragma once

#include "cross_station_types.h"
#include <QAbstractTableModel>
#include <QFuture>
#include <QTableView>

class CrossStationTaskModel;

bool has_filled_cross_station_task(const QVector<CrossStationResultRow>& rows,
                                   qsizetype sn_index, qsizetype task_count);

QFuture<QString> export_cross_station_table(const QString& file_path, const QStringList& headers,
                                            const QVector<CrossStationResultRow>& rows,
                                            bool wide = false, const QStringList& sns = {},
                                            const QVector<CrossStationTask>& tasks = {});

class CrossStationTaskTable final : public QTableView {
    Q_OBJECT
public:
    explicit CrossStationTaskTable(QWidget* parent);
    void set_tasks(const QVector<CrossStationTask>& tasks);

signals:
    void removeRequested(int row);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    CrossStationTaskModel* tasks_;
};

class CrossStationResultModel final : public QAbstractTableModel {
public:
    CrossStationResultModel(const QVector<CrossStationResultRow>& results, QObject* parent);
    void set_view(QStringList headers, QStringList sns, int task_count, bool wide);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QVariant data(const QModelIndex& cell, int role) const override;
    void result_changed(int flat);

private:
    const QVector<CrossStationResultRow>& results_;
    QStringList headers_;
    QStringList sns_;
    int task_count_ = 0;
    int row_count_ = 0;
    bool wide_ = false;
};
