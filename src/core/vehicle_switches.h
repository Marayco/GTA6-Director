#pragma once

// What can be switched on a vehicle of the film: its headlights, each door and the bonnet and boot open
// or shut, the light in its cabin, its siren, a convertible's roof down. Kept in the film with the vehicle and put on
// it each time it is made. The game's calls are letilav0/VISE's (MIT; its trainer, plugins/vise-menu/src/trainer.cpp,
// binary-verified on 1.0.2.1). Nothing here knows the game.

#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace gta6d {

// The game numbers a vehicle's doors so (seen on 1.0.2.1, 2026-12-17: an Asterope's doors opened one by one, a
// Carbonizzare coupe has 0 and 2): 0 front left, 1 rear left, 2 front right, 3 rear right, 4 bonnet, 5 boot. Not
// GTA V's order (1 was its front right there).
inline constexpr int kVehicleDoors = 6;
inline const char* VehicleDoorName(int door) {
  static const char* const kNames[kVehicleDoors] = {"Front left", "Rear left", "Front right", "Rear right", "Bonnet", "Boot"};
  return door >= 0 && door < kVehicleDoors ? kNames[door] : "";
}
// The order the editor shows them in: the front doors, the rear ones, the bonnet, the boot.
inline constexpr int kDoorsShown[kVehicleDoors] = {0, 2, 1, 3, 4, 5};

enum class Headlights : int8_t { Off = 0, On = 1, FullBeam = 2 };
enum class Indicators : int8_t { Off = 0, Left = 1, Right = 2, Hazards = 3 };

struct VehicleSwitches {
  uint8_t doors_open = 0;   // one bit a door, by the numbers above
  uint8_t doors_shut = 0;   // those kept shut whatever the vehicle's recording has them do (core/door_track.h)
  Headlights headlights = Headlights::Off;
  Indicators indicators = Indicators::Off;
  bool cabin_light = false;
  bool siren = false;
  bool roof_down = false;   // a convertible's
  bool searchlight = false; // police / heli / cruiser volumetric searchlight
  bool drift = false;       // low-grip drift physics (SET_VEHICLE_REDUCE_GRIP)

  bool DoorOpen(int door) const { return door >= 0 && door < kVehicleDoors && (doors_open >> door) & 1u; }
  void SetDoor(int door, bool open) {
    if (door < 0 || door >= kVehicleDoors) return;
    const uint8_t bit = static_cast<uint8_t>(1u << door);
    doors_open = static_cast<uint8_t>(open ? doors_open | bit : doors_open & ~bit);
    doors_shut = static_cast<uint8_t>(doors_shut & ~bit);
  }
  bool DoorKeptShut(int door) const { return door >= 0 && door < kVehicleDoors && (doors_shut >> door) & 1u; }
  // A recorded vehicle's: shut, though the recording opens it.
  void KeepDoorShut(int door) {
    if (door < 0 || door >= kVehicleDoors) return;
    SetDoor(door, false);
    doors_shut = static_cast<uint8_t>(doors_shut | (1u << door));
  }
  bool Default() const {
    return doors_open == 0 && doors_shut == 0 && headlights == Headlights::Off && indicators == Indicators::Off &&
           !cabin_light && !siren && !roof_down && !searchlight && !drift;
  }
  bool operator==(const VehicleSwitches& other) const {
    return doors_open == other.doors_open && doors_shut == other.doors_shut && headlights == other.headlights &&
           indicators == other.indicators && cabin_light == other.cabin_light && siren == other.siren &&
           roof_down == other.roof_down && searchlight == other.searchlight && drift == other.drift;
  }
  bool operator!=(const VehicleSwitches& other) const { return !(*this == other); }
};

