#pragma once

// Any clip of the game on a ped: the game's own clip player, PLAY_ENTITY_SCRIPTED_ANIM (0xB818030E885E113A). This
// build has no TASK_PLAY_ANIM; that native is the only one that gives the scripted clip task (script task 151), and it
// takes the entity and a pointer to a block the script fills in. The block's layout was read from the task's
// constructor (game+0x4A4E870, decompiled with IDA on 2026-12-18), the block beginning 8 bytes after the pointer:
//   +0x00 dictionary hash (joaat of its name; 0 leaves the clip unset), +0x04 clip hash (joaat of its name),
//   +0x08 phase, +0x0C rate, +0x10 a weight, +0x14 a filter hash, +0x18 blend in, +0x1C blend out (8 when unset),
//   +0x20 an int, +0x24 a qword, +0x2C ik flags, +0x30 / +0x38 / +0x40 three 64-bit flag sets (the first: bit 0
//   loops, bit 1 holds the last moment), +0x48 a third blend, +0x4C an int, +0x50 a place and +0x60 a rotation in degrees (all zero: where the
//   ped is), +0x70 an int with +0x74 a qword, +0x80 a byte (0: the dictionary is the streamed one).
// The dictionary must be in memory first (REQUEST_ANIM_DICT, HAS_ANIM_DICT_LOADED, both one int: the hash).
// A loaded dictionary's clips are read from the game's memory with their names ("pack:/<name>.clip"): the store's
// slot of the dictionary (the remap at game+0x7BDF420, the table at game+0xAB3CE78), its object (the pool at
// game+0xAB3CDF8), the object's map of clips at +0x48 (buckets) and +0x50 (count), each clip's name at +0x28 and its length in seconds at +0x78.
// Build 1.0.2.1 only.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "plugin/natives.h"

namespace gta6d::clip_player {

uint32_t Joaat(const std::string& text);

constexpr uint64_t kLoops = 1;   // ClipAsk::flags (core/game_performances.h ClipFlagsFor)
// Upper-body / secondary scripted anim settings on build 1.0.2.1 (disassembled from PLAY_ENTITY_SCRIPTED_ANIM
// 0x44F2BC0, AttachToPedAnimGraph 0x1115000, and verified live on running & seated peds):
//   flags2 bit 0 (0x1) schedules CTaskScriptedAnimation into secondary task tree 0x98 (script task 152) and binds
//   Ped Anim Graph secondary slot 0xE8046E9F so primary tasks (walking, running, vehicle seating) keep running;
//   bit 5 (0x20) keeps the secondary task alive across ped/vehicle states (required for seated gestures).
//   filter joaat("UpperBody_filter") = 0x35B1D869 masks the clip cleanly onto the upper body (spine/head/arms)
//   without suppressing arm motion or disturbing leg locomotion.
//   Secondary blend_out uses 0.25 s (the default 8.0 s swallows short gestures on build 1.0.2.1).
constexpr int kScriptedAnimSecondaryTask = 152;
constexpr uint64_t kSecondaryUpperFlags2 = 0x21ull;
constexpr uint32_t kUpperBodyFilter = 0x35B1D869u;   // joaat("UpperBody_filter")
constexpr float kUpperBodyBlendOut = 0.25f;
//   flags3 bit 38 keeps the game's arm IK off such a clip. On a ped in the picture (never on one out of it) the IK takes
//   the hands to where the primary clip has its targets, which the filter leaves out: over a lean on a car, hands that
//   belong 36 and 43 cm in front of the body were at 4 and 1 cm, the forearms through the belly; with the bit they are
//   where they belong. The ik flags (+0x2C) 2 and 0xF changed nothing.
constexpr uint64_t kSecondaryUpperFlags3 = 1ull << 38;
// One hand alone on the same layer: its fingers and its prop bone (ph_l_hand, ph_r_hand), nothing of the arm. Found
// 2026-12-22 among names tried in the game: one it does not know gives the clip's whole body.
constexpr uint32_t kLeftGripFilter = 0xDBA69D18u;    // joaat("Grip_L_Only_filter")
constexpr uint32_t kRightGripFilter = 0xB455BA3Au;   // joaat("Grip_R_Only_filter")

struct ClipAsk {
  uint32_t dict = 0, clip = 0;
  uint32_t filter = 0;   // +0x14: bone mask hash (0: full body)
  float phase = 0.0f, rate = 1.0f;
  float blend_in = 8.0f, blend_out = 8.0f;   // the seconds it takes (0.12, 0.3 measured), 0 at once
  // The first flag set (+0x30): bit 0 loops, bit 1 holds the last moment. Measured 2026-12-18: a clip told with
  // neither is over at once (its task gone in under 0.15 s, at rate 1, 0.5 or 0; only 0.01 lasted), whatever its
  // length; with either it plays, and with bit 1 it stands on its last moment past its end.
  uint64_t flags = 0;
  uint64_t flags2 = 0, flags3 = 0;
  int32_t time_ms = -1;        // +0x20: how long; -1 the whole clip
  // Where the clip starts (+0x50, the game's coordinates of the body's origin) and how it is turned (+0x60, degrees;
  // the third is the heading): with these the clip plays from that place, not from wherever the ped stands.
  bool anchored = false;
  float place[3] = {};
  float rotation[3] = {};
  std::vector<std::pair<uint32_t, uint32_t>> pokes;   // (offset in the block, dword) written last, for trials
};

// On the script thread.
bool DictExists(uint32_t dict);
void RequestDict(uint32_t dict);
void RemoveDict(uint32_t dict);
bool DictLoaded(uint32_t dict);
bool Play(const natives::Entity& ped, const ClipAsk& ask, std::string* why);

struct ClipName {
  uint32_t hash = 0;
  std::string name;   // without "pack:/" and ".clip"
  float seconds = 0;  // its length (the clip's +0x78)
};
// The clips of a loaded dictionary, read from memory (any thread). False with the reason when it is not loaded or
// this is not build 1.0.2.1.
bool ClipsOf(uint32_t dict, std::vector<ClipName>* out, std::string* why);

}  // namespace gta6d::clip_player
