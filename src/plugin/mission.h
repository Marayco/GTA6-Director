#pragma once

// The game's mission, kept out of the film's way.
//
// A story mission takes the player's character as its own (GET_ENTITY_SCRIPT names its thread) and
// runs cutscenes, objectives and failures over whatever is being filmed. While the person wants the
// mission held (Settings::hold_mission, World > Hold the mission), the script that has the player
// is asked to exit, and the gate (plugin/script_gate.h) refuses it when the game's flow starts it
// again: the game then goes on in free play, at the place the mission starts from. Measured on
// 1.0.2.1 with the prologue (2026-12-15): asked to exit alone, the mission came back from its
// beginning within seconds; held as well, the flow asked for it once, was refused and did not ask
// again, and the player had control. Ending the mission left a wanted level of four: it is cleared.
//
// Letting the mission run only opens the gate again: the flow does not ask a second time on its
// own, so the mission comes back when the game loads the save (from its last checkpoint there).

#include <cstdint>
#include <string>

namespace gta6d::mission {

struct State {
  bool can = false;      // the game's script start goes through the gate
  bool wish = false;     // the person wants the mission held
  bool held = false;     // wanted, and no mission has the player now
  int32_t thread = 0;    // a mission's thread that has the player (asked to exit while held)
  uint32_t script = 0;   // the mission last ended, by its name's hash; 0 for none
  uint64_t ended = 0;    // missions ended since the plugin came
  uint64_t refused = 0;  // starts of held scripts refused
  std::string problem;   // why it cannot be held, when it cannot
};

// Adds the step that keeps the wish (before the script tick goes in).
void Init();
State Get();

}  // namespace gta6d::mission
