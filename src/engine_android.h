// On Android the player outlives its window: a car or the notification may use it without one. So there is one for the whole
// process, made by whoever comes first, and never taken down. The window's loop moves it on, or else a thread of its own.
#pragma once
#include "player/player.h"
#include "ui/app.h"
#include "ui/remote.h"
#include <condition_variable>
#include <mutex>

struct Engine {
    static Engine& get();                       // after start()
    static void start(const std::string& home); // the app's own folder

    static void allowWindows();                 // more than one after another: SDL would end the process, and with it the music

    std::recursive_mutex lock;                  // for app and player
    void attach(ui::Platform* window);
    void lend(ui::Platform* screen);            // to a car's display, or null: back to the window
    bool lent() const { return away; }
    bool tick();                                // true when there is something new to see
    void wake();                                // something was asked for from outside
    std::string state();                        // JSON, for the service

private:
    struct Through final : ui::Platform {       // to the window, while there is one
        ui::Platform* to = nullptr;
        void openFiles() override { if (to) to->openFiles(); }
        bool hasDiscussions() const override { return to && to->hasDiscussions(); }
        void discussions() override { if (to) to->discussions(); }
        void typing(bool on, ui::Rect r, Text t) override { if (to) to->typing(on, r, t); }
        std::string clipboard() override { return to ? to->clipboard() : ""; }
        void playing(bool, const std::string&) override {}
    } platform;
    explicit Engine(const std::string& home);
    void run();
    std::mutex sleep;
    std::condition_variable more;
    bool asked = false;
    double lastTick = 0, anchor = 0;
    ui::Platform* window = nullptr;
    bool away = false;
    bool sounding = false;
    std::string told;                           // what the service knows

public:
    player::Player player;
    ui::App app;
    ui::Remote remote;
};
