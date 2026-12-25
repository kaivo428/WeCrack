#include "fileio.h"
#include "types.h"
#include <algorithm>
#include <stdexcept>
#include <windows.h>
#include <shlobj.h>

namespace wc {

bool file_exists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

uint64_t file_size(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d))
        return 0;
    return (uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
}

std::vector<uint8_t> read_all_bytes(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("cannot open file: " + to_utf8(path));
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f, &sz)) {
        CloseHandle(f);
        throw std::runtime_error("cannot size file: " + to_utf8(path));
    }
    std::vector<uint8_t> out((size_t)sz.QuadPart);
    size_t done = 0;
    while (done < out.size()) {
        DWORD chunk = (DWORD)std::min<size_t>(out.size() - done, 1u << 24);
        DWORD read = 0;
        if (!ReadFile(f, out.data() + done, chunk, &read, nullptr) || read == 0) {
            CloseHandle(f);
            throw std::runtime_error("read failed: " + to_utf8(path));
        }
        done += read;
    }
    CloseHandle(f);
    return out;
}

void write_all_bytes(const std::wstring& path, const uint8_t* data, size_t len) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("cannot create file: " + to_utf8(path));
    size_t done = 0;
    while (done < len) {
        DWORD chunk = (DWORD)std::min<size_t>(len - done, 1u << 24);
        DWORD wrote = 0;
        if (!WriteFile(f, data + done, chunk, &wrote, nullptr) || wrote == 0) {
            CloseHandle(f);
            throw std::runtime_error("write failed: " + to_utf8(path));
        }
        done += wrote;
    }
    CloseHandle(f);
}

void write_all_bytes(const std::wstring& path, const std::vector<uint8_t>& data) {
    write_all_bytes(path, data.data(), data.size());
}

void copy_file(const std::wstring& from, const std::wstring& to, bool overwrite) {
    if (!CopyFileW(from.c_str(), to.c_str(), overwrite ? FALSE : TRUE))
        throw std::runtime_error("copy failed: " + to_utf8(from) + " -> " + to_utf8(to));
}

void move_file(const std::wstring& from, const std::wstring& to, bool overwrite) {
    DWORD flags = MOVEFILE_COPY_ALLOWED | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(from.c_str(), to.c_str(), flags))
        throw std::runtime_error("move failed: " + to_utf8(from) + " -> " + to_utf8(to));
}

std::wstring local_appdata() {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) {
        std::wstring s(p);
        CoTaskMemFree(p);
        return s;
    }
    wchar_t buf[MAX_PATH];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH))
        return buf;
    return L"";
}

void ensure_dir(const std::wstring& dir) {
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

} // namespace wc
