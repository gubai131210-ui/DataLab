#include "preset_repository.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUuid>

namespace {

constexpr int kSchemaVersion = 1;

// 未编辑过的表格单元格 text() 返回 null QString（而不是空串）。null QString 绑定到 SQLite
// 会被当作 NULL，撞上 test_items.test_item / test_spec 的 NOT NULL 约束，报
// "NOT NULL constraint failed"。这里统一把 null 规范化为空串（空串在新约束下是合法值）。
QString text_or_empty(const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed.isNull()) {
        return QStringLiteral("");
    }
    return trimmed;
}

bool query_failed(QSqlQuery& query, QString* error) {
    if (error != nullptr) {
        *error = query.lastError().text();
    }
    return false;
}

PresetLine read_line(const QSqlQuery& query) {
    PresetLine line;
    line.id = query.value(QStringLiteral("id")).toLongLong();
    line.name = query.value(QStringLiteral("name")).toString();
    line.sort_order = query.value(QStringLiteral("sort_order")).toInt();
    return line;
}

PresetWipGroup read_group(const QSqlQuery& query) {
    PresetWipGroup group;
    group.id = query.value(QStringLiteral("id")).toLongLong();
    group.line_id = query.value(QStringLiteral("line_id")).toLongLong();
    group.name = query.value(QStringLiteral("name")).toString();
    group.sort_order = query.value(QStringLiteral("sort_order")).toInt();
    return group;
}

PresetTestItem read_item(const QSqlQuery& query) {
    PresetTestItem item;
    item.id = query.value(QStringLiteral("id")).toLongLong();
    item.group_id = query.value(QStringLiteral("group_id")).toLongLong();
    item.test_item = query.value(QStringLiteral("test_item")).toString();
    item.test_spec = query.value(QStringLiteral("test_spec")).toString();
    item.sort_order = query.value(QStringLiteral("sort_order")).toInt();
    return item;
}

}  // namespace

PresetRepository::PresetRepository(QObject* parent)
    : QObject(parent)
    , connection_name_(QStringLiteral("preset_%1").arg(QUuid::createUuid().toString())) {}

PresetRepository::~PresetRepository() {
    close_connection();
}

// Must not be called while a QSqlDatabase or QSqlQuery of this connection is still alive.
void PresetRepository::close_connection() {
    if (QSqlDatabase::contains(connection_name_)) {
        QSqlDatabase::removeDatabase(connection_name_);
    }
    open_ = false;
}

QString PresetRepository::default_database_path() {
    const QString file_name = QStringLiteral("test_preset_library.db");
    const QString app_dir = QCoreApplication::applicationDirPath();
    const QString beside_exe = app_dir + QLatin1Char('/') + file_name;
    // Existing installs keep their library next to the executable. The per-user folder is
    // only used when that location cannot be written (e.g. installed under Program Files),
    // where opening the library used to fail outright.
    if (QFileInfo::exists(beside_exe)) {
        return beside_exe;
    }
    QTemporaryFile probe(app_dir + QStringLiteral("/.mes_write_probe_XXXXXX"));
    if (probe.open()) {
        return beside_exe;
    }
    const QString user_dir =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (user_dir.isEmpty()) {
        return beside_exe;
    }
    return user_dir + QStringLiteral("/Mes_For_Q/") + file_name;
}

bool PresetRepository::open(QString* error) {
    return open_at(default_database_path(), error);
}

bool PresetRepository::open_at(const QString& db_path, QString* error) {
    if (open_ && db_path_ == db_path) {
        return true;
    }
    // Also drops a connection left behind by an earlier failed attempt.
    close_connection();
    db_path_ = db_path;
    QFileInfo info(db_path_);
    QDir().mkpath(info.absolutePath());
    bool opened = false;
    QString open_error;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                    connection_name_);
        db.setDatabaseName(db_path_);
        opened = db.open();
        if (!opened) {
            open_error = db.lastError().text();
        }
    }
    if (!opened) {
        close_connection();
        if (error != nullptr) {
            *error = open_error;
        }
        return false;
    }
    if (!ensure_schema(error)) {
        close_connection();
        return false;
    }
    open_ = true;
    return true;
}

