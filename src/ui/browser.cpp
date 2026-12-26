// The list of tunes on the left, or on a page of its own on a phone
#include "ui/app.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ui {

void App::screenButton(Canvas& c, Rect r, const std::string& label, std::function<void()> action, bool active) {
    const auto& t = theme();
    c.fill(r, active ? t.text : t.border);
    c.text(r, label, big ? 12.5 : 11.5, active ? t.screen : c64() ? t.bright : t.dark, Font::Mono, Align::Center);
    buttons.push_back({r, std::move(action)});
}

void App::drawBrowser(Canvas& c) {
    const auto& t = theme();
    const Rect p = browser;
    c.round(p, 5, t.border);
    const double tabH = big ? 32 : 24;
    const Rect in{p.x + 8, p.y + 8 + tabH, p.w - 16, p.h - 16 - tabH};
    c.fill(in, t.screen);
    const char* const names[] = {"LOCAL", "SERVER", "INFO", "STATS"};
    const double w = (p.w - 16) / 4;
    for (int i = 0; i < 4; ++i) {
        const Rect r{p.x + 8 + i * w, p.y + 8, w - 1, tabH};
        const bool active = int(tab) == i;
        c.round(r, 3, active ? Color(t.screen) : Color(t.border).mix(t.screen, .35));
        if (active) c.fill({r.x, r.bottom() - 4, r.w, 4}, t.screen);
        c.text(r, names[i], 12, active ? Color(t.bright) : Color(t.bright, .8f), Font::Mono, Align::Center);
        buttons.push_back({r, [this, i] { setFocus(Field::None); tab = Tab(i); refresh(); }});
    }
    if (tab == Tab::Info) drawInfo(c, in);
    else if (tab == Tab::Stats) drawStats(c, in);
    else if (tab == Tab::Server && setup) drawServerSetup(c, in);
    else drawList(c, in);
}

double App::drawField(Canvas& c, Rect r, Field f, const std::string& hint) {
    const auto& t = theme();
    const bool active = focus == f;
    std::string text = f == Field::Address ? address : f == Field::Token ? token : search;
    if (f == Field::Token) text = std::string(std::min<size_t>(text.size(), 40), '*');
    c.fill(r, t.dark);
    c.frame(r, 0, active ? t.bright : t.border, active ? 2 : 1);
    const Rect inner{r.x + 7, r.y, r.w - 14, r.h};
    const auto wide = [](const std::string& s) { return Canvas::textWidth(s, 12, Font::Mono); };
    const auto inside = [&](size_t i) { return i < text.size() && (static_cast<unsigned char>(text[i]) & 0xc0) == 0x80; };
    const auto next = [&](size_t i) { do ++i; while (inside(i)); return i; };
    size_t from = 0;                            // a long text is moved so that the cursor stays in sight
    if (text.empty() && !active) c.text(inner, hint, 12, Color(t.text, .6f), Font::Mono);
    else {
        const size_t here = std::min(caret, text.size());
        if (active) while (from < here && wide(text.substr(from, here - from)) > inner.w - 9) from = next(from);
        std::string seen = text.substr(from);
        if (active) while (!seen.empty() && wide(seen) > inner.w) { while (seen.size() > 1 && (static_cast<unsigned char>(seen.back()) & 0xc0) == 0x80) seen.pop_back(); seen.pop_back(); }
        if (active && fresh && !text.empty()) c.fill({inner.x, r.y + 4, std::min(inner.w, wide(seen)), r.h - 8}, Color(t.border, .6f));
        c.text(inner, seen, 12, t.bright, Font::Mono);
        if (active && !fresh) c.fill({inner.x + wide(text.substr(from, here - from)), r.y + r.h / 2 - 7, here < text.size() ? 2. : 7., 14}, t.bright); // a block at the end, a line in between
    }
    buttons.push_back({r, [this, f, text, from, left = inner.x, wide] {
        const auto next = [&](size_t i) { do ++i; while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xc0) == 0x80); return i; };
        const bool there = focus == f;
        setFocus(f);
        if (there) fresh = false;
        size_t at = std::min(from, text.size()); // to where it was pressed
        for (; at < text.size(); at = std::min(next(at), text.size())) if (left + wide(text.substr(from, at - from)) + wide(text.substr(at, next(at) - at)) / 2 > down.x) break;
        caret = at;
        touchUp();
    }});
    return r.bottom();
}

