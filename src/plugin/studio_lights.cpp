#include "plugin/studio_lights.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

#include "core/light_preset.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/switched_off.h"

namespace gta6d::studio_lights {
namespace {

using natives::Args;
using natives::Call;

namespace id {
constexpr uint64_t kSwitchOn = 0x8A1A5522F534D835ull;        // (); on some frames later
constexpr uint64_t kSwitchOff = 0x901C13EBF2873B42ull;       // ()
constexpr uint64_t kAreOn = 0xF43518F1377A2AB1ull;           // () -> bool
constexpr uint64_t kPauseGame = 0xD74E21B50513F772ull;       // (bool)
constexpr uint64_t kEnableFor = 0xC69645F312B47851ull;       // (ped)
constexpr uint64_t kDisableFor = 0xE9017602FFA7F6F6ull;      // (ped)
constexpr uint64_t kPresetCount = 0x93E605BB2CA1AE3Full;     // () -> int
// Neither null nor the end of the list is looked for by these: core/studio_light.cpp asks only when they are on and within
// the count.
constexpr uint64_t kPresetTitle = 0x8869149D210074DDull;     // (preset) -> hash
constexpr uint64_t kPresetMost = 0xF4B208C4B724634Bull;      // (preset) -> float
constexpr uint64_t kPresetCurve = 0x97A19F4DC914609Bull;     // (preset) -> int
constexpr uint64_t kPresetByArea = 0xE3CE3A8A20411C7Bull;    // (preset) -> bool
constexpr uint64_t kEasing = 0x1D77FD96640D7676ull;          // (curve, 0..1, from, to) -> float
constexpr uint64_t kAdd = 0x11368BCD95E31E73ull;             // () -> light
constexpr uint64_t kRemove = 0xF29380B47E3A6801ull;          // (light)
constexpr uint64_t kPreset = 0x0321DB0FF7E8A7FEull;          // (light, preset): its values copied onto the light
constexpr uint64_t kVisible = 0xE998671F8936516Full;         // (light, bool)
constexpr uint64_t kPosition = 0x6DE1B7DFF88BCCBEull;        // (light, vec3)
constexpr uint64_t kDirection = 0xC0BACCE30B51C3D2ull;       // (light, unit vec3)
constexpr uint64_t kTangent = 0x36689205015F57C6ull;         // (light, unit vec3)
constexpr uint64_t kInner = 0x58ED5B3D7759DB80ull;           // (light, radians)
constexpr uint64_t kOuter = 0x7F915646B0FA53CAull;           // (light, radians)
constexpr uint64_t kWidth = 0xF01696A418381024ull;           // (light, metres)
constexpr uint64_t kHeight = 0x96E1A749575028DDull;          // (light, metres)
constexpr uint64_t kColour = 0x35C71FAC24C9D519ull;          // (light, vec3 of 0..1)
constexpr uint64_t kReach = 0x7EB0DE33FDE2E64Eull;           // (light, metres)
constexpr uint64_t kMovingShadows = 0x8472E3D7B337BF50ull;   // (light, bool)
constexpr uint64_t kStillShadows = 0xFD87F42BFDE69021ull;    // (light, bool)
constexpr uint64_t kIntensity = 0x30C8ED8D2018A988ull;       // (light, float)
// What the light shines on: everything, people, or all but people. Its hash is not known, and while it is 0 the editor does
// not offer the choice; the numbers are LightMode's.
constexpr uint64_t kMode = 0;                                // (light, int)
}  // namespace id

constexpr uint64_t kNeeds[] = {id::kSwitchOn, id::kSwitchOff, id::kAreOn, id::kPauseGame, id::kEnableFor, id::kDisableFor, id::kPresetCount,
                               id::kPresetTitle, id::kPresetMost, id::kPresetCurve, id::kPresetByArea, id::kEasing, id::kAdd,
                               id::kRemove, id::kPreset, id::kVisible, id::kPosition, id::kDirection, id::kTangent, id::kInner,
                               id::kOuter, id::kWidth, id::kHeight, id::kColour, id::kReach, id::kMovingShadows,
                               id::kStillShadows, id::kIntensity};

std::atomic<bool> g_allowed{true};
// The game pauses itself once as the lights come on, as its photo mode wants it, and takes that back only when they go off.
// Its scripts stand in that pause, the plugin's among them, so OnFrame ends it from the thread that draws. Looked for until
// the scripts have run this often with the lights on: the pause comes a moment after them.
constexpr int kRunsAfterThePause = 10;
std::atomic<int> g_pause_comes{0};
// Without them for good: switched-off.txt has them.
bool Off() { return switched_off::Is(SwitchedPart::StudioLights); }
std::atomic<bool> g_half_cone{false};
std::atomic<bool> g_width_up{false};
std::atomic<bool> g_faulted{false};    // one of the calls did: none is made again while the plugin is there
std::atomic<uint32_t> g_settings{0};   // counts those changed: every light is told all of its values again

natives::Vec3 Turned(const float direction[3]) {
  natives::Vec3 out = game::ToGame(direction);
  const float length = std::sqrt(out.x * out.x + out.y * out.y + out.z * out.z);
  if (!(length > 1e-6f)) return {0, 0, -1, 0};
  return {out.x / length, out.y / length, out.z / length, 0};
}

// The first native the game does not have, 0 when it has them all.
uint64_t Missing() {
  for (const uint64_t need : kNeeds) {
    if (natives::HandlerOf(need) == 0) return need;
  }
  return 0;
}

class Game final : public StudioGame {
 public:
  bool Offers() override {
    if (!g_allowed.load() || Off()) return false;
    const uint64_t missing = Missing();
    if (missing) log::Line("studio lights: not offered, the game has no native %016llx", static_cast<unsigned long long>(missing));
    return missing == 0;
  }
  bool Faulted() override { return g_faulted.load(); }
  void SwitchOn() override {
    log::Line("studio lights: switched on");
    g_pause_comes.store(kRunsAfterThePause);
    Ask(id::kSwitchOn);
  }
  bool On() override {
    const natives::Result on = Ask(id::kAreOn);
    if (!on.ok || !on.Bool()) return false;
    if (g_pause_comes.load() > 0) --g_pause_comes;
    return true;
  }
  void SwitchOff() override {
    Ask(id::kSwitchOff);
    g_pause_comes.store(0);
    log::Line("studio lights: switched off");
  }
  bool ForThePlayer(bool on) override {
    if (!on) {
      const bool there = ped_.valid() && game::Exists(ped_);
      const bool ok = !there || Ask(id::kDisableFor, Args().E(ped_)).ok;
      ped_ = {};
      return ok;
    }
    ped_ = game::Player();
    return ped_.valid() && Ask(id::kEnableFor, Args().E(ped_)).ok;
  }
  int Presets() override {
    const natives::Result count = Ask(id::kPresetCount);
    return count.ok ? count.Int() : 0;
  }
  bool ReadPreset(int index, StudioPreset* out) override {
    const natives::Result title = Ask(id::kPresetTitle, Args().I(index));
    const natives::Result most = title.ok ? Ask(id::kPresetMost, Args().I(index)) : natives::Result{};
    const natives::Result curve = most.ok ? Ask(id::kPresetCurve, Args().I(index)) : natives::Result{};
    const natives::Result area = curve.ok ? Ask(id::kPresetByArea, Args().I(index)) : natives::Result{};
    if (!area.ok) return false;
    *out = {static_cast<uint32_t>(title.cells[0]), most.Float(), curve.Int(), area.Bool()};
    log::Line("studio lights: preset %d is %08x, at most %.1f, curve %d%s", index, out->title, static_cast<double>(out->most), out->curve,
              out->by_area ? ", for its area" : "");
    return true;
  }
  int Add() override {
    const natives::Result light = Ask(id::kAdd);
    return light.ok ? light.Int() : -1;
  }
  bool Begin(int light, int preset) override {
    told_.erase(light);
    return Ask(id::kPreset, Args().I(light).I(preset)).ok;
  }
  void Put(int light, const StudioLight& as, const StudioPreset& preset) override {
    Ask(id::kPosition, Args().I(light).V(game::ToGame(as.position)));
    const natives::Vec3 ahead = Turned(as.forward), across = Turned(as.across);
    Ask(id::kDirection, Args().I(light).V(ahead));
    // Along the width of a softbox; for trying out, along its height.
    const natives::Vec3 up{across.y * ahead.z - across.z * ahead.y, across.z * ahead.x - across.x * ahead.z, across.x * ahead.y - across.y * ahead.x, 0};
    Ask(id::kTangent, Args().I(light).V(g_width_up.load() ? up : across));
    Told& told = told_[light];
    const uint32_t settings = g_settings.load();
    const bool all = !told.known || told.settings != settings || told.as.soft != as.soft || told.as.preset != as.preset;
    // A light of one of the photo mode's presets is told what its page has rows for. The rest stays as the preset itself has
    // it: the beam of one without angles, and its shadows until the film switches them off.
    const bool own_beam = as.preset != LightPreset::None && as.outer <= 0;
    const bool own_shadows = as.preset != LightPreset::None && as.shadows;
    if (all || told.as.width != as.width || told.as.height != as.height || told.as.inner != as.inner || told.as.outer != as.outer) {
      const float share = g_half_cone.load() ? 0.5f : 1.0f;
      if (as.soft) {
        Ask(id::kWidth, Args().I(light).F(as.width));
        Ask(id::kHeight, Args().I(light).F(as.height));
      } else if (!own_beam) {
        Ask(id::kInner, Args().I(light).F(as.inner * share));
        Ask(id::kOuter, Args().I(light).F(as.outer * share));
      }
    }
    if (all || std::memcmp(told.as.colour, as.colour, sizeof(as.colour)) != 0) {
      Ask(id::kColour, Args().I(light).V({as.colour[0], as.colour[1], as.colour[2], 0}));
    }
    if (all || told.as.reach != as.reach) Ask(id::kReach, Args().I(light).F(as.reach));
    if (!own_shadows && (all || told.as.shadows != as.shadows)) {
      Ask(id::kMovingShadows, Args().I(light).B(as.shadows));
      Ask(id::kStillShadows, Args().I(light).B(as.shadows));
    }
    if constexpr (id::kMode != 0) {
      if (all || told.as.mode != as.mode) Ask(id::kMode, Args().I(light).I(static_cast<int>(as.mode)));
    }
    if (all || told.as.bright != as.bright || (preset.by_area && (told.as.width != as.width || told.as.height != as.height))) {
      const natives::Result eased = Ask(id::kEasing, Args().I(preset.curve).F(as.bright).F(0.001f).F(preset.most));
      float strength = eased.ok ? eased.Float() : as.bright * as.bright * preset.most;
      if (preset.by_area) strength *= as.width * as.height;
      if (std::isfinite(strength)) Ask(id::kIntensity, Args().I(light).F(as.bright > 0 ? strength : 0.0f));
    }
    if (!told.shown) Ask(id::kVisible, Args().I(light).B(true));
    told = {as, settings, true, true, false};
  }
  void Hide(int light) override {
    Told& told = told_[light];
    if (told.hidden) return;
    Ask(id::kVisible, Args().I(light).B(false));
    told.shown = false;
    told.hidden = true;
  }
  void Remove(int light) override {
    Ask(id::kRemove, Args().I(light));
    told_.erase(light);
  }