bool PresetRepository::is_open() const {
    return open_;
}

bool PresetRepository::ensure_schema(QString* error) {
    QSqlDatabase db = QSqlDatabase::database(connection_name_);
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("PRAGMA foreign_keys = ON;"))) {
        return query_failed(query, error);
    }
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL);"))) {
        return query_failed(query, error);
    }
    if (!query.exec(QStringLiteral("SELECT version FROM schema_version LIMIT 1;"))) {
        return query_failed(query, error);
    }
    if (!query.next()) {
        if (!query.exec(QStringLiteral("INSERT INTO schema_version VALUES (1);"))) {
            return query_failed(query, error);
        }
    } else if (query.value(0).toInt() < kSchemaVersion) {
        if (error != nullptr) {
            *error = QStringLiteral("不支持的数据库版本。");
        }
        return false;
    }

    const QStringList statements = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS line_names ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "name TEXT NOT NULL COLLATE NOCASE,"
            "sort_order INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
            "updated_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
            "UNIQUE(name));"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS wip_groups ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "line_id INTEGER NOT NULL REFERENCES line_names(id) ON DELETE CASCADE,"
            "name TEXT NOT NULL COLLATE NOCASE,"
            "sort_order INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
            "updated_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
            "UNIQUE(line_id, name));"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS test_items ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "group_id INTEGER NOT NULL REFERENCES wip_groups(id) ON DELETE CASCADE,"
            "test_item TEXT NOT NULL,"
            "test_spec TEXT NOT NULL DEFAULT '',"
            "sort_order INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
            "UNIQUE(group_id, test_item, test_spec));"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_wip_groups_line "
            "ON wip_groups(line_id, sort_order);"),
        QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_test_items_group "
            "ON test_items(group_id, sort_order);"),
    };
    for (const QString& sql : statements) {
        if (!query.exec(sql)) {
            return query_failed(query, error);
        }
    }
    return true;
}

bool PresetRepository::exec(const QString& sql, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    if (!query.exec(sql)) {
        return query_failed(query, error);
    }
    return true;
}

int PresetRepository::next_sort_order(const QString& table, const QString& foreign_column,
                                      qint64 foreign_id) const {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(sort_order), -1) + 1 FROM %1 WHERE %2 = ?")
                      .arg(table, foreign_column));
    query.addBindValue(foreign_id);
    if (query.exec() && query.next()) {
        return query.value(0).toInt();
    }
    return 0;
}

QVector<PresetLine> PresetRepository::list_lines() const {
    QVector<PresetLine> lines;
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    if (!query.exec(QStringLiteral(
            "SELECT id, name, sort_order FROM line_names ORDER BY sort_order, name;"))) {
        return lines;
    }
    while (query.next()) {
        lines.append(read_line(query));
    }
    return lines;
}

bool PresetRepository::insert_line(const QString& name, qint64* out_id, QString* error) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("LineName 不能为空。");
        }
        return false;
    }
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "INSERT INTO line_names(name, sort_order) VALUES(?, "
        "(SELECT COALESCE(MAX(sort_order), -1) + 1 FROM line_names));"));
    query.addBindValue(trimmed);
    if (!query.exec()) {
        if (error != nullptr) {
            *error = query.lastError().text().contains(QStringLiteral("UNIQUE"))
                ? QStringLiteral("LineName 已存在。")
                : query.lastError().text();
        }
        return false;
    }
    if (out_id != nullptr) {
        *out_id = query.lastInsertId().toLongLong();
    }
    emit data_changed();
    return true;
}