void App::drawServerSetup(Canvas& c, Rect in) {
    const auto& t = theme();
    const double x = in.x + 10, w = in.w - 20, h = big ? 38 : 26;
    double y = in.y + 10;
    const auto line = [&](const std::string& s, Color color) { c.text({x, y, w, 17}, s, 12, color, Font::Mono); y += 17; };
    line("TUNE SERVER", t.bright);
    y += 4;
    line("Address", t.text);
    y = drawField(c, {x, y, w, h}, Field::Address, "https://...") + 8;
    line("Token, if it wants one", t.text);
    y = drawField(c, {x, y, w, h}, Field::Token, "none") + 12;
    const bool busy = server.listing();
    screenButton(c, {x, y, 120, h}, busy ? "CONNECTING" : "CONNECT", [this] { setFocus(Field::None); connect(address, token); }, busy);
    if (connected) screenButton(c, {x + 128, y, 80, h}, "CANCEL", [this] { setup = false; address = server.address(); token = secret; refresh(); });
    y += h + 14;
    if (!message.empty()) { c.text({x, y, w, 17}, message, 12, c64() ? 0xe58a7c : 0xff8800, Font::Mono); y += 24; }
const std::vector<const char*> about = address == "https://chipplayer.dsys.org" && !connected
        ? std::vector<const char*>{"HVSC and the music of the", "Amiga, free to use. Or enter", "another server's address."}
        : std::vector<const char*>{"Any server that follows the", "API in docs/server-api.md of", "the ChipPlayer project will", "do."};
    for (const char* s : about) if (y + 17 < in.bottom()) line(s, t.text);
}

void App::drawList(Canvas& c, Rect in) {
    const auto& t = theme();
    const double x = in.x + 8, w = in.w - 16, h = big ? 34 : 20;
    double y = in.y + 6;
    if (tab == Tab::Local) {
        const bool own = !library.empty();
        if (!tv) screenButton(c, {x, y, 118, h}, own ? "ADD FILES" : "OPEN...", [this] { platform.openFiles(); });
        if (tv) y -= h + 5; // it has no files of its own to open
        else if (own) screenButton(c, {x + 124, y, 90, h}, "REMOVE", [this] { if (!bundle.empty()) listLocal(library); removing = !removing; }, removing);
        else screenButton(c, {x + 124, y, 64, h}, "HOME", [this] { listLocal(core::homeFolder()); }, false);
        if (!own && !tv && !player::bundledTunes().empty()) screenButton(c, {x + 194, y, w - 194, h}, "BUNDLED", [this] { listBundle("/"); }, !bundle.empty());
        y += h + 5;
        std::string place = own ? (removing ? "Tap a tune to remove it" : "MY TUNES") : core::toUtf8(folder);
        if (!bundle.empty()) place = bundle == "/" ? "BUNDLED TUNES" : bundle == "c64" ? "COMMODORE 64" : "AMIGA AND PC";
        const std::string home = core::toUtf8(core::homeFolder());
        if (!own && home.size() > 1 && !place.compare(0, home.size(), home)) place = "~" + place.substr(home.size());
        // The last folder says more than the first ones.
        if (Canvas::textWidth(place, 12, Font::Mono) > w) {
            for (size_t cut; (cut = place.find_first_of("/\\", 1)) != std::string::npos && Canvas::textWidth("\xe2\x80\xa6" + place, 12, Font::Mono) > w;) place.erase(0, cut);
            place = "\xe2\x80\xa6" + place;
        }
        c.text({x, y, w, 17}, place, 12, removing ? t.bright : t.text, Font::Mono);
        y += 20;
    } else {
        if (info.search) {
            y = drawField(c, {x, y, w - 76, h}, Field::Search, searchIn == "title" ? "Search titles" : searchIn == "author" ? "Search composers" : "Search");
            const bool clear = serverFound && focus != Field::Search && !picking;
            screenButton(c, {x + w - 70, y - h, 70, h}, clear ? "CLEAR" : "FIND", [this, clear] {
                if (clear) clearSearch();
                doSearch();
            });
            y += 5;
            const size_t count = info.filters.size() + !info.formats.empty();
            const double each = (w + 4) / double(std::max<size_t>(1, count));
            for (size_t i = 0; i < info.filters.size(); ++i) { // each is on or off; with none on, a search looks everywhere
                const auto& f = info.filters[i];
                screenButton(c, {x + double(i) * each, y, each - 4, h}, f == "title" ? "TITLE" : "COMPOSER", [this, f] { toggleFilter(f); }, filtered(f));
            }
            if (!info.formats.empty()) {
                const Rect r{x + double(count - 1) * each, y, each - 4, h};
                const bool lit = picking || !formats.empty();
                const auto n = std::to_string(formats.size());
                screenButton(c, r, picking ? "DONE" : formats.empty() ? "FORMAT  " : n + (formats.size() > 1 ? " FORMATS  " : " FORMAT  "), [this] { if (picking) closeFormats(); else openFormats(); }, lit);
                const double ax = r.right() - 13, ay = r.y + r.h / 2;
                if (!picking) c.polygon({{ax - 4, ay - 2.5}, {ax + 4, ay - 2.5}, {ax, ay + 3}}, lit ? t.screen : c64() ? t.bright : t.dark);
            }
            if (count) y += h + 5;
        }
        std::string of = serverFormats;
        for (size_t k = 0; (k = of.find(',', k)) != std::string::npos; k += 2) of.insert(k + 1, " ");
        const std::string place = picking ? "Tick one or more" : serverFound ? "Found: " + serverQuery + (serverQuery.empty() || of.empty() ? "" : " in ") + of : info.name + (serverPath.empty() ? "" : ": " + serverPath);
        c.text({x, y, w - 60, 17}, place, 12, t.text, Font::Mono);
        screenButton(c, {x + w - 54, y - (big ? 2 : 0), 54, big ? 24. : 17.}, "SETUP", [this] { setup = true; });
        y += big ? 26 : 20;
    }

    drawItems(c, in, y);
}