  void TakeAway(const std::vector<int>& lights) {
    if (Missing() != 0) return;
    if (On()) {
      for (const int light : lights) Remove(light);
    }
    ped_ = game::Player();
    ForThePlayer(false);
    SwitchOff();
  }
  // The player is another character than the one the lights are tied to.
  bool AnotherPlayer() const {
    if (!ped_.valid()) return false;
    const natives::Entity now = game::Player();
    return now.valid() && (now.a != ped_.a || now.b != ped_.b);
  }

 private:
  static natives::Result Ask(uint64_t native, const Args& args = Args()) {
    const natives::Result result = Call(native, args);
    if (result.fault) g_faulted.store(true);
    return result;
  }

  // What a light was last told, so that only what changed is told again.
  struct Told {
    StudioLight as;
    uint32_t settings = 0;
    bool known = false, shown = false, hidden = false;
  };
  std::map<int, Told> told_;
  natives::Entity ped_;
};

// Of the script thread's alone.
Game g_game;
StudioRig g_rig;

std::mutex g_mutex;
State g_state;

void Tell() {
  State now;
  now.on = g_rig.state() == StudioRig::State::On;
  now.coming = g_rig.coming();
  now.why = g_rig.why();
  now.held = static_cast<int>(g_rig.held());
  for (const int light : g_rig.Lights()) now.lights += (now.lights.empty() ? "" : ", ") + std::to_string(light);
  if (now.on && !now.coming) {
    for (int i = 0; i < kLightPresets; ++i) {
      if (!g_rig.Has(LightPresetAt(i).preset)) now.missing += (now.missing.empty() ? "" : ", ") + std::string(LightPresetAt(i).name);
    }
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!now.why.empty() && now.why != g_state.why) log::Line("studio lights: %s", now.why.c_str());
  g_state = std::move(now);
}

}  // namespace

std::vector<int> Show(const std::vector<StudioLight>& lights, double seconds) {
  static bool allowed = true;
  if (const bool now = g_allowed.load(); now != allowed) {
    allowed = now;
    g_rig.Release(&g_game);
  }
  if (g_game.AnotherPlayer()) g_rig.TieAgain(&g_game);
  std::vector<int> shine = g_rig.Step(&g_game, lights, seconds);
  Tell();
  return shine;
}

void OnFrame() {
  if (g_pause_comes.load(std::memory_order_relaxed) <= 0) return;
  const natives::Result on = Call(id::kAreOn);
  if (on.ok && on.Bool()) Call(id::kPauseGame, Args().B(false));
}

void Release() {
  g_rig.Release(&g_game);
  Tell();
}

bool Left(std::vector<int>* lights) {
  *lights = g_rig.Lights();
  return g_rig.switched();
}

void TakeAway(const std::vector<int>& lights) {
  if (!Off()) g_game.TakeAway(lights);
}

State Get() {
  State now;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    now = g_state;
  }
  now.offered = now.why.empty() && g_allowed.load() && !Off() && !g_faulted.load() && Missing() == 0;
  now.modes = id::kMode != 0;
  return now;
}

void Allow(bool allowed) { g_allowed.store(allowed); }
void HalfCone(bool half) {
  g_half_cone.store(half);
  ++g_settings;
}
void WidthUp(bool up) {
  g_width_up.store(up);
  ++g_settings;
}

std::string Describe() {
  const State now = Get();
  std::string text = !g_allowed.load() ? "switched off" : now.on ? "on, " + std::to_string(now.held) + " of " + std::to_string(kMostStudioLights) + " used" : "off";
  if (!now.why.empty()) text += " (" + now.why + ")";
  if (!now.lights.empty()) text += "; lights " + now.lights;
  if (!now.missing.empty()) text += "; the game's list has no " + now.missing;
  text += std::string("; a spot's angle is told ") + (g_half_cone.load() ? "half" : "whole") + ", a softbox's width runs " + (g_width_up.load() ? "up" : "across");
  return text;
}

}  // namespace gta6d::studio_lights
