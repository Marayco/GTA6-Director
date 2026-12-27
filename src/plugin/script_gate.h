#pragma once

// Which of the game's own scripts may start.
//
// A story mission is a script the game's flow starts by its name's hash
// (START_NEW_SCRIPT_WITH_NAME_HASH). Asked to exit, a mission's script goes, and the flow starts it
// again from its beginning: a film set inside a mission is interrupted by the mission's cutscenes
// and its failures. The gate routes that one native through the plugin (an KinHook inline hook, in
// memory only), notes every start, and refuses the scripts that are held: with the mission held
// and its thread asked to exit, the world stays and the mission does not come back.

#include <cstdint>
#include <string>
#include <vector>

#include "plugin/natives.h"

namespace gta6d::script_gate {

struct Start {
  uint32_t hash = 0;       // the script's name hash
  int32_t by_thread = 0;   // the script thread that asked
  uint32_t result = 0;     // what the game answered (the new thread's id), 0 when refused
  bool refused = false;
  uint64_t at = 0;         // GetTickCount64
  // The call's argument cells. The second differs from call to call (an object of the script
  // machine's, made for the call), so a start cannot be played back later from what is kept here.
  uint64_t cells[4] = {};
};

struct State {
  bool on = false;
  uint64_t starts = 0;
  uint64_t refused = 0;
  std::vector<uint32_t> held;
  std::vector<Start> last;   // the newest last, at most kKept
};
inline constexpr size_t kKept = 48;
inline constexpr size_t kMostHeld = 16;

// Routes the native through the plugin. False, with the reason, when it could not be.
bool Install(std::string* error);
// Gives it back. False when a call may still lead into the plugin: it must then stay mapped.
bool Remove();
// The plugin leaves: gives it back, and nothing routes it through the plugin again.
bool Leave();
bool Left();
// A held script is not started (0 is answered). False when no more can be held.
bool Hold(uint32_t hash, bool held);
bool Held(uint32_t hash);
State Get();

// One of the game's script threads, as its natives tell it. On the script thread only.
struct Thread {
  int32_t id = 0;
  uint32_t hash = 0;
  bool active = false;
};
std::vector<Thread> Threads();
// Asks a thread to exit (its script cleans up and ends). On the script thread only.
void AskToExit(int32_t thread);
// The id of the thread the caller is in, and the thread that has an entity (0 for none).
int32_t ThisThread();
int32_t OwnerOf(const natives::Entity& entity);
// Whether the game says of an entity that no thread has it; false as well when it does not say.
bool Nobodys(const natives::Entity& entity);
uint32_t HashOf(int32_t thread);

}  // namespace gta6d::script_gate