bool PresetRepository::rename_line(qint64 line_id, const QString& name, QString* error) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("LineName 不能为空。");
        }
        return false;
    }
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "UPDATE line_names SET name = ?, updated_at = datetime('now','localtime') "
        "WHERE id = ?;"));
    query.addBindValue(trimmed);
    query.addBindValue(line_id);
    if (!query.exec()) {
        if (error != nullptr) {
            *error = query.lastError().text().contains(QStringLiteral("UNIQUE"))
                ? QStringLiteral("LineName 已存在。")
                : query.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}

bool PresetRepository::delete_line(qint64 line_id, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("DELETE FROM line_names WHERE id = ?;"));
    query.addBindValue(line_id);
    if (!query.exec()) {
        return query_failed(query, error);
    }
    emit data_changed();
    return true;
}

bool PresetRepository::move_line(qint64 line_id, bool up, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("SELECT sort_order FROM line_names WHERE id = ?;"));
    query.addBindValue(line_id);
    if (!query.exec() || !query.next()) {
        return query_failed(query, error);
    }
    const int current = query.value(0).toInt();
    const int neighbor_order = up ? current - 1 : current + 1;
    query.prepare(QStringLiteral(
        "SELECT id FROM line_names WHERE sort_order = ? LIMIT 1;"));
    query.addBindValue(neighbor_order);
    if (!query.exec() || !query.next()) {
        return true;
    }
    const qint64 neighbor_id = query.value(0).toLongLong();
    QSqlDatabase db = QSqlDatabase::database(connection_name_);
    if (!db.transaction()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    QSqlQuery update(db);
    update.prepare(QStringLiteral("UPDATE line_names SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(neighbor_order);
    update.addBindValue(line_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    update.prepare(QStringLiteral("UPDATE line_names SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(current);
    update.addBindValue(neighbor_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    if (!db.commit()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}

QVector<PresetWipGroup> PresetRepository::list_groups(qint64 line_id) const {
    QVector<PresetWipGroup> groups;
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "SELECT id, line_id, name, sort_order FROM wip_groups "
        "WHERE line_id = ? ORDER BY sort_order, name;"));
    query.addBindValue(line_id);
    if (!query.exec()) {
        return groups;
    }
    while (query.next()) {
        groups.append(read_group(query));
    }
    return groups;
}

bool PresetRepository::insert_group(qint64 line_id, const QString& name, qint64* out_id,
                                    QString* error) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("WipGroup 不能为空。");
        }
        return false;
    }
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "INSERT INTO wip_groups(line_id, name, sort_order) VALUES(?, ?, ?);"));
    query.addBindValue(line_id);
    query.addBindValue(trimmed);
    query.addBindValue(next_sort_order(QStringLiteral("wip_groups"),
                                       QStringLiteral("line_id"), line_id));
    if (!query.exec()) {
        if (error != nullptr) {
            *error = query.lastError().text().contains(QStringLiteral("UNIQUE"))
                ? QStringLiteral("该 Line 下 WipGroup 已存在。")
                : query.lastError().text();
        }
        return false;
    }
    if (out_id != nullptr) {
        *out_id = query.lastInsertId().toLongLong();
    }
    emit data_changed();
    return true;
}

bool PresetRepository::append_groups(qint64 line_id, const QStringList& names,
                                     int* skipped_duplicates, QString* error) {
    if (skipped_duplicates != nullptr) {
        *skipped_duplicates = 0;
    }
    QSet<QString> existing;
    for (const PresetWipGroup& group : list_groups(line_id)) {
        existing.insert(group.name.toCaseFolded());
    }
    for (const QString& raw_name : names) {
        const QString name = raw_name.trimmed();
        if (name.isEmpty()) {
            continue;
        }
        const QString key = name.toCaseFolded();
        if (existing.contains(key)) {
            if (skipped_duplicates != nullptr) {
                ++(*skipped_duplicates);
            }
            continue;
        }
        qint64 group_id = 0;
        if (!insert_group(line_id, name, &group_id, error)) {
            return false;
        }
        existing.insert(key);
    }
    return true;
}

