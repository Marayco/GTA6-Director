#pragma once

// Loose mission/cutscene script objects and moving elevator cabs recorded as time-sampled paths (ThingWay).
// Unlike map-owned WorldThing entries, these objects have no persistent map GUID: mission props (population 7/8
// script objects actors interact with) and elevator cabs (spawned and kinematically driven by ElevatorManager)
// are identified by model, kind, and optional tag, and replayed from their recorded pose keys.
// Pure logic; nothing here depends on film.h or touches the game.

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace gta6d {

inline constexpr uint32_t kThingWayMissionProp = 0;   // population 7/8 script object actors work on
inline constexpr uint32_t kThingWayElevatorCab = 1;   // moving cab from ElevatorManager

inline constexpr size_t kThingWayMaxKeys = 300;
inline constexpr size_t kThingWaysMaxActive = 48;
inline constexpr size_t kThingWaysMostKept = 256;       // of one recording
inline constexpr double kThingWaysLeadSeconds = 3.0;    // pre-spawn lead before first key
inline constexpr double kThingWaysTrailSeconds = 8.0;   // keep-alive trail after last key
inline constexpr float kThingWaysMaxDistance = 250.0f;  // metres from camera

// One recorded pose sample along a ThingWay, with `t` in seconds relative to ThingWay::frame.
// `at` is in director space (metres); `turn` is a unit quaternion (x, y, z, w) matching ThingPose::turn.
struct ThingWayKey {
  float t = 0;
  float at[3] = {};
  float turn[4] = {0, 0, 0, 1};
  bool shown = true;

  bool operator==(const ThingWayKey& other) const {
    return t == other.t && at[0] == other.at[0] && at[1] == other.at[1] && at[2] == other.at[2] &&
           turn[0] == other.turn[0] && turn[1] == other.turn[1] && turn[2] == other.turn[2] &&
           turn[3] == other.turn[3] && shown == other.shown;
  }
};

// A recorded mission prop or elevator cab path in a shot.
struct ThingWay {
  int frame = 0;         // scene start frame; may be negative after trim/shift
  uint64_t model = 0;    // 64-bit model hash
  uint32_t kind = 0;     // 0 = MissionProp, 1 = ElevatorCab
  uint32_t tag = 0;      // optional elevator ID or script hash for matching live objects
  bool stays = false;    // stays visible at final key to end of shot
  std::vector<ThingWayKey> keys;

  bool operator==(const ThingWay& other) const {
    return frame == other.frame && model == other.model && kind == other.kind && tag == other.tag &&
           stays == other.stays && keys == other.keys;
  }
};

// Simplifies raw recorded keys: preserves first and last keys and visibility transitions, drops intermediate keys
// whose interpolated pose stays within 1 cm and 2 deg with the same `shown` state, and caps the result at 300 keys
// by repeatedly doubling position and angle tolerances.
std::vector<ThingWayKey> ThinThingWay(const std::vector<ThingWayKey>& raw);

// Evaluates `way` at fractional scene frame `moment` (at `fps` frames per second).
// Linearly interpolates `out_at` and short-way quaternion slerps `out_turn` between visible bracketing keys. Where the game put
// the thing elsewhere in one step, as a scene does when it cuts, it stays where it was until it is there.
// Returns false before the first key, after the last key unless `stays` is true, or when `shown` is false.
bool ThingWayAt(const ThingWay& way, int fps, double moment, float out_at[3], float out_turn[4]);

// The seconds of the recording `way` is of at `moment`, none before its first key and none after its last: what else was recorded of the
// thing (its skeleton, core/body_track.h) counts by them, whatever the film was cut by since.
double ThingWaySeconds(const ThingWay& way, int fps, double moment);

// Returns indices into `ways` that fall within the [-3s, +8s] staging window around `moment` (in scene frames)
// and within 250 m of `camera`, ordered with currently visible ways first, nearest to `camera` first, capped at
// `max_active`.
std::vector<size_t> ThingWaysWanted(const std::vector<ThingWay>& ways, int fps, double moment, const float camera[3],
                                    size_t max_active = kThingWaysMaxActive);

// What a way of a recording counts by when there are more than are kept.
struct ThingWayWeight {
  bool cab = false;      // an elevator's: always before the rest
  bool moved = false;
  float nearest = 0;     // metres, the nearest it was to whoever was played or to the picture
  float blast = 1e9f;    // ... and to an explosion while that was fresh (core/world_things.h kBlastIsNearFor)
};
// Of the ways of a recording, those that are kept, in their order: the cabs, then the nearest, one that moved counted as
// kThingWayMovedCounts nearer than it was. A long mission in a town has far more loose things about than anybody comes near. Of those
// that moved beside an explosion the nearest kThingWaysBlown are kept as the cabs are: what comes down from a high ceiling is far
// from everybody.
inline constexpr float kThingWayMovedCounts = 10.0f, kThingWayBlastReaches = 15.0f;
inline constexpr size_t kThingWaysBlown = 16;
std::vector<size_t> ThingWaysToKeep(const std::vector<ThingWayWeight>& ways, size_t most = kThingWaysMostKept);

// Why a thing beside somebody gets no way: the first of these that holds. What a scene seats people on is among them now and then,
// and which kind that is only the log of a recording tells.
enum class ThingWayLeft { OfTheMap, HasAnId, NotAMissions, AWeapon, Fastened, NoModel, kCount };
inline constexpr float kThingWayLeftWithin = 1.5f;   // metres from a person
class ThingWaysLeft {
 public:
  // Seen in one look; each thing counts once, for what it was left out for first.
  void Add(uint32_t number, uint64_t model, ThingWayLeft why, float away);
  std::string Text() const;   // a line for the log, empty for none
  void Clear() { *this = ThingWaysLeft{}; }

 private:
  struct One {
    uint32_t number = 0;
    uint64_t model = 0;
    ThingWayLeft why = ThingWayLeft::OfTheMap;
    float away = 0;   // the nearest
  };
  static constexpr size_t kMost = 2048;
  std::unordered_map<uint32_t, One> left_;
};

// Shifts every way's scene start frame by `delta_frames` (may become negative).
void ShiftThingWays(std::vector<ThingWay>* ways, int delta_frames);

// Trims ways to the half-open scene frame range [first, end): drops ways completely outside [first, end)
// (retaining `stays` ways whose final visible key precedes `first` and overlaps the kept range), and shifts
// remaining ways by `frame -= first`.
void TrimThingWays(std::vector<ThingWay>* ways, int first, int end, int fps);

// Approximate memory footprint of `ways` in bytes, for undo budget accounting.
size_t ThingWaysBytes(const std::vector<ThingWay>& ways);

}  // namespace gta6d
