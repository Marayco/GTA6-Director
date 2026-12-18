#include "core/hand_props.h"

#include <algorithm>
#include <cmath>

#include "core/film.h"
#include "core/weapon_names.h"

namespace gta6d {

const std::vector<HandProp>& HandProps() {
  static const std::vector<HandProp> list = {
      {"cash-stack", "Cash stack", "Money", "prop_am_com_cash_pile_pocket_01a"},
      {"cash-stack-2", "Cash stack 2", "Money", "prop_am_com_cash_pile_pocket_01b"},
      {"cash-stack-3", "Cash stack 3", "Money", "prop_am_com_cash_pile_pocket_01d"},
      {"cash-stack-4", "Cash stack 4", "Money", "prop_am_com_cash_pile_pocket_01f"},
      {"cash-stack-5", "Cash stack 5", "Money", "prop_am_com_cash_pile_pocket_02a"},
      {"used-bills", "Used bills", "Money", "prop_am_com_cash_pile_used_01a"},
      {"used-bills-2", "Used bills 2", "Money", "prop_am_com_cash_pile_used_02a"},
      {"used-bills-3", "Used bills 3", "Money", "prop_am_com_cash_pile_used_03a"},
      {"used-bills-4", "Used bills 4", "Money", "prop_am_com_cash_pile_used_04a"},
      {"cash-clip", "Money clip", "Money", "prop_am_com_cash_clip_pocket_01a"},
      {"cash-clip-2", "Money clip 2", "Money", "prop_am_com_cash_clip_pocket_01b"},
      {"cash-roll", "Cash roll", "Money", "prop_am_com_cash_roll_pocket_01a"},
      {"cash-envelope", "Cash envelope", "Money", "prop_am_com_cash_envelope_pocket_01a"},
      {"cigarette", "Cigarette", "Smoking", "prop_am_cigarette_01a"},
      {"joint", "Joint", "Smoking", "prop_am_joint_01a"},
      {"cigar", "Cigar", "Smoking", "prop_am_ped_cigar_01a"},
      {"vape", "Vape", "Smoking", "prop_am_vape_01b"},
  };
  return list;
}

const HandProp* FindHandProp(std::string_view key) {
  for (const HandProp& prop : HandProps()) {
    if (key == prop.key) return &prop;
  }
  return nullptr;
}

HandFit FitFor(const HandProp& prop, bool left) {
  // The prop handle of the hand (ph_*_hand) is where the game's own scripts fasten what a hand holds.
  HandFit fit{left ? "ph_l_hand" : "ph_r_hand", {0, 0, 0}, {0, 0, 0}};
  (void)prop;
  return fit;
}

std::vector<FloorCash> SpreadCash(int count) {
  static const char* const kModels[] = {
      "prop_am_com_cash_pile_used_01a", "prop_am_com_cash_pile_used_02a", "prop_am_com_cash_pile_used_03a",
      "prop_am_com_cash_pile_used_04a", "prop_am_com_cash_pile_pocket_01a", "prop_am_com_cash_pile_pocket_02a",
  };
  std::vector<FloorCash> out;
  count = std::clamp(count, 0, kMostFloorCash);
  // A sunflower's spiral, from 0.45 m out to about 1.9 m: even, never on the feet, and the same every time. Each one
  // turned its own way by a small hash of its number.
  const float golden = 2.39996323f;
  for (int i = 0; i < count; ++i) {
    FloorCash one;
    const float reach = 0.45f + 1.45f * std::sqrt((static_cast<float>(i) + 0.5f) / static_cast<float>(kMostFloorCash));
    const float angle = golden * static_cast<float>(i);
    one.across = reach * std::cos(angle);
    one.along = reach * std::sin(angle);
    uint32_t h = static_cast<uint32_t>(i) * 2654435761u;
    h ^= h >> 15;
    one.turn = static_cast<float>(h % 6283u) / 1000.0f;
    one.model = kModels[(h >> 8) % (sizeof kModels / sizeof kModels[0])];
    out.push_back(one);
  }
  return out;
}

namespace {

const Item* ActorIn(const Document& doc, int actor) {
  for (const Item& item : doc.shot().items) {
    if (item.id == actor && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

}  // namespace

std::string WeaponInHand(const Item& actor, bool left) {
  if (!IsWeaponChoice(actor.weapon) || actor.weapon == kUnarmed) return {};
  WeaponName name;
  if (!ParseWeapon(actor.weapon, &name)) return {};
  if (left) {
    switch (name.group) {
      case WeaponGroup::Pistols:
      case WeaponGroup::Revolvers:
      case WeaponGroup::Melee:
      case WeaponGroup::Thrown:
      case WeaponGroup::Other:
        return {};
      default:
        break;
    }
  }
  return WeaponLabel(actor.weapon);
}

bool HoldInHand(Document* doc, int actor, bool left, const std::string& key, std::string_view gesture) {
  const Item* who = ActorIn(*doc, actor);
  if (!who) return false;
  const HandProp* prop = key.empty() ? nullptr : FindHandProp(key);
  if (!key.empty() && !prop) return false;
  if (prop && !WeaponInHand(*who, left).empty()) return false;
  const std::string& had = left ? who->hold_left : who->hold_right;
  if (had == key) return false;
  const std::string hand = left ? "left hand" : "right hand";
  const std::string label = prop ? who->name + ": " + prop->name + " in the " + hand : who->name + ": nothing in the " + hand;
  if (Item* edit = doc->EditItem(actor, label, gesture)) (left ? edit->hold_left : edit->hold_right) = key;
  if (gesture.empty()) doc->EndGesture();
  return true;
}

bool CashOnTheFloor(Document* doc, int actor, int count, std::string_view gesture) {
  const Item* who = ActorIn(*doc, actor);
  if (!who) return false;
  count = std::clamp(count, 0, kMostFloorCash);
  if (who->floor_cash == count) return false;
  const std::string label = count ? who->name + ": cash on the floor" : who->name + ": no cash on the floor";
  if (Item* edit = doc->EditItem(actor, label, gesture)) edit->floor_cash = count;
  if (gesture.empty()) doc->EndGesture();
  return true;
}

}  // namespace gta6d
