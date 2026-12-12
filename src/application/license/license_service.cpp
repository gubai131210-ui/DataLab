#include "application/license/license_service.h"

#include "domain/license/license_fingerprint.h"
#include "domain/license/license_token.h"

#include <cmath>

namespace datalab::application::license {
namespace {

using namespace datalab::domain::license;

int whole_days_between(
    const std::chrono::system_clock::time_point& from,
    const std::chrono::system_clock::time_point& to)
{
    using Days = std::chrono::duration<int, std::ratio<86400>>;
    return static_cast<int>(std::chrono::duration_cast<Days>(to - from).count());
}

}  // namespace

LicenseService::LicenseService(
    LicenseStoreReader read_store,
    LicenseStoreWriter write_store,
    std::function<MachineIdentityInput()> read_identity,
    std::function<std::chrono::system_clock::time_point()> now_utc,
    LicenseVerifier verify_override)
    : read_store_(std::move(read_store)),
      write_store_(std::move(write_store)),
      read_identity_(std::move(read_identity)),
      now_utc_(std::move(now_utc)),
      verify_override_(std::move(verify_override))
{
}

OperationResult LicenseService::verify_token(
    const std::string& license_token,
    const FingerprintBytes& fingerprint) const
{
    if (verify_override_) {
        return verify_override_(license_token, fingerprint);
    }
    return verify_license_token(license_token, fingerprint);
}

LicenseStoreSnapshot LicenseService::ensure_first_launch(LicenseStoreSnapshot snapshot) const
{
    if (snapshot.first_launch_utc.has_value()) {
        return snapshot;
    }
    snapshot.first_launch_utc = now_utc_();
    write_store_(snapshot);
    return snapshot;
}

bool LicenseService::has_valid_license(const LicenseStoreSnapshot& snapshot) const
{
    if (snapshot.license_blob.empty()) {
        return false;
    }
    const FingerprintBytes fingerprint = compute_fingerprint(read_identity_());
    const OperationResult verified = verify_token(snapshot.license_blob, fingerprint);
    return verified.ok;
}

LicenseEvaluation LicenseService::evaluate() const
{
    LicenseStoreSnapshot snapshot = ensure_first_launch(read_store_());
    if (has_valid_license(snapshot)) {
        return {LicenseGateStatus::Licensed, 0};
    }

    if (!snapshot.first_launch_utc.has_value()) {
        return {LicenseGateStatus::Trial, kTrialDays};
    }

    const int elapsed_days = whole_days_between(*snapshot.first_launch_utc, now_utc_());
    const int days_left = kTrialDays - elapsed_days;
    if (days_left > 0) {
        return {LicenseGateStatus::Trial, days_left};
    }
    return {LicenseGateStatus::Expired, 0};
}

OperationResult LicenseService::import_license(const std::string& license_token)
{
    const FingerprintBytes fingerprint = compute_fingerprint(read_identity_());
    OperationResult verified = verify_token(license_token, fingerprint);
    if (!verified.ok) {
        return verified;
    }

    LicenseStoreSnapshot snapshot = ensure_first_launch(read_store_());
    snapshot.license_blob = license_token;
    if (!write_store_(snapshot)) {
        return {false, "无法保存授权信息。"};
    }
    return {true, {}};
}

std::string LicenseService::request_code() const
{
    return build_request_code(compute_fingerprint(read_identity_()));
}

MachineIdentityInput LicenseService::identity() const
{
    return read_identity_();
}

}  // namespace datalab::application::license
