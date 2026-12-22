// XMLHttpRequest, on the thread that waits for the answer. The browser follows redirects by itself.
#include "net/http.h"
#include "net/server.h"
#include <cstdlib>
#include <emscripten.h>
#include <mutex>
#include <set>

EM_JS(int, web_get, (const char* url, const char* headers, int limit, char** error, uint8_t** body, int* size), {
    var fail = function(text) { var n = lengthBytesUTF8(text) + 1, p = _malloc(n); stringToUTF8(text, p, n); HEAPU32[error >> 2] = p; return 0; };
    try {
        var x = new XMLHttpRequest();
        x.open("GET", UTF8ToString(url), false);
        x.responseType = "arraybuffer";
        UTF8ToString(headers).split("\n").forEach(function(line) { var at = line.indexOf(": "); if (at > 0) x.setRequestHeader(line.slice(0, at), line.slice(at + 2)); });
        x.send();
        var data = new Uint8Array(x.response || new ArrayBuffer(0));
        if (!x.status) return fail("Could not reach the server");
        if (data.length > limit) return fail("The answer is too long");
        var p = _malloc(data.length + 1);
        HEAPU8.set(data, p);
        HEAPU32[body >> 2] = p;
        HEAP32[size >> 2] = data.length;
        return x.status;
    } catch (e) { return fail("Could not reach the server"); }
});

namespace net {
namespace {
std::string client;
std::mutex lock;
std::set<std::string> strict; // servers whose rules for web pages do not allow our header

Response ask(const std::string& url, const std::string& lines, size_t limit) {
    char* error = nullptr;
    uint8_t* body = nullptr;
    int size = 0;
    Response r;
    r.status = web_get(url.c_str(), lines.c_str(), int(limit), &error, &body, &size);
    if (error) r.error = error;
    if (body) r.body.assign(body, body + size);
    std::free(error);
    std::free(body);
    return r;
}
}

void runsOn(const char* system) { client = "ChipPlayer/" CHIPPLAYER_VERSION " (" + std::string(system) + ")"; }

// A browser keeps its own User-Agent, so the player's name goes into a header beside it.
Response get(const std::string& url, const Headers& headers, size_t limit, const std::atomic<bool>&) {
    std::string lines;
    for (const auto& [name, value] : headers) lines += name + ": " + value + "\n";
    const auto origin = originOf(url);
    bool plain;
    { std::lock_guard<std::mutex> guard(lock); plain = strict.count(origin) != 0; }
    if (plain) return ask(url, lines, limit);
    auto r = ask(url, "X-ChipPlayer-Client: " + client + "\n" + lines, limit);
    if (r.status) return r;
    r = ask(url, lines, limit);
    if (r.status) { std::lock_guard<std::mutex> guard(lock); strict.insert(origin); }
    return r;
}
}
