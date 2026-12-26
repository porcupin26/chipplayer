#include "net/server.h"
#include "core/files.h"
#include "core/json.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace net {
namespace {
constexpr size_t longestAnswer = 8 << 20, longestFile = 32 << 20, mostFiles = 64, mostEntries = 10000;

bool web(const std::string& url) {
    const auto start = core::lower(url.substr(0, 8));
    return !start.compare(0, 7, "http://") || start == "https://";
}

// Follows redirects. The token goes only to the server it was given for.
Response load(std::string url, const std::string& base, const std::string& token, size_t limit, const std::atomic<bool>& cancel) {
    for (int hops = 0; hops < 6; ++hops) {
        Headers headers;
        if (!token.empty() && originOf(url) == originOf(base)) headers.push_back({"Authorization", "Bearer " + token});
        auto r = get(url, headers, limit, cancel);
        if (r.status < 300 || r.status >= 400) return r;
        const auto to = r.redirect.empty() ? "" : resolve(url, r.redirect);
        if (to.empty()) { r.status = 0; r.error = "The server redirects to nowhere"; return r; }
        const bool secure = !core::lower(url.substr(0, 8)).compare(0, 8, "https://");
        if (secure && core::lower(to.substr(0, 8)) != "https://") return {0, {}, "", "The server redirects to an address without encryption"};
        url = to;
    }
    return {0, {}, "", "The server redirects too often"};
}

std::string trouble(const Response& r) { // empty when all is well
    if (!r.status) return r.error.empty() ? "No answer from the server" : r.error;
    if (r.status >= 200 && r.status < 300) return {};
    core::Json j;
    std::string said;
    if (core::Json::parse(std::string(r.body.begin(), r.body.end()), j)) said = core::cleanUtf8(j["error"]["message"].text());
    if (!said.empty()) return said.substr(0, 200);
    if (r.status == 401 || r.status == 403) return "The server wants a valid token";
    return "The server answers with HTTP " + std::to_string(r.status);
}
}

std::string originOf(const std::string& url) {
    const auto start = url.find("://");
    if (start == std::string::npos) return {};
    auto origin = core::lower(url.substr(0, std::min(url.find_first_of("/?#", start + 3), url.size())));
    if (const auto at = origin.rfind('@'); at != std::string::npos && at > start) origin.erase(start + 3, at - start - 2);
    const bool secure = !origin.compare(0, 5, "https");
    const std::string usual = secure ? ":443" : ":80";
    if (origin.size() > usual.size() && !origin.compare(origin.size() - usual.size(), usual.size(), usual)) origin.resize(origin.size() - usual.size());
    return origin;
}

std::string normalBase(const std::string& typed) {
    std::string s;
    for (char c : typed) if (static_cast<unsigned char>(c) > 32) s += c;
    if (s.empty()) return {};
    if (s.find("://") == std::string::npos) s = "https://" + s;
    if (!web(s)) return {};
    s = s.substr(0, s.find_first_of("?#"));
    while (!s.empty() && s.back() == '/') s.pop_back();
    const auto host = s.find("://");
    return host == std::string::npos || host + 3 >= s.size() || s[host + 3] == '/' || s[host + 3] == ':' ? std::string() : s;
}

std::string resolve(const std::string& base, const std::string& link) {
    for (char c : link) if (static_cast<unsigned char>(c) <= 32 || c == '\\') return {};
    if (link.empty()) return {};
    if (web(link)) return link;
    const auto colon = link.find(':');
    if (colon != std::string::npos && colon < link.find_first_of("/?#")) return {}; // another scheme
    if (!link.compare(0, 2, "//")) return base.substr(0, base.find(':') + 1) + link;
    const auto host = base.find("://");
    if (host == std::string::npos) return {};
    const auto root = std::min(base.find_first_of("/?#", host + 3), base.size());
    if (link[0] == '/') return base.substr(0, root) + link;
    const auto path = base.substr(0, std::min(base.find_first_of("?#", root), base.size()));
    const auto slash = path.rfind('/');
    return (slash == std::string::npos || slash < root ? path.substr(0, root) + "/" : path.substr(0, slash + 1)) + link;
}

std::string escaped(const std::string& text) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || std::strchr("-._~", c)) out += c;
        else { out += '%'; out += hex[u >> 4]; out += hex[u & 15]; }
    }
    return out;
}

