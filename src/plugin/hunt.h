#pragma once

// The police and the enemies after the person's character (core/kept_hunt.h). While the director's camera is on nobody wants
// the character, which is held and hidden. A recording and the game after the camera have them as they were. With
// Settings::ignore_while_recording nobody goes after the character during a recording either.

#include <cstdint>
#include <vector>

#include "core/left_behind.h"
#include "plugin/game.h"

namespace gta6d::hunt {

// Adds its step to the script tick, after the recorder's and the director's. Before script_tick::Install.
void Init();

// On the script thread, each tick of the director's camera. The first keeps the hunt as it is.
void KeepAway();
// On the script thread, as the camera goes: the game has its police again. The stars come a moment later, or for a recording
// with its first ticks, when the character stands where it plays. May be called twice.
void LetGo(bool for_a_recording);
// The same with the stars at once, as the plugin goes.
void LetGoNow();

// On the script thread, each tick of a recording, and once after it.
void WhileRecording(const game::Entity& player);
void RecordingEnded();

// On the script thread: who of those around fights the character.
std::vector<game::Entity> Fighters(const game::Entity& player);

// Whether a ped's model (its key) is one of the police's or of SWAT.
bool IsPolice(uint64_t model);

// From any thread: what is kept does not come back.
void Forget();

struct State {
  bool held = false;      // nobody wants the character now
  bool ignored = false;   // and people take no notice of it: a recording with ignore_while_recording
  int stars = 0;          // kept, to be given back
  int fighters = 0;
  bool kept() const { return stars > 0 || fighters > 0; }
};
State Get();

// What is not given back yet, for the next plugin (once no tick comes any more), and that plugin's part, on the script thread.
void Left(LeftGame* left);
void GiveBackLeft(const LeftGame& left);

}  // namespace gta6d::hunt
