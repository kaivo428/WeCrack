#include "types.h"
#include <cstdio>
#include <windows.h>

namespace wc {

std::string human_size(uint64_t bytes) {
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = double(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        ++u;
    }
    char buf[64];
    if (u == 0)
        std::snprintf(buf, sizeof(buf), "%llu %s", (unsigned long long)bytes, units[u]);
    else
        std::snprintf(buf, sizeof(buf), "%.1f %s", v, units[u]);
    return buf;
}

std::string grouped(uint64_t n) {
    std::string s = std::to_string(n);
    std::string out;
    int count = 0;
    for (auto it = s.rbegin(); it != s.rend(); ++it) {
        if (count && count % 3 == 0)
            out.push_back(',');
        out.push_back(*it);
        ++count;
    }
    return std::string(out.rbegin(), out.rend());
}

std::string short_hash(const std::string& h) {
    if (h.size() >= 16)
        return h.substr(0, 16) + "...";
    return h;
}

std::string short_path(const std::string& fullPath) {
    // Split into segments on either separator.
    std::vector<std::string> seg;
    std::string cur;
    for (char c : fullPath) {
        if (c == '\\' || c == '/') {
            if (!cur.empty()) {
                seg.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty())
        seg.push_back(cur);
    if (seg.empty())
        return fullPath;

    auto iequals = [](const std::string& a, const char* b) {
        size_t n = std::char_traits<char>::length(b);
        if (a.size() != n)
            return false;
        for (size_t i = 0; i < n; ++i) {
            char x = a[i], y = b[i];
            if (x >= 'A' && x <= 'Z')
                x = (char)(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z')
                y = (char)(y - 'A' + 'a');
            if (x != y)
                return false;
        }
        return true;
    };

    // Prefer to anchor at the install folder itself ("Wand" / "WeMod") and keep it onward.
    size_t start = 0;
    bool anchored = false;
    for (size_t i = seg.size(); i-- > 0;) {
        if (iequals(seg[i], "Wand") || iequals(seg[i], "WeMod")) {
            start = i;
            anchored = true;
            break;
        }
    }
    if (!anchored) {
        // No install folder in the path — at least drop the user-profile prefix
        // (Users\<name>) so no username leaks; otherwise keep the last two segments.
        for (size_t i = 0; i < seg.size(); ++i) {
            if (iequals(seg[i], "Users") && i + 2 <= seg.size()) {
                start = i + 2;
                anchored = true;
                break;
            }
        }
        if (!anchored)
            start = seg.size() > 2 ? seg.size() - 2 : 0;
    }

    std::string out;
    for (size_t i = start; i < seg.size(); ++i) {
        if (i > start)
            out.push_back('\\');
        out += seg[i];
    }
    return out;
}

std::string to_utf8(const std::wstring& w) {
    if (w.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring to_wide(const std::string& s) {
    if (s.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

} // namespace wc
