#include "infrastructure/project_repository.h"
#include "infrastructure/output_serialization.h"

#include "domain/column_extract.h"

#include <QDateTime>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace datalab::infrastructure {
namespace {

constexpr int kProjectSchemaVersion = 2;

bool report_error(QString* error_message, const QString& reason)
{
    if (error_message) {
        *error_message = reason;
    }
    return false;
}

bool check_project(QSqlDatabase& database, QSqlQuery& query, bool creating, QString* error_message)
{
    if (!query.exec(QStringLiteral("PRAGMA user_version")) || !query.next()) {
        return report_error(error_message, QStringLiteral("无法读取项目格式。"));
    }
    const int version = query.value(0).toInt();
    query.finish();
    const auto tables = database.tables();
    if (creating && version == 0 && tables.isEmpty()) {
        return query.exec(QStringLiteral("PRAGMA user_version = %1").arg(kProjectSchemaVersion))
            || report_error(error_message, query.lastError().text());
    }
    if (version != kProjectSchemaVersion) {
        return report_error(error_message, QStringLiteral("项目格式不匹配，文件未更改。请使用当前版本创建的项目。"));
    }
    const QStringList required = {
        QStringLiteral("project_meta"), QStringLiteral("raw_columns"), QStringLiteral("raw_rows"),
        QStringLiteral("cleaning_operations"), QStringLiteral("output_pages"),
        QStringLiteral("extra_worksheets"), QStringLiteral("extra_worksheet_rows")};
    for (const auto& name : required) {
        if (!tables.contains(name)) {
            return report_error(error_message, QStringLiteral("项目缺少数据表 %1，文件未更改。").arg(name));
        }
    }
    if (!query.exec(QStringLiteral(
            "SELECT count(*) FROM project_meta WHERE key IN "
            "('name','row_count','sheet_count','page_count','row_ids')"))
        || !query.next() || query.value(0).toInt() != 5) {
        return report_error(error_message, QStringLiteral("项目元数据不完整，文件未更改。"));
    }
    query.finish();
    return true;
}

bool valid_widths(const domain::DataTable& table)
{
    for (const auto& row : table.rows) {
        if (row.size() > table.columns.size()) {
            return false;
        }
    }
    return true;
}

bool write_row_ids(QSqlQuery& query, const QString& key, const domain::DataTable& table,
                   QString* error_message)
{
    if (!table.row_ids.empty() && table.row_ids.size() != table.rows.size()) {
        return report_error(error_message, QStringLiteral("工作表行号与数据行数不一致。"));
    }
    QString encoded = QStringLiteral("sequential");
    for (std::size_t i = 0; i < table.row_ids.size(); ++i) {
        if (table.row_ids[i] == i) {
            continue;
        }
        // Decimal strings preserve IDs beyond the exact integer range of JSON doubles.
        QStringList ids;
        QSet<qulonglong> seen;
        for (const auto id : table.row_ids) {
            if (seen.contains(id)) {
                return report_error(error_message, QStringLiteral("工作表存在重复行号。"));
            }
            seen.insert(id);
            ids.append(QString::number(static_cast<qulonglong>(id)));
        }
        encoded = ids.join(',');
        break;
    }
    if (!query.prepare(QStringLiteral("INSERT INTO project_meta (key, value) VALUES (?, ?)"))) {
        return report_error(error_message, query.lastError().text());
    }
    query.addBindValue(key);
    query.addBindValue(encoded);
    return query.exec() || report_error(error_message, query.lastError().text());
}

bool finish_table(domain::DataTable& table, const QString& stored_ids, QString* error_message)
{
    if (!valid_widths(table)) {
        return report_error(error_message, QStringLiteral("项目数据行超出列数，已停止读取。"));
    }
    domain::populate_data_table_contract(table);
    if (stored_ids == QStringLiteral("sequential")) {
        return true;
    }
    const auto ids = stored_ids.split(',');
    if (static_cast<std::size_t>(ids.size()) != table.rows.size()) {
        return report_error(error_message, QStringLiteral("项目行号记录不完整。"));
    }
    QSet<qulonglong> seen;
    for (qsizetype i = 0; i < ids.size(); ++i) {
        bool ok = false;
        const auto id = ids.at(i).toULongLong(&ok);
        if (!ok || seen.contains(id)) {
            return report_error(error_message, QStringLiteral("项目行号无效或重复。"));
        }
        seen.insert(id);
        table.row_ids[static_cast<std::size_t>(i)] = id;
    }
    return true;
}

QString encode_row(const std::vector<std::string>& row)
{
    QJsonArray values;
    for (const auto& value : row) {
        values.append(QString::fromStdString(value));
    }
    return QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact));
}

