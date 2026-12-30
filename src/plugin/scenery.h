#pragma once

// Puts the world's own things back to how the film has them at the playhead (core/scenery_watch.h): what the film or its take broke
// or knocked over after that moment is whole again and where it was, the parts that flew off are gone, fires and marks on the
// ground are out. Script thread only, but for Get.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/scenery_watch.h"
#include "core/wreck_stay.h"
#include "plugin/natives.h"
#include "plugin/pools.h"

namespace gta6d::scenery {

struct Film {
  uint64_t id = 0;         // ... and its shot
  uint64_t serial = 0;     // the film alone; of a copy the render queue makes a video of, that of the film it was made from
  bool persons = false;    // the one the person has open, and not one the render queue shows
  double frame = 0;
  bool runs = false;       // the film's world: it plays, or is being exported
  bool goes_on = false;    // its frames: not while a video waits for its first picture
  bool settled = false;    // the playhead is not being dragged
  bool wreck_goes = false; // a wreck of what it went back over is still there
  const std::vector<SceneryWreck>* wrecks = nullptr;   // ... and those that are in sight; the director's axes
  // What the film does to a place and when, and where its people and vehicles are; the director's axes.
  const std::vector<SceneryMark>* marks = nullptr;
  const std::vector<SceneryMark>* places = nullptr;
};
// Each tick with the camera on.
void Keep(const Film& film);
// The director's camera is off, and no tick keeps the film any more.
void FlightEnded();

// Each tick of a recording, `seconds` by its clock. What is broken as it begins is how the person has the place.
void WhileRecording(double seconds);
// What the last look over all the game's objects found, good until the next one, and when that was (GetTickCount64): 0 while there was
// none, or where it could not be read. On the script thread.
const std::vector<pools::Kept>& LastLook();
uint64_t LookedAt();
// The recording is in the film, its second 0 at the film's frame `start`; or it is not kept, and what it did is undone.
void TakeAdded(double start, double frames_a_second);
void TakeLost();
// The recording that was added last is taken out of the film again (Discard).
void TakeTakenBack();

// The frame at which the film breaks again the first of what waits with the wreck of a vehicle (core/wreck_stay.h); far off for none.
double NextThatWaits(int item);
// What burns this near to a place (the director's axes) goes out, whoever lit it.
void FiresOut(const float at[3], float reach);
// Script thread: hands a map object's home pose to plugin/world_things.h when the film takes it over,
// and tells the keeper where a returned object belongs when it streams back in.
bool FilmTakes(uint32_t number, SceneryThing* was, bool* due);
void FilmHad(const SceneryThing& home);

// Whether the things around the camera have their bodies (core/scenery_watch.h PlaceBodies), by a look taken after `since`
// (GetTickCount64). True as well while nobody looks: with the camera off or without a film. For any thread.
bool PlaceIsSolid(uint64_t since = 0);
// When they were last looked at (GetTickCount64), 0 for never. For any thread.
uint64_t PlaceLookedAt();
bool PlaceSeenSolid();   // ... and whether they had them then
int PlaceSolidPercent(); // 0..100 share of nearby map things with collision bodies; 100 when solid

struct RestoreStats {
  int broken_fixed = 0;    // or fallen in its joints
  int moved_reset = 0;
  int parts_removed = 0;
  int left = 0;            // somebody has it, a script of the game's owns it, or the game had no reference to spare
};
// Everything that is broken anywhere, whoever did it and whenever, and everything known to have moved.
RestoreStats RestoreAll();
// As the plugin goes, once the film's vehicles are out of the game, which stood where the posts are to stand: the lamp posts and the
// like that the film or a take knocked over in their joints stand again. Not on the script thread. Waits.
void LeaveNow();

// The world's own things around a place, the nearest first, as the game has them now: for the command and for a look into a report.
struct Seen {
  uint32_t number = 0, part_of = 0;
  uint64_t model = 0;
  float away = 0;
  float at[3] = {}, turn[3] = {};   // the director's axes; the turn as the game's natives have it
  bool shown = false, broken = false, of_the_map = false, fastened = false;
  uint32_t state = 0;
};
std::vector<Seen> Look(const float center[3], float radius, size_t* all);

struct State {
  uint64_t looks = 0;
  size_t things = 0, broken = 0;       // at the last look
  size_t joints = 0, joints_old = 0;   // ... and how many things have joints that were looked at, and how many of those of an older frame
  size_t joints_known = 0;             // ... and how many of those the game had not made anew since they were last read, so that nobody read them
  size_t near_it = 0, solid = 0;       // the map's own around the camera, and those of them with a body
  float look_ms = 0, most_look_ms = 0;
  RestoreStats done;                   // since the plugin came in
  std::vector<SceneryKeeper::Change> changes;
};
State Get();   // on the script thread too

}  // namespace gta6d::scenery
