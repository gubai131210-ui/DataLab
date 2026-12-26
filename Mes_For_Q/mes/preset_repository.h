#pragma once

#include "preset_models.h"

#include <QObject>
#include <QVector>

class PresetRepository final : public QObject {
    Q_OBJECT

public:
    explicit PresetRepository(QObject* parent = nullptr);
    ~PresetRepository() override;

    static QString default_database_path();

    bool open(QString* error = nullptr);
    bool open_at(const QString& db_path, QString* error = nullptr);
    bool is_open() const;

    QVector<PresetLine> list_lines() const;
    bool insert_line(const QString& name, qint64* out_id, QString* error = nullptr);
    bool rename_line(qint64 line_id, const QString& name, QString* error = nullptr);
    bool delete_line(qint64 line_id, QString* error = nullptr);
    bool move_line(qint64 line_id, bool up, QString* error = nullptr);

    QVector<PresetWipGroup> list_groups(qint64 line_id) const;
    bool insert_group(qint64 line_id, const QString& name, qint64* out_id,
                      QString* error = nullptr);
    bool rename_group(qint64 group_id, const QString& name, QString* error = nullptr);
    bool delete_group(qint64 group_id, QString* error = nullptr);
    bool move_group(qint64 group_id, bool up, QString* error = nullptr);
    bool append_groups(qint64 line_id, const QStringList& names,
                       int* skipped_duplicates, QString* error = nullptr);

    QVector<PresetTestItem> list_items(qint64 group_id) const;
    bool replace_items(qint64 group_id, const QVector<PresetTestItem>& items,
                       QString* error = nullptr);
    bool append_items(qint64 group_id, const QVector<PresetTestItem>& items,
                      int* skipped_duplicates, QString* error = nullptr);
    bool delete_items(qint64 group_id, const QVector<qint64>& item_ids,
                      QString* error = nullptr);
    bool move_item(qint64 item_id, bool up, QString* error = nullptr);

signals:
    void data_changed();

private:
    void close_connection();
    bool ensure_schema(QString* error);
    bool exec(const QString& sql, QString* error);
    int next_sort_order(const QString& table, const QString& foreign_column,
                        qint64 foreign_id) const;

    QString db_path_;
    QString connection_name_;
    bool open_ = false;
};
