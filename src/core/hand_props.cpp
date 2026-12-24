#include "core/hand_props.h"

#include <algorithm>
#include <cmath>

#include "core/film.h"
#include "core/weapon_names.h"

namespace gta6d {

const std::vector<HandProp>& HandProps() {
  static const std::vector<HandProp> list = {
      {"cash-stack", "Cash stack", "Money", "prop_am_com_cash_pile_pocket_01a", Grip::Bills},
      {"cash-stack-2", "Cash stack 2", "Money", "prop_am_com_cash_pile_pocket_01b", Grip::Bills},
      {"cash-stack-3", "Cash stack 3", "Money", "prop_am_com_cash_pile_pocket_01d", Grip::Bills},
      {"cash-stack-4", "Cash stack 4", "Money", "prop_am_com_cash_pile_pocket_01f", Grip::Bills},
      {"cash-stack-5", "Cash stack 5", "Money", "prop_am_com_cash_pile_pocket_02a", Grip::Bills},
      {"used-bills", "Used bills", "Money", "prop_am_com_cash_pile_used_01a", Grip::Bills},
      {"used-bills-2", "Used bills 2", "Money", "prop_am_com_cash_pile_used_02a", Grip::Bills},
      {"used-bills-3", "Used bills 3", "Money", "prop_am_com_cash_pile_used_03a", Grip::Bills},
      {"used-bills-4", "Used bills 4", "Money", "prop_am_com_cash_pile_used_04a", Grip::Bills},
      {"cash-clip", "Money clip", "Money", "prop_am_com_cash_clip_pocket_01a", Grip::Bills},
      {"cash-clip-2", "Money clip 2", "Money", "prop_am_com_cash_clip_pocket_01b", Grip::Bills},
      {"cash-roll", "Cash roll", "Money", "prop_am_com_cash_roll_pocket_01a", Grip::Bills},
      {"cash-envelope", "Cash envelope", "Money", "prop_am_com_cash_envelope_pocket_01a", Grip::Bills},
      {"cigarette", "Cigarette", "Smoking", "prop_am_cigarette_01a", Grip::Cigarette},
      {"joint", "Joint", "Smoking", "prop_am_joint_01a", Grip::Joint},
      {"cigar", "Cigar", "Smoking", "prop_am_ped_cigar_01a", Grip::Cigar},
      {"vape", "Vape", "Smoking", "prop_am_vape_01b", Grip::Vape},
      {"phone", "Phone", "Phones and cameras", "prop_am_smartphone_01a", Grip::Phone},
      {"phone-2", "Phone 2", "Phones and cameras", "prop_am_smartphone_02a", Grip::Phone},
      {"phone-3", "Phone 3", "Phones and cameras", "prop_am_smartphone_03a", Grip::Phone},
      {"camera", "Camera", "Phones and cameras", "prop_am_camera_digital_01a", Grip::Camera},
      {"video-camera", "Video camera", "Phones and cameras", "prop_am_camera_video_01a", Grip::Top},
      {"hand-microphone", "Microphone", "Stage", "prop_am_microphone_01a", Grip::Microphone},
      {"microphone", "Table microphone", "Stage", "prop_am_microphone_tabletop_02a"},
      {"microphone-stand", "Microphone stand", "Stage", "prop_am_microphone_stand_01a"},
      {"microphone-stand-2", "Microphone stand 2", "Stage", "prop_am_microphone_stand_02a"},
      {"flashlight", "Flashlight", "Lights", "prop_am_torch_02a", Grip::Rod},
      {"work-light", "Work light", "Lights", "prop_am_torch_01a", Grip::Bills},
      {"water-bottle", "Water bottle", "Drinks", "prop_am_water_raine_bottle_01a", Grip::WaterBottle},
      {"beer", "Beer bottle", "Drinks", "prop_am_beer_piswasser_bottle_01a_open", Grip::Bottle},
      {"champagne", "Champagne bottle", "Drinks", "prop_am_champagne_bleuterd_bottle_01a", Grip::Neck},
      {"cup", "Cup", "Drinks", "prop_am_cup_polystyrene_01a", Grip::Cup},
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
  // The clip the left hand's hold is out of has its prop handle nowhere near: the right hand's fit, mirrored.
  if (prop.grip == Grip::Microphone && left) return FitWithoutGrip(prop, true);
  // The prop handle of the hand (ph_*_hand) is where the game's own scripts fasten what a hand holds.
  HandFit fit{left ? "ph_l_hand" : "ph_r_hand", {0, 0, 0}, {0, 0, 0}};
  if (prop.grip == Grip::Rod) {
    // Through the fist that has a champagne bottle by its neck, its head at the thumb.
    fit.offset[2] = 0.25f;
    fit.rotation[0] = -90.0f;
  }
  return fit;
}

HandFit FitWithoutGrip(const HandProp& prop, bool left) {
  // Read in the game 2026-12-22: each grip on a man who stands, the prop's place and turn from the left hand's bone. The
  // right hand's are the same in a mirror (measured too: apart by the bodies' sizes alone).
  struct Fit {
    Grip grip;
    float offset[3];
    float rotation[3];
  };
  static constexpr Fit fits[] = {
      {Grip::Bills, {0.114f, 0.030f, 0.054f}, {-0.8f, -60.2f, -51.3f}},
      {Grip::Cigarette, {0.157f, 0.031f, 0.032f}, {-25.6f, 30.8f, -101.8f}},
      {Grip::Joint, {0.095f, 0.017f, 0.083f}, {3.2f, -0.0f, 179.9f}},
      {Grip::Cigar, {0.125f, -0.001f, 0.025f}, {-7.5f, 80.5f, -159.8f}},
      {Grip::Vape, {0.075f, -0.000f, 0.000f}, {0.0f, -180.0f, 180.0f}},
      {Grip::Phone, {0.111f, 0.025f, 0.030f}, {-72.6f, -111.7f, -144.9f}},
      {Grip::Camera, {0.102f, 0.036f, 0.105f}, {7.7f, 20.9f, -132.6f}},
      {Grip::Top, {0.055f, -0.036f, 0.093f}, {16.6f, 116.4f, 54.0f}},
      {Grip::Rod, {0.092f, 0.043f, 0.039f}, {24.4f, 67.8f, 160.7f}},
      {Grip::Microphone, {0.048f, -0.082f, 0.035f}, {-43.4f, -82.2f, -96.7f}},
      {Grip::WaterBottle, {0.184f, -0.072f, 0.125f}, {-11.2f, 119.9f, 133.7f}},
      {Grip::Bottle, {0.194f, -0.042f, 0.136f}, {45.6f, 145.1f, 92.3f}},
      {Grip::Neck, {0.017f, -0.163f, 0.135f}, {20.1f, 116.0f, 61.2f}},
      {Grip::Cup, {0.072f, -0.041f, 0.095f}, {5.1f, 112.5f, 76.2f}},
  };
  for (const Fit& one : fits) {
    if (one.grip != prop.grip) continue;
    HandFit fit{left ? "skel_l_hand" : "skel_r_hand", {one.offset[0], one.offset[1], one.offset[2]}, {one.rotation[0], one.rotation[1], one.rotation[2]}};
    if (!left) {
      fit.offset[2] = -fit.offset[2];
      fit.rotation[0] = -fit.rotation[0];
      fit.rotation[1] = 180.0f - fit.rotation[1];
    }
    return fit;
  }
  return FitFor(prop, left);
}

GripClip GripFor(const HandProp& prop, bool left, bool woman) {
  const std::string hand = left ? "lefthand" : "righthand", short_hand = left ? "lh" : "rh";
  const std::string at = "ambient@iteminteraction@";
  switch (prop.grip) {
    case Grip::None: return {};
    case Grip::Bills: return {at + "misc@moneystack@" + hand + "@male@1h@low", "base"};
    case Grip::Cigarette: return {at + "smoke@cigarette@" + hand + "@male@betweenfingers@standing", "base"};
    case Grip::Joint: return {at + "smoke@joint@" + hand + "@male", "base"};
    case Grip::Cigar: return {at + "smoke@cigar@" + hand + "@male@low", "base"};
    case Grip::Vape: return {at + "smoke@ecigarette@" + hand + (woman ? "@female" : "@male") + "@overhandgrip@low", "base"};
    case Grip::Phone: return {at + "cellphone@" + short_hand + "@heldatside", "base"};
    case Grip::Camera: return {at + "cellphone@" + short_hand + "@landscape@camera@regular", "base"};
    case Grip::Top: return {at + "drink@can@" + hand + "@male", "base"};
    case Grip::Rod:
    case Grip::Neck: return {at + "drink@champagnebottle@" + hand + "@male@low", "base"};
    case Grip::Microphone:
      // Two rappers' show in the game's own story: she has it at the mouth in the right hand, later in the left.
      if (left) return {"cin@clb_party_mcs9_security_remove_rapper_p3_t03", "baelux", 0.723f};
      return {"cin@clb_party_mcs9_security_remove_rapper_p3_pr1_t08", "baelux", 0.375f};
    case Grip::WaterBottle: return {at + "drink@waterbottle@" + hand + (woman ? "@female@low" : "@male@1h@low"), "base"};
    case Grip::Bottle: return {at + "drink@bottle@" + hand + (woman ? "@female@low" : "@male@low"), "base"};
    case Grip::Cup: return {at + "drink@coffeetogocup@" + hand + "@male@low", "base"};
  }
  return {};
}

bool GripMayBeToldAgain(bool runs, double since_ms, int told_again) { return since_ms >= 100 && (runs || told_again < 2); }

bool HoldsItself(const HandProp& prop, bool left, std::string_view performance) {
  struct Words {
    std::string_view group;
    std::vector<std::string_view> words;
  };
  static const std::vector<Words> kinds = {
      {"Money", {"money", "cash", "bills", "dollar", "envelope"}},
      {"Smoking", {"smok", "cigar", "joint", "vape", "vaping", "blunt"}},
      {"Phones and cameras", {"phone", "selfie", "texting", "photo", "camera", "filming"}},
      {"Drinks", {"drink", "cheers", "sip", "chug", "bottle", "beer", "coffee", "toast", "champagne"}},
      {"Lights", {"flashlight", "torch"}},
      {"Stage", {"microphone"}},
  };
  std::string low(performance);
  for (char& c : low) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
  if (low.find(left ? "right hand)" : "left hand)") != std::string::npos) return false;
  for (const Words& kind : kinds) {
    if (kind.group != prop.group) continue;
    for (const std::string_view word : kind.words) {
      if (low.find(word) != std::string::npos) return true;
    }
  }
  return false;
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
