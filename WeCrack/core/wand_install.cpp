#include "wand_install.h"
#include "fileio.h"
#include "sha256.h"
#include "types.h"
#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <windows.h>
#include <tlhelp32.h>

namespace wc {
namespace {

const std::string kFuseSentinel = "dL7pKGdnNz796PbbjQWNKmHXBZaB9tsX";
// Actual bytes: [{"file":"resources\\app.asar","alg":"SHA256","value":"  (two literal backslashes)
const std::string kHashSlotPrefix =
    "[{\"file\":\"resources\\\\app.asar\",\"alg\":\"SHA256\",\"value\":\"";

long long index_of(const std::vector<uint8_t>& hay, const std::string& needle) {
    if (needle.empty() || hay.size() < needle.size())
        return -1;
    const size_t last = hay.size() - needle.size();
    for (size_t i = 0; i <= last; ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j)
            if (hay[i + j] != (uint8_t)needle[j]) {
                ok = false;
                break;
            }
        if (ok)
            return (long long)i;
    }
    return -1;
}

// Parse "app-12.82.0" -> up to 4 numeric components. Returns false if not an app- dir.
bool parse_version(const std::wstring& folder, std::array<int, 4>& out, std::string& dotted) {
    const std::wstring pfx = L"app-";
    if (folder.size() <= pfx.size() || folder.compare(0, pfx.size(), pfx) != 0)
        return false;
    out = {-1, -1, -1, -1};
    std::wstring rest = folder.substr(pfx.size());
    dotted.clear();
    for (wchar_t c : rest)
        dotted.push_back((char)c);
    int idx = 0;
    std::wstringstream ss(rest);
    std::wstring tok;
    while (std::getline(ss, tok, L'.') && idx < 4) {
        try {
            size_t pos = 0;
            int v = std::stoi(tok, &pos);
            if (pos != tok.size())
                return false;
            out[idx++] = v;
        } catch (...) {
            return false;
        }
    }
    return idx > 0;
}

bool version_greater(const std::array<int, 4>& a, const std::array<int, 4>& b) {
    for (int i = 0; i < 4; ++i) {
        int av = a[i] < 0 ? 0 : a[i], bv = b[i] < 0 ? 0 : b[i];
        if (av != bv)
            return av > bv;
    }
    return false;
}

std::wstring reg_read_string(HKEY root, const wchar_t* subkey, const wchar_t* value) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        return L"";
    wchar_t buf[1024];
    DWORD cb = sizeof(buf);
    DWORD type = 0;
    std::wstring out;
    if (RegQueryValueExW(k, value, nullptr, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ))
        out.assign(buf, cb / sizeof(wchar_t) ? (cb / sizeof(wchar_t)) - 1 : 0);
    RegCloseKey(k);
    // Trim any embedded trailing NUL.
    while (!out.empty() && out.back() == L'\0')
        out.pop_back();
    return out;
}

// Seeked read/write on Wand.exe.
std::vector<uint8_t> read_at(const std::wstring& path, uint64_t offset, size_t len) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("open failed: " + to_utf8(path));
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)offset;
    SetFilePointerEx(f, li, nullptr, FILE_BEGIN);
    std::vector<uint8_t> buf(len);
    DWORD read = 0;
    BOOL ok = ReadFile(f, buf.data(), (DWORD)len, &read, nullptr);
    CloseHandle(f);
    if (!ok || read != len)
        throw std::runtime_error("seeked read short/failed");
    return buf;
}

void write_at(const std::wstring& path, uint64_t offset, const uint8_t* data, size_t len) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("open rw failed: " + to_utf8(path));
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)offset;
    SetFilePointerEx(f, li, nullptr, FILE_BEGIN);
    DWORD wrote = 0;
    BOOL ok = WriteFile(f, data, (DWORD)len, &wrote, nullptr);
    CloseHandle(f);
    if (!ok || wrote != len)
        throw std::runtime_error("seeked write short/failed");
}

bool is_lower_hex(const std::string& s) {
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    return true;
}

} // namespace

std::wstring WandInstall::join(const std::wstring& a, const std::wstring& b) {
    if (a.empty())
        return b;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L"\\" + b;
}

std::wstring WandInstall::auxService() const {
    std::wstring p = join(versionDir_, L"resources");
    p = join(p, L"app.asar.unpacked");
    p = join(p, L"static");
    p = join(p, L"unpacked");
    p = join(p, L"auxiliary");
    p = join(p, L"WandAuxiliaryService.exe");
    return p;
}

std::string WandInstall::rootUtf8() const { return to_utf8(root_); }
std::string WandInstall::versionDirUtf8() const { return to_utf8(versionDir_); }

