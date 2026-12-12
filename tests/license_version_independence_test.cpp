#include "domain/license/license_constants.h"
#include "domain/license/license_token.h"

#include <QtTest/QtTest>

#include <string>

class LicenseVersionIndependenceTest final : public QObject {
    Q_OBJECT

private slots:
    void payload_format_version_is_not_app_version();
    void serialized_payload_has_no_app_version_field();
};

void LicenseVersionIndependenceTest::payload_format_version_is_not_app_version()
{
    // Guardrail: kLicensePayloadFormatVersion must remain the stable token schema id.
    QCOMPARE(datalab::domain::license::kLicensePayloadFormatVersion, 1);
    QCOMPARE(
        std::string(datalab::domain::license::kFingerprintSalt),
        std::string("DataLab-License-v1"));
}

void LicenseVersionIndependenceTest::serialized_payload_has_no_app_version_field()
{
    datalab::domain::license::LicensePayload payload;
    payload.version = datalab::domain::license::kLicensePayloadFormatVersion;
    payload.fingerprint_hex = "683c4cfcb89555dd87b34dcc2b99a3394f934dca839291cbd420513c188bc99c";
    payload.permanent = true;
    payload.issued_at = "2026-09-01T00:00:00.000Z";

    const std::string json = datalab::domain::license::serialize_payload_json(payload);
    QVERIFY(!json.empty());
    QVERIFY(json.find("app") == std::string::npos);
    QVERIFY(json.find("release") == std::string::npos);
    QVERIFY(json.find("DataLab") == std::string::npos);
}

QTEST_MAIN(LicenseVersionIndependenceTest)
#include "license_version_independence_test.moc"