// Makes links of the names in a line that is there already: each leads to everything by that composer.
void App::drawAuthors(Canvas& c, Rect r, const std::string& names, double size, Color ink, bool right) {
    const double all = Canvas::textWidth(names, size, Font::Mono), start = right && all < r.w ? r.right() - all : r.x;
    for (size_t from = 0; from < names.size();) {
        const size_t end = std::min(names.find(", ", from), names.size());
        const auto name = names.substr(from, end - from);
        const double x = start + Canvas::textWidth(names.substr(0, from), size, Font::Mono), wide = std::min(Canvas::textWidth(name, size, Font::Mono), r.right() - x);
        from = end + 2;
        if (wide < 12) break;
        if (name.find_first_of("<?") != std::string::npos || (tab == Tab::Server && serverFound && serverIn == "author" && core::lower(serverQuery) == core::lower(name))) continue;
        const double under = r.y + r.h / 2 + size * .55 + 1;
        c.line(x, under, x + wide, under, Color(ink.rgb, .4f));
        const double top = std::max(r.y, listArea.y), bottom = std::min(r.bottom(), right ? listArea.bottom() : r.bottom()); // the last row may be cut off
        buttons.push_back({{x - 3, right ? top : r.y, wide + 6, bottom - (right ? top : r.y)}, [this, name] { searchAuthor(name); }});
    }
}

