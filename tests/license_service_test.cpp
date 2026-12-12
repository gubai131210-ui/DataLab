#include "application/license/license_service.h"
#include "domain/license/license_fingerprint.h"
#include "domain/license/license_token.h"

extern "C" {
#include "monocypher.h"
}

#include <QtTest/QtTest>

#include <chrono>

namespace {

void make_key_pair(
    std::uint8_t public_key[datalab::domain::license::kEd25519PublicKeySize],
    std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize])
{
    const std::uint8_t seed[32] = {
        9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 9, 8, 7, 6, 5, 4,
        3, 2, 1, 0, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 9, 8};
    crypto_eddsa_key_pair(private_key, public_key, const_cast<std::uint8_t*>(seed));
}

}  // namespace

class LicenseServiceTest final : public QObject {
    Q_OBJECT

private slots:
    void first_run_grants_seven_day_trial();
    void expired_after_seven_days();
    void import_valid_license_unlocks();
};

void LicenseServiceTest::first_run_grants_seven_day_trial()
{
    datalab::application::license::LicenseStoreSnapshot store;
    const auto now = std::chrono::system_clock::now();
    store.first_launch_utc = now;

    datalab::application::license::LicenseService service(
        [&store] { return store; },
        [&store](const datalab::application::license::LicenseStoreSnapshot& snapshot) {
            store = snapshot;
            return true;
        },
        [] {
            return datalab::domain::license::MachineIdentityInput{
                "AA:BB:CC:DD:EE:01", "svc-host"};
        },
        [now] { return now; });

    const auto evaluation = service.evaluate();
    QCOMPARE(
        evaluation.status,
        datalab::domain::license::LicenseGateStatus::Trial);
    QCOMPARE(evaluation.trial_days_left, 7);
}

void LicenseServiceTest::expired_after_seven_days()
{
    datalab::application::license::LicenseStoreSnapshot store;
    const auto now = std::chrono::system_clock::now();
    store.first_launch_utc = now - std::chrono::hours(24 * 8);

    datalab::application::license::LicenseService service(
        [&store] { return store; },
        [&store](const datalab::application::license::LicenseStoreSnapshot& snapshot) {
            store = snapshot;
            return true;
        },
        [] {
            return datalab::domain::license::MachineIdentityInput{
                "AA:BB:CC:DD:EE:02", "svc-host"};
        },
        [now] { return now; });

    const auto evaluation = service.evaluate();
    QCOMPARE(
        evaluation.status,
        datalab::domain::license::LicenseGateStatus::Expired);
}

void LicenseServiceTest::import_valid_license_unlocks()
{
    std::uint8_t public_key[datalab::domain::license::kEd25519PublicKeySize];
    std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize];
    make_key_pair(public_key, private_key);

    const datalab::domain::license::MachineIdentityInput identity{
        "AA:BB:CC:DD:EE:03", "svc-host"};
    const auto fingerprint = datalab::domain::license::compute_fingerprint(identity);
    std::string token;
    QVERIFY(datalab::domain::license::build_license_token_from_fingerprint(
                fingerprint, private_key, "2026-09-01T00:00:00.000Z", token)
                .ok);

    datalab::application::license::LicenseStoreSnapshot store;
    const auto now = std::chrono::system_clock::now();
    store.first_launch_utc = now - std::chrono::hours(24 * 30);

    datalab::application::license::LicenseService service(
        [&store] { return store; },
        [&store](const datalab::application::license::LicenseStoreSnapshot& snapshot) {
            store = snapshot;
            return true;
        },
        [identity] { return identity; },
        [now] { return now; },
        [public_key](const std::string& license_token,
                     const datalab::domain::license::FingerprintBytes& expected) {
            return datalab::domain::license::verify_license_token(
                license_token, expected, public_key);
        });

    const auto import_result = service.import_license(token);
    QVERIFY2(import_result.ok, import_result.error_message.c_str());
    const auto evaluation = service.evaluate();
    QCOMPARE(
        evaluation.status,
        datalab::domain::license::LicenseGateStatus::Licensed);
}

QTEST_MAIN(LicenseServiceTest)
#include "license_service_test.moc"
