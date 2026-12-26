#pragma once

// What gta6d sees of the game before anything is loaded into it, and what a person is told when the plugin cannot go in
// (the launcher prints it as it is).

#include <string>

namespace gta6d {

struct AttachLook {
  bool running = false;     // the process is there, and it is plain which one is meant
  bool several = false;     // more than one of its kind is, and none could be told to be the one with the game
  bool readable = true;     // Windows lets us see what is loaded in it
  bool image = false;       // the game's own image is among that
  bool itself = false;      // none is, as the program itself was made out of the game
  bool supported = false;   // and it is a build the plugin knows
  std::string host;         // what the program that runs the game is called; empty when it is not known
};

// The game is on its way into it, or into one of them: waiting is all that is needed.
inline bool StillLoading(const AttachLook& look) {
  return (look.running || look.several) && look.readable && !look.image && !look.itself && !look.supported;
}

// Empty when the plugin may go in.
inline std::string WhyNotAttach(const AttachLook& look) {
  if ((look.running || look.several) && !look.readable) {
    const std::string who = look.host.empty() ? "the program that runs the game was started as administrator" : look.host + " runs as administrator";
    return "Windows does not let Director see into the game: " + who + ". Start Director as administrator too, or start " +
           (look.host.empty() ? std::string("the game") : look.host) + " without it.";
  }
  if (look.several && look.image) {
    return "The game is open more than once. Close all but one, then try again.";
  }
  if (look.several) {
    return "More than one " + (look.host.empty() ? std::string("program that runs the game") : look.host) +
           " is open, and it is not clear which one has the game. Close the others, or wait until the game is loaded, then "
           "try again.";
  }
  if (!look.running) {
    return "The game is not running. Start the game and wait until you can move, then run this again.";
  }
  if (look.supported) return std::string();
  if (look.itself) {
    return (look.host.empty() ? std::string("This program") : look.host) +
           " runs the game in a new way that Director does not support yet. If its launcher has a native mode, turn it off "
           "and start the game again.";
  }
  if (!look.image) {
    return "The game is not loaded yet. Wait until you can move, then try again. If you can move already, this way of running "
           "the game is not one Director knows.";
  }
  return "This version of the game is not one Director knows. It needs Xbox Series build 1.0.2.1. Nothing was loaded.";
}

}  // namespace gta6d
