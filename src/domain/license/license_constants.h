#pragma once

namespace datalab::domain::license {

// Stable license protocol identifiers — do NOT tie to application release version.
// Changing these breaks existing request codes and issued licenses.
constexpr int kLicensePayloadFormatVersion = 1;
constexpr char kFingerprintSalt[] = "DataLab-License-v1";

}  // namespace datalab::domain::license
