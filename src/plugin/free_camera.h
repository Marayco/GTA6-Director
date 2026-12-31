#pragma once

// The free camera: the director's own script camera (plugin/game.h), flown by the plugin's fly
// camera (plugin/fly.h) while the game gets no mouse and no keys (the flight takes the raw input,
// plugin/game_input.h holds back the rest and frees the cursor), with the editor up
// (plugin/overlay.h).
//
// The Record key starts a take, from the flight or from the game itself with one press, and ends it; the
// free camera's key ends a take too.
//
// Its key (F2 unless the person chose another in Settings > Keys, plugin/keys.h) turns it on and
// off while the game's window is in front. A watcher here reads the director's keys
// (core/director_keys.h); the keys held to fly are the fly camera's.

#include <cstdint>
#include <string>

namespace gta6d::free_camera {

struct State {
  bool supported = false;
  bool on = false;
  bool recording = false;    // record mode: a take is being recorded, the person plays
  uint64_t presses = 0;      // presses of a director key the watcher acted on
  std::string last;          // what the last one did, or why it did nothing
};

// Call once after the plugin has identified its host. In the supported build, starts watching the
// director's keys.
void Init(bool supported_build);
// Leaves the free camera if it is on, and stops watching. Before the script tick comes out.
void Shutdown();

bool Enter(std::string* error);
bool Leave(std::string* error);
// Asks the watcher thread to leave free camera asynchronously (safe from UI / script threads).
void RequestLeave();
// Turns it on as soon as the game's scripts run again: asked for in the pause menu, where they stand (plugin/vise_entry.cpp).
// Forgotten when they do not within half a minute, or when the free camera's own key comes first.
void OpenOnceRunning();
// Record mode: from the free camera the person gets the game back and plays, while the view the game
// shows and their character are recorded (plugin/record.h); ending it goes back into the free camera
// and puts the take on the timeline (plugin/director.h AddTake), as a camera of its own or, asked for
// an actor (director::RecordTakeFor, the Actor page's Record path), as a take on that actor's track.
// The police and the enemies go after the person as the game has them (plugin/hunt.h).
// `editor_shown` (Show director) keeps the whole editor on screen through the take, the game in its
// picture; it listens to nothing until the take ends. `from_the_game`: with the free camera off it is turned
// on first, without the editor coming up. `count`: the seconds the person has in the actor's place before it is recorded; below 0
// three for an actor's path and none else. Stopped before they are over, nothing is recorded and the film is as it was.
bool StartRecording(bool editor_shown, std::string* error, bool from_the_game = false, int count = -1);
bool StopRecording(std::string* error);
bool Recording();   // and while it is counted down to
int CountLeft();    // the seconds still to go then, 0 for no count
State Get();

}  // namespace gta6d::free_camera
