#include "domain/license/license_fingerprint.h"

#include "domain/license/license_constants.h"
#include "domain/license/license_encoding.h"

extern "C" {
#include "monocypher.h"
}

#include <algorithm>
#include <cctype>
#include <sstream>

namespace datalab::domain::license {
namespace {

constexpr char kRequestPrefix[] = "DLAB-REQ-";

std::string normalize_mac(std::string mac)
{
    std::transform(mac.begin(), mac.end(), mac.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    mac.erase(std::remove(mac.begin(), mac.end(), ':'), mac.end());
    mac.erase(std::remove(mac.begin(), mac.end(), '-'), mac.end());
    return mac;
}

std::string normalize_host(std::string host)
{
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    host.erase(host.begin(), std::find_if(host.begin(), host.end(), not_space));
    host.erase(std::find_if(host.rbegin(), host.rend(), not_space).base(), host.end());
    std::transform(host.begin(), host.end(), host.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return host;
}

}  // namespace

FingerprintBytes compute_fingerprint(const MachineIdentityInput& identity)
{
    const std::string mac = normalize_mac(identity.mac_address);
    const std::string host = normalize_host(identity.host_name);
    const std::string material =
        std::string(kFingerprintSalt) + "|mac=" + mac + "|host=" + host;

    FingerprintBytes out{};
    crypto_blake2b(out.data(), kFingerprintSize,
                   reinterpret_cast<const std::uint8_t*>(material.data()), material.size());
    return out;
}

std::string fingerprint_to_hex(const FingerprintBytes& fingerprint)
{
    return bytes_to_hex(fingerprint.data(), fingerprint.size());
}

OperationResult fingerprint_from_hex(const std::string& hex, FingerprintBytes& out)
{
    std::vector<std::uint8_t> bytes;
    if (!hex_to_bytes(hex, bytes) || bytes.size() != kFingerprintSize) {
        return {false, "指纹格式无效。"};
    }
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return {true, {}};
}

std::string build_request_code(const FingerprintBytes& fingerprint)
{
    const std::string encoded = base32_encode(fingerprint.data(), fingerprint.size());
    return std::string(kRequestPrefix) + format_grouped_code(encoded, 4);
}

OperationResult parse_request_code(const std::string& request_code, FingerprintBytes& out)
{
    std::string trimmed = request_code;
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    trimmed.erase(trimmed.begin(), std::find_if(trimmed.begin(), trimmed.end(), not_space));
    trimmed.erase(std::find_if(trimmed.rbegin(), trimmed.rend(), not_space).base(), trimmed.end());

    if (trimmed.rfind(kRequestPrefix, 0) != 0) {
        return {false, "申请码前缀无效。"};
    }
    const std::string payload = trimmed.substr(std::char_traits<char>::length(kRequestPrefix));
    std::vector<std::uint8_t> bytes;
    if (!base32_decode(payload, bytes) || bytes.size() != kFingerprintSize) {
        return {false, "申请码内容无效。"};
    }
    std::copy(bytes.begin(), bytes.end(), out.begin());
    return {true, {}};
}

}  // namespace datalab::domain::license
