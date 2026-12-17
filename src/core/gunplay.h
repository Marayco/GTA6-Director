#pragma once

// A recording's gun. The recorder reads, each tick the person's
// character is on foot, the weapon in its hand, whether the person aims and whether a shot left the weapon, whom
// the aim was on and where its line met the world (GunSample). The recording keeps that on the actor that plays
// the character, on the film's clock (Gunplay, Item::gun): it holds the weapon from that frame, aims and fires
// where the person did, and the person of the street it killed dies at its frame (Item::dies_at). A reload is
// not read: no native Kerosene calls tells one.

#include <cstdint>
#include <vector>

namespace gta6d {

// The game's "Unarmed": nothing in the hand, as 0 is.
inline constexpr uint32_t kUnarmedWeapon = 0x5595784Fu;

// One tick of the person's character on foot, its seconds from the recording's start.
struct GunSample {
  double seconds = 0;
  uint32_t weapon = 0;     // in its hand; 0 or kUnarmedWeapon for nothing
  bool aiming = false;     // the person aims (IS_PLAYER_FREE_AIMING)
  bool shooting = false;   // a shot left the weapon in this tick (IS_PED_SHOOTING)
  int target = -1;         // the person of the street the aim was on (core/recorded_scene.h OtherTrack::key); -1 none
  bool has_at = false;
  float at[3] = {};        // where the aim's line met the world
};

// On the film's clock, on the actor (Item::gun). From `frame` on it holds `weapon` (0: nothing).
struct GunHeld {
  int frame = 0;
  uint32_t weapon = 0;
};
// It aims from `from` to `until` (frames, both in) at the actor `target` (an item of the shot; 0: none), or
// at the place `at` when it has no target.
struct GunAim {
  int from = 0;
  int until = 0;
  int target = 0;
  float at[3] = {};
};
// A shot at `frame`: at the actor `target` (0: none), or at the place `at`.
struct GunShot {
  int frame = 0;
  int target = 0;
  float at[3] = {};
};
struct Gunplay {
  std::vector<GunHeld> held;    // in the order of their frames, each another weapon than the one before
  std::vector<GunAim> aims;     // in order, never overlapping
  std::vector<GunShot> shots;   // in order
  bool empty() const { return held.empty() && aims.empty() && shots.empty(); }
};

// Two moments of aiming this close are one aim (seconds): the game drops the aim for a tick as the shot goes.
inline constexpr double kAimGap = 0.35;
// A weapon that keeps firing (IS_PED_SHOOTING tick after tick) fires at most this often (seconds).
inline constexpr double kShotEvery = 0.1;

// The gun of a recording on the film's clock at `fps`: the samples (in the order of their seconds; one that
// does not come after the one before is left out), `items` the film's items made of the street's people (the
// item of the person whose OtherTrack::key is k is items[k], 0 for none). Nothing when no sample had a weapon in
// hand, aimed or shot.
Gunplay GunplayOf(const std::vector<GunSample>& samples, int fps, const std::vector<int>& items);

// What `gun` has in the hand at `frame`: the last held at or before it, the first one before them all; 0 for
// nothing. `has` is false when the gun holds no weapon at all (the actor holds what it is given otherwise).
uint32_t HeldAt(const Gunplay& gun, double frame, bool* has);
// The aim `frame` is in (an index of gun.aims), or -1.
int AimAt(const Gunplay& gun, double frame);
// The aim that begins after `frame` and within `lead` frames of it (an index of gun.aims), or -1: a fight played
// back starts that much ahead, the game's fighter taking over a second to turn and raise its weapon.
int AimComing(const Gunplay& gun, double frame, double lead);
// How long before an aim its fight is begun (seconds): the game's fighter, told at the aim's first frame, had its
// pistol up 1.3 s later (2026-12-17), when the person had theirs up from that frame.
inline constexpr double kFightLead = 1.2;
// The film playing from `before` to `now` (frames): the shots it passed, `before` left out and `now` in. None
// when it went back, on by more than `within` frames (the playhead was put there), or `before` is below 0.
std::vector<int> ShotsPlayed(const Gunplay& gun, double before, double now, double within);

// Whether an actor that dies at `dies_at` (Item::dies_at; below 0: never) is dead at `frame`.
inline bool DeadAt(int dies_at, double frame) { return dies_at >= 0 && frame >= dies_at; }

}  // namespace gta6d
