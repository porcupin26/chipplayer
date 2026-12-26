#include "ui/app.h"
#include "core/json.h"
#include <algorithm>
#include <utility>
#include <cctype>
#include <cmath>
#include <tuple>
#include <cstring>

namespace ui {
namespace fs = std::filesystem;
namespace {

// Warm case colours around screens in the C64's own palette
constexpr Theme breadbin{0x1c1916, 0x35302a, 0x2a2621, 0x14110f, 0x4a443b, 0x17130f, 0xeee4cc, 0xa89c84, 0x6f6655,
                         0x2b2068, 0x6c5eb5, 0xb3a9f2, 0xe9e5ff, 0x1c1450, {0xe58a7c, 0x94d995, 0x74c8cf, 0xd5dc86}, 3, 0x9ae29b, 0xf0a8dc, 0xd5dc86};
// The grey case of the computer around screens in the colours of its Workbench
constexpr Theme workbench{0x1b1c1f, 0x3a3b3f, 0x2d2e32, 0x131417, 0x505258, 0x17181b, 0xf0efe8, 0xa9a9a6, 0x6c6d70,
                          0x0055aa, 0x9cc0e8, 0xc4daf4, 0xffffff, 0x003f80, {0xf07a68, 0x8ed68a, 0xe8cf62, 0x70c8e0}, 4, 0xffffff, 0xffa040, 0xff9a3c};
// A cabinet in a dark hall
constexpr Theme cabinet{0x0e0e13, 0x2c2c37, 0x1f1f28, 0x0b0b10, 0x474757, 0x0a0a10, 0xf4f1fa, 0xa09fb4, 0x62617a,
                        0x1b0b34, 0xc23a86, 0xf59ccb, 0xffffff, 0x120624, {0x5fd4f0, 0xffc24a, 0xff6fae, 0x7de88f}, 4, 0x7de8b0, 0xff8fc4, 0xffc24a};
constexpr double deskW = 1320, deskH = 850;
const char* const projectServer = "https://chipplayer.dsys.org"; // the project's own, see README.md
}

// SID, MOD, TFMX: what the file's name says it is
std::string App::typeOf(const std::string& path) {
    auto type = core::plainName(path.substr(path.rfind('/') + 1)).second;
    for (auto& c : type) c = char(std::toupper(static_cast<unsigned char>(c)));
    return type.substr(0, 5);
}
std::string App::usualServer = projectServer;
App::App(Platform& p, player::Player& pl, const fs::path& file, const fs::path& own, bool touch)
    : platform(p), player(pl), settingsFile(file), library(own), touchScreen(touch), tv(p.television()), big(touch || tv) {
    folder = library.empty() ? core::homeFolder() : library;
    loadSettings();
    loadMine();
    player.apply(settings);
    rowHeight = touchScreen ? 36 : tv ? 27 : 19;
    if (!library.empty()) { std::error_code ec; fs::create_directories(library, ec); }
    if ((tv || !bundle.empty()) && !player::bundledTunes().empty()) listBundle(bundle.empty() ? "/" : bundle); else listLocal(folder);
    if (!address.empty()) { server.configure(address, secret); server.connect(); }
    else { setup = true; address = App::usualServer; } // typed in already, but nobody is asked before CONNECT is pressed
}
App::~App() {
#ifdef CHIPPLAYER_GAMES
    stopLooking();
    closeGame(false);
#endif
    save();
}

const Theme& App::theme() const { return c64() ? breadbin : arcade() ? cabinet : workbench; }
bool App::arcade() const { return shown && shown->machine == player::Machine::Arcade; }
bool App::c64() const { return !shown || shown->machine == player::Machine::C64; }

// --- settings ------------------------------------------------------------------------------

void App::loadSettings() {
    bundle = "/"; // what a new user sees first
    const auto data = core::readFile(settingsFile, 1 << 20);
    core::Json j;
    if (data.empty() || !core::Json::parse(std::string(data.begin(), data.end()), j)) return;
    settings.volume = std::clamp(j["volume"].num(settings.volume), 0., 1.);
    settings.width = std::clamp(j["width"].num(settings.width), 0., 1.);
    const auto& dual = j["dualSid"];
    settings.dual.on = dual["on"].truth();
    settings.dual.detune = std::clamp(dual["detune"].num(settings.dual.detune), 0., 100.);
    settings.dual.pulse = std::clamp(dual["pulse"].num(settings.dual.pulse), 0., 2000.);
    settings.dual.cutoff = std::clamp(dual["cutoff"].num(settings.dual.cutoff), 0., 1000.);
    settings.dual.width = std::clamp(dual["width"].num(settings.dual.width), 0., 1.);
    for (size_t v = 0; v < settings.dual.side.size(); ++v) settings.dual.side[v] = player::Side(int(std::clamp(dual["side" + std::to_string(v + 1)].num(1), 0., 2.)));
    for (size_t v = 0; v < settings.pan.size(); ++v) settings.pan[v] = std::clamp(j["pan" + std::to_string(v + 1)].num(player::Settings::ownPan), -1., player::Settings::ownPan);
    settings.sid = player::SidModel(int(std::clamp(j["sidModel"].num(0), 0., 2.)));
    settings.amiga = pr::Model(int(std::clamp(j["amigaModel"].num(0), 0., 2.)));
    settings.endless = std::clamp(j["endlessSeconds"].num(settings.endless), 30., 1800.);
    repeat = j["repeat"].text() == "song" ? Repeat::Song : j["repeat"].text() == "tune" || j["repeat"].truth() ? Repeat::Tune : Repeat::Off; // it was only true or false once
    skipShort = j["skipShort"].truth(true);
    reporting = j["countPlays"].truth(true);
#ifdef CHIPPLAYER_GAMES
    controls.load(j["gameKeys"]);
    for (const auto& name : j["oneDrive"].items) if (!name.text().empty() && oneDrive.size() < 1000) oneDrive.insert(name.text());
#endif
    address = net::normalBase(j["server"].text());
    secret = token = j["serverToken"].text();
    bundle = j["bundle"].text();
    const auto path = core::pathFromUtf8(j["folder"].text());
    std::error_code ec;
    if (library.empty() && !path.empty() && fs::is_directory(path, ec)) folder = path;
}
void App::save() {
    auto j = core::Json::object();
    j.set("volume", settings.volume).set("width", settings.width).set("sidModel", int(settings.sid)).set("amigaModel", int(settings.amiga));
    auto dual = core::Json::object();
    dual.set("on", settings.dual.on).set("detune", settings.dual.detune).set("pulse", settings.dual.pulse).set("cutoff", settings.dual.cutoff).set("width", settings.dual.width);
    for (size_t v = 0; v < settings.dual.side.size(); ++v) dual.set("side" + std::to_string(v + 1), int(settings.dual.side[v]));
    j.set("dualSid", dual);
    for (size_t v = 0; v < settings.pan.size(); ++v) if (settings.pan[v] <= 1) j.set("pan" + std::to_string(v + 1), settings.pan[v]);
    j.set("endlessSeconds", settings.endless).set("repeat", repeat == Repeat::Song ? "song" : repeat == Repeat::Tune ? "tune" : "").set("server", server.address()).set("serverToken", server.address().empty() ? "" : secret);
    j.set("bundle", bundle).set("skipShort", skipShort).set("countPlays", reporting);
    if (library.empty()) j.set("folder", core::toUtf8(folder));
#ifdef CHIPPLAYER_GAMES
    j.set("gameKeys", controls.save());
    auto one = core::Json::array();
    for (const auto& name : oneDrive) one.items.push_back(name);
    j.set("oneDrive", one);
#endif
    const auto text = j.dump();
    if (!core::writeFile(settingsFile, text.data(), text.size())) return;
    std::error_code ec; // the token is nobody else's business
    fs::permissions(settingsFile, fs::perms::owner_read | fs::perms::owner_write, ec);
}
void App::changed() { player.apply(settings); touchUp(); }

void App::say(const std::string& text) {
    message = text;
    messageUntil = time + 6;
    touchUp();
}

// --- layout ----------------------------------------------------------------------------------

void App::resize(int w, int h, double display) {
    display = std::max(.25, display);
    const double fit = std::min(w / display / deskW, h / display / deskH);
    unit = display * (fit >= .78 ? fit : touchScreen ? 1.08 : 1);
    W = w / unit;
    H = h / unit;
    shape = fit >= .78 ? Shape::Wide : W > H ? Shape::Short : Shape::Tall;
    base.resize(w, h, unit);
    screen.resize(w, h, unit);
    touchUp();
}

Rect App::stage() const {
    if (shape == Shape::Wide) return {transport.x, header.bottom() + 8, transport.w, transport.y - 6 - header.bottom() - 8};
    return {8, header.bottom() + 6, W - 16, transport.y - header.bottom() - 12};
}

void App::layout() {
    header = scopeBox = statusBox = browser = tabs = voicesArea = chipArea = stereoStrip = rollArea = transport = {};
    if (shape == Shape::Wide) {
        header = {0, 0, W, 64};
        statusBox = {W - 238, 8, 226, 50};
        scopeBox = {W - 494, 8, 250, 50};
        browser = {12, 72, 300, H - 84};
        const double x = 320, w = W - 332, bottom = H - 12;
        transport = {x, bottom - 54, w, 54};
        const double voices = c64() ? 372 : 434, chip = c64() ? 150 : 88;
        voicesArea = {x, 72, w, voices};
        chipArea = {x, 72 + voices + 6, w, chip};
        const double y = chipArea.bottom() + 6;
        rollArea = {x, y, w, transport.y - 6 - y};
        return;
    }
    const double m = 8;
    if (shape == Shape::Tall) {
        header = {0, 0, W, 50};
        tabs = {m, 56, W - 2 * m, 30};
        transport = {m, H - 98, W - 2 * m, 92};
        const Rect in{m, 92, W - 2 * m, transport.y - 98};
        if (page == Page::Tunes) { browser = in; return; }
        const double half = (in.w - 6) / 2;
        scopeBox = {in.x, in.y, half, 50};
        statusBox = {in.x + half + 6, in.y, half, 50};
        const double left = in.h - 56, chip = left > 420 ? 84 : 0, roll = std::clamp(left * (c64() ? .26 : .3), 70., 260.);
        rollArea = {in.x, in.bottom() - roll, in.w, roll};
        double end = rollArea.y - 6;
        if (c64() && left > 300) { stereoStrip = {in.x, end - 36, in.w, 36}; end -= 42; }
        if (chip > 0) { chipArea = {in.x, end - chip, in.w, chip}; end -= chip + 6; }
        voicesArea = {in.x, in.y + 56, in.w, end - in.y - 56};
        if (const double spare = voicesArea.h + 5 - channels() * 126.; spare > 0) { // a tablet: the voices have grown enough, so the rest is for the notes
            voicesArea.h -= spare;
            for (Rect* r : {&chipArea, &stereoStrip, &rollArea}) if (r->w > 0) r->y -= spare;
            rollArea.h += spare;
        }
        return;
    }
    header = {0, 0, W, 40};
    tabs = {W - 208, 6, 200, 28};
    transport = {m, H - 52, W - 2 * m, 46};
    const Rect in{m, 46, W - 2 * m, transport.y - 52};
    if (page == Page::Tunes) { browser = in; return; }
    const double half = (in.w - 6) / 2;
    voicesArea = {in.x, in.y, half, in.h};
    const double x = in.x + half + 6, q = (half - 6) / 2;
    scopeBox = {x, in.y, q, 50};
    statusBox = {x + q + 6, in.y, q, 50};
    rollArea = {x, in.y + 56, half, in.h - 56};
    if (c64() && in.h > 170) { stereoStrip = {x, rollArea.y, half, 36}; rollArea.y += 42; rollArea.h -= 42; }
}

// --- time --------------------------------------------------------------------------------------

bool App::tick(double now) {
    const double elapsed = std::clamp(now - time, 0., .1);
    time = now;
#ifdef CHIPPLAYER_GAMES
    gamesFound();
#endif
    net::Server::Event e;
    while (server.poll(e)) {
        switch (e.type) {
        case net::Server::Event::Connected:
            info = e.info;
            connected = true;
            setup = false;
            save();
            goBack();
            if (tab == Tab::Stats) listStats();
            break;
        case net::Server::Event::Listed: takeListing(e.listing); break;
        case net::Server::Event::Counted: takeStats(e.listing); break;
        case net::Server::Event::Chosen: surprise(e.listing); break;
        case net::Server::Event::CountFailed: say(e.error); break;
        case net::Server::Event::Fetched: player.open(e.source); break;
        case net::Server::Event::ListFailed:
            if (!connected) setup = true;
            if (std::exchange(wantedScroll, -1) >= 0) { clearSearch(); serverBack.clear(); listServer(""); break; } // that folder is gone
            say(e.error);
            break;
        case net::Server::Event::FetchFailed: trouble = e.error; say(e.error); break;
        }
        touchUp();
        e = {};
    }
    if (player.poll()) {
        const auto error = player.takeError();
        if (!error.empty()) {
            trouble = error;
            say(error);
            if (player.current()) {} // the start plays, the rest does not come
            else if (++skipped < int(queue.size()) && skipped < 20 && wasPlaying && at + 1 < int(queue.size())) playItem(at + 1);
            else { wasPlaying = false; platform.playing(false, ""); }
        } else {
            skipped = 0;
            wasPlaying = true;
        }
        if (!error.empty()) touchUp();
    }
    // Until the next tune is there, the picture of the last one stays: an empty player in between would flash.
    const bool coming = player.loading() || server.fetching();
    if (!coming) comingSince = now;
    if (shown && !player.current() && coming) between = true;
    else if (shown != player.current()) {
        const bool other = std::exchange(between, false) || !shown || !player.current() || shown->title != player.current()->title;
        // More of the same tune changes only what is drawn all the time.
        const bool more = !other && shown->song == player.current()->song && shown->length == player.current()->length && shown->channels.size() == player.current()->channels.size() && shown->rate == player.current()->rate;
        shown = player.current();
#ifdef CHIPPLAYER_GAMES
        if (other) matchGame();
#endif
        if (!more && dragging && held.tune) { dragging = undecided = false; target = -1; travelled = true; } // that was another tune
        if (shown && other) platform.playing(player.playing(), shown->title);
        if (!more) touchUp();
        // How long it is may be known only now.
        if (skipShort && shown && passed > 0 && passed < shown->songs && shown->complete && shown->length - (shown->ended ? 0 : player::fadeSeconds) < effect && repeat != Repeat::Tune &&
            (tuneAfter() || at + 1 < int(queue.size()))) goOn();
    }
    listen(now);
    if (player.finished() && shown && shown->complete && !server.fetching()) { // and not while the next one is on its way
        goOn();
    }
    if (!message.empty() && now > messageUntil) { message.clear(); touchUp(); }

    // A list goes on for a while when it was thrown.
    if (!pressed && std::abs(speed) > 8) {
        listScroll += speed * elapsed;
        speed *= std::exp(-elapsed * 3.2);
        touchUp();
    } else if (!pressed) speed = 0;

    moving = player.playing() || player.loading() || server.listing() || server.fetching() || server.counting() || speed != 0;
#ifdef CHIPPLAYER_GAMES
    moving = moving || gaming();
#endif
    return moving || dirty || nudged;
}

// --- tunes -------------------------------------------------------------------------------------------

void App::refresh() {
    leaveFormats();
    items.clear();
    listScroll = 0;
    removing = false;
    if (tab == Tab::Local) { if (bundle.empty()) listLocal(folder); else listBundle(bundle); }
    else if (tab == Tab::Stats) listStats();
    else if (tab == Tab::Server && connected) { if (!serverFound) listServer(serverPath); else server.search(serverQuery, serverIn, serverFormats); }
    touchUp();
}

void App::listLocal(const fs::path& where) {
    std::vector<core::FileEntry> found;
    if (!core::listFolder(where, found, where == library)) {
        say("Could not open " + core::toUtf8(where));
        if (where != core::homeFolder() && library.empty()) listLocal(core::homeFolder());
        return;
    }
    leaveFormats();
    folder = where;
    bundle.clear();
    items.clear();
    listScroll = speed = 0;
    if (!player::bundledTunes().empty() && (where == library || where == core::homeFolder())) { Item i; i.name = "Bundled tunes"; i.folder = true; i.detail = std::to_string(player::bundledTunes().size()); i.path = "/"; i.bundled = 0; items.push_back(i); }
    const auto up = where.parent_path();
    if (!up.empty() && up != where && where != library) { Item i; i.name = ".."; i.folder = true; i.path = up; items.push_back(i); }
#ifdef _WIN32
    else for (char d = 'A'; d <= 'Z'; ++d) {
        const fs::path drive = std::string(1, d) + ":\\";
        std::error_code e;
        if (drive != where && fs::exists(drive, e)) { Item i; i.name = drive.string(); i.folder = true; i.path = drive; items.push_back(i); }
    }
#endif
    for (auto& f : found) { Item i; i.name = f.name; i.type = f.detail.substr(0, 5); i.folder = f.folder; i.path = f.path; items.push_back(std::move(i)); }
    touchUp();
}

void App::listBundle(const std::string& where) {
    leaveFormats();
    bundle = where;
    removing = false;
    items.clear();
    listScroll = speed = 0;
    const auto folders = {std::pair{"c64", "Commodore 64"}, std::pair{"amiga", "Amiga and PC"}};
    Item up;
    up.name = "..";
    up.folder = true;
    if (where != "/") { up.bundled = 0; up.path = "/"; } else up.path = library.empty() ? core::homeFolder() : library;
    if (!tv || where != "/") items.push_back(up);
    listRow = tv ? 0 : -1;
    const auto& tunes = player::bundledTunes();
    if (where == "/") {
        for (const auto& [id, name] : folders) {
            Item i;
            i.name = name;
            i.folder = true;
            i.bundled = 0;
            i.path = id;
            i.detail = std::to_string(std::count_if(tunes.begin(), tunes.end(), [&, id = id](const auto& t) { return t.folder == id; }));
            items.push_back(std::move(i));
        }
    } else {
        for (size_t k = 0; k < tunes.size(); ++k) {
            if (tunes[k].folder != where) continue;
            Item i;
            i.name = tunes[k].title;
            i.detail = tunes[k].author;
            i.type = typeOf(tunes[k].file);
            i.bundled = int(k);
            items.push_back(std::move(i));
        }
    }
    touchUp();
}

void App::connect(const std::string& where, const std::string& with) {
    const auto good = net::normalBase(where);
    if (good.empty()) { say("Type the address of a tune server"); return; }
    leaveFormats();
    address = good;
    secret = token = with;
    connected = false;
    serverPath.clear();
    serverQuery.clear();
    serverFound = false;
    clearSearch();
    searchIn.clear();
    serverBack.clear();
    if (tab == Tab::Server) items.clear();
    server.configure(address, secret);
    server.connect();
    touchUp();
}
std::string App::place() const {
    if (!connected) return wanted;
    auto j = core::Json::object();
    auto back = core::Json::array();
    for (const auto& b : serverBack) back.items.push_back(b);
    j.set("server", server.address()).set("path", serverPath).set("back", back).set("scroll", wantedScroll >= 0 ? wantedScroll : picking ? behindScroll : tab == Tab::Server ? listScroll : 0.);
    if (serverFound) j.set("found", true).set("query", serverQuery).set("in", serverIn).set("formats", serverFormats);
    return j.dump();
}
void App::returnTo(const std::string& place) { wanted = place; }
void App::goBack() {
    core::Json j;
    if (!core::Json::parse(std::exchange(wanted, {}), j) || j["server"].text() != server.address()) { listServer(""); return; }
    serverBack.clear();
    for (const auto& b : j["back"].items) if (serverBack.size() < 100) serverBack.push_back(b.text());
    if (j["found"].truth()) {
        serverPath = j["path"].text();
        search = j["query"].text();
        searchIn = j["in"].text();
        const auto list = "," + j["formats"].text() + ",";
        formats.clear();
        for (const auto& f : info.formats) if (list.find("," + f.name + ",") != std::string::npos) formats.push_back(f.name);
        doSearch();
    } else listServer(j["path"].text());
    wantedScroll = std::clamp(j["scroll"].num(0), 0., 1e7);
}
bool App::linksAuthors() const { return connected && !tv && !picking && info.search && std::find(info.filters.begin(), info.filters.end(), "author") != info.filters.end(); }
void App::searchAuthor(const std::string& name) {
    setFocus(Field::None);
    const auto from = tab == Tab::Stats ? "stats" : place();
    auto before = std::move(cameFrom);
    if (before.size() < 50) before.push_back(from);
    leaveFormats();
    formats.clear();
    search = name;
    searchIn = "author";
    tab = Tab::Server;
    page = Page::Tunes;
    setup = false;
    items.clear();
    doSearch();
    cameFrom = std::move(before);
}
void App::listServer(const std::string& path) {
    cameFrom.clear();
    wantedScroll = -1;
    leaveFormats();
    serverQuery.clear();
    serverFound = false;
    server.browse(path);
    touchUp();
}
void App::doSearch() {
    cameFrom.clear();
    wantedScroll = -1;
    setFocus(Field::None);
    leaveFormats();
    while (!search.empty() && search.back() == ' ') search.pop_back();
    if (search.empty() && formats.empty()) { listServer(serverPath); return; }
    server.search(search, searchIn, formatList());
    touchUp();
}
void App::toggleFilter(const std::string& filter) {
    std::string on;
    for (const auto& f : info.filters) if (filtered(f) != (f == filter)) on += (on.empty() ? "" : ",") + f;
    searchIn = on;
    if (!search.empty()) doSearch();
    touchUp();
}
std::string App::formatList() const {
    std::string all;
    for (const auto& f : formats) all += (all.empty() ? "" : ",") + f;
    return all;
}
void App::openFormats() {
    if (picking) return;
    setFocus(Field::None);
    behind = std::move(items);
    behindScroll = listScroll;
    behindRow = listRow;
    pickedBefore = formatList();
    picking = true;
    listScroll = speed = 0;
    if (listRow >= 0 || tv) listRow = 0;
    listFormats();
}
void App::listFormats() {
    items.clear();
    Item any;
    any.name = "Any format";
    items.push_back(any);
    for (const auto& f : info.formats) { Item i; i.name = f.name; i.detail = f.detail; items.push_back(std::move(i)); }
    touchUp();
}
void App::leaveFormats() {
    if (!picking) return;
    picking = false;
    items = std::move(behind);
    behind.clear();
    listScroll = behindScroll;
    speed = 0;
    if (listRow >= 0) listRow = std::max(0, behindRow);
    touchUp();
}
void App::closeFormats() {
    if (!picking) return;
    leaveFormats();
    if (formatList() != pickedBefore) doSearch();
}
void App::takeListing(const net::Listing& l) {
    if (picking) { // it goes behind the list of formats
        const auto place = std::pair{listScroll, listRow};
        std::swap(items, behind);
        picking = false;
        listScroll = behindScroll;
        listRow = behindRow;
        takeListing(l);
        picking = true;
        behindScroll = listScroll;
        behindRow = listRow;
        std::swap(items, behind);
        std::tie(listScroll, listRow) = place;
        return;
    }
    serverPath = l.found ? serverPath : l.path;
    serverFound = l.found;
    serverFormats = l.formats;
    serverQuery = l.query;
    serverIn = l.in;
    serverMore = l.next;
    if (tab != Tab::Server) return; // it is asked for again when the list is shown
    if (!l.more) { items.clear(); listScroll = std::max(0., std::exchange(wantedScroll, -1)); speed = 0; if (tv) listRow = 0; }
    while (!items.empty() && items.back().more) items.pop_back();
    if (!l.more && (l.found ? !cameFrom.empty() : !l.path.empty())) { Item i; i.name = ".."; i.folder = true; i.entry.folder = true; items.push_back(i); }
    for (const auto& e : l.entries) {
        Item i;
        i.name = e.name;
        i.folder = e.folder;
        i.entry = e;
        i.detail = !e.author.empty() ? e.author : e.format;
        if (!e.files.empty()) i.type = typeOf(e.files[0].name);
        items.push_back(std::move(i));
    }
    if (!l.next.empty()) { Item i; i.name = "MORE..."; i.more = true; items.push_back(i); }
}

void App::choose(int row) {
    if (row < 0 || row >= int(items.size())) return;
    if (picking) {
        const auto it = row ? std::find(formats.begin(), formats.end(), items[size_t(row)].name) : formats.end();
        if (!row) formats.clear();
        else if (it != formats.end()) formats.erase(it);
        else formats.push_back(items[size_t(row)].name);
        touchUp();
        return;
    }
    const auto item = items[size_t(row)];
    if (item.more) {
        if (server.listing()) return;
        if (!serverFound) server.browse(serverPath, serverMore); else server.search(serverQuery, serverIn, serverFormats, serverMore);
        touchUp();
        return;
    }
    if (tab == Tab::Stats) {
        if (item.folder) { statsOf = item.entry.path; listStats(); return; }
    } else if (tab == Tab::Local) {
        if (item.folder) { if (item.bundled >= 0) listBundle(core::toUtf8(item.path)); else listLocal(item.path); return; }
        if (removing && item.bundled < 0) {
            std::error_code ec;
            if (item.path.parent_path() == library && !library.empty()) fs::remove(item.path, ec);
            const double keep = listScroll;
            listLocal(folder);
            listScroll = keep;
            return;
        }
    } else if (item.folder) {
        if (item.name == ".." && serverFound && !cameFrom.empty()) {
            auto left = std::move(cameFrom);
            const auto to = std::move(left.back());
            left.pop_back();
            clearSearch();
            searchIn.clear();
            if (to == "stats") { tab = Tab::Stats; listStats(); }
            else { wanted = to; goBack(); }
            cameFrom = std::move(left);
        } else if (item.name == ".." && item.entry.path.empty()) {
            std::string up;
            if (!serverBack.empty()) { up = serverBack.back(); serverBack.pop_back(); }
            listServer(up);
        } else {
            serverBack.push_back(serverPath);
            listServer(item.entry.path);
        }
        return;
    }
    queue.clear();
    int index = 0;
    for (int i = 0; i < int(items.size()); ++i) {
        if (items[size_t(i)].folder || items[size_t(i)].more) continue;
        if (i == row) index = int(queue.size());
        queue.push_back(items[size_t(i)]);
    }
    skipped = 0;
    playItem(index);
}

void App::playItem(int index) {
    if (index < 0 || index >= int(queue.size())) return;
#ifdef CHIPPLAYER_GAMES
    closeGame(false);
#endif
    at = index;
    passed = 0;
    heard = 0;
    heardAt = -1;
    counted = false;
    const auto& item = queue[size_t(at)];
    message.clear();
    trouble.clear();
    server.cancelFetch();
    if (!item.entry.files.empty()) {
        server.fetch(item.entry);
    } else if (item.bundled >= 0) {
        player.open(player::openBundled(size_t(item.bundled)));
    } else {
        auto s = std::make_shared<player::Source>();
        s->name = core::toUtf8(item.path.filename());
        s->folder = item.path.parent_path();
        s->data = core::readFile(item.path, 32 << 20);
        if (s->data.empty()) say(trouble = "Could not read " + s->name);
        else player.open(std::move(s));
    }
    touchUp();
}
App::Now App::now() const {
    Now n;
    if (const auto s = player.current()) {
        n.title = s->title; n.author = s->author; n.released = s->released; n.format = s->format;
        n.length = s->length; n.song = s->song; n.songs = s->songs; n.any = true;
        n.position = player.position();
        n.playing = player.playing() && !player.finished();
    }
    const Item* item = at >= 0 && at < int(queue.size()) ? &queue[size_t(at)] : nullptr;
    n.loading = server.fetching() || player.loading();
    if (item && n.author.empty()) n.author = item->entry.files.empty() ? item->detail : item->entry.author;
    if (item && (!n.any || n.loading || !trouble.empty())) { n.title = item->name; n.author = item->detail; n.released.clear(); }
    else if (item && core::lower(item->name).find(core::lower(n.title)) != std::string::npos) n.title = item->name; // Turrican: Bonus, and not only Bonus
    n.next = at + 1 < int(queue.size());
    n.previous = at > 0 || n.any;
    n.repeat = repeat;
    n.trouble = trouble;
    return n;
}
App::Playable App::current() const {
    if (at < 0 || at >= int(queue.size())) return {};
    const auto& i = queue[size_t(at)];
    return {i.name, i.detail, i.type, i.path, i.entry, i.bundled};
}
void App::playList(std::vector<Playable> list, int first) {
    if (first < 0 || first >= int(list.size())) return;
    queue.clear();
    for (auto& p : list) { Item i; i.name = std::move(p.name); i.detail = std::move(p.detail); i.type = std::move(p.type); i.path = std::move(p.path); i.entry = std::move(p.entry); i.bundled = p.bundled; queue.push_back(std::move(i)); }
    skipped = 0;
    playItem(first);
}

void App::step(int by) {
    if (by < 0 && player.position() > 3 && shown) { player.seek(0); player.play(true); touchUp(); return; }
    if (at + by >= 0 && at + by < int(queue.size())) playItem(at + by);
}
int App::tuneAfter() const {
    const auto& lengths = player.source()->lengths;
    const int here = shown->song, all = shown->songs;
    for (int n = here + 1; n < here + all && (n <= all || repeat == Repeat::Song); ++n) { // after the last one comes the first
        const size_t i = size_t((n - 1) % all);
        if (!skipShort || i >= lengths.size() || lengths[i] <= 0 || lengths[i] >= effect) return int(i) + 1;
    }
    return repeat == Repeat::Song ? here : 0;
}
void App::goOn() {
    const int next = repeat == Repeat::Tune ? shown->song : tuneAfter();
    if (next == shown->song) { player.seek(0); player.play(true); }
    else if (next) { ++passed; player.open(player.source(), next); touchUp(); }
    else if (at >= 0 && at + 1 < int(queue.size())) step(1);
    else if (wasPlaying) { wasPlaying = false; platform.playing(false, shown->title); touchUp(); }
}
void App::changeSong(int by) {
    if (!shown || shown->songs < 2 || player.loading()) return;
    passed = 0;
    player.open(player.source(), (shown->song - 1 + by + shown->songs) % shown->songs + 1);
    touchUp();
}
void App::open(const std::vector<fs::path>& paths) {
    std::vector<Item> found;
    for (const auto& p : paths) {
        std::error_code ec;
        if (fs::is_directory(p, ec)) { tab = Tab::Local; listLocal(fs::weakly_canonical(p, ec)); page = Page::Tunes; continue; }
        const auto [title, type] = core::plainName(core::toUtf8(p.filename()));
        const auto name = core::lower(core::toUtf8(p.filename()));
        if (paths.size() > 1 && (!name.compare(0, 5, "smpl.") || p.extension() == ".ins" || core::lower(core::toUtf8(p.extension())) == ".pdx")) continue; // it belongs to another one
        Item i;
        i.name = title;
        i.path = fs::weakly_canonical(p, ec);
        if (ec) i.path = p;
        found.push_back(std::move(i));
    }
    if (tab == Tab::Local && !library.empty() && !paths.empty()) listLocal(library);
    if (found.empty()) return;
    queue = std::move(found);
    skipped = 0;
    playItem(0);
}

bool App::back() {
#ifdef CHIPPLAYER_GAMES
    if (gaming()) {
        if (settingUp) { if (asked >= 0) asked = -1; else setUp(false); } else if (typingGame) typeInGame(false); else closeGame(true);
        touchUp();
        return true;
    }
#endif
    if (focus != Field::None) { setFocus(Field::None); return true; }
    if (removing) { removing = false; touchUp(); return true; }
    if (picking && tab == Tab::Server) { closeFormats(); return true; }
    if (stereoPage && tab == Tab::Info) { stereoPage = false; if (fromPlayer) page = Page::Player; fromPlayer = false; touchUp(); return true; }
    if (shape != Shape::Wide && page == Page::Player) { page = Page::Tunes; touchUp(); return true; }
    if (tab != Tab::Info && !items.empty() && items[0].name == "..") { choose(0); return true; }
    if (tab == Tab::Server && serverFound) { clearSearch(); listServer(serverPath); return true; }
    return false;
}

void App::fill(const std::string& s) {
    if (auto* text = fieldText()) *text = core::cleanUtf8(s).substr(0, 1000);
    caret = std::string::npos;
    fresh = false;
    touchUp();
}

// --- a remote control -------------------------------------------------------------------------------

Rect App::cursorArea() const {
    if (listRow >= 0 && listArea.h > 0 && tab != Tab::Info && listRow < int(items.size()))
        return {listArea.x, listArea.y + listRow * rowHeight - listScroll, listArea.w - (listHeight > listArea.h ? 11 : 0), rowHeight};
    // The smallest thing at that place, or the nearest one when it is gone
    const Button* best = nullptr;
    double score = 1e18;
    for (const auto& b : buttons) {
        const double dx = std::max({b.area.x - cursor.x, cursor.x - b.area.right(), 0.}), dy = std::max({b.area.y - cursor.y, cursor.y - b.area.bottom(), 0.});
        const double s = (dx * dx + dy * dy) * 1e6 + b.area.w * b.area.h;
        if (s < score) { score = s; best = &b; }
    }
    return best ? best->area : Rect{};
}

// Scrolls half a page at a time: a TV takes a while to draw the list anew.
void App::showRow() {
    const double top = listRow * rowHeight;
    if (top >= listScroll && top + rowHeight <= listScroll + listArea.h) return;
    listScroll = std::clamp(top - listArea.h / 2, 0., std::max(0., listHeight - listArea.h));
    touchUp();
}

void App::move(int dx, int dy) {
    const Rect from = cursorArea();
    if (listRow >= 0 && dy) {
        if (listRow + dy >= 0 && listRow + dy < int(items.size())) {
            listRow += dy;
            showRow();
            return;
        }
        if (dy > 0) return;
    }
    const Point c{from.x + from.w / 2, from.y + from.h / 2};
    const bool inside = browser.contains(c.x, c.y);
    const Button* best = nullptr;
    double score = 1e18;
    for (const auto& b : buttons) {
        const Rect& r = b.area;
        const Point to{r.x + r.w / 2, r.y + r.h / 2};
        const double along = dx ? (to.x - c.x) * dx : (to.y - c.y) * dy;
        if (along < 3) continue;
        // How far apart they are across the direction, once they no longer overlap
        const double across = dx ? std::max({r.y - from.bottom(), from.y - r.bottom(), 0.}) : std::max({r.x - from.right(), from.x - r.right(), 0.});
        const bool near = inside && browser.contains(to.x, to.y); // things in one panel belong together
        if (dy && across > 0 && !near && listArea.contains(to.x, to.y)) continue; // the list is entered from the side
        const double gap = dx ? std::max(0., dx > 0 ? r.x - from.right() : from.x - r.right()) : std::max(0., dy > 0 ? r.y - from.bottom() : from.y - r.bottom());
        const double s = gap + 4 * across + (across > 0 && !near ? 400 : 0) + .05 * along + .3 * std::abs(dx ? to.y - c.y : to.x - c.x);
        if (s < score) { score = s; best = &b; }
    }
    if (!best) return;
    cursor = {best->area.x + best->area.w / 2, best->area.y + best->area.h / 2};
    const bool row = tab != Tab::Info && !items.empty() && listArea.contains(cursor.x, cursor.y);
    listRow = row ? std::clamp(int((cursor.y - listArea.y + listScroll) / rowHeight), 0, int(items.size()) - 1) : -1;
    if (row) showRow();
}

void App::remote(Key k) {
    if (dirty) paint(); // where things are now
    switch (k) {
    case Key::Left: move(-1, 0); nudged = true; return;
    case Key::Right: move(1, 0); nudged = true; return;
    case Key::Up: move(0, -1); nudged = true; return;
    case Key::Down: move(0, 1); nudged = true; return;
    case Key::Enter: {
        if (listRow >= 0 && listRow < int(items.size()) && listArea.h > 0) {
            const auto before = bundle + "|" + serverPath;
            const bool folder = items[size_t(listRow)].folder;
            choose(listRow);
            if (folder && before != bundle + "|" + serverPath) listRow = 0;
            break;
        }
        const Rect r = cursorArea();
        for (size_t i = buttons.size(); i-- > 0;) {
            const Rect& b = buttons[i].area;
            if (b.x != r.x || b.y != r.y || b.w != r.w || b.h != r.h) continue;
            const auto action = buttons[i].action;
            action();
            break;
        }
        break;
    }
    default: key(k);
    }
    touchUp();
}

void App::toggle() {
    if (!shown) return;
    player.play(!player.playing());
    wasPlaying = player.playing();
    platform.playing(player.playing(), shown->title);
    touchUp();
}

// --- input ----------------------------------------------------------------------------------------------

void App::mouseDown(double px, double py) {
    const Point p{px / unit, py / unit};
    down = last = p;
    lastTime = time;
    pressed = true;
    travelled = false;
    speed = 0;
    dragging = undecided = false;
    target = -1;
    for (int i = int(sliders.size()) - 1; i >= 0; --i)
        if (sliders[size_t(i)].area.contains(p.x, p.y)) {
            dragging = true;
            held = sliders[size_t(i)];
            undecided = held.tune && touchScreen;
            if (!undecided) held.move(p.x, p.y);
            touchUp();
            return;
        }
    dragList = listArea.contains(p.x, p.y);
}
void App::mouseMove(double px, double py) {
    if (!pressed) return;
    const Point p{px / unit, py / unit};
    if (dragging && undecided) {
        const double dx = std::abs(p.x - down.x), dy = std::abs(p.y - down.y);
        if (std::hypot(dx, dy) <= 9) return;
        undecided = false;
        if (dy > dx) { dragging = false; travelled = true; return; } // up or down: not meant for the tune
        held.move(down.x, down.y);
    }
    if (dragging) { held.move(p.x, p.y); touchUp(); return; }
    if (std::hypot(p.x - down.x, p.y - down.y) > (touchScreen ? 9 : 5)) travelled = true;
    if (dragList && travelled) {
        listScroll -= p.y - last.y;
        const double passed = std::max(.004, time - lastTime);
        speed += .5 * ((last.y - p.y) / passed - speed);
        touchUp();
    }
    last = p;
    lastTime = time;
}
void App::mouseUp() {
    if (!pressed) return;
    pressed = false;
    if (dragging) {
        if (undecided) held.move(down.x, down.y); // a tap
        dragging = undecided = false;
        if (target >= 0) player.seek(std::exchange(target, -1));
        touchUp();
        return;
    }
    if (travelled) { if (time - lastTime > .08 || !dragList) speed = 0; return; }
    speed = 0;
    for (size_t i = buttons.size(); i-- > 0;) {
        if (!buttons[i].area.contains(down.x, down.y)) continue;
        const auto action = buttons[i].action; // it may change the list of buttons
        action();
        touchUp();
        return;
    }
    if (focus != Field::None) setFocus(Field::None);
}
void App::wheel(double px, double py, double notches) {
    const Point p{px / unit, py / unit};
    if (listArea.contains(p.x, p.y)) { listScroll -= notches * rowHeight * 3; speed = 0; touchUp(); }
    else if (rollArea.contains(p.x, p.y)) player.seek(player.position() - notches * 2);
    else if (transport.contains(p.x, p.y)) { settings.volume = std::clamp(settings.volume + notches * .04, 0., 1.); changed(); }
}

std::string* App::fieldText() {
    return focus == Field::Address ? &address : focus == Field::Token ? &token : focus == Field::Search ? &search : nullptr;
}
void App::setFocus(Field f) {
    if (f == focus) return;
    focus = f;
    fresh = f == Field::Address || f == Field::Token; // those are mostly replaced as a whole, a search is mostly corrected
    caret = std::string::npos;                  // at the end
    platform.typing(f != Field::None, {browser.x * unit, browser.y * unit, browser.w * unit, 120 * unit},
                    f == Field::Token ? Platform::Text::Secret : f == Field::Address ? Platform::Text::Exact : Platform::Text::Words);
    touchUp();
}
void App::type(const std::string& s) {
    auto* text = fieldText();
    if (!text) return;
    if (fresh) text->clear();
    fresh = false;
    caret = std::min(caret, text->size());
    const auto clean = core::cleanUtf8(s);
    if (text->size() + clean.size() <= 1000) { text->insert(caret, clean); caret += clean.size(); }
    touchUp();
}
void App::key(Key k) {
    if (auto* text = fieldText()) {
        caret = std::min(caret, text->size());
        const auto inside = [&](size_t at) { return at < text->size() && (static_cast<unsigned char>((*text)[at]) & 0xc0) == 0x80; }; // of a letter
        const auto before = [&](size_t at) { if (at) --at; while (at && inside(at)) --at; return at; };
        const auto after = [&](size_t at) { if (at < text->size()) ++at; while (inside(at)) ++at; return at; };
        const auto go = [&](size_t to) { caret = to; fresh = false; };
        switch (k) {
        case Key::Enter:
            if (focus == Field::Search) doSearch();
            else { setFocus(Field::None); connect(address, token); }
            break;
        case Key::Escape: setFocus(Field::None); break;
        case Key::Backspace:
        case Key::Delete:
            if (fresh) { text->clear(); go(0); }
            else if (k == Key::Backspace) { const size_t to = before(caret); text->erase(to, caret - to); go(to); }
            else text->erase(caret, after(caret) - caret);
            break;
        case Key::Left: go(fresh ? 0 : before(caret)); break;
        case Key::Right: go(fresh ? text->size() : after(caret)); break;
        case Key::Home: case Key::Up: go(0); break;
        case Key::End: case Key::Down: go(text->size()); break;
        case Key::Paste: type(platform.clipboard()); break;
        case Key::SelectAll: fresh = true; break;
        case Key::Tab: if (focus != Field::Search) setFocus(focus == Field::Address ? Field::Token : Field::Address); break;
        default: break;
        }
        touchUp();
        return;
    }
    switch (k) {
    case Key::Space: toggle(); break;
    case Key::Left: player.seek(player.position() - 5); break;
    case Key::Right: player.seek(player.position() + 5); break;
    case Key::Up: settings.volume = std::min(1., settings.volume + .05); changed(); break;
    case Key::Down: settings.volume = std::max(0., settings.volume - .05); changed(); break;
    case Key::PageUp: listScroll -= listArea.h; break;
    case Key::PageDown: listScroll += listArea.h; break;
    case Key::Home: listScroll = 0; break;
    case Key::End: listScroll = listHeight; break; // drawing keeps it in bounds
    case Key::Next: step(1); break;
    case Key::Previous: step(-1); break;
    case Key::Tab:
        tab = Tab((int(tab) + 1) % 4);
        refresh();
        break;
    default: break;
    }
    touchUp();
}

// --- painting -----------------------------------------------------------------------------------------------

const Canvas& App::paint() {
    nudged = false;
    if (dirty) {
        dirty = false;
        layout();
        drawBase(base);
    }
    if (player.current() || !shown) player.view(view);
    if (target >= 0) view.position = target;
    std::memcpy(screen.pixels(), base.pixels(), size_t(base.width()) * size_t(base.height()) * 4);
    drawLive(screen);
    return screen;
}

void App::drawBase(Canvas& c) {
    buttons.clear();
    sliders.clear();
    listArea = {};
    c.clearClip();
    c.fill({0, 0, W + 1, H + 1}, theme().back);
    drawHeader(c);
    if (browser.w > 0) drawBrowser(c);
    if (scopeBox.w > 0) for (const auto& r : {scopeBox, statusBox}) { c.round(r, 3, theme().screen); c.frame(r, 3, theme().border); }
    if (voicesArea.w > 0) for (int i = 0; i < channels(); ++i) drawVoice(c, i, false);
    if (chipArea.w > 0) drawChip(c, false);
    if (stereoStrip.w > 0) drawStereoStrip(c);
    drawTransport(c);
#ifdef CHIPPLAYER_GAMES
    if (gaming()) drawGameFrame(c);
#endif
}
void App::drawLive(Canvas& c) {
    c.clearClip();
    if (scopeBox.w > 0) { drawScope(c); drawStatus(c); }
    if (voicesArea.w > 0) for (int i = 0; i < channels(); ++i) drawVoice(c, i, true);
    if (chipArea.w > 0) drawChip(c, true);
    if (rollArea.w > 0) drawRoll(c);
    drawTransportLive(c);
    c.clearClip();
#ifdef CHIPPLAYER_GAMES
    if (gaming()) {                             // it lies over the voices and the notes
        const Rect a = gameArea();
        for (int y = std::max(0, int(a.y * unit)); y < std::min(c.height(), int(a.bottom() * unit)); ++y) std::memcpy(c.pixels() + size_t(y) * size_t(c.width()) + int(a.x * unit), base.pixels() + size_t(y) * size_t(c.width()) + int(a.x * unit), size_t(std::min(int(a.w * unit), c.width() - int(a.x * unit))) * 4);
        drawGame(c);
    }
#endif
    if (tv && focus == Field::None)
        if (const Rect r = cursorArea(); r.w > 0) { c.frame(r.inset(-3), 5, 0x000000, 2); c.frame(r.inset(-2), 5, 0xffffff, 2.5); }
}

std::string clockText(double seconds) {
    const int s = std::max(0, int(seconds));
    return std::to_string(s / 60) + (s % 60 < 10 ? ":0" : ":") + std::to_string(s % 60);
}
std::string noteName(double note) {
    static const char* const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int n = int(std::lround(note));
    return names[((n % 12) + 12) % 12] + std::to_string(int(std::floor(n / 12.)) - 1);
}
}
