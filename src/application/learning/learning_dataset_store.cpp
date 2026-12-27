#include "application/learning/learning_dataset_store.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryFile>
#include <QUuid>

#include <utility>

namespace datalab::application::learning {

struct LearningDatabaseSession::State {
    const QString name = QStringLiteral("learning_center_%1")
                             .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    std::unique_ptr<QTemporaryFile> copy;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);

    ~State()
    {
        // Queries die before the session. Windows needs the SQLite handle closed
        // before QTemporaryFile can remove a fallback copy, including on errors.
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
};

LearningDatabaseSession::LearningDatabaseSession(QString* error_message, Storage storage)
    : state_(std::make_unique<State>())
{
    if (error_message) error_message->clear();
    const auto resource = QString::fromLatin1(LearningDatasetStore::kResourcePath);
    auto& db = state_->db;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (storage == Storage::PreferEmbedded) {
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_USE_QT_VFS"));
        db.setDatabaseName(resource);
        if (db.open()) return;
        db.close();
    }
#else
    Q_UNUSED(storage)
#endif
    QFile source(resource);
    const auto size = source.size();
    auto& copy = state_->copy;
    copy.reset(QTemporaryFile::createNativeFile(source));
    if (!copy || size <= 0 || copy->size() != size || !copy->flush()) {
        if (error_message) *error_message = QStringLiteral("无法准备学习中心的临时数据库。");
        return;
    }
    copy->close();
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    db.setDatabaseName(copy->fileName());
    if (!db.open() && error_message) *error_message = db.lastError().text();
}

LearningDatabaseSession::~LearningDatabaseSession() = default;

bool LearningDatabaseSession::is_open() const { return state_->db.isOpen(); }
QString LearningDatabaseSession::path() const { return state_->db.databaseName(); }
QSqlDatabase& LearningDatabaseSession::database() { return state_->db; }

namespace {

QString read_meta_value(QSqlDatabase& database, const QString& key)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT value FROM meta WHERE key = ?"));
    query.addBindValue(key);
    if (!query.exec() || !query.next()) {
        return {};
    }
    return query.value(0).toString();
}

}  // namespace

QString LearningDatasetStore::catalog_version(QString* error_message)
{
    LearningDatabaseSession connection(error_message);
    if (!connection.is_open()) {
        return {};
    }
    return read_meta_value(connection.database(), QStringLiteral("catalog_version"));
}

std::vector<LearningDatasetSummary> LearningDatasetStore::list_datasets(QString* error_message)
{
    std::vector<LearningDatasetSummary> summaries;
    LearningDatabaseSession connection(error_message);
    if (!connection.is_open()) {
        return summaries;
    }
    QSqlQuery query(connection.database());
    if (!query.exec(QStringLiteral(
            "SELECT dataset_id, title, industry, story, row_count, notes "
            "FROM datasets ORDER BY dataset_id"))) {
        if (error_message != nullptr) {
            *error_message = query.lastError().text();
        }
        return {};
    }
    while (query.next()) {
        LearningDatasetSummary summary;
        summary.dataset_id = query.value(0).toString();
        summary.title = query.value(1).toString();
        summary.industry = query.value(2).toString();
        summary.story = query.value(3).toString();
        summary.row_count = query.value(4).toInt();
        summary.notes = query.value(5).toString();
        summaries.push_back(std::move(summary));
    }
    return summaries;
}

std::optional<domain::DataTable> LearningDatasetStore::load_dataset(
    const QString& dataset_id, QString* error_message)
{
    if (dataset_id.isEmpty()) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("dataset_id 为空。");
        }
        return std::nullopt;
    }

    LearningDatabaseSession connection(error_message);
    if (!connection.is_open()) {
        return std::nullopt;
    }

    QSqlQuery meta_query(connection.database());
    meta_query.prepare(QStringLiteral(
        "SELECT title, row_count FROM datasets WHERE dataset_id = ?"));
    meta_query.addBindValue(dataset_id);
    if (!meta_query.exec() || !meta_query.next()) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("未找到数据集：%1").arg(dataset_id);
        }
        return std::nullopt;
    }

    domain::DataTable table;
    table.name = QStringLiteral("demo_%1").arg(dataset_id).toStdString();
    table.import_metadata.dataset_id = dataset_id.toStdString();
    table.import_metadata.provider_id = "learning_center";
    table.import_metadata.object_kind = "demo_dataset";

    QSqlQuery column_query(connection.database());
    column_query.prepare(QStringLiteral(
        "SELECT name FROM dataset_columns WHERE dataset_id = ? ORDER BY column_index"));
    column_query.addBindValue(dataset_id);
    if (!column_query.exec()) {
        if (error_message != nullptr) {
            *error_message = column_query.lastError().text();
        }
        return std::nullopt;
    }
    while (column_query.next()) {
        table.columns.push_back(column_query.value(0).toString().toStdString());
    }

    const int row_count = meta_query.value(1).toInt();
    table.rows.resize(static_cast<std::size_t>(row_count));
    for (auto& row : table.rows) {
        row.resize(table.columns.size());
    }

    QSqlQuery cell_query(connection.database());
    cell_query.prepare(QStringLiteral(
        "SELECT row_index, column_index, value FROM dataset_cells "
        "WHERE dataset_id = ? ORDER BY row_index, column_index"));
    cell_query.addBindValue(dataset_id);
    if (!cell_query.exec()) {
        if (error_message != nullptr) {
            *error_message = cell_query.lastError().text();
        }
        return std::nullopt;
    }
    while (cell_query.next()) {
        const int row_index = cell_query.value(0).toInt();
        const int column_index = cell_query.value(1).toInt();
        const QString value = cell_query.value(2).toString();
        if (row_index >= 0 && row_index < row_count
            && column_index >= 0
            && static_cast<std::size_t>(column_index) < table.columns.size()) {
            table.rows[static_cast<std::size_t>(row_index)]
                     [static_cast<std::size_t>(column_index)] = value.toStdString();
        }
    }

    table.import_metadata.column_count = table.columns.size();
    table.import_metadata.original_row_count = table.rows.size();
    return table;
}

}  // namespace datalab::application::learning
