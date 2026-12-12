#pragma once

#include "domain/license/license_fingerprint.h"
#include "domain/license/license_types.h"
#include <chrono>
#include <functional>
#include <optional>
#include <string>

namespace datalab::application::license {

using LicenseStoreSnapshot = datalab::domain::license::LicenseStoreSnapshot;

struct LicenseContext {
    datalab::domain::license::MachineIdentityInput identity;
    LicenseStoreSnapshot store;
    std::chrono::system_clock::time_point now_utc;
};

using LicenseStoreReader = std::function<LicenseStoreSnapshot()>;
using LicenseStoreWriter = std::function<bool(const LicenseStoreSnapshot&)>;
using LicenseVerifier = std::function<datalab::domain::license::OperationResult(
    const std::string& license_token,
    const datalab::domain::license::FingerprintBytes& fingerprint)>;

class LicenseService {
public:
    LicenseService(
        LicenseStoreReader read_store,
        LicenseStoreWriter write_store,
        std::function<datalab::domain::license::MachineIdentityInput()> read_identity,
        std::function<std::chrono::system_clock::time_point()> now_utc,
        LicenseVerifier verify_override = {});

    datalab::domain::license::LicenseEvaluation evaluate() const;
    datalab::domain::license::OperationResult import_license(const std::string& license_token);

    std::string request_code() const;
    datalab::domain::license::MachineIdentityInput identity() const;

private:
    LicenseStoreSnapshot ensure_first_launch(LicenseStoreSnapshot snapshot) const;
    bool has_valid_license(const LicenseStoreSnapshot& snapshot) const;
    datalab::domain::license::OperationResult verify_token(
        const std::string& license_token,
        const datalab::domain::license::FingerprintBytes& fingerprint) const;

    LicenseStoreReader read_store_;
    LicenseStoreWriter write_store_;
    std::function<datalab::domain::license::MachineIdentityInput()> read_identity_;
    std::function<std::chrono::system_clock::time_point()> now_utc_;
    LicenseVerifier verify_override_;
};

}  // namespace datalab::application::license
