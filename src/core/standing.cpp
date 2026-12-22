#include "core/standing.h"

#include <algorithm>
#include <cmath>

namespace gta6d {
namespace {

// The game's passers-by at a hotel stand like this: three ways for a man's body and three for a woman's, each a loop with two
// small moves (a look aside, the weight on the other leg). Read out of the game with their lengths on 2026-12-22.
#define GTA6D_CASUAL(who, way, idle, first, second)                                                            \
  Casual({"gameplay@locomotion@" who "_type@hotel_population@casual@" way "@normal@idle@stance_neutral", idle}, \
         {"gameplay@locomotion@" who "_type@hotel_population@casual@" way "@normal@idle_var01@stance_neutral", first}, \
         {"gameplay@locomotion@" who "_type@hotel_population@casual@" way "@normal@idle_var02@stance_neutral", second})

// Twice the loop before the first small move, once before the other: about eight seconds between two.
StandingWay Casual(StandingClip idle, StandingClip first, StandingClip second) { return {{idle, idle, first, idle, second}}; }

const StandingWay kMen[] = {GTA6D_CASUAL("male", "var_01", 230, 198, 210), GTA6D_CASUAL("male", "var_02", 305, 237, 197),
                            GTA6D_CASUAL("male", "var_03", 200, 228, 197)};
const StandingWay kWomen[] = {GTA6D_CASUAL("female", "var_01", 184, 266, 248), GTA6D_CASUAL("female", "var_02", 232, 182, 244),
                              GTA6D_CASUAL("female", "var_03", 186, 193, 260)};
#undef GTA6D_CASUAL

// With a weapon in the hand, held low: the game's own stand for each size of it.
#define GTA6D_ARMED(who, arm, length) \
  StandingWay { { {"gameplay@locomotion@" who "_generic@normal@standing@armed@" arm "@idle@stance_neutral", length} } }
struct Armed {
  StandingWay hand, smg, rifle;
};
const Armed kManArmed = {GTA6D_ARMED("male", "shortarm@2h", 227), GTA6D_ARMED("male", "shortarm@2h_smg", 160),
                         GTA6D_ARMED("male", "longarm@2h", 190)};
const Armed kWomanArmed = {GTA6D_ARMED("female", "shortarm@2h", 183), GTA6D_ARMED("female", "shortarm@2h_smg", 115),
                           GTA6D_ARMED("female", "longarm@2h", 183)};
#undef GTA6D_ARMED

}  // namespace

double StandingWay::seconds() const {
  double all = 0;
  for (const StandingClip& clip : clips) all += clip.seconds();
  return all;
}

const StandingWay* StandingWayFor(bool male, const std::string& weapon_kind, int actor) {
  if (weapon_kind.empty()) {
    const size_t way = static_cast<size_t>(std::abs(actor)) % 3;
    return male ? &kMen[way] : &kWomen[way];
  }
  const Armed& armed = male ? kManArmed : kWomanArmed;
  if (weapon_kind == "pistol" || weapon_kind == "revolver") return &armed.hand;
  if (weapon_kind == "smg") return &armed.smg;
  if (weapon_kind == "rifle" || weapon_kind == "sniper" || weapon_kind == "shotgun") return &armed.rifle;
  return nullptr;
}

float StandingLeft(double seconds) {
  const double gone = seconds / kStandingBlend;
  return gone >= 0 && gone < 1 ? static_cast<float>(1 - gone * gone * (3 - 2 * gone)) : 0.0f;
}

StandingMoment StandingAt(const StandingWay& way, int actor, double seconds) {
  StandingMoment moment;
  const double round = way.seconds();
  if (way.clips.empty() || !(round > 0)) return moment;
  // The golden ratio spreads any row of numbers evenly over the round.
  const double begins = std::abs(actor) * 0.6180339887498949;
  double at = std::fmod(std::max(0.0, seconds) + (begins - std::floor(begins)) * round, round);
  while (moment.part + 1 < way.clips.size() && at >= way.clips[moment.part].seconds()) at -= way.clips[moment.part++].seconds();
  moment.clip = &way.clips[moment.part];
  moment.phase = std::clamp(at / moment.clip->seconds(), 0.0, 0.999999);
  return moment;
}

}  // namespace gta6d
