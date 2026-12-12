#pragma once

#include "domain/license/license_types.h"

#include <array>
#include <cstdint>
#include <string>

namespace datalab::domain::license {

using FingerprintBytes = std::array<std::uint8_t, kFingerprintSize>;

FingerprintBytes compute_fingerprint(const MachineIdentityInput& identity);
std::string fingerprint_to_hex(const FingerprintBytes& fingerprint);

OperationResult fingerprint_from_hex(const std::string& hex, FingerprintBytes& out);

std::string build_request_code(const FingerprintBytes& fingerprint);
OperationResult parse_request_code(const std::string& request_code, FingerprintBytes& out);

}  // namespace datalab::domain::license
