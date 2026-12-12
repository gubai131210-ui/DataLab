#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>

namespace datalab::domain::license {

constexpr int kTrialDays = 7;
constexpr std::size_t kFingerprintSize = 32;
constexpr std::size_t kEd25519PublicKeySize = 32;
constexpr std::size_t kEd25519PrivateKeySize = 64;
constexpr std::size_t kEd25519SignatureSize = 64;

struct LicenseStoreSnapshot {
    std::optional<std::chrono::system_clock::time_point> first_launch_utc;
    std::string license_blob;
};

struct MachineIdentityInput {
    std::string mac_address;
    std::string host_name;
};

enum class LicenseGateStatus {
    Licensed,
    Trial,
    Expired,
};

struct LicenseEvaluation {
    LicenseGateStatus status = LicenseGateStatus::Expired;
    int trial_days_left = 0;
};

struct LicensePayload {
    int version = 1;
    std::string fingerprint_hex;
    bool permanent = true;
    std::string issued_at;
};

struct OperationResult {
    bool ok = false;
    std::string error_message;
};

}  // namespace datalab::domain::license
