// What an iPhone or iPad wants of a music player: its file picker, the lock screen, and good manners with the loudspeaker.
#pragma once
#include "ui/app.h"
#include <functional>
#include <string>
#include <vector>

namespace ios { // all of it on the main thread, which is the one the player runs on
std::string home();                              // the app's own folder. It has another name after each update, so paths are kept relative to it.
void begin(ui::App&);                            // the buttons on the lock screen, headphones and the car work it from now on
void end();
void show(ui::App&);                             // on the lock screen; cheap when nothing has changed
void loud();                                     // the sound has just been opened: it is music, and others stop for it
void rest(double seconds);                       // until something happens
void pickFiles(std::function<void(std::vector<std::string>)>); // copies, which are ours to take away
}
