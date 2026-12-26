// What the player makes of a server's answers. With an address as argument it also talks to that server.
#include "check.h"
#include "net/server.h"
#include <chrono>
#include <cstring>
#include <thread>

int main(int argc, char** argv) {
    using namespace net;
    CHECK(normalBase(" tunes.example.org/ ") == "https://tunes.example.org");
    CHECK(normalBase("http://10.0.0.2:8080/chip/?x") == "http://10.0.0.2:8080/chip");
    CHECK(normalBase("ftp://a").empty() && normalBase("").empty() && normalBase("https://").empty());
    CHECK(originOf("HTTPS://Example.org:443/a") == "https://example.org" && originOf("http://a:80") == "http://a" && originOf("https://u:p@b.c/d") == "https://b.c");
    CHECK(originOf("https://a.b/") != originOf("http://a.b/"));
    const std::string base = "https://a.b/chip/";
    CHECK(resolve(base, "files/x.sid") == "https://a.b/chip/files/x.sid");
    CHECK(resolve(base, "/x.sid?y=1:2") == "https://a.b/x.sid?y=1:2");
    CHECK(resolve(base, "//cdn.c/x") == "https://cdn.c/x");
    CHECK(resolve(base, "http://c.d/x") == "http://c.d/x");
    CHECK(resolve("https://a.b", "x") == "https://a.b/x");
    CHECK(resolve(base, "file:///etc/passwd").empty() && resolve(base, "javascript:x").empty() && resolve(base, "a b").empty());
    CHECK(escaped("a/b \xc3\xa9") == "a%2Fb%20%C3%A9");

    ServerInfo info;
    std::string error;
    CHECK(readInfo(R"({"api": "chipplayer", "version": 1, "name": "X", "search": true})", info, error) && info.name == "X" && info.search && info.filters.empty());
    CHECK(readInfo(R"({"api": "chipplayer", "version": 1, "search": true, "filters": ["author", "mood", 3, "title"], "formats": [{"name": "SID", "detail": "C64"}, {"name": "a,b"}, 4, {"name": "MOD"}]})", info, error));
    CHECK(info.filters == std::vector<std::string>({"title", "author"}) && info.formats.size() == 2 && info.formats[0].detail == "C64" && info.formats[1].name == "MOD");
    CHECK(info.stats.empty() && !info.random && readInfo(R"({"api": "chipplayer", "version": 1, "stats": ["machines", 5, "moods", "top"], "random": true})", info, error) && info.stats == std::vector<std::string>({"top", "machines"}) && info.random);
    { Listing s; CHECK(readListing(R"({"entries": [{"type": "folder", "name": "C64", "path": "machine/C64", "plays": 7}, {"type": "tune", "name": "A", "plays": -4, "files": [{"name": "a.sid", "url": "a"}]}]})", s, error) && s.entries.size() == 2 && s.entries[0].plays == 7 && s.entries[1].plays == 0); }
    CHECK(!readInfo(R"({"api": "chipplayer", "version": 2})", info, error) && !readInfo("<html>", info, error));
    Listing l;
    CHECK(readListing(R"({"path": "", "next": "p2", "later": 1, "entries": [
        {"type": "folder", "name": "Hubbard", "path": "h"},
        {"type": "tune", "name": "Commando", "author": "Rob Hubbard", "songs": 19, "lengths": [215, 10.5], "files": [{"name": "Commando.sid", "url": "f/1"}]},
        {"type": "tune", "title": "T2", "files": [{"name": "../mdat.t2", "url": "f/2"}, {"name": "smpl.t2", "url": "f/3"}]},
        {"type": "tune", "name": "no files"}, {"type": "playlist", "name": "from the future"}, 7]})", l, error));
    CHECK(l.entries.size() == 3 && l.next == "p2" && l.entries[0].folder && l.entries[1].lengths.size() == 2 && l.entries[1].songs == 19);
    CHECK(l.entries[2].name == "T2" && l.entries[2].files[0].name == "mdat.t2" && l.entries[2].files.size() == 2);
    CHECK(!readListing("{}", l, error) && !readListing("[", l, error));

    if (argc > 1) {
        Server s;
        s.configure(normalBase(argv[1]), argc > 2 ? argv[2] : "");
        const auto wait = [&](Server::Event& e) {
            for (int i = 0; i < 20000; ++i) { e = {}; if (s.poll(e)) return true; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
            return false;
        };
        Server::Event e;
        s.connect();
        CHECK(wait(e));
        std::printf("connect: %d %s %s\n", int(e.type), e.info.name.c_str(), e.error.c_str());
        s.browse("");
        CHECK(wait(e) && e.type == Server::Event::Listed);
        std::printf("browse: %zu entries, next '%s' %s\n", e.listing.entries.size(), e.listing.next.c_str(), e.error.c_str());
        for (const auto& x : e.listing.entries) if (!x.folder) {
            s.fetch(x);
            Server::Event f;
            CHECK(wait(f));
            std::printf("fetch %s: %zu bytes, %zu more files %s\n", x.name.c_str(), f.source ? f.source->data.size() : 0, f.source ? f.source->others.size() : 0, f.error.c_str());
        }
    }
    std::printf(failures ? "%d failed\n" : "all good\n", failures);
    return failures != 0;
}
