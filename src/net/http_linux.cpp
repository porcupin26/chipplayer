// libcurl, found when it is first needed, so the player starts on systems without it.
#include "net/http.h"
#include <dlfcn.h>
#include <type_traits>

namespace net {
namespace {
struct Curl {
    void* (*init)() = nullptr;
    int (*setopt)(void*, int, ...) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*getinfo)(void*, int, ...) = nullptr;
    void (*cleanup)(void*) = nullptr;
    const char* (*strerror)(int) = nullptr;
    void* (*append)(void*, const char*) = nullptr;
    void (*freeList)(void*) = nullptr;
    bool ready = false;
    Curl() {
        void* lib = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"}) if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) return;
        const auto load = [&](auto& f, const char* name) { f = reinterpret_cast<std::decay_t<decltype(f)>>(dlsym(lib, name)); return f != nullptr; };
        int (*global)(long) = nullptr;
        ready = load(global, "curl_global_init") && load(init, "curl_easy_init") && load(setopt, "curl_easy_setopt") && load(perform, "curl_easy_perform") &&
                load(getinfo, "curl_easy_getinfo") && load(cleanup, "curl_easy_cleanup") && load(strerror, "curl_easy_strerror") &&
                load(append, "curl_slist_append") && load(freeList, "curl_slist_free_all") && global(3) == 0;
    }
};
// From curl/curl.h. These numbers are part of its ABI.
enum { WriteData = 10001, Url = 10002, HttpHeader = 10023, XferInfoData = 10057, UserAgent = 10018, AcceptEncoding = 10102, ProtocolsText = 10318,
       NoProgress = 43, FollowLocation = 52, ConnectTimeout = 78, NoSignal = 99, LowSpeedLimit = 19, LowSpeedTime = 20,
       WriteFunction = 20011, XferInfoFunction = 20219, ResponseCode = 0x200002, RedirectUrl = 0x10001f };

struct Transfer { Response* response; size_t limit; const std::atomic<bool>* cancel; bool tooLong; };
size_t onData(char* data, size_t size, size_t count, void* p) {
    auto& t = *static_cast<Transfer*>(p);
    const size_t n = size * count;
    if (t.response->body.size() + n > t.limit) { t.tooLong = true; return 0; }
    t.response->body.insert(t.response->body.end(), data, data + n);
    return n;
}
int onProgress(void* p, long long, long long, long long, long long) { return static_cast<Transfer*>(p)->cancel->load(); }
}

Response get(const std::string& url, const Headers& headers, size_t limit, const std::atomic<bool>& cancel) {
    static const Curl curl;
    Response r;
    if (!curl.ready) { r.error = "libcurl is not installed"; return r; }
    void* c = curl.init();
    if (!c) { r.error = "libcurl does not start"; return r; }
    Transfer t{&r, limit, &cancel, false};
    void* list = nullptr;
    for (const auto& [name, value] : headers) list = curl.append(list, (name + ": " + value).c_str());
    curl.setopt(c, Url, url.c_str());
    curl.setopt(c, HttpHeader, list);
    curl.setopt(c, UserAgent, "ChipPlayer/" CHIPPLAYER_VERSION);
    curl.setopt(c, AcceptEncoding, "");
    curl.setopt(c, ProtocolsText, "http,https"); // server.cpp has checked it too, for versions that do not know this option
    curl.setopt(c, FollowLocation, 0L);
    curl.setopt(c, NoSignal, 1L);
    curl.setopt(c, ConnectTimeout, 15L);
    curl.setopt(c, LowSpeedLimit, 1L);
    curl.setopt(c, LowSpeedTime, 30L);
    curl.setopt(c, WriteFunction, onData);
    curl.setopt(c, WriteData, &t);
    curl.setopt(c, NoProgress, 0L);
    curl.setopt(c, XferInfoFunction, onProgress);
    curl.setopt(c, XferInfoData, &t);
    const int result = curl.perform(c);
    long status = 0;
    curl.getinfo(c, ResponseCode, &status);
    if (const char* to = nullptr; result == 0 && curl.getinfo(c, RedirectUrl, &to) == 0 && to) r.redirect = to;
    if (result == 0) r.status = int(status);
    else r.error = t.tooLong ? "The answer is too long" : curl.strerror(result);
    curl.cleanup(c);
    curl.freeList(list);
    return r;
}
}
