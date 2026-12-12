#include "domain/license/license_fingerprint.h"

#include <QtTest/QtTest>

class LicenseFingerprintTest final : public QObject {
    Q_OBJECT

private slots:
    void same_identity_same_fingerprint();
    void different_host_different_fingerprint();
    void request_code_roundtrip();
    void golden_fingerprint_vector_is_stable();
};

void LicenseFingerprintTest::golden_fingerprint_vector_is_stable()
{
    // Regression guard: app release updates must NOT change fingerprint algorithm.
    const auto fingerprint = datalab::domain::license::compute_fingerprint(
        {"AA:BB:CC:DD:EE:FF", "workstation-a"});
    QCOMPARE(
        QString::fromStdString(datalab::domain::license::fingerprint_to_hex(fingerprint)),
        QStringLiteral("683c4cfcb89555dd87b34dcc2b99a3394f934dca839291cbd420513c188bc99c"));
}

void LicenseFingerprintTest::same_identity_same_fingerprint()
{
    const datalab::domain::license::MachineIdentityInput identity{
        "AA:BB:CC:DD:EE:FF", "workstation-a"};
    const auto a = datalab::domain::license::compute_fingerprint(identity);
    const auto b = datalab::domain::license::compute_fingerprint(identity);
    QCOMPARE(a, b);
}

void LicenseFingerprintTest::different_host_different_fingerprint()
{
    const auto a = datalab::domain::license::compute_fingerprint(
        {"AA:BB:CC:DD:EE:FF", "workstation-a"});
    const auto b = datalab::domain::license::compute_fingerprint(
        {"AA:BB:CC:DD:EE:FF", "workstation-b"});
    QVERIFY(a != b);
}

void LicenseFingerprintTest::request_code_roundtrip()
{
    const auto fingerprint = datalab::domain::license::compute_fingerprint(
        {"11:22:33:44:55:66", "test-host"});
    const std::string request = datalab::domain::license::build_request_code(fingerprint);
    datalab::domain::license::FingerprintBytes parsed{};
    const auto result = datalab::domain::license::parse_request_code(request, parsed);
    QVERIFY(result.ok);
    QCOMPARE(parsed, fingerprint);
}

QTEST_MAIN(LicenseFingerprintTest)
#include "license_fingerprint_test.moc"
