#include "domain/license/license_fingerprint.h"
#include "domain/license/license_token.h"

extern "C" {
#include "monocypher.h"
}

#include <QtTest/QtTest>

#include <array>

class LicenseTokenTest final : public QObject {
    Q_OBJECT

private slots:
    void sign_and_verify_roundtrip();
    void tampered_payload_fails();

private:
    static void make_key_pair(
        std::uint8_t public_key[datalab::domain::license::kEd25519PublicKeySize],
        std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize])
    {
        const std::array<std::uint8_t, 32> seed = {
            {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
             17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32}};
        crypto_eddsa_key_pair(private_key, public_key, const_cast<std::uint8_t*>(seed.data()));
    }
};

void LicenseTokenTest::sign_and_verify_roundtrip()
{
    std::uint8_t public_key[datalab::domain::license::kEd25519PublicKeySize];
    std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize];
    make_key_pair(public_key, private_key);

    const auto fingerprint = datalab::domain::license::compute_fingerprint(
        {"AA:BB:CC:DD:EE:FF", "token-host"});
    std::string token;
    const auto signed_result = datalab::domain::license::build_license_token_from_fingerprint(
        fingerprint, private_key, "2026-09-01T00:00:00.000Z", token);
    QVERIFY(signed_result.ok);

    const auto verify_result =
        datalab::domain::license::verify_license_token(token, fingerprint, public_key);
    QVERIFY2(verify_result.ok, verify_result.error_message.c_str());
}

void LicenseTokenTest::tampered_payload_fails()
{
    std::uint8_t public_key[datalab::domain::license::kEd25519PublicKeySize];
    std::uint8_t private_key[datalab::domain::license::kEd25519PrivateKeySize];
    make_key_pair(public_key, private_key);

    const auto fingerprint = datalab::domain::license::compute_fingerprint(
        {"AA:BB:CC:DD:EE:FF", "token-host"});
    std::string token;
    QVERIFY(datalab::domain::license::build_license_token_from_fingerprint(
                fingerprint, private_key, "2026-09-01T00:00:00.000Z", token)
                .ok);
    token.replace(token.size() - 4, 2, "ZZ");

    const auto verify_result =
        datalab::domain::license::verify_license_token(token, fingerprint, public_key);
    QVERIFY(!verify_result.ok);
}

QTEST_MAIN(LicenseTokenTest)
#include "license_token_test.moc"
