// One HTTP GET, done by what the system brings along: libcurl, WinHTTP, NSURLSession or HttpURLConnection. So
// certificates, proxies and encryption are the system's own.
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace net {
struct Response {
    int status = 0;                 // 0 when nothing came back; `error` says why
    std::vector<uint8_t> body;
    std::string redirect;           // where the answer sends us instead
    std::string error;
};
using Headers = std::vector<std::pair<std::string, std::string>>;

// Waits for the answer. Does not follow redirects: server.cpp does, since the token must not go to another host.
// Fails beyond `limit` bytes.
Response get(const std::string& url, const Headers&, size_t limit, const std::atomic<bool>& cancel);
}
