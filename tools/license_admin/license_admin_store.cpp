#include "license_admin_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {

bool query_failed(const QSqlQuery& query, QString* error) {
    if (error != nullptr) {
        *error = query.lastError().text();
    }
    return false;
}

LicenseRecordRow read_row(const QSqlQuery& query) {
    LicenseRecordRow row;
    row.id = query.value(QStringLiteral("id")).toLongLong();
    row.user_name = query.value(QStringLiteral("user_name")).toString();
    row.request_code = query.value(QStringLiteral("request_code")).toString();
    row.license_code = query.value(QStringLiteral("license_code")).toString();
    row.fingerprint_hex = query.value(QStringLiteral("fingerprint_hex")).toString();
    row.created_at = query.value(QStringLiteral("created_at")).toString();
    return row;
}

}  // namespace

LicenseAdminStore::LicenseAdminStore()
    : connection_name_(QStringLiteral("license_admin_%1").arg(QUuid::createUuid().toString())) {}

QString LicenseAdminStore::default_database_path() {
    return QCoreApplication::applicationDirPath() + QStringLiteral("/license_admin.db");
}

bool LicenseAdminStore::is_open() const {
    return open_;
}

bool LicenseAdminStore::open(QString* error) {
    return open_at(default_database_path(), error);
}

bool LicenseAdminStore::open_at(const QString& db_path, QString* error) {
    if (open_) {
        if (db_path_ == db_path) {
            return true;
        }
        QSqlDatabase::removeDatabase(connection_name_);
        open_ = false;
    }

    db_path_ = db_path;
    const QFileInfo info(db_path_);
    QDir().mkpath(info.absolutePath());

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name_);
    db.setDatabaseName(db_path_);
    if (!db.open()) {
        if (error != nullptr) {
            *error = db.lastError().text();
        }
        QSqlDatabase::removeDatabase(connection_name_);
        return false;
    }

    if (!ensure_schema(error)) {
        db.close();
        QSqlDatabase::removeDatabase(connection_name_);
        return false;
    }

    open_ = true;
    return true;
}

bool LicenseAdminStore::ensure_schema(QString* error) {
    QSqlQuery query(QSqlDatabase::database(connection_name_));
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS license_records ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "user_name TEXT NOT NULL,"
            "request_code TEXT NOT NULL,"
            "license_code TEXT NOT NULL,"
            "fingerprint_hex TEXT,"
            "created_at TEXT NOT NULL"
            ")"))) {
        return query_failed(query, error);
    }
    return true;
}

bool LicenseAdminStore::insert_record(const QString& user_name,
                                      const QString& request_code,
                                      const QString& license_code,
                                      const QString& fingerprint_hex,
                                      const QString& created_at,
                                      QString* error) {
    if (!open_) {
        if (error != nullptr) {
            *error = QStringLiteral("数据库未打开。");
        }
        return false;
    }

    QSqlQuery query(QSqlDatabase::database(connection_name_));
    query.prepare(QStringLiteral(
        "INSERT INTO license_records "
        "(user_name, request_code, license_code, fingerprint_hex, created_at) "
        "VALUES (?, ?, ?, ?, ?)"));
    query.addBindValue(user_name.trimmed());
    query.addBindValue(request_code.trimmed());
    query.addBindValue(license_code.trimmed());
    query.addBindValue(fingerprint_hex.trimmed());
    query.addBindValue(created_at.trimmed());
    if (!query.exec()) {
        return query_failed(query, error);
    }
    return true;
}

QVector<LicenseRecordRow> LicenseAdminStore::list_records(QString* error) const {
    QVector<LicenseRecordRow> rows;
    if (!open_) {
        if (error != nullptr) {
            *error = QStringLiteral("数据库未打开。");
        }
        return rows;
    }

    QSqlQuery query(QSqlDatabase::database(connection_name_));
    if (!query.exec(QStringLiteral(
            "SELECT id, user_name, request_code, license_code, fingerprint_hex, created_at "
            "FROM license_records ORDER BY created_at DESC, id DESC"))) {
        if (error != nullptr) {
            *error = query.lastError().text();
        }
        return rows;
    }

    while (query.next()) {
        rows.append(read_row(query));
    }
    return rows;
}
