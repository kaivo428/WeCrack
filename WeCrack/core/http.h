#pragma once
#include <string>

namespace wc {
struct HttpResult {
    bool ok = false;     // transport succeeded AND status==200
    int status = 0;
    std::string body;
    std::string error;
};
// HTTPS GET of a full https:// URL. Generic User-Agent, no personal data. Short timeouts.
HttpResult http_get(const std::string& url, int timeoutMs = 8000);
} // namespace wc