bool readInfo(const std::string& json, ServerInfo& info, std::string& error) {
    core::Json j;
    if (!core::Json::parse(json, j) || j["api"].text() != "chipplayer") { error = "This is not a ChipPlayer tune server"; return false; }
    if (j["version"].num() != 1) { error = "The server speaks another version of the API"; return false; }
    info.name = core::cleanUtf8(j["name"].text("Tune server"));
    info.search = j["search"].truth();
    info.filters.clear();
    for (const char* known : {"title", "author"})
        for (const auto& f : j["filters"].items) if (f.text() == known) { info.filters.push_back(known); break; }
    info.formats.clear();
    for (const auto& f : j["formats"].items) {
        const auto name = core::cleanUtf8(f["name"].text());
        if (!name.empty() && name.find(',') == std::string::npos && info.formats.size() < 200) info.formats.push_back({name, core::cleanUtf8(f["detail"].text())});
    }
    info.stats.clear();
    for (const char* known : {"top", "rising", "composers", "machines"})
        for (const auto& s : j["stats"].items) if (s.text() == known) { info.stats.push_back(known); break; }
    info.random = j["random"].truth();
    return true;
}

bool readListing(const std::string& json, Listing& out, std::string& error) {
    core::Json j;
    if (!core::Json::parse(json, j) || !j["entries"].is(core::Json::Array)) { error = "The server's answer is not a list of tunes"; return false; }
    for (const auto& e : j["entries"].items) {
        if (out.entries.size() >= mostEntries) break;
        Entry x;
        x.name = core::cleanUtf8(e["name"].text());
        x.plays = int(std::clamp(e["plays"].num(0), 0., 1e9));
        if (e["type"].text() == "folder") {
            x.folder = true;
            x.path = e["path"].text();
            if (x.name.empty() || x.path.empty()) continue;
        } else if (e["type"].text() == "tune") {
            x.title = core::cleanUtf8(e["title"].text());
            x.author = core::cleanUtf8(e["author"].text());
            x.format = core::cleanUtf8(e["format"].text());
            x.songs = int(std::clamp(e["songs"].num(1), 1., 1000.));
            for (const auto& l : e["lengths"].items) if (x.lengths.size() < 1000) x.lengths.push_back(std::clamp(l.num(), 0., 3600.));
            for (const auto& f : e["files"].items) {
                FileRef ref{core::safeFileName(core::cleanUtf8(f["name"].text())), f["url"].text()};
                if (!ref.url.empty() && !f["name"].text().empty() && x.files.size() < mostFiles) x.files.push_back(std::move(ref));
            }
            if (x.files.empty()) continue;
            if (x.name.empty()) x.name = x.title.empty() ? x.files[0].name : x.title;
        } else continue; // something newer than this player
        out.entries.push_back(std::move(x));
    }
    out.next = j["next"].text();
    return true;
}

Server::~Server() {
    drop(list);
    drop(tune);
    drop(numbers);
    drop(note);
    for (auto& t : old) if (t->thread.joinable()) t->thread.join();
}
void Server::drop(std::unique_ptr<Task>& slot) {
    if (!slot) return;
    slot->cancel = true;
    old.push_back(std::move(slot)); // it ends when it notices; nobody waits for it
}
void Server::cancelFetch() { drop(tune); }
std::string cleanToken(const std::string& secret) {
    std::string token;
    for (char c : secret) if (static_cast<unsigned char>(c) > 32 && static_cast<unsigned char>(c) < 127) token += c;
    return token;
}
void Server::configure(const std::string& address, const std::string& secret) {
    drop(list);
    drop(tune);
    drop(numbers);
    base = address;
    token = cleanToken(secret);
}
void Server::start(std::unique_ptr<Task>& slot, std::function<void(Event&, const std::atomic<bool>&)> work) {
    drop(slot);
    slot = std::make_unique<Task>();
    slot->thread = std::thread([t = slot.get(), work = std::move(work)] {
        try {
            work(t->result, t->cancel);
        } catch (const std::exception& e) {
            t->result.error = e.what();
        }
        t->done = true;
    });
}

