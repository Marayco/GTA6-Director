#pragma once

// A gun with a suppressor on it.
//
// A weapon's parts are items on the one in the hand, and the game asks that one whether it is silent: a shot of the film is fired
// by the gun in the actor's hand (core/gunplay.h HowToShoot), which was given plain. The game gives one with all its parts at once by
// the name of one of its ready setups. So the recorder reads the parts of a gun in the hand, and where a suppressor is among
// them it keeps the setup of that weapon that comes nearest (Gunplay::setups), and the actor is given the weapon in that. A
// weapon the game has no setup of with a suppressor stays plain.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace gta6d {

// Not seen on an actor yet. Off: no part is read, and every actor is given the plain weapon, whatever the film says.
inline constexpr bool kSilencers = true;

// One of the game's ready setups.
struct ReadySetup {
  uint32_t setup = 0;
  uint32_t weapon = 0;
  std::vector<uint32_t> parts;
};

// The parts that are suppressors, in order. Seven have no name in the game's list of parts: they go on the muzzle as the others do,
// with a suppressor's figures. That they silence was not heard.
inline constexpr uint32_t kSuppressors[] = {
    0x00E351C7u, 0x047BB728u, 0x085E77E2u, 0x0F16CC5Eu, 0x133CF67Au, 0x153ADEB3u, 0x23EA9F82u, 0x246E6E8Bu, 0x2CFFE32Au,
    0x2E809D09u, 0x31C13B2Fu, 0x37B0CC57u, 0x3E63CEF5u, 0x402D509Cu, 0x4038C079u, 0x42B2465Fu, 0x44FB9C6Fu, 0x45CB688Cu,
    0x4C2E6A8Au, 0x4CDD20B8u, 0x50C0E27Cu, 0x510E465Fu, 0x5AF60ACDu, 0x5CAB5062u, 0x68553697u, 0x7149C682u, 0x724FB99Du,
    0x7718131Bu, 0x83F1190Eu, 0x8F39914Cu, 0x91F589DFu, 0x935A2D71u, 0x96151351u, 0x9633BD93u, 0x9E421181u, 0xA1173503u,
    0xA789560Fu, 0xABE5BE21u, 0xACC192B1u, 0xAF9EDAC0u, 0xB6C0D3D7u, 0xBD2C032Cu, 0xBF1579ADu, 0xC434F4E4u, 0xC7EAA549u,
    0xC892777Au, 0xD0517E67u, 0xD1B184C9u, 0xD4E0CEABu, 0xD9554CCDu, 0xDCC9B6E9u, 0xE08CC7D5u, 0xE6F7AF55u, 0xE781E926u,
    0xEAAFF938u, 0xEE1562E6u, 0xEEAD0309u, 0xF70AEB6Bu, 0xF9AC5A7Eu, 0xFAC599CFu,
};
// The one among `parts`, 0 for none.
inline uint32_t SuppressorOf(const std::vector<uint32_t>& parts) {
  for (const uint32_t part : parts) {
    if (std::binary_search(std::begin(kSuppressors), std::end(kSuppressors), part)) return part;
  }
  return 0;
}

// The setup for `weapon` with `parts`:
// - If `parts` has a suppressor: match the silenced setup with the same suppressor (else another suppressor) and fewest mismatched parts.
// - If `parts` has no suppressor: match the closest non-suppressed modded setup whose attachments are present on the gun, without
//   upgrading a plain unmodded gun (0 when no non-suppressed setup closely matches).
inline uint32_t SetupFor(uint32_t weapon, const std::vector<uint32_t>& parts, const std::vector<ReadySetup>& setups) {
  if (weapon == 0 || parts.empty()) return 0;
  const uint32_t suppressor = SuppressorOf(parts);
  const auto without = [](const std::vector<uint32_t>& some, const std::vector<uint32_t>& others) {
    return std::count_if(some.begin(), some.end(), [&](uint32_t part) { return std::find(others.begin(), others.end(), part) == others.end(); });
  };
  uint32_t best = 0;
  std::ptrdiff_t least = 0;
  if (suppressor != 0) {
    for (const ReadySetup& one : setups) {
      const uint32_t has = one.weapon == weapon ? SuppressorOf(one.parts) : 0;
      if (has == 0) continue;
      const std::ptrdiff_t off = (has == suppressor ? 0 : 1000) + without(parts, one.parts) + without(one.parts, parts);
      if (best != 0 && off >= least) continue;
      best = one.setup;
      least = off;
    }
    return best;
  }
  // Non-suppressed modded weapon (e.g. tactical polymer stock, red dot optic, foregrip, extended mag, flashlight, preset skin):
  // require a strong attachment overlap so a barebones gun never picks up an unrelated preset.
  std::ptrdiff_t best_overlap = 0;
  for (const ReadySetup& one : setups) {
    if (one.weapon != weapon || one.setup == 0 || one.parts.empty() || SuppressorOf(one.parts) != 0) continue;
    const std::ptrdiff_t extra = without(one.parts, parts);
    const std::ptrdiff_t overlap = static_cast<std::ptrdiff_t>(one.parts.size()) - extra;
    if (overlap <= 0) continue;
    if (one.parts.size() == 1 ? extra != 0 : (extra > 1 || overlap * 2 < static_cast<std::ptrdiff_t>(one.parts.size()))) continue;
    const std::ptrdiff_t off = without(parts, one.parts) + extra;
    if (best != 0 && (overlap < best_overlap || (overlap == best_overlap && off >= least))) continue;
    best = one.setup;
    best_overlap = overlap;
    least = off;
  }
  return best;
}

