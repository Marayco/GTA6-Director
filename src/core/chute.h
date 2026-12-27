#pragma once

// A parachute in a recording: when the person fell with one on the back, opened it, glided and landed. A take keeps it as a
// few changes (Walk::chute); the plugin shows the bag and the canopy, two of the game's objects, on the actor by them.
// Nothing here touches the game.

#include <string_view>
#include <vector>

namespace gta6d {

struct BodySample;
struct PropBox;
struct Walk;
struct WalkBlock;

enum class ChuteState { None, Worn, Opening, Open, Landing };   // Worn: on the back, in free fall

const char* ChuteName(ChuteState state);   // "none", "worn", "opening", "open", "landing": as a film saves it
bool ChuteFromName(std::string_view name, ChuteState* out);

// From `at` seconds into the take it is so, until the next.
struct ChuteKey {
  float at = 0;
  ChuteState is = ChuteState::None;
  bool operator==(const ChuteKey& other) const { return at == other.at && is == other.is; }
};

// The state the game's own number for a person says (plugin/game.h ChuteNumber): -1 none, 0 on the back, 1 opening, 2
// open, 3 landing. One on the back of somebody who is not in the air is not in use: none.
ChuteState ChuteOfGame(int number, bool in_air);

// A fall with a parachute that was never opened counts from this long on, seconds: less is a jump off a wall.
inline constexpr double kChuteFallLeast = 1.0;
// Breaks up to this long are the game's, and none of the person's.
inline constexpr double kChuteBreak = 0.25;
// The changes in a recording's samples, their seconds from the first (as KeysOfBody's keys), the last one None unless it
// was in use to the end. Nothing when no parachute was used.
std::vector<ChuteKey> ChuteOfBody(const std::vector<BodySample>& samples);
ChuteState ChuteAt(const std::vector<ChuteKey>& keys, double seconds);
// Whether one is in use within `ahead` seconds from then: its things are made before they are seen.
bool ChuteSoon(const std::vector<ChuteKey>& keys, double seconds, double ahead);
// An actor's parachute at a frame of the film, by the take it is in then (`blocks`: its walks in the film, core/walk_plan.h):
// none after a take's end, though the recording was stopped with one in use. `soon`: one is in use then or within `ahead`
// seconds.
struct ChuteMoment {
  ChuteState now = ChuteState::None;
  bool soon = false;
};
ChuteMoment ChuteOfWalks(const std::vector<Walk>& walks, const std::vector<WalkBlock>& blocks, double frame, int fps, double ahead);
// A take cut to `from`..`to` seconds (core/trim.h), counted from `from`.
std::vector<ChuteKey> CutChute(const std::vector<ChuteKey>& keys, double from, double to);

inline constexpr char kChuteBagModel[] = "prop_am_player_parachute_ram_bag_01a";
inline constexpr char kChuteCanopyModel[] = "prop_am_player_parachute_ram_chute_01a";

// Where one of its things goes, as ATTACH_ENTITY_TO_ENTITY takes it: metres and radians, turned about z, then x, then y.
struct ChuteFit {
  float offset[3] = {};
  float rotation[3] = {};
};
// The bag behind the back bone, upright when the body is. `bone`: that bone's turn within the body at rest (x to the
// right, y ahead, z up); `box`: the model's, null for unknown.
ChuteFit BagFit(const PropBox* box, const float bone[4]);
// The canopy over the body, within the body: its lines meet at the shoulders, or, a model without lines, it is so high
// over them; its wide side is across.
ChuteFit CanopyFit(const PropBox* box);

}  // namespace gta6d