bool append_row(const QByteArray& encoded, domain::DataTable& table)
{
    const auto document = QJsonDocument::fromJson(encoded);
    if (!document.isArray()) {
        return false;
    }
    const auto values = document.array();
    if (static_cast<std::size_t>(values.size()) > table.columns.size()) {
        return false;
    }
    auto& row = table.rows.emplace_back();
    row.reserve(static_cast<std::size_t>(values.size()));
    for (const auto& value : values) {
        if (!value.isString()) {
            return false;
        }
        row.push_back(value.toString().toStdString());
    }
    return true;
}

QString operations_to_json(const std::vector<domain::CleaningOperation>& operations)
{
    QJsonArray array;
    for (const domain::CleaningOperation& operation : operations) {
        QJsonArray rows;
        for (const std::size_t row : operation.affected_rows) {
            rows.append(static_cast<qint64>(row));
        }
        QJsonObject object;
        object.insert(QStringLiteral("operation"), QString::fromStdString(operation.operation));
        object.insert(QStringLiteral("reason"), QString::fromStdString(operation.reason));
        object.insert(QStringLiteral("affected_rows"), rows);
        array.append(object);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

bool parse_operations(const QString& text, std::vector<domain::CleaningOperation>& operations)
{
    const auto document = QJsonDocument::fromJson(text.toUtf8());
    if (!document.isArray()) {
        return false;
    }
    for (const QJsonValue& value : document.array()) {
        if (!value.isObject() || !value.toObject().value(QStringLiteral("affected_rows")).isArray()) {
            return false;
        }
        const QJsonObject object = value.toObject();
        domain::CleaningOperation operation;
        operation.operation = object.value(QStringLiteral("operation")).toString().toStdString();
        operation.reason = object.value(QStringLiteral("reason")).toString().toStdString();
        for (const QJsonValue& row : object.value(QStringLiteral("affected_rows")).toArray()) {
            if (row.toInteger(-1) < 0) {
                return false;
            }
            operation.affected_rows.push_back(static_cast<std::size_t>(row.toInteger()));
        }
        operations.push_back(std::move(operation));
    }
    return true;
}

}  // namespace

bool ProjectRepository::save(
    const QString& project_path,
    const domain::DataTable& table,
    const std::vector<domain::CleaningOperation>& operations,
    QString* error_message) const
{
    return save(project_path, table, operations, {}, error_message);
}

bool ProjectRepository::save(
    const QString& project_path,
    const domain::DataTable& table,
    const std::vector<domain::CleaningOperation>& operations,
    const std::vector<domain::OutputPage>& pages,
    QString* error_message) const
{
    return save(project_path, table, operations, pages, {}, error_message);
}

bool ProjectRepository::save(
    const QString& project_path,
    const domain::DataTable& table,
    const std::vector<domain::CleaningOperation>& operations,
    const std::vector<domain::OutputPage>& pages,
    const std::vector<ProjectWorksheet>& other_worksheets,
    QString* error_message) const
{
    if (project_path.trimmed().isEmpty()) {
        return report_error(error_message, QStringLiteral("项目路径为空。"));
    }
    if (!valid_widths(table)) {
        return report_error(error_message, QStringLiteral("当前表的数据行与列定义不一致，未保存。"));
    }
    QSet<QString> names{QString::fromStdString(table.name)};
    for (const auto& worksheet : other_worksheets) {
        const auto name = QString::fromStdString(worksheet.table.name);
        if (name.trimmed().isEmpty() || names.contains(name) || !valid_widths(worksheet.table)) {
            return report_error(error_message, QStringLiteral("附表名称重复、为空或数据行超出列数，未保存。"));
        }
        names.insert(name);
    }
    const bool existing = QFileInfo(project_path).size() > 0;
    const auto connection_name = QUuid::createUuid().toString();
    // Declare the guard first so all database and query handles die before removal.
    const auto cleanup_connection = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection_name); });
    auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(project_path);
    if (!database.open()) {
        return report_error(error_message, database.lastError().text());
    }
    if (!database.transaction()) {
        return report_error(error_message, database.lastError().text());
    }
    // Schema and metadata updates must roll back with the data on every error path.
    auto rollback = qScopeGuard([&] { database.rollback(); });
    QSqlQuery query(database);
    const auto fail = [&](const QString& message) { return report_error(error_message, message); };
    if (!check_project(database, query, !existing, error_message)) {
        return false;
    }
    const QStringList schema = {
        QStringLiteral("CREATE TABLE IF NOT EXISTS project_meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS raw_columns (position INTEGER PRIMARY KEY, name TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS raw_rows (row_number INTEGER PRIMARY KEY, values_json TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS cleaning_operations (id INTEGER PRIMARY KEY AUTOINCREMENT, operation TEXT, reason TEXT, affected_rows TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS output_pages (id INTEGER PRIMARY KEY AUTOINCREMENT, page_id TEXT, payload TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS extra_worksheets (position INTEGER PRIMARY KEY, name TEXT NOT NULL, source_path TEXT, columns_json TEXT NOT NULL, operations_json TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS extra_worksheet_rows (worksheet INTEGER NOT NULL, row_number INTEGER NOT NULL, values_json TEXT NOT NULL, PRIMARY KEY (worksheet, row_number))")
    };
    for (const QString& statement : schema) {
        if (!query.exec(statement)) {
            return fail(query.lastError().text());
        }
    }
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO project_meta (key, value) VALUES (?, ?)"));
    query.addBindValue(QStringLiteral("name"));
    query.addBindValue(QString::fromStdString(table.name));
    if (!query.exec()) {
        return fail(query.lastError().text());
    }
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO project_meta (key, value) VALUES (?, ?)"));
    query.addBindValue(QStringLiteral("source_path"));
    query.addBindValue(QString::fromStdString(table.source_path));
    if (!query.exec()) {
        return fail(query.lastError().text());
    }
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO project_meta (key, value) VALUES (?, ?)"));
    query.addBindValue(QStringLiteral("saved_at"));
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!query.exec()) {
        return fail(query.lastError().text());
    }

    const auto put_count = [&](const QString& name, std::size_t count) {
        if (!query.prepare(QStringLiteral("INSERT OR REPLACE INTO project_meta (key, value) VALUES (?, ?)"))) {
            return false;
        }
        query.addBindValue(name);
        query.addBindValue(QString::number(static_cast<qulonglong>(count)));
        return query.exec();
    };
    if (!put_count(QStringLiteral("page_count"), pages.size())
        || !put_count(QStringLiteral("row_count"), table.rows.size())
        || !put_count(QStringLiteral("sheet_count"), other_worksheets.size())) {
        return fail(query.lastError().text());
    }

    const QStringList cleanup = {
        QStringLiteral("DELETE FROM project_meta WHERE key = 'row_ids' OR key GLOB 'row_ids.*' OR key GLOB 'sheet_rows.*'"),
        QStringLiteral("DELETE FROM raw_columns"),
        QStringLiteral("DELETE FROM raw_rows"),
        QStringLiteral("DELETE FROM cleaning_operations"),
        QStringLiteral("DELETE FROM output_pages"),
        QStringLiteral("DELETE FROM extra_worksheets"),
        QStringLiteral("DELETE FROM extra_worksheet_rows")};
    for (const QString& statement : cleanup) {
        if (!query.exec(statement)) {
            return fail(query.lastError().text());
        }
    }

    if (!write_row_ids(query, QStringLiteral("row_ids"), table, error_message)) {
        return false;
    }
    query.prepare(QStringLiteral("INSERT INTO raw_columns (position, name) VALUES (?, ?)"));
    for (std::size_t index = 0; index < table.columns.size(); ++index) {
        query.addBindValue(static_cast<qlonglong>(index));
        query.addBindValue(QString::fromStdString(table.columns[index]));
        if (!query.exec()) {
            return fail(query.lastError().text());
        }
    }

    query.prepare(QStringLiteral("INSERT INTO raw_rows (row_number, values_json) VALUES (?, ?)"));
    for (std::size_t row_index = 0; row_index < table.rows.size(); ++row_index) {
        query.addBindValue(static_cast<qlonglong>(row_index));
        query.addBindValue(encode_row(table.rows[row_index]));
        if (!query.exec()) {
            return fail(query.lastError().text());
        }
    }

    query.prepare(QStringLiteral("INSERT INTO cleaning_operations (operation, reason, affected_rows) VALUES (?, ?, ?)"));
    for (const domain::CleaningOperation& operation : operations) {
        QStringList affected_rows;
        for (const std::size_t row : operation.affected_rows) {
            affected_rows.append(QString::number(static_cast<qulonglong>(row)));
        }
        query.addBindValue(QString::fromStdString(operation.operation));
        query.addBindValue(QString::fromStdString(operation.reason));
        query.addBindValue(affected_rows.join(','));
        if (!query.exec()) {
            return fail(query.lastError().text());
        }
    }

    query.prepare(QStringLiteral("INSERT INTO output_pages (page_id, payload) VALUES (?, ?)"));
    for (const domain::OutputPage& page : pages) {
        query.addBindValue(QString::fromStdString(page.id));
        query.addBindValue(QString::fromUtf8(
            QJsonDocument(output_page_to_json(page)).toJson(QJsonDocument::Compact)));
        if (!query.exec()) {
            return fail(query.lastError().text());
        }
    }

    for (std::size_t sheet = 0; sheet < other_worksheets.size(); ++sheet) {
        const ProjectWorksheet& worksheet = other_worksheets[sheet];
        if (!put_count(QStringLiteral("sheet_rows.%1").arg(static_cast<qulonglong>(sheet)),
                       worksheet.table.rows.size())) {
            return fail(query.lastError().text());
        }
        if (!write_row_ids(query, QStringLiteral("row_ids.%1").arg(static_cast<qulonglong>(sheet)),
                           worksheet.table, error_message)) {
            return false;
        }
        QJsonArray columns;
        for (const std::string& column : worksheet.table.columns) {
            columns.append(QString::fromStdString(column));
        }
        query.prepare(QStringLiteral(
            "INSERT INTO extra_worksheets (position, name, source_path, columns_json, operations_json)"
            " VALUES (?, ?, ?, ?, ?)"));
        query.addBindValue(static_cast<qlonglong>(sheet));
        query.addBindValue(QString::fromStdString(worksheet.table.name));
        query.addBindValue(QString::fromStdString(worksheet.table.source_path));
        query.addBindValue(QString::fromUtf8(QJsonDocument(columns).toJson(QJsonDocument::Compact)));
        query.addBindValue(operations_to_json(worksheet.operations));
        if (!query.exec()) {
            return fail(query.lastError().text());
        }
        query.prepare(QStringLiteral(
            "INSERT INTO extra_worksheet_rows (worksheet, row_number, values_json) VALUES (?, ?, ?)"));
        for (std::size_t row_index = 0; row_index < worksheet.table.rows.size(); ++row_index) {
            query.addBindValue(static_cast<qlonglong>(sheet));
            query.addBindValue(static_cast<qlonglong>(row_index));
            query.addBindValue(encode_row(worksheet.table.rows[row_index]));
            if (!query.exec()) {
                return fail(query.lastError().text());
            }
        }
    }

    if (!database.commit()) {
        return fail(database.lastError().text());
    }
    rollback.dismiss();
    return true;
}

