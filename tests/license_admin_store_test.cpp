#include "tools/license_admin/license_admin_store.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QtTest/QtTest>

class LicenseAdminStoreTest final : public QObject {
    Q_OBJECT

private slots:
    void insert_and_list_records();
    void list_orders_by_created_at_desc();
};

void LicenseAdminStoreTest::insert_and_list_records()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    LicenseAdminStore store;
    QString error;
    QVERIFY2(store.open_at(directory.filePath(QStringLiteral("license_admin.db")), &error),
               qPrintable(error));

    QVERIFY(store.insert_record(
        QStringLiteral("张三"),
        QStringLiteral("DLAB-REQ-TEST-1"),
        QStringLiteral("DLAB-LIC-TEST-1"),
        QStringLiteral("abc123"),
        QStringLiteral("2026-01-02T10:00:00.000Z"),
        &error));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    const QVector<LicenseRecordRow> rows = store.list_records(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.at(0).user_name, QStringLiteral("张三"));
    QCOMPARE(rows.at(0).request_code, QStringLiteral("DLAB-REQ-TEST-1"));
    QCOMPARE(rows.at(0).license_code, QStringLiteral("DLAB-LIC-TEST-1"));
    QCOMPARE(rows.at(0).fingerprint_hex, QStringLiteral("abc123"));
    QCOMPARE(rows.at(0).created_at, QStringLiteral("2026-01-02T10:00:00.000Z"));
}

void LicenseAdminStoreTest::list_orders_by_created_at_desc()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    LicenseAdminStore store;
    QString error;
    QVERIFY(store.open_at(directory.filePath(QStringLiteral("license_admin.db")), &error));

    QVERIFY(store.insert_record(
        QStringLiteral("A"), QStringLiteral("REQ-1"), QStringLiteral("LIC-1"), {},
        QStringLiteral("2026-01-01T00:00:00.000Z"), &error));
    QVERIFY(store.insert_record(
        QStringLiteral("B"), QStringLiteral("REQ-2"), QStringLiteral("LIC-2"), {},
        QStringLiteral("2026-01-03T00:00:00.000Z"), &error));

    const QVector<LicenseRecordRow> rows = store.list_records(&error);
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).user_name, QStringLiteral("B"));
    QCOMPARE(rows.at(1).user_name, QStringLiteral("A"));
}

QTEST_MAIN(LicenseAdminStoreTest)
#include "license_admin_store_test.moc"
