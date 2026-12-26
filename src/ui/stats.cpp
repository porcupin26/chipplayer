// The STATS tab: what the server's listeners play most, and what is played here most. The latter stays on this device.
#include "ui/app.h"
#include "core/json.h"
#include <algorithm>
#include <cmath>
#include <ctime>

namespace ui {
namespace {
namespace fs = std::filesystem;
constexpr size_t mostMine = 300, mostShown = 25;
constexpr double enough = 30;                   // seconds: who has heard this much has played it
}

std::string App::keyOf(const Playable& p) {
    return p.bundled >= 0 ? "b" + std::to_string(p.bundled) : !p.entry.files.empty() ? "s" + p.entry.files[0].url : "f" + core::toUtf8(p.path);
}

core::Json App::written(const Playable& p, const std::string& server) {
    auto j = core::Json::object();
    j.set("name", p.name).set("detail", p.detail).set("type", p.type);
    if (p.bundled >= 0) j.set("bundled", player::bundledTunes()[size_t(p.bundled)].file);
    else if (p.entry.files.empty()) j.set("path", core::toUtf8(p.path));
    else {
        const auto& e = p.entry;
        auto lengths = core::Json::array(), files = core::Json::array();
        for (double l : e.lengths) lengths.items.push_back(l);
        for (const auto& f : e.files) files.items.push_back(core::Json::object().set("name", f.name).set("url", f.url));
        j.set("server", server).set("title", e.title).set("author", e.author).set("format", e.format).set("songs", e.songs).set("lengths", lengths).set("files", files);
    }
    return j;
}

bool App::read(const core::Json& j, Playable& p, std::string& server) {
    const auto& tunes = player::bundledTunes();
    p.name = j["name"].text();
    p.detail = j["detail"].text();
    p.type = j["type"].text();
    if (j["bundled"].is(core::Json::String)) {
        const auto t = std::find_if(tunes.begin(), tunes.end(), [&](const auto& x) { return x.file == j["bundled"].text(); });
        if (t == tunes.end()) return false;
        p.bundled = int(t - tunes.begin());
    } else if (j["path"].is(core::Json::String)) {
        p.path = core::pathFromUtf8(j["path"].text());
        std::error_code ec;
        if (!fs::exists(p.path, ec)) return false;
    } else {
        p.entry.name = p.name;
        p.entry.title = j["title"].text();
        p.entry.author = j["author"].text();
        p.entry.format = j["format"].text();
        p.entry.songs = int(std::clamp(j["songs"].num(1), 1., 1000.));
        for (const auto& l : j["lengths"].items) p.entry.lengths.push_back(l.num());
        for (const auto& f : j["files"].items) p.entry.files.push_back({f["name"].text(), f["url"].text()});
        if (p.entry.files.empty()) return false;
        server = j["server"].text();
    }
    return !p.name.empty();
}

// --- counting --------------------------------------------------------------------------------------------

fs::path App::mineFile() const { return settingsFile.parent_path() / (settingsFile.stem().string() + "-mine.json"); }

void App::loadMine() {
    const auto data = core::readFile(mineFile(), 4 << 20);
    core::Json all;
    if (data.empty() || !core::Json::parse(std::string(data.begin(), data.end()), all)) return;
    for (const auto& j : all.items) {
        Mine m;
        m.count = int(std::clamp(j["count"].num(1), 1., 1e9));
        m.last = int64_t(j["last"].num());
        if (mine.size() < mostMine && read(j, m.tune, m.server)) mine.push_back(std::move(m));
    }
}
void App::saveMine() const {
    auto all = core::Json::array();
    for (const auto& m : mine) all.items.push_back(written(m.tune, m.server).set("count", m.count).set("last", double(m.last)));
    const auto text = all.dump();
    core::writeFile(mineFile(), text.data(), text.size());
}

// Called all the time. Only sound that comes out counts, so neither pauses nor a browser that has not let the page play yet.
void App::listen(double now) {
    const double passes = std::clamp(now - listened, 0., 1.);
    listened = now;
    if (counted || !shown || between || at < 0) return;
    const bool ended = player.finished();
    if (const double place = player.position(); player.playing() && !ended && place != heardAt) { heard += passes; heardAt = place; }
    const double whole = shown->complete ? shown->length - (shown->ended ? 0 : player::fadeSeconds) : 1e9;
    if (heard < enough && heard < .9 * whole && !(ended && heard > .5 * whole)) return;
    counted = true;
    const auto p = current();
    if (p.name.empty()) return;
    const auto key = keyOf(p);
    const std::string from = p.entry.files.empty() ? "" : server.address();
    auto m = std::find_if(mine.begin(), mine.end(), [&](const Mine& x) { return x.server == from && keyOf(x.tune) == key; });
    if (m == mine.end()) {
        if (mine.size() >= mostMine) mine.erase(std::min_element(mine.begin(), mine.end(), [](const Mine& a, const Mine& b) { return std::pair{a.count, a.last} < std::pair{b.count, b.last}; }));
        m = mine.insert(mine.end(), Mine{p, from, 0, 0});
    }
    ++m->count;
    m->last = std::max<int64_t>(int64_t(std::time(nullptr)), mine.empty() ? 0 : 1 + std::max_element(mine.begin(), mine.end(), [](const Mine& a, const Mine& b) { return a.last < b.last; })->last);
    saveMine();
    if (reporting && connected && !info.stats.empty() && !p.entry.files.empty()) server.report(p.entry.files[0].url);
    if (tab == Tab::Stats && stats == Stats::Mine) { const double keep = listScroll; listStats(); listScroll = keep; }
}

// --- the lists ---------------------------------------------------------------------------------------------

bool App::offers(Stats s) const {
    static const char* const names[] = {"top", "rising", "composers", "machines"};
    return s == Stats::Mine || (connected && std::find(info.stats.begin(), info.stats.end(), names[int(s)]) != info.stats.end());
}

void App::showStats(Stats s) {
    stats = s;
    statsOf.clear();
    forgetting = false;
    listStats();
}

void App::listStats() {
    items.clear();
    listScroll = speed = 0;
    if (listRow >= 0) listRow = 0;
    if (!offers(stats)) stats = offers(Stats::Top) ? Stats::Top : Stats::Mine;
    touchUp();
    if (stats != Stats::Mine) {
        static const char* const names[] = {"top", "rising", "composers", "machines"};
        server.stats(statsOf.empty() ? names[int(stats)] : "top", stats == Stats::Rising ? "" : period, statsOf);
        return;
    }
    server.cancelStats();
    std::vector<const Mine*> all;
    for (const auto& m : mine) if (m.server.empty() || m.server == server.address()) all.push_back(&m);
    std::sort(all.begin(), all.end(), [&](const Mine* a, const Mine* b) { return mineRecent || a->count == b->count ? a->last > b->last : a->count > b->count; });
    if (all.size() > mostShown) all.resize(mostShown);
    for (const auto* m : all) {
        Item i;
        i.name = m->tune.name; i.detail = m->tune.detail; i.type = m->tune.type; i.plays = std::to_string(m->count); i.path = m->tune.path; i.entry = m->tune.entry; i.bundled = m->tune.bundled;
        items.push_back(std::move(i));
    }
}

void App::takeStats(const net::Listing& l) {
    if (tab != Tab::Stats || stats == Stats::Mine) return;
    items.clear();
    if (!statsOf.empty()) { Item i; i.name = ".."; i.folder = true; items.push_back(i); }
    for (const auto& e : l.entries) {
        Item i;
        i.name = e.name;
        i.folder = e.folder;
        i.entry = e;
        i.detail = !e.author.empty() ? e.author : e.format;
        if (!e.files.empty()) i.type = typeOf(e.files[0].name);
        if (e.plays) i.plays = std::to_string(e.plays);
        items.push_back(std::move(i));
    }
}

void App::surprise(const net::Listing& l) {
    if (l.entries.empty() || l.entries[0].folder) return;
    const auto& e = l.entries[0];
    playList({{e.name, !e.author.empty() ? e.author : e.format, "", {}, e, -1}}, 0);
    say("Surprise: " + e.name);
    if (tab == Tab::Stats && items.empty()) listStats(); // the list gave way to the question
    if (shape != Shape::Wide) page = Page::Player;
}

void App::drawStats(Canvas& c, Rect in) {
    const auto& t = theme();
    const double x = in.x + 8, w = in.w - 16, h = big ? 34 : 20;
    double y = in.y + 6;
    struct Choice { std::string label; std::function<void()> action; bool on; };
    std::vector<Choice> tabs;
    static const char* const names[] = {"TOP", "RISING", "COMPOSERS", "MACHINES", "MINE"};
    for (int i = 0; i < 5; ++i) if (const auto s = Stats(i); offers(s)) tabs.push_back({names[i], [this, s] { showStats(s); }, stats == s});
    if (connected && info.random) tabs.push_back({"SURPRISE ME", [this] { server.random(); touchUp(); }, false});
    const auto row = [&](const std::vector<Choice>& all, size_t from, size_t count) {
        const double each = (w + 4) / double(count);
        for (size_t i = from; i < std::min(all.size(), from + count); ++i) screenButton(c, {x + double(i - from) * each, y, each - 4, h}, all[i].label, all[i].action, all[i].on);
        y += h + 5;
    };
    const size_t across = w > 520 ? 6 : 3;
    for (size_t i = 0; i < tabs.size(); i += across) row(tabs, i, std::min(across, std::max<size_t>(2, tabs.size())));
    if (stats == Stats::Mine) {
        row({{"MOST PLAYED", [this] { mineRecent = forgetting = false; listStats(); }, !mineRecent}, {"RECENT", [this] { mineRecent = true; forgetting = false; listStats(); }, mineRecent},
             {forgetting ? "SURE?" : "CLEAR", [this] { if (std::exchange(forgetting, !forgetting)) { mine.clear(); saveMine(); listStats(); } }, forgetting}}, 0, 3);
    } else if (stats != Stats::Rising) {
        std::vector<Choice> spans;
        for (const auto& [name, label] : {std::pair{"day", "24 HOURS"}, {"week", "7 DAYS"}, {"month", "30 DAYS"}, {"all", "ALL TIME"}}) spans.push_back({label, [this, n = std::string(name)] { period = n; listStats(); }, period == name});
        row(spans, 0, 4);
    }
    const auto behind = statsOf.find('/');
    const std::string about = stats == Stats::Mine ? "Played here; stays on this device" : stats == Stats::Rising ? "More plays than the week before" : behind != std::string::npos ? "Most played: " + statsOf.substr(behind + 1)
        : stats == Stats::Top ? "Most played" : stats == Stats::Composers ? "Most played composers" : "Most played machines";
    c.text({x, y, w, 17}, about, 12, t.text, Font::Mono);
    y += big ? 26 : 20;
    drawItems(c, in, y);
}
}
