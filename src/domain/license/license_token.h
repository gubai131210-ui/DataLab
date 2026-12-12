#pragma once

#include "domain/license/license_fingerprint.h"
#include "domain/license/license_public_key.h"
#include "domain/license/license_types.h"

#include <array>
#include <string>

namespace datalab::domain::license {

constexpr char kLicensePrefix[] = "DLAB-LIC-";

std::string serialize_payload_json(const LicensePayload& payload);
OperationResult parse_payload_json(const std::string& json, LicensePayload& out);

OperationResult verify_license_token(
    const std::string& license_token,
    const FingerprintBytes& expected_fingerprint,
    const std::uint8_t public_key[kEd25519PublicKeySize] = kLicensePublicKey);

OperationResult sign_license_token(
    const LicensePayload& payload,
    const std::uint8_t private_key[kEd25519PrivateKeySize],
    std::string& license_token_out);

OperationResult build_license_token_from_fingerprint(
    const FingerprintBytes& fingerprint,
    const std::uint8_t private_key[kEd25519PrivateKeySize],
    const std::string& issued_at,
    std::string& license_token_out);

}  // namespace datalab::domain::license
