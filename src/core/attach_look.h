#pragma once

// What gta6d sees of the game before anything is loaded into it, and what a person is told when the plugin cannot go in
// (the launcher prints it as it is).

#include <string>

namespace gta6d {

struct AttachLook {
  bool running = false;     // the process is there, and it is plain which one is meant
  bool several = false;     // more than one of that name is, and none could be told to be the one with the game
  bool readable = true;     // Windows lets us see what is loaded in it
  bool image = false;       // the game's own image is among that
  bool supported = false;   // and it is a build the plugin knows
};

// Empty when the plugin may go in.
inline std::string WhyNotAttach(const AttachLook& look) {
  if ((look.running || look.several) && !look.readable) {
    return "Windows does not let Director see into the game: Vodka runs as administrator. Start Director as administrator "
           "too, or start Vodka without it.";
  }
  if (look.several) {
    return "More than one Vodka is open, and it is not clear which one has the game. Close the others, or wait until the "
           "game is loaded, then try again.";
  }
  if (!look.running) {
    return "The game is not running. Start the game and wait until you can move, then run this again.";
  }
  if (look.supported) return std::string();
  if (!look.image) {
    return "The game is not loaded yet. Wait until you can move, then try again. If you can move already, this way of running "
           "the game is not one Director knows.";
  }
  return "This version of the game is not one Director knows. It needs Xbox Series build 1.0.2.1. Nothing was loaded.";
}

}  // namespace gta6d
