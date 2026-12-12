#include "domain/license/license_token.h"

#include "domain/license/license_constants.h"
#include "domain/license/license_encoding.h"
#include "domain/license/license_fingerprint.h"

extern "C" {
#include "monocypher.h"
}

#include <algorithm>
#include <cctype>
#include <sstream>

namespace datalab::domain::license {
namespace {

std::string json_escape(const std::string& value)
{
    std::string out;
    out.reserve(value.size() + 8);
    for (char c : value) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        default:
            out.push_back(c);
            break;
        }
    }
    return out;
}

bool extract_json_string(const std::string& json, const std::string& key, std::string& out)
{
    const std::string needle = "\"" + key + "\":\"";
    const std::size_t start = json.find(needle);
    if (start == std::string::npos) {
        return false;
    }
    std::size_t pos = start + needle.size();
    out.clear();
    while (pos < json.size()) {
        const char c = json[pos++];
        if (c == '"') {
            return true;
        }
        if (c == '\\' && pos < json.size()) {
            out.push_back(json[pos++]);
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool extract_json_bool(const std::string& json, const std::string& key, bool& out)
{
    const std::string needle = "\"" + key + "\":";
    const std::size_t start = json.find(needle);
    if (start == std::string::npos) {
        return false;
    }
    const std::size_t pos = start + needle.size();
    if (json.compare(pos, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (json.compare(pos, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

bool extract_json_int(const std::string& json, const std::string& key, int& out)
{
    const std::string needle = "\"" + key + "\":";
    const std::size_t start = json.find(needle);
    if (start == std::string::npos) {
        return false;
    }
    std::size_t pos = start + needle.size();
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
        ++pos;
    }
    int value = 0;
    bool negative = false;
    if (pos < json.size() && json[pos] == '-') {
        negative = true;
        ++pos;
    }
    if (pos >= json.size() || !std::isdigit(static_cast<unsigned char>(json[pos]))) {
        return false;
    }
    while (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos])) != 0) {
        value = value * 10 + (json[pos] - '0');
        ++pos;
    }
    out = negative ? -value : value;
    return true;
}

OperationResult parse_license_body(
    const std::string& license_token,
    std::string& payload_json,
    std::vector<std::uint8_t>& signature)
{
    std::string trimmed = license_token;
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    trimmed.erase(trimmed.begin(), std::find_if(trimmed.begin(), trimmed.end(), not_space));
    trimmed.erase(std::find_if(trimmed.rbegin(), trimmed.rend(), not_space).base(), trimmed.end());

    if (trimmed.rfind(kLicensePrefix, 0) != 0) {
        return {false, "授权码前缀无效。"};
    }
    const std::size_t prefix_len = std::char_traits<char>::length(kLicensePrefix);
    const std::size_t dot = trimmed.find('.', prefix_len);
    if (dot == std::string::npos) {
        return {false, "授权码格式无效。"};
    }
    const std::string payload_b64 = trimmed.substr(prefix_len, dot - prefix_len);
    const std::string signature_b64 = trimmed.substr(dot + 1);
    std::vector<std::uint8_t> payload_bytes;
    if (!base64_decode(payload_b64, payload_bytes)) {
        return {false, "授权码 payload 无效。"};
    }
    if (!base64_decode(signature_b64, signature) || signature.size() != kEd25519SignatureSize) {
        return {false, "授权码签名无效。"};
    }
    payload_json.assign(payload_bytes.begin(), payload_bytes.end());
    return {true, {}};
}

}  // namespace

std::string serialize_payload_json(const LicensePayload& payload)
{
    std::ostringstream stream;
    stream << "{"
           << "\"v\":" << payload.version << ","
           << "\"fp\":\"" << json_escape(payload.fingerprint_hex) << "\","
           << "\"perm\":" << (payload.permanent ? "true" : "false") << ","
           << "\"iat\":\"" << json_escape(payload.issued_at) << "\""
           << "}";
    return stream.str();
}

OperationResult parse_payload_json(const std::string& json, LicensePayload& out)
{
    LicensePayload payload;
    if (!extract_json_int(json, "v", payload.version)) {
        return {false, "授权 payload 缺少版本号。"};
    }
    if (!extract_json_string(json, "fp", payload.fingerprint_hex)) {
        return {false, "授权 payload 缺少指纹。"};
    }
    if (!extract_json_bool(json, "perm", payload.permanent)) {
        return {false, "授权 payload 缺少 perm 字段。"};
    }
    if (!extract_json_string(json, "iat", payload.issued_at)) {
        return {false, "授权 payload 缺少签发时间。"};
    }
    out = payload;
    return {true, {}};
}

OperationResult verify_license_token(
    const std::string& license_token,
    const FingerprintBytes& expected_fingerprint,
    const std::uint8_t public_key[kEd25519PublicKeySize])
{
    std::string payload_json;
    std::vector<std::uint8_t> signature;
    OperationResult parsed = parse_license_body(license_token, payload_json, signature);
    if (!parsed.ok) {
        return parsed;
    }

    LicensePayload payload;
    OperationResult payload_result = parse_payload_json(payload_json, payload);
    if (!payload_result.ok) {
        return payload_result;
    }
    // v = license payload format version, NOT application release version.
    if (payload.version != kLicensePayloadFormatVersion || !payload.permanent) {
        return {false, "授权版本或类型不受支持。"};
    }

    FingerprintBytes payload_fingerprint;
    OperationResult fp_result = fingerprint_from_hex(payload.fingerprint_hex, payload_fingerprint);
    if (!fp_result.ok) {
        return fp_result;
    }
    if (payload_fingerprint != expected_fingerprint) {
        return {false, "授权码与当前机器不匹配。"};
    }

    if (crypto_eddsa_check(
            signature.data(),
            public_key,
            reinterpret_cast<const std::uint8_t*>(payload_json.data()),
            payload_json.size())
        != 0) {
        return {false, "授权码签名校验失败。"};
    }
    return {true, {}};
}

OperationResult sign_license_token(
    const LicensePayload& payload,
    const std::uint8_t private_key[kEd25519PrivateKeySize],
    std::string& license_token_out)
{
    const std::string payload_json = serialize_payload_json(payload);
    std::uint8_t signature[kEd25519SignatureSize];
    crypto_eddsa_sign(
        signature,
        private_key,
        reinterpret_cast<const std::uint8_t*>(payload_json.data()),
        payload_json.size());

    license_token_out = std::string(kLicensePrefix)
        + base64_encode(reinterpret_cast<const std::uint8_t*>(payload_json.data()), payload_json.size())
        + '.'
        + base64_encode(signature, kEd25519SignatureSize);
    return {true, {}};
}

OperationResult build_license_token_from_fingerprint(
    const FingerprintBytes& fingerprint,
    const std::uint8_t private_key[kEd25519PrivateKeySize],
    const std::string& issued_at,
    std::string& license_token_out)
{
    LicensePayload payload;
    payload.version = kLicensePayloadFormatVersion;
    payload.fingerprint_hex = fingerprint_to_hex(fingerprint);
    payload.permanent = true;
    payload.issued_at = issued_at;
    return sign_license_token(payload, private_key, license_token_out);
}

}  // namespace datalab::domain::license
