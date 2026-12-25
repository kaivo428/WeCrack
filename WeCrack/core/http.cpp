#include "http.h"
#include "types.h"
#include <windows.h>
#include <winhttp.h>

namespace wc {
namespace {
struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h)
            WinHttpCloseHandle(h);
    }
};
} // namespace

HttpResult http_get(const std::string& url, int timeoutMs) {
    HttpResult r;
    std::wstring wurl = to_wide(url);

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{}, path[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2047;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        r.error = "bad URL";
        return r;
    }
    bool https = uc.nScheme == INTERNET_SCHEME_HTTPS;

    Handle session;
    session.h = WinHttpOpen(L"WeCrack-Updater/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) {
        r.error = "WinHttpOpen failed";
        return r;
    }
    WinHttpSetTimeouts(session.h, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    Handle connect;
    connect.h = WinHttpConnect(session.h, host, uc.nPort, 0);
    if (!connect.h) {
        r.error = "WinHttpConnect failed";
        return r;
    }

    Handle req;
    req.h = WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0);
    if (!req.h) {
        r.error = "WinHttpOpenRequest failed";
        return r;
    }

    if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req.h, nullptr)) {
        r.error = "request failed (offline?)";
        return r;
    }

    DWORD code = 0, len = sizeof(code);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code,
                        &len, nullptr);
    r.status = (int)code;

    std::string body;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail) || avail == 0)
            break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(req.h, chunk.data(), avail, &read) || read == 0)
            break;
        body.append(chunk.data(), read);
        if (body.size() > 8u * 1024 * 1024) // sanity cap
            break;
    }
    r.body = std::move(body);
    r.ok = (r.status == 200);
    if (!r.ok && r.error.empty())
        r.error = "HTTP " + std::to_string(r.status);
    return r;
}

} // namespace wc
