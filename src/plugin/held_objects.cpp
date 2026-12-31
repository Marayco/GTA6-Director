#include "plugin/held_objects.h"

#include <algorithm>

#include "core/body_channels.h"
#include "core/turn_quat.h"
#include "plugin/game.h"
#include "plugin/pools.h"
#include "plugin/props.h"

namespace gta6d::held_objects {
namespace {

constexpr float kWithinReach = 2.0f;   // metres from the body's middle, at a stretch with something long
constexpr size_t kMostNearThem = 256;

// Of which hand a bone is, the hand's own bone too: weapons are on its wh_ bone, other things on that or its ph_ one.
uint8_t HandOf(const body_rig::Rig& rig, int bone) {
  if (bone < 0 || static_cast<size_t>(bone) >= rig.hands.size()) return 0;
  return bone == rig.palms[0] ? kRightHand : bone == rig.palms[1] ? kLeftHand : rig.hands[static_cast<size_t>(bone)];
}

}  // namespace

bool On(const body_rig::Rig& rig, std::vector<FastenedThing>* out, std::vector<ObjectRef>* objects) {
  out->clear();
  if (objects) objects->clear();
  float place[3];
  std::vector<pools::Near> near_them;
  if (!pools::Fastenings() || !game::Origin(rig.ped, place) || !pools::Around(pools::Kind::Objects, place, kWithinReach, &near_them, nullptr, kMostNearThem)) return false;
  for (const pools::Near& one : near_them) {
    if (!one.shown || !(one.on == rig.ped)) continue;
    const uint8_t hand = HandOf(rig, one.bone);
    if (hand == 0 && props::Owns(one.entity)) continue;   // the film's own: a parachute's bag
    FastenedThing& on = out->emplace_back();
    on.number = one.bone;
    on.object = one.number;
    on.is_weapon = one.is_weapon;
    on.weapon = one.weapon;
    HeldThing& thing = on.thing;
    thing.bone = body_rig::IdOf(rig, one.bone);
    thing.model = one.model;
    thing.left = hand == kLeftHand;
    thing.body = hand == 0;
    std::copy_n(one.offset, 3, thing.offset);
    TurnOfQuat({one.turn[0], one.turn[1], one.turn[2], one.turn[3]}, thing.rotation);
    if (objects && !one.is_weapon && one.model != 0) {
      // What nobody has asked for has no reference, and its skeleton is asked for by one.
      ObjectRef ref;
      ref.entity = one.entity;
      if (!ref.entity.valid() && !pools::ReferenceOfNumber(one.number, true, &ref.entity)) continue;
      ref.model = one.model;
      std::copy_n(place, 3, ref.place);
      objects->push_back(ref);
    }
  }
  return true;
}

}  // namespace gta6d::held_objects
