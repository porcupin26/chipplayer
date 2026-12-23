// The player for those who have no screen of ours: a car, a watch, a voice. It offers the tunes as lists of folders and
// tunes with an id each, and remembers what was played. Only Android uses it, but nothing in here belongs to Android.
#pragma once
#include "ui/app.h"
#include <map>
#include <memory>
#include <mutex>

namespace ui {

class Remote {
public:
    // `lock` guards the app. Asking a server may take long, so it is not held meanwhile.
    Remote(App&, std::recursive_mutex& lock, const std::filesystem::path& memory);

    struct Node { std::string id, title, detail; bool folder = false; };
    // "/" is the top; "find:words" looks for words. False with an error when a list cannot be had.
    bool children(const std::string& id, std::vector<Node>&, std::string& error);
    bool play(const std::string& id, std::string& error);       // a tune, and the rest of its list after it
    bool playWords(const std::string& said, std::string& error); // nothing said: go on with what was played last
    bool resume(std::string& error);                            // the same, or the first bundled tune
    void remember();                                            // to be called now and then: notes what plays

    static std::string cleanWords(const std::string& said);     // "Commando by Rob Hubbard": commando rob hubbard

private:
    struct List { std::vector<Node> nodes; std::vector<App::Playable> tunes; };
    App& app;
    std::recursive_mutex& lock;
    std::filesystem::path memory;
    std::mutex cacheLock;
    std::vector<std::pair<std::string, std::shared_ptr<const List>>> cache; // the newest last
    std::vector<std::pair<std::string, App::Playable>> recent;  // the server they came from, and the tune; the newest first
    std::string noted;

    std::shared_ptr<const List> list(const std::string& id, std::string& error);
    bool fetch(const std::string& id, List&, std::string& error);
    void add(List&, const std::string& id, App::Playable) const;
    static std::string keyOf(const App::Playable&);
    void load();
    void store() const;
};
}