// What to tell the game to go from `before` (what it was told last; null: nothing yet, a vehicle just made) to
// `wanted`, but for the siren (core/siren_told.h). The game shuts doors only all at once (SET_VEHICLE_DOORS_SHUT), so a
// door to shut shuts them all and the ones that stay open are opened again.
struct SwitchSteps {
  bool shut_all = false;
  uint8_t open = 0;            // doors to open (at once)
  bool lights = false;         // tell the headlights
  bool indicators = false;     // tell turn signals / hazards
  bool cabin = false;          // tell the cabin light
  bool roof = false;           // lower or raise the roof
  bool roof_at_once = false;   // a vehicle just made has it down at once; one switched by the person lowers it
  bool searchlight = false;    // tell vehicle searchlight
  bool drift = false;          // tell reduce-grip / drift mode
};
inline SwitchSteps StepsTo(const VehicleSwitches& wanted, const VehicleSwitches* before) {
  SwitchSteps steps;
  if (!before) {
    steps.open = wanted.doors_open;
    steps.lights = wanted.headlights != Headlights::Off;
    steps.indicators = wanted.indicators != Indicators::Off;
    steps.cabin = wanted.cabin_light;
    steps.roof = wanted.roof_down;
    steps.roof_at_once = true;
    steps.searchlight = wanted.searchlight;
    steps.drift = wanted.drift;
    return steps;
  }
  const uint8_t closing = static_cast<uint8_t>(before->doors_open & ~wanted.doors_open);
  if (closing != 0) {
    steps.shut_all = true;
    steps.open = wanted.doors_open;
  } else {
    steps.open = static_cast<uint8_t>(wanted.doors_open & ~before->doors_open);
  }
  steps.lights = wanted.headlights != before->headlights;
  steps.indicators = wanted.indicators != before->indicators;
  steps.cabin = wanted.cabin_light != before->cabin_light;
  steps.roof = wanted.roof_down != before->roof_down;
  steps.searchlight = wanted.searchlight != before->searchlight;
  steps.drift = wanted.drift != before->drift;
  return steps;
}

// What to take one for that the person had for themselves: they may have switched anything on it, so that all of `wanted` is
// told again. Lights the film never had on are left to the game.
inline VehicleSwitches SwitchedByHand(const VehicleSwitches& wanted, const VehicleSwitches* told) {
  VehicleSwitches by_hand = wanted;
  by_hand.doors_open = static_cast<uint8_t>(~wanted.doors_open & ((1u << kVehicleDoors) - 1u));
  by_hand.cabin_light = !wanted.cabin_light;
  by_hand.siren = !wanted.siren;
  by_hand.roof_down = !wanted.roof_down;
  if (wanted.indicators != Indicators::Off || (told && told->indicators != Indicators::Off)) {
    by_hand.indicators = wanted.indicators == Indicators::Off ? Indicators::Hazards : Indicators::Off;
  }
  if (wanted.searchlight || (told && told->searchlight)) by_hand.searchlight = !wanted.searchlight;
  if (wanted.drift || (told && told->drift)) by_hand.drift = !wanted.drift;
  if (wanted.headlights != Headlights::Off || (told && told->headlights != Headlights::Off)) {
    by_hand.headlights = wanted.headlights == Headlights::Off ? Headlights::On : Headlights::Off;
  }
  return by_hand;
}

