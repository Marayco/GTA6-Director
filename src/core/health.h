#pragma once

// How each part of Director that depends on the game's inner layout, or on a hook, stands (the `health` command,
// plugin/health.h, and the diagnostic, scripts/report-facts.ps1): it works, it is off and why, or it was not tried yet. A
// part says so of itself, without trying anything. The routines of the game it needs are looked at as they are in memory
// now: one that does not begin with its own bytes is told with what is there, and who a jump there leads to.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace gta6d::health {

enum class Is { Works, Off, NotTried };

// The parts' names, in `health` and in the log alike.
namespace part {
inline constexpr const char* kNatives = "natives";
inline constexpr const char* kScripts = "the game's scripts (tick)";
inline constexpr const char* kPicture = "picture (the editor on screen)";
inline constexpr const char* kLook = "look (colours and grain)";
inline constexpr const char* kOverlays = "overlays";
inline constexpr const char* kDepth = "depth of the picture";
inline constexpr const char* kInterface = "the game's interface told from its picture";
inline constexpr const char* kInput = "input (mouse and keyboard)";
inline constexpr const char* kPointer = "mouse pointer";
inline constexpr const char* kController = "controller";
inline constexpr const char* kPose = "skeleton pose";
inline constexpr const char* kMovement = "recorded movement";
inline constexpr const char* kBones = "bones";
inline constexpr const char* kCloth = "clothes on recorded bodies";
inline constexpr const char* kFaces = "faces";
inline constexpr const char* kLooks = "looks (outfits)";
inline constexpr const char* kWardrobe = "wardrobe (single pieces)";
inline constexpr const char* kModShop = "vehicle parts and colours";
inline constexpr const char* kSteering = "steering";
inline constexpr const char* kLights = "studio lights";
inline constexpr const char* kMaking = "making people, vehicles and objects";
inline constexpr const char* kPhysics = "the game's physics at rest";
inline constexpr const char* kMissions = "holding missions back";
inline constexpr const char* kNotices = "answering the game's notices";
inline constexpr const char* kSound = "game sound in videos";
}  // namespace part

struct Routine {
  const char* name;
  uint32_t rva;                     // in the game's image
  const uint8_t* starts = nullptr;  // its own first bytes, `count` of them; null: they are not known
  size_t count = 0;
  // One that begins with a near jump and NOPs is used all the same when its own bytes follow from here on; 0: it is not. One
  // of kStartBytes is judged as plugin/routines.h does (core/routine_start.h).
  size_t rest_from = 0;
};

struct Part {
  const char* name;
  Is is = Is::NotTried;
  std::string why;                  // of one that is off; else a word on how it goes, or nothing
  std::vector<Routine> routines;
};

// What a part found when it tried last: said on the thread that tries, read from any.
class Verdict {
 public:
  bool Say(bool works, const std::string& why = {});   // gives `works` back; `why` counts of one that does not
  Is is() const { return is_.load(std::memory_order_acquire); }
  std::string why() const;

 private:
  mutable std::mutex mutex_;
  std::string why_;
  std::atomic<Is> is_{Is::NotTried};
};

// Why each part is off, as it was said last, and the log's line of it: every reason with one beginning, which the diagnostic
// goes by. For any thread.
class OffBook {
 public:
  // "off: <part>: <reason>", or "works again: <part>" when the reason is empty now; empty when nothing changed.
  std::string Say(const std::string& part, std::string reason);
  std::string Why(const std::string& part) const;

 private:
  mutable std::mutex mutex_;
  std::map<std::string, std::string> why_;
};

// Of a part that found its routines (1), did not (-1), or has not looked yet (0).
inline Is Checked(int checked) { return checked > 0 ? Is::Works : checked < 0 ? Is::Off : Is::NotTried; }

struct Memory {
  std::function<bool(uintptr_t at, void* out, size_t size)> read;   // false where nothing can be read
  std::function<std::string(uintptr_t at)> module;   // the file name of the module an address is in; empty for none
  std::string own;                                   // the plugin's own file name
  std::string game;                                  // and the game image's
};

// Where the jump leads that the code at `at` begins with, through the relays after it. 0 for no jump.
uintptr_t LeadsTo(uintptr_t at, const Memory& memory);

inline constexpr size_t kSaidBytes = 24;

struct Seen {
  bool same = true;       // its own bytes, as many as its part goes by, or the plugin's own hook on them
  std::string bytes;      // of one that is not: the first kSaidBytes, "E9 1B 00 ..."; empty where nothing can be read
  bool used = false;      // ... all the same: somebody else's hook, and the rest is its own
  std::string leads_to;   // ... and the module its jump leads to, "no module" for memory of none; empty for no jump
};
// `off`: its part is off, so that one whose own bytes are not known is told in any case.
Seen LookAt(const Routine& routine, uintptr_t base, bool off, const Memory& memory);

// {"part":"faces","state":"off","why":"...","routines":[{"name":"...","at":"game+0x5D9AA60","bytes":"...","leads_to":"..."}]},
// with those that are not the same alone.
std::string PartJson(const Part& part, uintptr_t base, const Memory& memory);

}  // namespace gta6d::health
