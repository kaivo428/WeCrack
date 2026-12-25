#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace wc {
// Lowercase-hex SHA256 via Windows CNG (bcrypt). Throw std::runtime_error on failure.
std::string sha256_hex(const uint8_t* data, size_t len);
std::string sha256_hex(const std::vector<uint8_t>& data);
std::string sha256_hex_file(const std::wstring& path); // streaming, bounded memory
} // namespace wc