std::optional<WandInstall> WandInstall::tryLoad(const std::wstring& inPath) {
    std::wstring path = inPath;
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/' || path.back() == L' '))
        path.pop_back();
    if (path.empty())
        return std::nullopt;
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
        return std::nullopt;

    // If pointed at an app-X.Y.Z folder, walk up to the real root.
    {
        size_t slash = path.find_last_of(L"\\/");
        std::wstring base = slash == std::wstring::npos ? path : path.substr(slash + 1);
        if (base.size() > 4 && (base.compare(0, 4, L"app-") == 0 || base.compare(0, 4, L"App-") == 0)) {
            if (slash != std::wstring::npos) {
                std::wstring parent = path.substr(0, slash);
                if (GetFileAttributesW(parent.c_str()) != INVALID_FILE_ATTRIBUTES)
                    path = parent;
            }
        }
    }

    // Find highest app-* subdir containing Wand.exe.
    std::wstring bestDir;
    std::array<int, 4> bestVer{-1, -1, -1, -1};
    std::string bestDotted;
    WIN32_FIND_DATAW fd{};
    std::wstring pattern = join(path, L"app-*");
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                continue;
            std::array<int, 4> ver{};
            std::string dotted;
            if (!parse_version(fd.cFileName, ver, dotted))
                continue;
            std::wstring cand = join(path, fd.cFileName);
            if (!file_exists(join(cand, L"Wand.exe")))
                continue;
            if (bestDir.empty() || version_greater(ver, bestVer)) {
                bestDir = cand;
                bestVer = ver;
                bestDotted = dotted;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (bestDir.empty())
        return std::nullopt;

    std::wstring wandExe = join(bestDir, L"Wand.exe");
    std::vector<uint8_t> raw;
    try {
        raw = read_all_bytes(wandExe);
    } catch (...) {
        return std::nullopt;
    }
    long long fuseIdx = index_of(raw, kFuseSentinel);
    if (fuseIdx < 0)
        return std::nullopt; // not a fuses build — refuse to patch blind
    long long hashIdx = index_of(raw, kHashSlotPrefix);
    if (hashIdx < 0)
        return std::nullopt;

    WandInstall w;
    w.root_ = path;
    w.versionDir_ = bestDir;
    w.version_ = bestDotted;
    w.fuseOffset_ = (uint64_t)fuseIdx + kFuseSentinel.size() + 2 + 4;
    w.hashSlotOffset_ = (uint64_t)hashIdx + kHashSlotPrefix.size();
    return w;
}

WandInstall WandInstall::discover(const std::string& overrideRootUtf8) {
    std::vector<std::string> attempts;

    if (!overrideRootUtf8.empty()) {
        attempts.push_back("config override: " + overrideRootUtf8);
        auto inst = tryLoad(to_wide(overrideRootUtf8));
        if (inst)
            return *inst;
    }

    struct RegCand {
        HKEY root;
        const wchar_t* label;
        const wchar_t* sub;
    };
    const RegCand cands[] = {
        {HKEY_CURRENT_USER, L"HKCU",
         L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wand"},
        {HKEY_LOCAL_MACHINE, L"HKLM",
         L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wand"},
        {HKEY_LOCAL_MACHINE, L"HKLM\\WOW6432Node",
         L"Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Wand"},
    };
    for (const auto& c : cands) {
        attempts.push_back("registry: " + to_utf8(c.label) + "\\" + to_utf8(c.sub) + "\\InstallLocation");
        std::wstring loc = reg_read_string(c.root, c.sub, L"InstallLocation");
        if (!loc.empty()) {
            auto inst = tryLoad(loc);
            if (inst)
                return *inst;
        }
    }

    std::wstring lad = local_appdata();
    for (const wchar_t* name : {L"WeMod", L"Wand"}) {
        std::wstring root = join(lad, name);
        attempts.push_back("default: " + to_utf8(root));
        auto inst = tryLoad(root);
        if (inst)
            return *inst;
    }

    std::string msg = "WeMod / Wand install not found. Sources tried:";
    for (const auto& a : attempts)
        msg += "\n  " + a;
    throw std::runtime_error(msg);
}

uint8_t WandInstall::readFuseByte() const {
    return read_at(wandExe(), fuseOffset_, 1)[0];
}

std::optional<std::string> WandInstall::readStoredHash() const {
    auto buf = read_at(wandExe(), hashSlotOffset_, HashHexLength);
    std::string s((const char*)buf.data(), buf.size());
    if (!is_lower_hex(s))
        return std::nullopt;
    return s;
}

void WandInstall::writeStoredHash(const std::string& hex64) {
    if ((int)hex64.size() != HashHexLength)
        throw std::runtime_error("stored hash must be 64 hex chars");
    if (!is_lower_hex(hex64))
        throw std::runtime_error("stored hash must be lowercase hex");
    write_at(wandExe(), hashSlotOffset_, (const uint8_t*)hex64.data(), HashHexLength);
}

std::string WandInstall::computeAsarHeaderHash(const std::wstring& asarPath) {
    HANDLE f = CreateFileW(asarPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("asar: cannot open");
    uint8_t head[16];
    DWORD read = 0;
    if (!ReadFile(f, head, 16, &read, nullptr) || read != 16) {
        CloseHandle(f);
        throw std::runtime_error("asar too short for header");
    }
    uint32_t jsonLen = head[12] | (head[13] << 8) | (head[14] << 16) | ((uint32_t)head[15] << 24);
    std::vector<uint8_t> json(jsonLen);
    size_t done = 0;
    while (done < jsonLen) {
        DWORD chunk = (DWORD)std::min<size_t>(jsonLen - done, 1u << 20);
        if (!ReadFile(f, json.data() + done, chunk, &read, nullptr) || read == 0) {
            CloseHandle(f);
            throw std::runtime_error("asar truncated inside header");
        }
        done += read;
    }
    CloseHandle(f);
    return sha256_hex(json);
}

void WandInstall::ensureNotRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    std::vector<std::string> hits;
    if (Process32FirstW(snap, &pe)) {
        do {
            std::wstring name = pe.szExeFile;
            std::wstring lower = name;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
            if (lower.rfind(L"wand", 0) == 0 || lower.rfind(L"wemod", 0) == 0)
                hits.push_back(to_utf8(name) + " (pid " + std::to_string(pe.th32ProcessID) + ")");
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (!hits.empty()) {
        std::string msg = "Wand / WeMod is currently running — close it before continuing.";
        for (const auto& h : hits)
            msg += "\n  " + h;
        throw std::runtime_error(msg);
    }
}

} // namespace wc