bool PresetRepository::rename_group(qint64 group_id, const QString& name, QString* error) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("WipGroup 不能为空。");
        }
        return false;
    }
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "UPDATE wip_groups SET name = ?, updated_at = datetime('now','localtime') "
        "WHERE id = ?;"));
    query.addBindValue(trimmed);
    query.addBindValue(group_id);
    if (!query.exec()) {
        if (error != nullptr) {
            *error = query.lastError().text().contains(QStringLiteral("UNIQUE"))
                ? QStringLiteral("该 Line 下 WipGroup 已存在。")
                : query.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}

bool PresetRepository::delete_group(qint64 group_id, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("DELETE FROM wip_groups WHERE id = ?;"));
    query.addBindValue(group_id);
    if (!query.exec()) {
        return query_failed(query, error);
    }
    emit data_changed();
    return true;
}

bool PresetRepository::move_group(qint64 group_id, bool up, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("SELECT line_id, sort_order FROM wip_groups WHERE id = ?;"));
    query.addBindValue(group_id);
    if (!query.exec() || !query.next()) {
        return query_failed(query, error);
    }
    const qint64 line_id = query.value(0).toLongLong();
    const int current = query.value(1).toInt();
    const int neighbor_order = up ? current - 1 : current + 1;
    query.prepare(QStringLiteral(
        "SELECT id FROM wip_groups WHERE line_id = ? AND sort_order = ? LIMIT 1;"));
    query.addBindValue(line_id);
    query.addBindValue(neighbor_order);
    if (!query.exec() || !query.next()) {
        return true;
    }
    const qint64 neighbor_id = query.value(0).toLongLong();
    QSqlDatabase db = QSqlDatabase::database(connection_name_);
    if (!db.transaction()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    QSqlQuery update(db);
    update.prepare(QStringLiteral("UPDATE wip_groups SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(neighbor_order);
    update.addBindValue(group_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    update.prepare(QStringLiteral("UPDATE wip_groups SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(current);
    update.addBindValue(neighbor_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    if (!db.commit()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}

QVector<PresetTestItem> PresetRepository::list_items(qint64 group_id) const {
    QVector<PresetTestItem> items;
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "SELECT id, group_id, test_item, test_spec, sort_order FROM test_items "
        "WHERE group_id = ? ORDER BY sort_order, test_item;"));
    query.addBindValue(group_id);
    if (!query.exec()) {
        return items;
    }
    while (query.next()) {
        items.append(read_item(query));
    }
    return items;
}

bool PresetRepository::replace_items(qint64 group_id, const QVector<PresetTestItem>& items,
                                     QString* error) {
    QSqlDatabase db = QSqlDatabase::database(connection_name_);
    if (!db.transaction()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    QSqlQuery delete_query(db);
    delete_query.prepare(QStringLiteral("DELETE FROM test_items WHERE group_id = ?;"));
    delete_query.addBindValue(group_id);
    if (!delete_query.exec()) {
        db.rollback();
        return query_failed(delete_query, error);
    }
    QSqlQuery insert_query(db);
    insert_query.prepare(QStringLiteral(
        "INSERT INTO test_items(group_id, test_item, test_spec, sort_order) "
        "VALUES(?, ?, ?, ?);"));
    int order = 0;
    for (const PresetTestItem& item : items) {
        const QString test_item = text_or_empty(item.test_item);
        const QString test_spec = text_or_empty(item.test_spec);
        // TestItem / TestSpec 允许只填其中一个，两个都空才忽略。
        if (test_item.isEmpty() && test_spec.isEmpty()) {
            continue;
        }
        insert_query.addBindValue(group_id);
        insert_query.addBindValue(test_item);
        insert_query.addBindValue(test_spec);
        insert_query.addBindValue(order++);
        if (!insert_query.exec()) {
            db.rollback();
            if (error != nullptr) {
                *error = insert_query.lastError().text().contains(QStringLiteral("UNIQUE"))
                    ? QStringLiteral("存在重复的 TestItem/TestSpec。")
                    : insert_query.lastError().text();
            }
            return false;
        }
        insert_query.finish();
    }
    if (!db.commit()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}

bool PresetRepository::append_items(qint64 group_id, const QVector<PresetTestItem>& items,
                                    int* skipped_duplicates, QString* error) {
    if (skipped_duplicates != nullptr) {
        *skipped_duplicates = 0;
    }
    QSet<QString> existing;
    for (const PresetTestItem& current : list_items(group_id)) {
        existing.insert(current.test_item + QLatin1Char('\x1F') + current.test_spec);
    }
    int order = next_sort_order(QStringLiteral("test_items"), QStringLiteral("group_id"),
                                group_id);
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "INSERT INTO test_items(group_id, test_item, test_spec, sort_order) "
        "VALUES(?, ?, ?, ?);"));
    for (const PresetTestItem& item : items) {
        const QString test_item = text_or_empty(item.test_item);
        const QString test_spec = text_or_empty(item.test_spec);
        // TestItem / TestSpec 允许只填其中一个，两个都空才忽略。
        if (test_item.isEmpty() && test_spec.isEmpty()) {
            continue;
        }
        const QString key = test_item + QLatin1Char('\x1F') + test_spec;
        if (existing.contains(key)) {
            if (skipped_duplicates != nullptr) {
                ++(*skipped_duplicates);
            }
            continue;
        }
        query.addBindValue(group_id);
        query.addBindValue(test_item);
        query.addBindValue(test_spec);
        query.addBindValue(order++);
        if (!query.exec()) {
            if (error != nullptr) {
                *error = query.lastError().text();
            }
            return false;
        }
        existing.insert(key);
        query.finish();
    }
    emit data_changed();
    return true;
}

bool PresetRepository::delete_items(qint64 group_id, const QVector<qint64>& item_ids,
                                      QString* error) {
    if (item_ids.isEmpty()) {
        return true;
    }
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    for (qint64 item_id : item_ids) {
        query.prepare(QStringLiteral(
            "DELETE FROM test_items WHERE id = ? AND group_id = ?;"));
        query.addBindValue(item_id);
        query.addBindValue(group_id);
        if (!query.exec()) {
            return query_failed(query, error);
        }
    }
    emit data_changed();
    return true;
}

bool PresetRepository::move_item(qint64 item_id, bool up, QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral("SELECT group_id, sort_order FROM test_items WHERE id = ?;"));
    query.addBindValue(item_id);
    if (!query.exec() || !query.next()) {
        return query_failed(query, error);
    }
    const qint64 group_id = query.value(0).toLongLong();
    const int current = query.value(1).toInt();
    const int neighbor_order = up ? current - 1 : current + 1;
    query.prepare(QStringLiteral(
        "SELECT id FROM test_items WHERE group_id = ? AND sort_order = ? LIMIT 1;"));
    query.addBindValue(group_id);
    query.addBindValue(neighbor_order);
    if (!query.exec() || !query.next()) {
        return true;
    }
    const qint64 neighbor_id = query.value(0).toLongLong();
    QSqlDatabase db = QSqlDatabase::database(connection_name_);
    if (!db.transaction()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    QSqlQuery update(db);
    update.prepare(QStringLiteral("UPDATE test_items SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(neighbor_order);
    update.addBindValue(item_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    update.prepare(QStringLiteral("UPDATE test_items SET sort_order = ? WHERE id = ?;"));
    update.addBindValue(current);
    update.addBindValue(neighbor_id);
    if (!update.exec()) {
        db.rollback();
        return query_failed(update, error);
    }
    if (!db.commit()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        return false;
    }
    emit data_changed();
    return true;
}