// What the log says of a gun whose parts no setup fits, for an actor is given it plain then: the parts, how many setups the game has of
// that weapon, and of the one with the most of these parts, which SetupFor found too far off, what it lacks and what it has besides.
// Empty where one fits, or where there are no parts.
inline std::string NoSetupFits(uint32_t weapon, const std::vector<uint32_t>& parts, const std::vector<ReadySetup>& setups) {
  if (weapon == 0 || parts.empty() || SetupFor(weapon, parts, setups) != 0) return {};
  const auto list = [](const std::vector<uint32_t>& some, const std::vector<uint32_t>* others) {
    std::string out;
    for (const uint32_t part : some) {
      if (others && std::find(others->begin(), others->end(), part) != others->end()) continue;
      char text[12];
      std::snprintf(text, sizeof text, " %08X", part);
      out += text;
    }
    return out.empty() ? std::string(" none") : out;
  };
  size_t its = 0;
  std::ptrdiff_t most = 0;
  const ReadySetup* nearest = nullptr;
  for (const ReadySetup& one : setups) {
    if (one.weapon != weapon) continue;
    ++its;
    const std::ptrdiff_t common =
        std::count_if(one.parts.begin(), one.parts.end(), [&](uint32_t part) { return std::find(parts.begin(), parts.end(), part) != parts.end(); });
    if (common <= most) continue;
    most = common;
    nearest = &one;
  }
  std::string out = std::to_string(parts.size()) + " parts:" + list(parts, nullptr) + "; " + std::to_string(its) + " setups of it";
  if (nearest) {
    char text[12];
    std::snprintf(text, sizeof text, "%08X", nearest->setup);
    out += ", the nearest " + std::string(text) + " lacks" + list(parts, &nearest->parts) + " and has besides" + list(nearest->parts, &parts);
  }
  return out;
}

// In which setup each weapon was given to somebody. The film may want another one later, when a take with a suppressor is put on an
// actor who has the gun plain, or is undone: the game gives nobody a weapon they have, so the old one goes first.
class GivenSetups {
 public:
  static constexpr int kTries = 2;                 // then it stays as it is
  static constexpr uint64_t kGoesWithinMs = 1500;
  enum class Do { Nothing, TakeOff, Wait };
  void Given(uint32_t weapon, uint32_t setup) { Of(weapon) = {weapon, setup, setup, 0, 0, false, false}; }
  // One that nobody gave is a plain one.
  bool Differs(uint32_t weapon, uint32_t wanted) const {
    for (const One& one : all_) {
      if (one.weapon == weapon) return one.setup != wanted;
    }
    return wanted != 0;
  }
  // While it differs, each tick. `on_them`: they have the weapon. Nothing: it is given, or left as it is.
  Do Look(uint32_t weapon, uint32_t wanted, bool on_them, uint64_t now) {
    if (weapon == 0 || !on_them || !Differs(weapon, wanted)) return Do::Nothing;
    One& one = Of(weapon);
    if (one.wanted != wanted) {
      one.wanted = wanted;
      one.tries = 0;
      one.stays = one.unknown = false;
    }
    if (one.stays) return Do::Nothing;
    if (one.tries > 0 && now - one.at < kGoesWithinMs) return Do::Wait;
    if (one.tries >= kTries) {
      one.setup = wanted;
      return Do::Nothing;
    }
    ++one.tries;
    one.at = now;
    return Do::TakeOff;
  }
  // It could not be taken off: a weapon the model came with is in what they carry and at no place of theirs. Nothing is waited for, it
  // is drawn as it is. In which setup it is nobody knows until it is in a hand (IsIn).
  void NotAtAPlace(uint32_t weapon) {
    One& one = Of(weapon);
    one.stays = one.unknown = true;
  }
  bool Unknown(uint32_t weapon) const {
    return std::any_of(all_.begin(), all_.end(), [&](const One& one) { return one.weapon == weapon && one.unknown; });
  }
  // Read off the one in the hand. In another than is wanted it stays all the same: anew it would go from the hand and come back.
  void IsIn(uint32_t weapon, uint32_t setup) {
    One& one = Of(weapon);
    one.setup = setup;
    one.unknown = false;
  }
  // Once a weapon that came with the model is actually drawn into a hand, it now occupies a real place (0/1) and
  // TakeOffWeapon can remove it so AskItem can grant the recorded setup. Allow one fresh swap pass.
  void RetryInHand(uint32_t weapon) {
    One& one = Of(weapon);
    if (!one.stays) return;
    one.stays = false;
    one.tries = 0;
    one.at = 0;
  }

 private:
  struct One {
    uint32_t weapon = 0;
    uint32_t setup = 0;    // what was asked for when it was given, though the game may have had only the plain one
    uint32_t wanted = 0;   // what it is taken off for
    int tries = 0;
    uint64_t at = 0;
    bool stays = false;    // it cannot be taken off for `wanted`
    bool unknown = false;  // ... and nobody has looked in which setup it is
  };
  One& Of(uint32_t weapon) {
    for (One& one : all_) {
      if (one.weapon == weapon) return one;
    }
    all_.push_back({weapon, 0, 0, 0, 0, false, false});
    return all_.back();
  }
  std::vector<One> all_;
};

}  // namespace gta6d