// The rows of a list, from y on
void App::drawItems(Canvas& c, Rect in, double y) {
    const auto& t = theme();
    const double x = in.x + 8, w = in.w - 16;
    c.line(in.x + 4, y, in.right() - 4, y, t.border);
    y += 3;
    const bool note = !message.empty();
    listArea = {in.x + 4, y, in.w - 8, in.bottom() - 4 - y - (note ? 24 : 0)};
    if (note) c.text({x, listArea.bottom() + 4, w, 17}, message, 12, c64() ? 0xf0a090 : 0xffa040, Font::Mono);
    listHeight = double(items.size()) * rowHeight;
    listScroll = std::clamp(listScroll, 0., std::max(0., listHeight - listArea.h));
    if (items.empty()) {
        std::vector<std::string> text = {"No tunes here."};
        if (tab == Tab::Server) { if (server.listing()) text = {"LOADING..."}; else if (serverFound) text = {"Nothing found."}; }
        else if (tab == Tab::Stats) text = {server.counting() ? "LOADING..." : stats == Stats::Mine ? "Nothing yet: play a tune." : "Nothing in this time."};
        else if (!library.empty()) text = {"No tunes yet.", "", "ADD FILES copies tunes from", "this device into the player."};
        for (size_t i = 0; i < text.size(); ++i) c.text({x, listArea.y + 6 + 17. * double(i), w, 17}, text[i], 12, t.text, Font::Mono);
        return;
    }
    c.setClip(listArea);
    const bool bar = listHeight > listArea.h;
    const double size = big ? 13.5 : 12;
    const int first = int(listScroll / rowHeight), last = std::min(int(items.size()) - 1, int((listScroll + listArea.h) / rowHeight));
    const Item* playing = at >= 0 && at < int(queue.size()) ? &queue[size_t(at)] : nullptr;
    for (int i = first; i <= last; ++i) {
        const auto& item = items[size_t(i)];
        const Rect r{listArea.x, listArea.y + i * rowHeight - listScroll, listArea.w - (bar ? 11 : 0), rowHeight};
        const bool chosen = playing && !picking && !item.folder && !item.more && item.path == playing->path && item.bundled == playing->bundled &&
                            (item.entry.files.empty() ? playing->entry.files.empty() : !playing->entry.files.empty() && item.entry.files[0].url == playing->entry.files[0].url);
        if (chosen) c.fill(r, t.text);
        const Color ink = chosen ? t.screen : item.folder || item.more ? t.text : t.bright;
        const std::string& tag = tab == Tab::Stats ? item.plays : item.type;
        const double small = size - 1, type = tag.empty() ? 0 : Canvas::textWidth("MODX", small, Font::Mono) + 8, room = r.w - type;
        const double detail = item.detail.empty() ? 0 : std::min(room * .42, Canvas::textWidth(item.detail, small, Font::Mono) + 8);
        double left = r.x + 6;
        if (tab == Tab::Stats && item.name != "..") { // its place in the list
            const int place = i + (items[0].name != "..");
            const double wide = Canvas::textWidth("25", small, Font::Mono);
            c.text({left - 2, r.y, wide, r.h}, std::to_string(place), small, chosen ? Color(t.screen) : Color(t.text, .7f), Font::Mono, Align::Right);
            left += wide + 5;
        }
        if (picking) { // a box to tick
            const bool ticked = i ? std::find(formats.begin(), formats.end(), item.name) != formats.end() : formats.empty();
            const double a = size - 1, top = r.y + (r.h - a) / 2;
            c.frame({left, top, a, a}, 0, ink, 1.5);
            if (ticked) c.fill({left + 3, top + 3, a - 6, a - 6}, ink);
            left += a + 8;
        }
        c.text({left, r.y, r.x + room - 6 - detail - left, r.h}, (item.folder ? "/" : "") + item.name, size, ink, Font::Mono);
        const Rect who{r.x + room - 6 - detail + 8, r.y, detail - 8, r.h};
        if (detail > 0) c.text(who, item.detail, small, chosen ? t.screen : t.text, Font::Mono, Align::Right);
        if (type > 0) c.text({r.right() - type - 2, r.y, type - 2, r.h}, tag, small, chosen ? Color(t.screen) : Color(t.text, .7f), Font::Mono, Align::Right);
        const Rect hit{r.x, std::max(r.y, listArea.y), r.w, std::min(r.bottom(), listArea.bottom()) - std::max(r.y, listArea.y)};
        if (hit.h > 0) buttons.push_back({hit, [this, i] { setFocus(Field::None); const bool tick = picking; choose(i); if (!tick && shape != Shape::Wide && !items.empty() && at >= 0 && (server.fetching() || player.loading())) page = Page::Player; }});
        if (detail > 0 && hit.h > 6 && linksAuthors() && !item.entry.author.empty() && item.detail == item.entry.author) drawAuthors(c, who, item.detail, small, chosen ? t.screen : t.text, true);
    }
    c.clearClip();
    if (bar) {
        const Rect track{listArea.right() - 9, listArea.y, 9, listArea.h};
        c.fill(track, t.dark);
        const double thumb = std::max(24., track.h * listArea.h / listHeight);
        c.fill({track.x + 1, track.y + (track.h - thumb) * listScroll / (listHeight - listArea.h), 7, thumb}, t.border);
        sliders.push_back({{track.x - (big ? 14 : 2), track.y, track.w + (big ? 14 : 2), track.h}, [this, track, thumb](double, double y) {
            listScroll = std::clamp((y - track.y - thumb / 2) / (track.h - thumb), 0., 1.) * (listHeight - listArea.h);
        }});
    }
}

