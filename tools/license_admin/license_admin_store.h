#pragma once

#include <QVector>
#include <QString>

struct LicenseRecordRow {
    qint64 id = 0;
    QString user_name;
    QString request_code;
    QString license_code;
    QString fingerprint_hex;
    QString created_at;
};

class LicenseAdminStore final {
public:
    LicenseAdminStore();

    static QString default_database_path();

    bool is_open() const;
    bool open(QString* error = nullptr);
    bool open_at(const QString& db_path, QString* error = nullptr);

    bool insert_record(const QString& user_name,
                       const QString& request_code,
                       const QString& license_code,
                       const QString& fingerprint_hex,
                       const QString& created_at,
                       QString* error = nullptr);

    QVector<LicenseRecordRow> list_records(QString* error = nullptr) const;

private:
    bool ensure_schema(QString* error);

    QString connection_name_;
    QString db_path_;
    bool open_ = false;
};
