#include "plugin/back_guns.h"

#include <algorithm>

#include <kinhook/core/memory.hpp>

#include "core/back_gun_look.h"
#include "core/turn_quat.h"
#include "plugin/arms.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/pools.h"
#include "plugin/wardrobe.h"

namespace gta6d::back_guns {
namespace {

constexpr uint32_t kBuild = 1794606036;   // Xbox Series 1.0.2.1

// 0 where the game is another one.
uintptr_t Base() {
  const game_image::Image& image = game_image::Get();
  return image.timestamp == kBuild ? image.base : 0;
}

const ReadGame& Reader() {
  static const ReadGame read = [](uint64_t at, void* out, size_t size) { return at >= 0x10000 && kinhook::memory::ReadSafe(at, out, size); };
  return read;
}

}  // namespace

bool On(const body_rig::Rig& rig, std::vector<BackGun>* out) {
  out->clear();
  std::vector<GunHangs> hang;
  if (!GunsThatHang(Base(), wardrobe::ObjectOf(rig.ped), Reader(), &hang)) return false;
  for (const GunHangs& one : hang) {
    BackGun gun;
    gun.weapon = game::WeaponOn(rig.ped, one.place);
    if (!arms::KindOf(gun.weapon)) continue;
    gun.bone = body_rig::IdOf(rig, one.bone);
    if (gun.bone == 0) return false;
    gun.shown = one.shown;
    std::copy_n(one.offset, 3, gun.offset);
    TurnOfQuat({one.turn[0], one.turn[1], one.turn[2], one.turn[3]}, gun.rotation);
    out->push_back(gun);
  }
  return true;
}

bool HasTheGames(const natives::Entity& ped) {
  return ped == game::Player() || GoesWithThePerson(Base(), wardrobe::ObjectOf(ped), Reader());
}

bool AtTheHand(const natives::Entity& ped) {
  constexpr float kWithinReach = 2.0f;   // metres
  std::string why;
  float place[3];
  std::vector<pools::Near> near_them;
  const int hand = bones::IndexOf(ped, "wh_r_hand", &why);
  if (hand < 0 || !pools::Fastenings() || !game::Origin(ped, place) || !pools::Around(pools::Kind::Objects, place, kWithinReach, &near_them, nullptr, 256)) return false;
  return std::any_of(near_them.begin(), near_them.end(), [&](const pools::Near& one) { return one.shown && one.bone == hand && one.on == ped; });
}

}  // namespace gta6d::back_guns