void App::stepper(Canvas& c, Rect r, const std::string& label, const std::string& text, std::function<void(int)> action) {
    const auto& t = theme();
    c.text({r.x, r.y, r.w - 146, r.h}, label, 12, t.text, Font::Mono);
    screenButton(c, {r.right() - 142, r.y, 38, r.h}, "-", [action] { action(-1); });
    c.text({r.right() - 102, r.y, 62, r.h}, text, 12, t.bright, Font::Mono, Align::Center);
    screenButton(c, {r.right() - 38, r.y, 38, r.h}, "+", [action] { action(1); });
}

// Everything about stereo that the panels have, and for screens without room for those
void App::drawStereoPage(Canvas& c, Rect in) {
    const auto& t = theme();
    const double h = big ? 32 : 22, w = std::min(in.w - 16, 360.), step = std::min(h + 6, (in.h - 12) / 6);
    Rect r{in.x + 8, in.y + 8, w, std::min(h, step - 2)};
    const auto number = [](double v) { return std::to_string(int(std::lround(v))); };
    listArea = {};
    screenButton(c, {r.x, r.y, 70, r.h}, "BACK", [this] { stereoPage = false; if (fromPlayer) page = Page::Player; fromPlayer = false; });
    const auto row = [&](const std::string& label, double& value, double by, double high, const std::string& text) {
        r.y += step;
        stepper(c, r, label, text, [this, v = &value, by, high](int way) { *v = std::clamp(std::round(*v / by + way) * by, 0., high); changed(); });
    };
    if (arcade()) { c.text({r.x, r.y + step, w, r.h}, "This tune keeps its own stereo", 12, t.text, Font::Mono); return; }
    if (!c64()) {
        row("WIDTH", settings.width, .1, 1, number(settings.width * 100) + "%");
        if (channels() > pr::voices) { c.text({r.x, r.y + step, w, r.h}, "This module places its voices", 12, t.text, Font::Mono); return; }
        const bool own = std::all_of(settings.pan.begin(), settings.pan.end(), [](double p) { return p > 1; });
        screenButton(c, {r.right() - 142, in.y + 8, 142, r.h}, "PAN AS IN TUNE", [this] { settings.pan.fill(player::Settings::ownPan); changed(); }, own);
        for (int i = 0; i < pr::voices; ++i) {
            const double pan = settings.pan[size_t(i)] <= 1 ? settings.pan[size_t(i)] : double(view.ports[size_t(i)].pan); // the tune's own
            const int side = int(std::lround(pan * 100));
            r.y += step;
            stepper(c, r, "PAN " + std::to_string(i + 1), side ? (side < 0 ? "L" : "R") + std::to_string(std::abs(side)) : "C", [this, i, pan](int way) {
                settings.pan[size_t(i)] = std::clamp(std::round(pan * 10 + way) / 10, -1., 1.);
                changed();
            });
        }
        return;
    }
    auto& d = settings.dual;
    if (ownStereo()) { c.text({r.x, r.y + step, w, r.h}, "This tune is in stereo already", 12, t.text, Font::Mono); return; }
    screenButton(c, {r.right() - 142, r.y, 142, r.h}, d.on ? "DUAL SID IS ON" : "DUAL SID IS OFF", [this] { settings.dual.on = !settings.dual.on; changed(); }, d.on);
    row("DETUNE", d.detune, 2, 100, number(d.detune) + " ct");
    row("PULSE", d.pulse, 50, 2000, number(d.pulse));
    row("CUTOFF", d.cutoff, 25, 1000, number(d.cutoff));
    row("WIDTH", d.width, .1, 1, number(d.width * 100) + "%");
    r.y += step;
    const double each = (w + 6) / sr::voices;
    for (int i = 0; i < sr::voices; ++i) {
        const char* const names[] = {"LEFT", "BOTH", "RIGHT"};
        const int side = int(d.side[size_t(i)]);
        screenButton(c, {r.x + i * each, r.y, each - 6, r.h}, std::to_string(i + 1) + ": " + names[side], [this, i, side] {
            const int next = side == 1 ? 0 : side == 0 ? 2 : 1; // both, left, right
            settings.dual.side[size_t(i)] = player::Side(next);
            if (next != 1) settings.dual.on = true;
            changed();
        }, d.on && side != 1);
    }
}

