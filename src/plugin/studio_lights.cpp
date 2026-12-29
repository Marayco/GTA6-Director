#include "plugin/studio_lights.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#include "core/light_preset.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "core/guarded_work.h"
#include "core/health.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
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
// Its scripts stand in that pause, the plugin's among them, so a thread of its own ends it. Not the one that draws: a native
// waits for the lock of all of them, and who holds that may be waiting for the picture. Looked for until the scripts have run
// this often with the lights on: the pause comes a moment after them.
constexpr int kRunsAfterThePause = 10;
constexpr DWORD kPauseLookMs = 10, kPauseEndMs = 5000;
std::atomic<int> g_pause_comes{0};
// The lights were let go of before they were on: they still come, with their pause, and are switched off then (StudioRig).
std::atomic<bool> g_owed{false};
std::atomic<uint64_t> g_asked_at{0};   // when they were asked for last
constexpr uint64_t kOwedHoldsMs = 6000;    // for so long nothing new is asked of the game for them
constexpr DWORD kOwedLookMs = 100, kOwedWaitMs = 3000;
std::atomic<bool> g_holds{false};
HANDLE g_stop = nullptr, g_comes = nullptr;
std::thread* g_thread = nullptr;   // never destroyed by itself: a game that closes has ended it by then

void EndPauses() {
  const HANDLE either[] = {g_stop, g_comes};
  while (WaitForMultipleObjects(2, either, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
    // Only the pause is ended here. Switched off they are on the script thread: the game takes its lights apart with that.
    while (g_pause_comes.load() > 0 || g_owed.load()) {
      const natives::Result on = natives::CallFromOutside(id::kAreOn);
      if (on.ok && on.Bool()) natives::CallFromOutside(id::kPauseGame, Args().B(false));
      const bool long_owed = g_pause_comes.load() <= 0 && GetTickCount64() - g_asked_at.load() > kOwedHoldsMs;
      if (WaitForSingleObject(g_stop, long_owed ? kOwedLookMs : kPauseLookMs) != WAIT_TIMEOUT) return;
    }
  }
}
// Without them for good: switched-off.txt has them.
bool Off() { return switched_off::Is(SwitchedPart::StudioLights); }
std::atomic<bool> g_half_cone{false};
std::atomic<bool> g_width_up{false};
std::atomic<bool> g_faulted{false};    // one of the calls did: none is made again while the plugin is there
std::atomic<uint32_t> g_settings{0};   // counts those changed: every light is told all of its values again

// The lights belong to the game's photo mode, and with that on its camera takes the picture a moment later: the director's is
// not followed any more, and no native gives it back. Every picture the game asks each kind of camera it has whether it wants
// the picture, through the table of functions that camera's object points to. The photo mode's is given a copy of its table
// in which that one function is another of the game's own, one that only answers no. The copy names nothing of the plugin's
// and is never let go, so nothing can go wrong with it when the plugin leaves (1.0.2.1).
constexpr uint32_t kCameraBuild = 1794606036;
constexpr uintptr_t kCamerasFirst = 0x98C1470, kCamerasEnd = 0x98C14D0;   // where the objects are listed, 8 bytes each
constexpr uintptr_t kPhotoTable = 0x63D97E0;
constexpr int kWantsThePicture = 11;       // the function's place in the table
constexpr int kTableCopied = 24;           // it has 18
constexpr uintptr_t kPhotoWants = 0xBE0780, kAnswersNo = 0x4810;
constexpr uint8_t kPhotoWantsCode[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x89, 0xCE};
constexpr uint8_t kAnswersNoCode[] = {0x31, 0xC0, 0xC3};

bool PhotoCameraAsRead(uintptr_t base) {
  __try {
    const auto* table = reinterpret_cast<const uintptr_t*>(base + kPhotoTable);
    return table[kWantsThePicture] == base + kPhotoWants &&
           std::memcmp(reinterpret_cast<const void*>(base + kPhotoWants), kPhotoWantsCode, sizeof(kPhotoWantsCode)) == 0 &&
           std::memcmp(reinterpret_cast<const void*>(base + kAnswersNo), kAnswersNoCode, sizeof(kAnswersNoCode)) == 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// The photo mode's camera gets `copy`, or its own table back with null. Whether it is there, with the one or the other.
bool GiveTable(uintptr_t base, const uintptr_t* copy) {
  __try {
    const auto* own = reinterpret_cast<const uintptr_t*>(base + kPhotoTable);
    for (uintptr_t at = base + kCamerasFirst; at < base + kCamerasEnd; at += sizeof(uintptr_t)) {
      auto* const camera = *reinterpret_cast<uintptr_t* const*>(at);
      if (!camera) continue;
      const auto* const table = reinterpret_cast<const uintptr_t*>(*camera);
      // A copy that an earlier plugin left is known by what is in it.
      if (table != own && (table[0] != own[0] || table[1] != own[1] || table[kWantsThePicture] != base + kAnswersNo)) continue;
      const uintptr_t* const wanted = copy ? copy : own;
      if (table != wanted) {
        InterlockedExchange64(reinterpret_cast<volatile LONG64*>(camera), static_cast<LONG64>(reinterpret_cast<uintptr_t>(wanted)));
      }
      return true;
    }
    return false;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool PhotoCameraKnown() {
  const game_image::Image& image = game_image::Get();
  return image.base && image.timestamp == kCameraBuild && PhotoCameraAsRead(image.base);
}

// Of the script thread's alone.
bool g_photo_camera_out = false;

// Each tick while the lights are on because of the film: the game may have made its cameras anew.
void KeepPhotoCameraOut(bool out) {
  if (!out && !g_photo_camera_out) return;
  if (!PhotoCameraKnown()) return;
  const uintptr_t base = game_image::Get().base;
  static uintptr_t* copy = nullptr;
  if (out && !copy) {
    auto* const room = static_cast<uintptr_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!room) return;
    // With the cell before the table, which is what tells a table's kind.
    std::memcpy(room, reinterpret_cast<const uintptr_t*>(base + kPhotoTable) - 1, (kTableCopied + 1) * sizeof(uintptr_t));
    room[1 + kWantsThePicture] = base + kAnswersNo;
    copy = room + 1;
  }
  const bool there = GiveTable(base, out ? copy : nullptr);
  if (out != g_photo_camera_out) {
    log::Line("studio lights: the photo mode's camera %s%s", out ? "kept out of the picture" : "let in again", there ? "" : " (not found)");
  }
  g_photo_camera_out = out;
}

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
    if (missing == 0 && !g_thread) {
      log::Line("studio lights: not offered, nothing would end the game's pause");
      return false;
    }
    const bool camera = PhotoCameraKnown();
    if (!camera) log::Line("studio lights: not offered, the photo mode's camera is not the one that is known");
    return missing == 0 && camera;
  }
  bool Faulted() override { return g_faulted.load(); }
  bool Quiet() override { return spawn::InFlight() == 0; }
  void SwitchOn() override {
    log::Line("studio lights: switched on");
    g_asked_at.store(GetTickCount64());
    g_pause_comes.store(kRunsAfterThePause);
    SetEvent(g_comes);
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

  // False when they are not on yet: with none of its own among them they were still coming as that plugin left.
  bool TakeAway(const std::vector<int>& lights) {
    if (Missing() != 0) return true;
    const bool on = On();
    if (on) {
      for (const int light : lights) Remove(light);
    }
    ped_ = game::Player();
    ForThePlayer(false);
    if (!on && lights.empty()) return false;
    SwitchOff();
    return true;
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
  if (now.why != g_state.why) log::Off(health::part::kLights, now.why);
  g_state = std::move(now);
}

// After whatever the rig did: what it owes, for the thread that ends the pause, and the photo mode's camera, which stays
// out until they are off. `before`: what it owed before that.
void FollowTheRig(bool before) {
  const bool owes = g_rig.owes();
  g_owed.store(owes);   // before the count goes: the thread looks at both
  if (owes && !before) {
    SetEvent(g_comes);
    log::Line("studio lights: let go of before they were on: they are switched off once they are");
  } else if (before && !owes && g_rig.switched()) {   // wanted again meanwhile
    g_pause_comes.store(kRunsAfterThePause);
    SetEvent(g_comes);
  }
  if (!g_rig.switched()) g_pause_comes.store(0);   // the game has switched them off itself
  KeepPhotoCameraOut(g_rig.switched() || owes);
}

// Every tick, with the camera off too.
void SettleStep(float) {
  if (!g_rig.owes()) return;
  g_rig.Settle(&g_game);
  if (g_rig.owes()) return;
  FollowTheRig(true);
  Tell();
}

}  // namespace

std::vector<int> Show(const std::vector<StudioLight>& lights, double seconds) {
  static bool allowed = true;
  const bool owed = g_rig.owes();
  if (const bool now = g_allowed.load(); now != allowed) {
    allowed = now;
    g_rig.Release(&g_game);
  }
  if (g_game.AnotherPlayer()) g_rig.TieAgain(&g_game);
  std::vector<int> shine = g_rig.Step(&g_game, lights, seconds);
  FollowTheRig(owed);
  if (const bool holds = g_rig.HoldsTheRest(); holds != g_holds.exchange(holds) && holds) {
    log::Line("studio lights: wait until the game has made the %zu it was asked for", spawn::InFlight());
  }
  Tell();
  return shine;
}

bool HoldsTheRest() {
  return g_pause_comes.load() > 0 || g_holds.load() || (g_owed.load() && GetTickCount64() - g_asked_at.load() < kOwedHoldsMs);
}

void InitStep() { script_tick::AddFrame(&SettleStep, "the studio lights"); }

void Init(bool supported_build) {
  if (!supported_build || g_thread) return;
  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  g_comes = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (g_stop && g_comes) RunWork([] { g_thread = new std::thread([] { RunWork(EndPauses); }); });
  if (g_comes && g_owed.load()) SetEvent(g_comes);   // asked before there was anybody to wake (Expect, TakeAway)
}

bool Shutdown() {
  // The scripts still run: lights that come on after the thread has gone would leave the game paused. What does not come in
  // this time the next plugin is told of (Left).
  const uint64_t since = GetTickCount64();
  while (g_owed.load() && GetTickCount64() - since < kOwedWaitMs) Sleep(kPauseLookMs);
  if (g_owed.load()) log::Line("studio lights: not on yet as the plugin leaves: left for the next one to switch off");
  if (g_thread) {
    SetEvent(g_stop);
    if (WaitForSingleObject(g_thread->native_handle(), kPauseEndMs) != WAIT_OBJECT_0) {
      log::Line("studio lights: the thread that ends the game's pause did not end in time");
      return false;   // it still waits on g_stop
    }
    g_thread->join();
    delete g_thread;
    g_thread = nullptr;
  }
  for (HANDLE* one : {&g_stop, &g_comes}) {
    if (*one) CloseHandle(*one);
    *one = nullptr;
  }
  return true;
}

void Release() {
  const bool owed = g_rig.owes();
  g_rig.Release(&g_game);
  g_holds.store(false);
  FollowTheRig(owed);
  Tell();
}

bool Left(std::vector<int>* lights) {
  *lights = g_rig.Lights();
  return g_rig.switched() || g_rig.owes();
}

void Expect() {
  g_asked_at.store(GetTickCount64());
  g_owed.store(true);
  if (g_comes) SetEvent(g_comes);
  log::Line("studio lights: those the plugin before asked for may still come: the pause they bring is ended");
}

void TakeAway(const std::vector<int>& lights) {
  const bool owed = g_rig.owes();
  if (Off()) {
    g_owed.store(owed);
    return;
  }
  if (!g_game.TakeAway(lights)) {
    g_asked_at.store(GetTickCount64());
    g_rig.Owe();
  }
  g_photo_camera_out = true;   // as the plugin before this one left it
  FollowTheRig(owed);
}

State Get() {
  State now;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    now = g_state;
  }
  now.offered = now.why.empty() && g_allowed.load() && !Off() && !g_faulted.load() && Missing() == 0 && PhotoCameraKnown();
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
  if (g_owed.load()) text += "; let go of before they were on, switched off once they are";
  if (!now.lights.empty()) text += "; lights " + now.lights;
  if (!now.missing.empty()) text += "; the game's list has no " + now.missing;
  text += std::string("; a spot's angle is told ") + (g_half_cone.load() ? "half" : "whole") + ", a softbox's width runs " + (g_width_up.load() ? "up" : "across");
  return text;
}

}  // namespace gta6d::studio_lights
