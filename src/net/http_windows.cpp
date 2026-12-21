#include "net/http.h"
#include <windows.h>
#include <winhttp.h>

namespace net {
namespace {
std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
std::string narrow(const std::wstring& w) {
    std::string s(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), int(s.size()), nullptr, nullptr);
    return s;
}
struct Handle {
    HINTERNET h;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    explicit operator bool() const { return h != nullptr; }
};
std::string reason() {
    switch (const DWORD code = GetLastError()) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "The server's name is not known";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "Could not connect to the server";
    case ERROR_WINHTTP_TIMEOUT: return "The server does not answer";
    case ERROR_WINHTTP_SECURE_FAILURE: return "The server's certificate is not valid";
    default: return "Network error " + std::to_string(code);
    }
}
}

Response get(const std::string& url, const Headers& headers, size_t limit, const std::atomic<bool>& cancel) {
    Response r;
    const auto address = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts)) { r.error = "The address is not valid"; return r; }
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength), path(parts.lpszUrlPath, parts.dwUrlPathLength + parts.dwExtraInfoLength);
    const Handle session{WinHttpOpen(wide("ChipPlayer/" CHIPPLAYER_VERSION).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) { r.error = reason(); return r; }
    WinHttpSetTimeouts(session.h, 15000, 15000, 30000, 30000);
    const Handle connection{WinHttpConnect(session.h, host.c_str(), parts.nPort, 0)};
    if (!connection) { r.error = reason(); return r; }
    const Handle request{WinHttpOpenRequest(connection.h, L"GET", path.empty() ? L"/" : path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!request) { r.error = reason(); return r; }
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER, unpack = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    WinHttpSetOption(request.h, WINHTTP_OPTION_DECOMPRESSION, &unpack, sizeof unpack);
    for (const auto& [name, value] : headers) WinHttpAddRequestHeaders(request.h, wide(name + ": " + value).c_str(), DWORD(-1), WINHTTP_ADDREQ_FLAG_ADD);
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) { r.error = reason(); return r; }
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    size = 0;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && size) {
        std::wstring to(size / sizeof(wchar_t), L'\0');
        if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, to.data(), &size, WINHTTP_NO_HEADER_INDEX)) { to.resize(size / sizeof(wchar_t)); r.redirect = narrow(to); }
    }
    std::vector<uint8_t> part(65536);
    for (DWORD got = 0;;) {
        if (cancel) { r.error = "Cancelled"; return r; }
        if (!WinHttpReadData(request.h, part.data(), DWORD(part.size()), &got)) { r.error = reason(); return r; }
        if (!got) break;
        if (r.body.size() + got > limit) { r.error = "The answer is too long"; return r; }
        r.body.insert(r.body.end(), part.begin(), part.begin() + got);
    }
    r.status = int(status);
    return r;
}
}