void App::drawInfo(Canvas& c, Rect in) {
    if (stereoPage) { drawStereoPage(c, in); return; }
    const auto& t = theme();
    const double x = in.x + 8, w = in.w - 16, h = big ? 32 : 20;
    double y = in.y + 8;
    const auto line = [&](const std::string& s, Color color) {
        if (s.empty()) return;
        c.text({x, y, w, 17}, s, 12, color, Font::Mono);
        y += 17;
    };
    if (shown) {
        line(shown->title, t.bright);
        if (linksAuthors() && !shown->author.empty()) drawAuthors(c, {x, y, w, 17}, shown->author, 12, t.text, false);
        line(shown->author, t.text);
        line(shown->released, t.text);
        line(shown->format, t.text);
        char text[80];
        std::snprintf(text, sizeof text, "%d channels, %.0f Hz player", int(shown->channels.size()), shown->rate);
        line(text, t.text);
        if (player.source()) line(player.source()->name, t.text);
        line(shown->remark, t.text);
    } else {
        line("ChipPlayer " CHIPPLAYER_VERSION, t.bright);
        line("Plays SID tunes and modules.", t.text);
    }
    y += 6;
    c.line(in.x + 4, y, in.right() - 4, y, t.border);
    y += 6;
    line("Tunes without an end play for", t.text);
    const auto change = [this](double by) {
        settings.endless = std::clamp(settings.endless + by, 30., 1800.);
        changed();
        say("This counts from the next tune on");
    };
    y += 2;
    screenButton(c, {x, y, 34, h}, "-", [=] { change(settings.endless > 60 ? -60 : -30); });
    c.text({x + 38, y, 64, h}, clockText(settings.endless), 12, t.bright, Font::Mono, Align::Center);
    screenButton(c, {x + 106, y, 34, h}, "+", [=] { change(settings.endless >= 60 ? 60 : 30); });
    if (platform.hasAbout()) screenButton(c, {in.right() - 78, y, 70, h}, "ABOUT", [this] { platform.about(); });
    const bool beside = w > 520;                // a phone on its side has no room below
    if (!beside) y += h + 6;
    const double box = big ? 16 : 12, left = beside ? x + 170 : x, top = y + (h - box) / 2, wide = beside ? 260 : w;
    c.frame({left + 1, top, box, box}, 0, t.bright, 1.5);
    if (skipShort) c.fill({left + 4, top + 3, box - 6, box - 6}, t.bright);
    c.text({left + box + 9, y, wide - box - 9, h}, "Skip tunes under 10 seconds", 12, t.bright, Font::Mono);
    buttons.push_back({{left, y, wide, h}, [this] { skipShort = !skipShort; save(); }});
    y += h + 2;
    c.frame({x + 1, y + (h - box) / 2, box, box}, 0, t.bright, 1.5);
    if (reporting) c.fill({x + 4, y + (h - box) / 2 + 3, box - 6, box - 6}, t.bright);
    c.text({x + box + 9, y, w - box - 9, h}, "Count my plays in STATS", 12, t.bright, Font::Mono);
    buttons.push_back({{x, y, std::min(w, 320.), h}, [this] { reporting = !reporting; save(); }});
    y += h + 6;
    screenButton(c, {x, y, w, h}, "STEREO...", [this] { stereoPage = true; fromPlayer = false; listScroll = 0; });
    y += h + 8;
    if (shown) { line("ChipPlayer " CHIPPLAYER_VERSION, t.text); y += 5; }
    c.line(in.x + 4, y, in.right() - 4, y, t.border);
    y += 4;

    listArea = {in.x + 4, y, in.w - 8, in.bottom() - 4 - y};
    const auto* names = shown ? &shown->names : nullptr;
    listHeight = names ? double(names->size()) * 17 : 0;
    listScroll = std::clamp(listScroll, 0., std::max(0., listHeight - listArea.h));
    if (!names || names->empty()) return;
    c.setClip(listArea);
    for (size_t i = size_t(listScroll / 17); i < names->size(); ++i) {
        const double at = listArea.y + double(i) * 17 - listScroll;
        if (at > listArea.bottom()) break;
        char number[8];
        std::snprintf(number, sizeof number, "%02d", int(i % 1000) + 1);
        c.text({x, at, 24, 17}, number, 11, t.text, Font::Mono);
        c.text({x + 28, at, w - 28, 17}, (*names)[i], 12, t.bright, Font::Mono);
    }
    c.clearClip();
}
}