// Switches set by words, as a command gives them: "lights off|on|full", "door <0..5|fl|fr|rl|rr|bonnet|hood|boot|
// trunk|all> open|shut", "cabin on|off", "siren on|off", "roof down|up"; several in a row. False with the reason
// for words it does not know (nothing changed then). `recorded`: a vehicle whose doors were recorded: one told to shut
// stays shut, and "door <which> recorded" gives it back to the recording.
inline bool SwitchByWords(const std::vector<std::string>& words, VehicleSwitches* switches, std::string* error, bool recorded = false) {
  VehicleSwitches out = *switches;
  auto on_off = [](const std::string& word, bool* value) {
    if (word == "on") *value = true;
    else if (word == "off") *value = false;
    else return false;
    return true;
  };
  for (size_t i = 0; i < words.size();) {
    const std::string& what = words[i];
    const bool has_next = i + 1 < words.size();
    if (what == "lights" && has_next) {
      const std::string& how = words[i + 1];
      if (how == "off") out.headlights = Headlights::Off;
      else if (how == "on") out.headlights = Headlights::On;
      else if (how == "full") out.headlights = Headlights::FullBeam;
      else return *error = "lights off|on|full", false;
      i += 2;
    } else if (what == "door" && i + 2 < words.size()) {
      const std::string& which = words[i + 1];
      const std::string& how = words[i + 2];
      if (how != "open" && how != "shut" && (how != "recorded" || !recorded)) {
        return *error = recorded ? "door <which> open|shut|recorded" : "door <which> open|shut", false;
      }
      const auto set = [&](int one) {
        if (how == "shut" && recorded) out.KeepDoorShut(one);
        else out.SetDoor(one, how == "open");
      };
      static const char* const kNames[][2] = {{"0", "fl"}, {"1", "rl"}, {"2", "fr"}, {"3", "rr"}, {"4", "bonnet"}, {"5", "boot"}};
      int door = -1;
      for (int d = 0; d < kVehicleDoors; ++d) {
        if (which == kNames[d][0] || which == kNames[d][1]) door = d;
      }
      if (which == "hood") door = 4;
      if (which == "trunk") door = 5;
      if (which == "all") {
        for (int d = 0; d < kVehicleDoors; ++d) set(d);
      } else if (door < 0) {
        return *error = "a door is 0..5, fl, fr, rl, rr, bonnet (hood), boot (trunk) or all", false;
      } else {
        set(door);
      }
      i += 3;
    } else if ((what == "signals" || what == "indicators") && has_next) {
      const std::string& how = words[i + 1];
      if (how == "off") out.indicators = Indicators::Off;
      else if (how == "left") out.indicators = Indicators::Left;
      else if (how == "right") out.indicators = Indicators::Right;
      else if (how == "hazards") out.indicators = Indicators::Hazards;
      else return *error = "signals off|left|right|hazards", false;
      i += 2;
    } else if (what == "hazards" && has_next) {
      bool on = false;
      if (!on_off(words[i + 1], &on)) return *error = "hazards on|off", false;
      out.indicators = on ? Indicators::Hazards : Indicators::Off;
      i += 2;
    } else if (what == "cabin" && has_next && on_off(words[i + 1], &out.cabin_light)) {
      i += 2;
    } else if (what == "siren" && has_next && on_off(words[i + 1], &out.siren)) {
      i += 2;
    } else if (what == "roof" && has_next && (words[i + 1] == "down" || words[i + 1] == "up")) {
      out.roof_down = words[i + 1] == "down";
      i += 2;
    } else if (what == "searchlight" && has_next && on_off(words[i + 1], &out.searchlight)) {
      i += 2;
    } else if (what == "drift" && has_next && on_off(words[i + 1], &out.drift)) {
      i += 2;
    } else {
      return *error = "switches: lights off|on|full, signals off|left|right|hazards, hazards on|off, door <which> open|shut, cabin on|off, siren on|off, roof down|up, searchlight on|off, drift on|off", false;
    }
  }
  *switches = out;
  return true;
}

// Whether a vehicle of this kind (an item's kit, "Category/model/Version") has a siren to switch on: the police's,
// the sheriff's, an ambulance, a fire engine, the rangers' and the coastguard's versions and models.
inline bool KitHasSiren(const std::string& kit) {
  std::string lower;
  lower.reserve(kit.size());
  for (const char c : kit) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  static const char* const kWords[] = {"police", "sheriff", "ambulance", "fire", "ranger", "rescue", "coastguard", "coast guard",
                                       "emergency", "fib", "lifeguard", "swat", "patrol"};
  for (const char* word : kWords) {
    if (lower.find(word) != std::string::npos) return true;
  }
  return false;
}

}  // namespace gta6d