bool ProjectRepository::load(
    const QString& project_path,
    domain::DataTable* table,
    std::vector<domain::CleaningOperation>* operations,
    QString* error_message) const
{
    return load(project_path, table, operations, nullptr, error_message);
}

bool ProjectRepository::load(
    const QString& project_path,
    domain::DataTable* table,
    std::vector<domain::CleaningOperation>* operations,
    std::vector<domain::OutputPage>* pages,
    QString* error_message) const
{
    return load(project_path, table, operations, pages, nullptr, error_message);
}

bool ProjectRepository::load(
    const QString& project_path,
    domain::DataTable* table,
    std::vector<domain::CleaningOperation>* operations,
    std::vector<domain::OutputPage>* pages,
    std::vector<ProjectWorksheet>* other_worksheets,
    QString* error_message) const
{
    if (table == nullptr || operations == nullptr) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("无效的项目输出参数。");
        }
        return false;
    }
    if (!QFileInfo(project_path).isFile()) {
        return report_error(error_message, QStringLiteral("找不到项目文件。"));
    }
    const auto connection_name = QUuid::createUuid().toString();
    // Declare the guard first so all database and query handles die before removal.
    const auto cleanup_connection = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection_name); });
    auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    database.setDatabaseName(project_path);
    if (!database.open() || !database.transaction()) {
        return report_error(error_message, database.lastError().text());
    }
    auto rollback = qScopeGuard([&] { database.rollback(); });
    QSqlQuery query(database);
    const auto fail = [&](const QString& message) { return report_error(error_message, message); };
    if (!check_project(database, query, false, error_message)) {
        return false;
    }
    QHash<QString, QString> metadata;
    if (!query.exec(QStringLiteral("SELECT key, value FROM project_meta"))) {
        return fail(query.lastError().text());
    }
    while (query.next()) {
        metadata.insert(query.value(0).toString(), query.value(1).toString());
    }
    if (query.lastError().isValid() || !metadata.contains(QStringLiteral("name"))) {
        return fail(QStringLiteral("项目元数据不完整。"));
    }
    domain::DataTable loaded;
    loaded.name = metadata.value(QStringLiteral("name")).toStdString();
    loaded.source_path = metadata.value(QStringLiteral("source_path")).toStdString();
    if (!query.exec(QStringLiteral("SELECT position, name FROM raw_columns ORDER BY position"))) {
        return fail(query.lastError().text());
    }
    while (query.next()) {
        if (query.value(0).toULongLong() != loaded.columns.size()) {
            return fail(QStringLiteral("项目列号不连续。"));
        }
        loaded.columns.push_back(query.value(1).toString().toStdString());
    }
    if (query.lastError().isValid()) {
        return fail(query.lastError().text());
    }
    if (!query.exec(QStringLiteral("SELECT row_number, values_json FROM raw_rows ORDER BY row_number"))) {
        return fail(query.lastError().text());
    }
    while (query.next()) {
        if (query.value(0).toULongLong() != loaded.rows.size()) {
            return fail(QStringLiteral("项目数据行缺失。"));
        }
        if (!append_row(query.value(1).toByteArray(), loaded)) {
            return fail(QStringLiteral("当前工作表第 %1 行数据损坏。").arg(query.value(0).toLongLong() + 1));
        }
    }
    if (query.lastError().isValid()) {
        return fail(query.lastError().text());
    }
    std::vector<domain::CleaningOperation> loaded_operations;
    if (!query.exec(QStringLiteral(
            "SELECT operation, reason, affected_rows FROM cleaning_operations ORDER BY id"))) {
        return fail(query.lastError().text());
    }
    while (query.next()) {
        domain::CleaningOperation operation;
        operation.operation = query.value(0).toString().toStdString();
        operation.reason = query.value(1).toString().toStdString();
        for (const QString& row : query.value(2).toString().split(',', Qt::SkipEmptyParts)) {
            bool ok = false;
            const auto index = row.toULongLong(&ok);
            if (!ok) {
                return fail(QStringLiteral("清洗记录中的行号无效。"));
            }
            operation.affected_rows.push_back(static_cast<std::size_t>(index));
        }
        loaded_operations.push_back(std::move(operation));
    }
    if (query.lastError().isValid()) {
        return fail(query.lastError().text());
    }
    std::vector<domain::OutputPage> loaded_pages;
    if (pages) {
        if (!query.exec(QStringLiteral("SELECT page_id, payload FROM output_pages ORDER BY id"))) {
            return fail(query.lastError().text());
        }
        while (query.next()) {
            const auto document = QJsonDocument::fromJson(query.value(1).toByteArray());
            const auto id = document.object().value(QStringLiteral("id"));
            if (!id.isString() || id.toString() != query.value(0).toString()) {
                return fail(QStringLiteral("第 %1 个结果页损坏，项目未载入。")
                    .arg(static_cast<qulonglong>(loaded_pages.size() + 1)));
            }
            loaded_pages.push_back(output_page_from_json(document.object()));
        }
        if (query.lastError().isValid()) {
            return fail(query.lastError().text());
        }
    }
    std::vector<ProjectWorksheet> sheets;
    if (other_worksheets) {
        if (!query.exec(QStringLiteral(
                "SELECT position, name, source_path, columns_json, operations_json"
                " FROM extra_worksheets ORDER BY position"))) {
            return fail(query.lastError().text());
        }
        QSet<QString> sheet_names{QString::fromStdString(loaded.name)};
        while (query.next()) {
            const auto name = query.value(1).toString();
            const auto columns = QJsonDocument::fromJson(query.value(3).toByteArray());
            auto& sheet = sheets.emplace_back();
            if (query.value(0).toULongLong() != sheets.size() - 1
                || name.trimmed().isEmpty() || sheet_names.contains(name)
                || !columns.isArray() || !parse_operations(query.value(4).toString(), sheet.operations)) {
                return fail(QStringLiteral("附加工作表的名称、列或清洗记录无效。"));
            }
            sheet_names.insert(name);
            sheet.table.name = name.toStdString();
            sheet.table.source_path = query.value(2).toString().toStdString();
            for (const auto& column : columns.array()) {
                if (!column.isString()) {
                    return fail(QStringLiteral("附加工作表列名损坏。"));
                }
                sheet.table.columns.push_back(column.toString().toStdString());
            }
        }
        if (!sheets.empty() && loaded.name.empty()) {
            QString active = QStringLiteral("工作表1");
            for (int suffix = 2; sheet_names.contains(active); ++suffix) {
                active = QStringLiteral("工作表%1").arg(suffix);
            }
            loaded.name = active.toStdString();
        }
        if (query.lastError().isValid() || !query.exec(QStringLiteral(
                "SELECT worksheet, row_number, values_json FROM extra_worksheet_rows"
                " ORDER BY worksheet, row_number"))) {
            return fail(query.lastError().text());
        }
        while (query.next()) {
            const auto index = query.value(0).toULongLong();
            if (index >= sheets.size() || query.value(1).toULongLong() != sheets[index].table.rows.size()) {
                return fail(QStringLiteral("附加工作表数据行缺失或归属不明。"));
            }
            if (!append_row(query.value(2).toByteArray(), sheets[index].table)) {
                return fail(QStringLiteral("附加工作表 %1 第 %2 行数据损坏。")
                    .arg(index + 1).arg(query.value(1).toLongLong() + 1));
            }
        }
        if (query.lastError().isValid()) {
            return fail(query.lastError().text());
        }
    }
    const auto count_matches = [&](const QString& key, std::size_t size) {
        bool ok = false;
        const auto expected = metadata.value(key).toULongLong(&ok);
        return ok && expected == size;
    };
    if (!count_matches(QStringLiteral("row_count"), loaded.rows.size())
        || (pages && !count_matches(QStringLiteral("page_count"), loaded_pages.size()))
        || (other_worksheets && !count_matches(QStringLiteral("sheet_count"), sheets.size()))) {
        return fail(QStringLiteral("项目行数、工作表数或结果页数与保存记录不一致。"));
    }
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        if (!count_matches(QStringLiteral("sheet_rows.%1").arg(static_cast<qulonglong>(i)),
                           sheets[i].table.rows.size())) {
            return fail(QStringLiteral("附加工作表行数与保存记录不一致。"));
        }
    }
    query.finish();
    if (!database.commit()) {
        return fail(database.lastError().text());
    }
    rollback.dismiss();
    if (!finish_table(loaded, metadata.value(QStringLiteral("row_ids")), error_message)) {
        return false;
    }
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        const auto key = QStringLiteral("row_ids.%1").arg(static_cast<qulonglong>(i));
        if (!finish_table(sheets[i].table, metadata.value(key), error_message)) {
            return false;
        }
    }
    // Publish all outputs together, only after the entire snapshot was read successfully.
    if (pages) {
        *pages = std::move(loaded_pages);
    }
    if (other_worksheets) {
        *other_worksheets = std::move(sheets);
    }
    *table = std::move(loaded);
    *operations = std::move(loaded_operations);
    return true;
}

}  // namespace datalab::infrastructure
