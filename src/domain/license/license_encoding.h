#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace datalab::domain::license {

std::string bytes_to_hex(const std::uint8_t* data, std::size_t size);
bool hex_to_bytes(const std::string& hex, std::vector<std::uint8_t>& out);

std::string base32_encode(const std::uint8_t* data, std::size_t size);
bool base32_decode(const std::string& encoded, std::vector<std::uint8_t>& out);

std::string base64_encode(const std::uint8_t* data, std::size_t size);
bool base64_decode(const std::string& encoded, std::vector<std::uint8_t>& out);

std::string format_grouped_code(const std::string& raw, int group_size);

}  // namespace datalab::domain::license
