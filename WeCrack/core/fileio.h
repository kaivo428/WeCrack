#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace wc {
bool file_exists(const std::wstring& path);
uint64_t file_size(const std::wstring& path);          // 0 if missing
std::vector<uint8_t> read_all_bytes(const std::wstring& path); // throws on failure
void write_all_bytes(const std::wstring& path, const uint8_t* data, size_t len); // create/truncate
void write_all_bytes(const std::wstring& path, const std::vector<uint8_t>& data);
void copy_file(const std::wstring& from, const std::wstring& to, bool overwrite); // throws
void move_file(const std::wstring& from, const std::wstring& to, bool overwrite); // throws
std::wstring local_appdata();                            // %LocalAppData%
void ensure_dir(const std::wstring& dir);                // mkdir -p
} // namespace wc
