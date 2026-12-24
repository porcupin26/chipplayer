#include "ui/remote.h"
#include "core/files.h"
#include "core/json.h"
#include "player/bundle.h"
#include <algorithm>
#include <atomic>
#include <sstream>

namespace ui {
namespace fs = std::filesystem;
namespace {
constexpr size_t mostRecent = 50, mostLists = 16;
const std::string dir = "dir:", find = "find:", tune = "tune:", again = "again:";
bool begins(const std::string& s, const std::string& with) { return !s.compare(0, with.size(), with); }

App::Playable bundled(size_t k) {
    const auto& t = player::bundledTunes()[k];
    App::Playable p;
    p.name = t.title;
    p.detail = t.author;
    p.bundled = int(k);
    return p;
}
// How well a name answers what was asked for: best of all when it is just that, or else by how many of the words it has
int fit(const std::string& name, const std::string& words) {
    const auto low = core::lower(name);
    if (low == words) return 1000;
    std::istringstream in(words);
    int n = 0;
    for (std::string w; in >> w;) n += low.find(w) != std::string::npos;
    return n;
}
bool holds(const std::string& text, const std::string& words) {
    std::istringstream in(words);
    for (std::string w; in >> w;) if (text.find(w) == std::string::npos) return false;
    return true;
}
}

Remote::Remote(App& a, std::recursive_mutex& l, const fs::path& file) : app(a), lock(l), memory(file) { load(); }

std::string Remote::cleanWords(const std::string& said) {
    static const std::vector<std::string> fillers{"by", "from", "play", "some", "music", "tune", "tunes", "song", "songs", "chipplayer"};
    std::string out, all;
    for (char c : core::lower(core::cleanUtf8(said))) all += std::string(",.!?\"()").find(c) == std::string::npos ? c : ' ';
    std::istringstream in(all);
    for (std::string w; in >> w;) if (std::find(fillers.begin(), fillers.end(), w) == fillers.end()) out += (out.empty() ? "" : " ") + w;
    return out;
}

void Remote::add(List& l, const std::string& id, App::Playable p) const {
    const int tunes = p.bundled >= 0 ? int(player::bundledTunes()[size_t(p.bundled)].lengths.size()) : p.entry.songs; // as far as anybody knows
    const auto many = tunes > 1 ? std::to_string(tunes) + " tunes" : "";
    l.nodes.push_back({tune + std::to_string(l.tunes.size()) + ":" + id, p.name, p.detail + (p.detail.empty() || many.empty() ? "" : " \u00b7 ") + many, false});
    l.tunes.push_back(std::move(p));
}

bool Remote::fetch(const std::string& id, List& l, std::string& error) {
    const auto& tunes = player::bundledTunes();
    std::string base, token;
    fs::path own;
    {
        std::lock_guard<std::recursive_mutex> guard(lock);
        base = app.serverAddress();
        token = net::cleanToken(app.serverToken());
        own = app.ownTunes();
    }
    const auto mine = [&](const std::string& words) {
        std::vector<core::FileEntry> files;
        if (!own.empty()) core::listFolder(own, files);
        for (auto& f : files) {
            const auto name = core::lower(core::toUtf8(f.path.filename()));
            if (f.folder || begins(name, "smpl.") || core::lower(core::toUtf8(f.path.extension())) == ".ins" || core::lower(core::toUtf8(f.path.extension())) == ".pdx" || !holds(name, words)) continue; // it belongs to another one
            App::Playable p;
            p.name = f.name;
            p.detail = f.detail;
            p.path = f.path;
            add(l, id, std::move(p));
        }
    };
    if (id == "/") {
        l.nodes = {{"recent", "Recent", "", true}, {"bundled", "Bundled", "", true}, {"mine", "My tunes", "", true}, {"server", "Server", "", true}};
        std::lock_guard<std::recursive_mutex> guard(lock);
        if (recent.empty()) std::rotate(l.nodes.begin(), l.nodes.begin() + 1, l.nodes.end()); // nothing to begin with
    } else if (id == "recent" || id == "last") {
        std::lock_guard<std::recursive_mutex> guard(lock);
        for (const auto& [from, p] : recent) {
            if (!p.entry.files.empty() && from != base) continue;
            add(l, id, p);
            if (id == "last") break;
        }
    } else if (id == "bundled") {
        for (const auto& [folder, name] : {std::pair{"c64", "Commodore 64"}, std::pair{"amiga", "Amiga and PC"}}) {
            const auto n = std::count_if(tunes.begin(), tunes.end(), [f = folder](const auto& t) { return t.folder == f; });
            if (n) l.nodes.push_back({std::string("bundled/") + folder, name, std::to_string(n) + " tunes", true});
        }
    } else if (begins(id, "bundled/")) {
        for (size_t k = 0; k < tunes.size(); ++k) if (tunes[k].folder == id.substr(8)) add(l, id, bundled(k));
    } else if (id == "mine") {
        mine("");
    } else if (id == "server" && base.empty()) { // nobody is asked before somebody wants that
        l.nodes.push_back({"connect", "Connect to " + App::usualServer.substr(App::usualServer.find("//") + 2), "A free collection of tunes", true});
    } else if (id == "server" || id == "connect" || begins(id, dir) || begins(id, find)) {
        if (id == "connect" && base.empty()) {
            std::lock_guard<std::recursive_mutex> guard(lock);
            app.connect(App::usualServer, "");
            base = app.serverAddress();
        }
        // dir:<cursor>:<path>, find:<words>
        std::string cursor, argument;
        const bool search = begins(id, find);
        if (search) {
            argument = cleanWords(id.substr(find.size()));
            if (argument.empty()) return true;
            for (bool exact : {true, false})
                for (size_t k = 0; k < tunes.size(); ++k)
                    if (holds(core::lower(tunes[k].title + " " + tunes[k].author), argument) && (core::lower(tunes[k].title) == argument) == exact) add(l, id, bundled(k));
            mine(argument);
            if (base.empty()) return true;
        } else if (begins(id, dir)) {
            const auto colon = id.find(':', dir.size());
            if (colon == std::string::npos) { error = "There is no such folder"; return false; }
            cursor = id.substr(dir.size(), colon - dir.size());
            argument = id.substr(colon + 1);
        }
        net::Listing answer;
        const std::atomic<bool> never{false};
        if (!net::fetchListing(base, token, search ? "search" : "browse", argument, "", "", cursor, answer, error, never)) {
            if (!l.tunes.empty()) error.clear(); // the bundled ones will do
            return error.empty();
        }
        for (auto& e : answer.entries) {
            if (e.folder) { l.nodes.push_back({dir + ":" + e.path, e.name, "", true}); continue; }
            App::Playable p;
            p.name = e.name;
            p.detail = !e.author.empty() ? e.author : e.format;
            p.entry = std::move(e);
            add(l, id, std::move(p));
        }
        if (!answer.next.empty() && !search && answer.next.find(':') == std::string::npos) l.nodes.push_back({dir + answer.next + ":" + argument, "More...", "", true});
    } else {
        error = "There is no such folder";
        return false;
    }
    return true;
}

std::shared_ptr<const Remote::List> Remote::list(const std::string& id, std::string& error) {
    const bool lasting = begins(id, dir) || begins(id, find) || begins(id, "bundled/");
    {
        std::lock_guard<std::mutex> guard(cacheLock);
        for (const auto& [name, l] : cache) if (name == id && lasting) return l;
    }
    auto l = std::make_shared<List>();
    if (!fetch(id, *l, error)) return nullptr;
    std::lock_guard<std::mutex> guard(cacheLock);
    cache.erase(std::remove_if(cache.begin(), cache.end(), [&](const auto& c) { return c.first == id; }), cache.end());
    if (cache.size() >= mostLists) cache.erase(cache.begin());
    cache.push_back({id, l});
    return l;
}

bool Remote::children(const std::string& id, std::vector<Node>& out, std::string& error) {
    if (begins(id, again)) return children(id.substr(again.size()), out, error);
    const auto l = list(id, error);
    if (!l) { out = {{again + id, error, "Try again", true}}; return false; }
    out = l->nodes;
    return true;
}

bool Remote::play(const std::string& id, std::string& error) {
    // tune:<number>:<list>
    const auto colon = begins(id, tune) ? id.find(':', tune.size()) : std::string::npos;
    if (colon == std::string::npos) { error = "There is no such tune"; return false; }
    const auto name = id.substr(colon + 1);
    const size_t at = size_t(std::atoi(id.c_str() + tune.size()));
    std::shared_ptr<const List> l;
    { // as it was shown, though more may have been played since
        std::lock_guard<std::mutex> guard(cacheLock);
        for (const auto& [n, c] : cache) if (n == name) l = c;
    }
    if (!l) l = list(name, error);
    if (!l) return false;
    if (at >= l->tunes.size()) { error = "There is no such tune"; return false; }
    std::lock_guard<std::recursive_mutex> guard(lock);
    app.playList(l->tunes, int(at));
    return true;
}

bool Remote::playWords(const std::string& said, std::string& error) {
    const auto words = cleanWords(said);
    if (words.empty()) return resume(error);
    const auto l = list(find + said, error);
    if (!l) return false;
    if (l->tunes.empty()) { error = "Nothing found for " + words; return false; }
    size_t best = 0;
    for (size_t i = 1; i < l->tunes.size(); ++i) if (fit(l->tunes[i].name, words) > fit(l->tunes[best].name, words)) best = i;
    std::lock_guard<std::recursive_mutex> guard(lock);
    app.playList(l->tunes, int(best));
    return true;
}

bool Remote::resume(std::string& error) {
    {
        std::lock_guard<std::recursive_mutex> guard(lock);
        if (app.now().any) { app.play(true); return true; }
    }
    const auto l = list("recent", error);
    if (l && !l->tunes.empty()) return play(tune + "0:recent", error);
    return play(tune + "0:bundled/c64", error);
}

// --- what was played -------------------------------------------------------------------------------

std::string Remote::keyOf(const App::Playable& p) {
    return p.bundled >= 0 ? "b" + std::to_string(p.bundled) : !p.entry.files.empty() ? "s" + p.entry.files[0].url : "f" + core::toUtf8(p.path);
}

void Remote::remember() {
    std::lock_guard<std::recursive_mutex> guard(lock);
    const auto n = app.now();
    if (!n.playing || n.loading || n.position < 2) return; // what was only skipped does not count
    const auto p = app.current();
    if (p.name.empty()) return;
    const auto key = keyOf(p);
    if (key == noted) return;
    noted = key;
    recent.erase(std::remove_if(recent.begin(), recent.end(), [&](const auto& r) { return keyOf(r.second) == key; }), recent.end());
    recent.insert(recent.begin(), {p.entry.files.empty() ? "" : app.serverAddress(), p});
    if (recent.size() > mostRecent) recent.resize(mostRecent);
    store();
}

void Remote::store() const {
    auto all = core::Json::array();
    for (const auto& [from, p] : recent) {
        auto j = core::Json::object();
        j.set("name", p.name).set("detail", p.detail).set("type", p.type);
        if (p.bundled >= 0) j.set("bundled", player::bundledTunes()[size_t(p.bundled)].file);
        else if (p.entry.files.empty()) j.set("path", core::toUtf8(p.path));
        else {
            const auto& e = p.entry;
            auto lengths = core::Json::array(), files = core::Json::array();
            for (double l : e.lengths) lengths.items.push_back(l);
            for (const auto& f : e.files) files.items.push_back(core::Json::object().set("name", f.name).set("url", f.url));
            j.set("server", from).set("title", e.title).set("author", e.author).set("format", e.format).set("songs", e.songs).set("lengths", lengths).set("files", files);
        }
        all.items.push_back(j);
    }
    const auto text = all.dump();
    core::writeFile(memory, text.data(), text.size());
}

void Remote::load() {
    const auto data = core::readFile(memory, 1 << 20);
    core::Json all;
    if (data.empty() || !core::Json::parse(std::string(data.begin(), data.end()), all)) return;
    const auto& tunes = player::bundledTunes();
    for (const auto& j : all.items) {
        App::Playable p;
        p.name = j["name"].text();
        p.detail = j["detail"].text();
        p.type = j["type"].text();
        if (j["bundled"].is(core::Json::String)) {
            const auto t = std::find_if(tunes.begin(), tunes.end(), [&](const auto& x) { return x.file == j["bundled"].text(); });
            if (t == tunes.end()) continue;
            p.bundled = int(t - tunes.begin());
        } else if (j["path"].is(core::Json::String)) {
            p.path = core::pathFromUtf8(j["path"].text());
            std::error_code ec;
            if (!fs::exists(p.path, ec)) continue;
        } else {
            p.entry.name = p.name;
            p.entry.title = j["title"].text();
            p.entry.author = j["author"].text();
            p.entry.format = j["format"].text();
            p.entry.songs = int(j["songs"].num(1));
            for (const auto& l : j["lengths"].items) p.entry.lengths.push_back(l.num());
            for (const auto& f : j["files"].items) p.entry.files.push_back({f["name"].text(), f["url"].text()});
            if (p.entry.files.empty()) continue;
        }
        if (!p.name.empty() && recent.size() < mostRecent) recent.push_back({j["server"].text(), std::move(p)});
    }
}
}
