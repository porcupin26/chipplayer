// A tune server, as docs/server-api.md describes it. Requests run in the background; poll() hands over what came back.
#pragma once
#include "net/http.h"
#include "player/song.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace net {

struct FileRef { std::string name, url; };
struct Entry {
    bool folder = false;
    std::string name, path;           // the path is for folders
    std::string title, author, format;
    int songs = 1;
    std::vector<double> lengths;      // seconds, one for each song
    std::vector<FileRef> files;       // the first is the tune
    int plays = 0;                    // in the statistics
};
struct Listing {
    std::string path, query;          // one of them says what was asked for
    bool found = false;               // it answers a search: the query may be empty if there are formats
    std::string in, formats;          // where the query was looked for, and in which formats; with commas, empty for all
    std::vector<Entry> entries;
    std::string next;                 // where the list goes on, or empty
    bool more = false;                // it continues one that came before
};
struct ServerInfo { std::string name; bool search = false;
    std::vector<std::string> filters; // where a search can look: title, author
    struct Format { std::string name, detail; };
    std::vector<Format> formats;      // what a search can be limited to
    std::vector<std::string> stats;   // its lists of what is played most: top, rising, composers, machines
    bool random = false;              // it can choose a tune
};

// Pure functions, for the tests
std::string normalBase(const std::string& typed);                         // "" when it cannot be an address
std::string originOf(const std::string& url);                             // scheme, host and port
std::string resolve(const std::string& base, const std::string& link);    // "" when it is neither http nor https
std::string escaped(const std::string& text);                             // for a query
bool readInfo(const std::string& json, ServerInfo&, std::string& error);
bool readListing(const std::string& json, Listing&, std::string& error);

// Asks at once and waits for the answer. `call` is browse or search, the argument a path or a query.
bool fetchListing(const std::string& base, const std::string& token, const std::string& call, const std::string& argument, const std::string& in, const std::string& formats,
                  const std::string& cursor, Listing&, std::string& error, const std::atomic<bool>& cancel);
std::string cleanToken(const std::string&);

class Server {
public:
    ~Server();
    void configure(const std::string& base, const std::string& token);
    const std::string& address() const { return base; }

    void connect();
    void browse(const std::string& path, const std::string& cursor = "");
    void search(const std::string& query, const std::string& in = "", const std::string& formats = "", const std::string& cursor = "");
    void fetch(const Entry&);
    void cancelFetch();
    void stats(const std::string& list, const std::string& period, const std::string& of);
    void cancelStats();
    void random();
    void report(const std::string& file); // somebody has listened to it; there is no answer
    bool counting() const { return numbers != nullptr; }
    bool listing() const { return list != nullptr; }
    bool fetching() const { return tune != nullptr; }

    struct Event {
        enum Type { Connected, Listed, Fetched, ListFailed, FetchFailed, Counted, Chosen, CountFailed } type;
        ServerInfo info;
        Listing listing;
        std::shared_ptr<player::Source> source;
        std::string error;
    };
    bool poll(Event&);                // true while there is something new

private:
    struct Task {
        std::thread thread;
        std::atomic<bool> cancel{false}, done{false};
        Event result{};
    };
    std::string base, token;
    std::unique_ptr<Task> list, tune, numbers, note;
    std::vector<std::unique_ptr<Task>> old;
    void start(std::unique_ptr<Task>& slot, std::function<void(Event&, const std::atomic<bool>&)>);
    void drop(std::unique_ptr<Task>& slot);
    void ask(const std::string& call, const std::string& argument, const std::string& in, const std::string& formats, const std::string& cursor);
};
}