void Server::connect() {
    start(list, [base = base, token = token](Event& e, const std::atomic<bool>& cancel) {
        const auto r = load(base + "/v1/info", base, token, longestAnswer, cancel);
        e.type = Event::ListFailed;
        e.error = trouble(r);
        if (e.error.empty() && readInfo(std::string(r.body.begin(), r.body.end()), e.info, e.error)) e.type = Event::Connected;
    });
}
bool fetchListing(const std::string& base, const std::string& token, const std::string& call, const std::string& argument, const std::string& in, const std::string& formats,
                  const std::string& cursor, Listing& out, std::string& error, const std::atomic<bool>& cancel) {
    const bool search = call == "search";
    auto url = base + "/v1/" + call + (search ? "?q=" : "?path=") + escaped(argument);
    if (!in.empty()) url += "&in=" + escaped(in);
    if (!formats.empty()) url += "&format=" + escaped(formats);
    if (!cursor.empty()) url += "&cursor=" + escaped(cursor);
    const auto r = load(url, base, token, longestAnswer, cancel);
    error = trouble(r);
    (search ? out.query : out.path) = argument;
    out.found = search;
    out.in = in;
    out.formats = formats;
    out.more = !cursor.empty();
    return error.empty() && readListing(std::string(r.body.begin(), r.body.end()), out, error);
}
void Server::ask(const std::string& call, const std::string& argument, const std::string& in, const std::string& formats, const std::string& cursor) {
    start(list, [=, base = base, token = token](Event& e, const std::atomic<bool>& cancel) {
        e.type = fetchListing(base, token, call, argument, in, formats, cursor, e.listing, e.error, cancel) ? Event::Listed : Event::ListFailed;
    });
}
void Server::browse(const std::string& path, const std::string& cursor) { ask("browse", path, "", "", cursor); }
void Server::search(const std::string& query, const std::string& in, const std::string& formats, const std::string& cursor) { ask("search", query, in, formats, cursor); }

void Server::fetch(const Entry& entry) {
    start(tune, [entry, base = base, token = token](Event& e, const std::atomic<bool>& cancel) {
        e.type = Event::FetchFailed;
        auto s = std::make_shared<player::Source>();
        size_t total = 0;
        for (size_t i = 0; i < entry.files.size(); ++i) {
            const auto url = resolve(base + "/", entry.files[i].url);
            if (url.empty()) { e.error = "The server gives an address that cannot be used"; return; }
            auto r = load(url, base, token, longestFile, cancel);
            e.error = trouble(r);
            if (e.error.empty() && r.body.empty()) e.error = "The file is empty";
            if (!e.error.empty()) return;
            total += r.body.size();
            if (total > 2 * longestFile) { e.error = "The tune is too large"; return; }
            if (!i) { s->name = entry.files[i].name; s->data = std::move(r.body); }
            else s->others[core::lower(entry.files[i].name)] = std::move(r.body);
        }
        s->lengths = entry.lengths;
        s->title = entry.title;
        s->author = entry.author;
        e.source = std::move(s);
        e.type = Event::Fetched;
    });
}

void Server::stats(const std::string& kind, const std::string& period, const std::string& of) {
    auto url = base + "/v1/stats?list=" + escaped(kind);
    if (!period.empty()) url += "&period=" + escaped(period);
    if (!of.empty()) url += "&of=" + escaped(of);
    start(numbers, [url, base = base, token = token](Event& e, const std::atomic<bool>& cancel) {
        const auto r = load(url, base, token, longestAnswer, cancel);
        e.error = trouble(r);
        e.type = e.error.empty() && readListing(std::string(r.body.begin(), r.body.end()), e.listing, e.error) ? Event::Counted : Event::CountFailed;
    });
}
void Server::cancelStats() { drop(numbers); }
void Server::random() {
    start(numbers, [base = base, token = token](Event& e, const std::atomic<bool>& cancel) {
        const auto r = load(base + "/v1/random", base, token, longestAnswer, cancel);
        e.error = trouble(r);
        e.type = e.error.empty() && readListing(std::string(r.body.begin(), r.body.end()), e.listing, e.error) ? Event::Chosen : Event::CountFailed;
    });
}
void Server::report(const std::string& file) {
    start(note, [file, base = base, token = token](Event&, const std::atomic<bool>& cancel) { load(base + "/v1/played?file=" + escaped(file), base, token, 1 << 16, cancel); });
}

bool Server::poll(Event& out) {
    if (note && note->done) { note->thread.join(); note.reset(); }
    old.erase(std::remove_if(old.begin(), old.end(), [](auto& t) {
        if (!t->done) return false;
        t->thread.join();
        return true;
    }), old.end());
    for (auto* slot : {&list, &tune, &numbers}) {
        if (!*slot || !(*slot)->done) continue;
        (*slot)->thread.join();
        out = std::move((*slot)->result);
        slot->reset();
        return true;
    }
    return false;
}
}
