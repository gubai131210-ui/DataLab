#include "domain/license/license_encoding.h"

#include <cctype>

namespace datalab::domain::license {
namespace {

constexpr char kBase32Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

}  // namespace

std::string bytes_to_hex(const std::uint8_t* data, std::size_t size)
{
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(digits[(data[i] >> 4) & 0x0F]);
        out.push_back(digits[data[i] & 0x0F]);
    }
    return out;
}

bool hex_to_bytes(const std::string& hex, std::vector<std::uint8_t>& out)
{
    std::string cleaned;
    cleaned.reserve(hex.size());
    for (char c : hex) {
        if (std::isxdigit(static_cast<unsigned char>(c)) != 0) {
            cleaned.push_back(c);
        }
    }
    if (cleaned.size() % 2 != 0) {
        return false;
    }
    out.clear();
    out.reserve(cleaned.size() / 2);
    for (std::size_t i = 0; i < cleaned.size(); i += 2) {
        const int hi = hex_value(cleaned[i]);
        const int lo = hex_value(cleaned[i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

std::string base32_encode(const std::uint8_t* data, std::size_t size)
{
    std::string out;
    int buffer = 0;
    int bits_left = 0;
    for (std::size_t i = 0; i < size; ++i) {
        buffer = (buffer << 8) | data[i];
        bits_left += 8;
        while (bits_left >= 5) {
            bits_left -= 5;
            out.push_back(kBase32Alphabet[(buffer >> bits_left) & 0x1F]);
        }
    }
    if (bits_left > 0) {
        out.push_back(kBase32Alphabet[(buffer << (5 - bits_left)) & 0x1F]);
    }
    return out;
}

bool base32_decode(const std::string& encoded, std::vector<std::uint8_t>& out)
{
    int buffer = 0;
    int bits_left = 0;
    out.clear();
    for (char c : encoded) {
        if (c == '-' || c == ' ' || c == '\n' || c == '\r') {
            continue;
        }
        int value = -1;
        if (c >= 'A' && c <= 'Z') {
            value = c - 'A';
        } else if (c >= '2' && c <= '7') {
            value = 26 + (c - '2');
        } else if (c >= 'a' && c <= 'z') {
            value = c - 'a';
        }
        if (value < 0) {
            return false;
        }
        buffer = (buffer << 5) | value;
        bits_left += 5;
        if (bits_left >= 8) {
            bits_left -= 8;
            out.push_back(static_cast<std::uint8_t>((buffer >> bits_left) & 0xFF));
        }
    }
    return !out.empty();
}

std::string base64_encode(const std::uint8_t* data, std::size_t size)
{
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (std::size_t i = 0; i < size; i += 3) {
        const std::uint32_t chunk =
            (static_cast<std::uint32_t>(data[i]) << 16)
            | ((i + 1 < size) ? (static_cast<std::uint32_t>(data[i + 1]) << 8) : 0)
            | ((i + 2 < size) ? static_cast<std::uint32_t>(data[i + 2]) : 0);
        out.push_back(kBase64Alphabet[(chunk >> 18) & 0x3F]);
        out.push_back(kBase64Alphabet[(chunk >> 12) & 0x3F]);
        out.push_back((i + 1 < size) ? kBase64Alphabet[(chunk >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < size) ? kBase64Alphabet[chunk & 0x3F] : '=');
    }
    return out;
}

bool base64_decode(const std::string& encoded, std::vector<std::uint8_t>& out)
{
    auto decode_char = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') {
            return c - 'A';
        }
        if (c >= 'a' && c <= 'z') {
            return c - 'a' + 26;
        }
        if (c >= '0' && c <= '9') {
            return c - '0' + 52;
        }
        if (c == '+') {
            return 62;
        }
        if (c == '/') {
            return 63;
        }
        if (c == '=') {
            return -2;
        }
        return -1;
    };

    out.clear();
    int buffer = 0;
    int bits_left = 0;
    for (char c : encoded) {
        const int value = decode_char(c);
        if (value == -2) {
            break;
        }
        if (value < 0) {
            continue;
        }
        buffer = (buffer << 6) | value;
        bits_left += 6;
        if (bits_left >= 8) {
            bits_left -= 8;
            out.push_back(static_cast<std::uint8_t>((buffer >> bits_left) & 0xFF));
        }
    }
    return !out.empty();
}

std::string format_grouped_code(const std::string& raw, int group_size)
{
    std::string out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (i > 0 && (i % static_cast<std::size_t>(group_size)) == 0) {
            out.push_back('-');
        }
        out.push_back(raw[i]);
    }
    return out;
}

}  // namespace datalab::domain::license
