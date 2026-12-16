#pragma once

// The game's full-screen notices, answered with nobody at the keyboard (core/game_notice.h).
//
// A watch of its own (the game's scripts stand at a notice, so nothing of the tick can do it): when
// no script has run for a second and a half it takes the game's next frame, and when that is a
// notice's backdrop it presses the notice's key in the game's own key reads. By itself only while the
// editor has the game's keys (the person cannot answer then) and the person has not switched it off
// (Settings::answer_notices); asked to (Answer, `game notice`, the editor's "Answer it"), whenever a
// notice is up.

#include <cstdint>
#include <string>

namespace gta6d::notices {

struct State {
  bool watching = false;   // the watch runs
  bool up = false;         // a notice is in the picture and the scripts stand
  bool answering = false;  // a key of the watch's is held, or the game has its time after one
  bool gave_up = false;    // every key was tried and it stands: it is the person's
  bool wish = false;       // the person wants notices answered (the setting)
  bool may = false;        // the watch answers by itself (the setting, with the editor up or not)
  int tried = 0;           // keys pressed at the notice that is up
  uint64_t answered = 0;   // notices that went after a key of the watch's, since the plugin came
  uint64_t looks = 0;      // frames looked at
  uint64_t seen = 0;       // ... that were a notice
  std::string last_key;    // the key last pressed: "R", "Shift", "Space"
};

// Starts the watch, in the supported build. After the script tick's Init.
void Init(bool supported_build);
// Ends it. Before the editor's drawing and the game's input come out.
void Shutdown();
State Get();
// The notice that is up is answered now, whoever has the keys: its keys once round.
void Answer();

}  // namespace gta6d::notices
