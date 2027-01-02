#include "plugin/scene_props.h"
#include "core/packed_resource.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <mutex>
#include <iterator>
#include <set>

#include "core/guarded_work.h"
#include "core/model_key.h"
#include "core/screen_video.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/routines.h"
#include "plugin/script_tick.h"
#include "plugin/spawn.h"
#include "ui/files.h"

namespace gta6d::scene_props {
namespace {

constexpr uint64_t kSetEntityAsMissionEntity = 0xF7D1A79123E63D77ull;   // (entity, true, true), as for a person or a vehicle
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;         // (model, low*, high*): plugin/vehicles.cpp
// Bink video & prop render-target natives (verified against 1.0.2.1):
constexpr uint64_t kSetBinkMovieFromHash = 0x41A3B779106F0024ull;              // (u32 hash, bool forceNew, bool p2, i32 track, bool loop, f32 start) -> i32 handle (0..7 or -1)
constexpr uint64_t kGetBinkMovieLoadState = 0x0435B9DE747F9CE2ull;             // (i32 handle) -> i32 (0 invalid, 1 loading, 2 ready)
constexpr uint64_t kPlayBinkMovie = 0xA5016779EEC949E3ull;                     // (i32 handle)
constexpr uint64_t kStopBinkMovie = 0x2A7CF556B27DD496ull;                     // (i32 handle)
constexpr uint64_t kGetBinkMovieTime = 0xCACA84DF879BF2D4ull;                  // (i32 handle) -> f32, how far it is: 0 to 100
constexpr uint64_t kReleaseBinkMovie = 0x1F33DC2C833FD48Bull;                  // (i32 handle)
constexpr uint64_t kSetBinkMovieAudioFrontend = 0xAC491CAF5FD9421Cull;         // (i32 handle, bool frontend)
constexpr uint64_t kSetBinkMovieVolume = 0x1EB7555E83290BD6ull;                // (i32 handle, f32 linearGain)
constexpr uint64_t kGetRenderTargetNumOfModel = 0xBB2B5BD41887D70Dull;         // (u64 model) -> u32
constexpr uint64_t kGetRenderTargetHashOfModel = 0x667EB624B4425D48ull;        // (u64 model, i32 slot) -> u32
constexpr uint64_t kUpdateBinkMovieOnEntity = 0xB385BE27CFC70B7Aull;           // (Entity, i32 slot, i32 handle) -> bool
constexpr uint64_t kAttachBinkMovieToEntity = 0x9260B80BE1CB2C3Aull;           // (i32 handle, Entity)
constexpr uint64_t kRemovePerEntityRenderTarget = 0x6CEAB8DEDA79634Dull;       // (Entity)
constexpr uint64_t kEntityIsRenderTargetOfTypeReady = 0xDFBDBA6EC647BCFAull;   // (Entity, i32 slot) -> bool
constexpr uint64_t kGetRenderTargetHashOfEntity = 0x0966BC4A9F574FC6ull;       // (Entity, i32 slot) -> u32
constexpr uint64_t kSetEntityRenderTargets = 0x1490BD4CB4A1F498ull;            // (Entity, rtArr, pad, hArr, wArr, count, perModel, flag)
constexpr uint64_t kSetEntityLights = 0xE2F865451423ED79ull;                   // (Entity, bool disable)
constexpr uint64_t kSkipDefaultRenderTargetOnEntity = 0x86F7B27E53A30C34ull;   // (Entity, bool skip)
constexpr uint64_t kGetAreAnyEntityLightsOn = 0x80A59E1951907606ull;           // (Entity) -> bool
constexpr uint64_t kGetEntityRenderTargetId = 0x05DB53CE80F94EE6ull;           // (Entity, u32 rtHash) -> i32
constexpr uint64_t kSetTextRenderId = 0xD72A98A81AAF321Eull;                   // (i32 rtId)
constexpr uint64_t kGetDefaultScriptRenderTargetId = 0x92C93F43E72CA7D7ull;    // () -> i32
constexpr uint64_t kDrawBinkMovie = 0xC55C0C33D58CEC75ull;                     // (i32 handle, x, y, w, h, rot, r, g, b, a)
constexpr float kRadians = 0.0174532925f;

// Up to 4 scene-prop spawns in flight simultaneously (counted against prop tickets only, not global peds/vehicles,
// while still respecting spawn::Busy() so crowded streets never starve props behind actors or cars).
constexpr size_t kAtOnce = 4;
// One the game would not make is asked for again after this long, a few times: it may have been short of memory. After
// that only once its model or its place is another.
constexpr ULONGLONG kAskAgainAfter = 5000;
constexpr int kMostAsks = 3;
// Whether the game still has each is looked at this often.
constexpr ULONGLONG kLookEvery = 500;
constexpr size_t kMostBoxes = 4096;
constexpr int kMostScreenSlots = 8;
constexpr int kMaxRebindTries = 3;
constexpr ULONGLONG kRebindEveryMs = 350;
constexpr size_t kScreenScanPerTick = 128;
constexpr ULONGLONG kRetireBufferMs = 4000;
// The game plays 8 movies at once, its own among them.
constexpr size_t kMostScreenVideos = 6;
// One that does not open is tried this often, kAskAgainAfter apart, and then only when it is asked for again.
constexpr int kMostVideoTries = 3;
// The first one after the game was started takes over ten seconds.
constexpr ULONGLONG kLongestLoadMs = 30000;
// No movie behind its handle for this long: the game let go of it. Right after it was opened that means nothing yet.
constexpr ULONGLONG kGoneAfterMs = 1500;
constexpr ULONGLONG kLongestTickMs = 250;    // of a tick, for those two: a menu or a load stands the ticks
// A prop hidden for a moment, or the next scene, may want the same video.
constexpr ULONGLONG kKeepUnusedMs = 5000;
constexpr uint64_t kMemoryLeftFree = 256ull * 1024 * 1024;
// An export waits this long for a prop's video, from when the prop was there with it.
constexpr ULONGLONG kExportWaitsMs = kLongestLoadMs + 2000;

// Build 1.0.2.1 Bink player open routines: [params + 0x298] holds an optional memory buffer pointer.
// When non-null, the game itself sets BINKFROMMEMORY (0x04000000) and passes that buffer to BinkOpenWithOptions.
constexpr routines::Routine kBinkStreamOpen{
    "bink stream open",
    0x0199EF20,
    {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x30, 0x04, 0x00, 0x00, 0x48, 0x89,
     0xD7, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x15, 0x90, 0x71, 0xDE, 0x04, 0x44, 0x89, 0xC3, 0x48, 0x89,
     0xF9, 0xE8, 0x6A, 0x16, 0x5A, 0x04, 0x4C, 0x8D, 0xBC, 0x24, 0x88, 0x01, 0x00, 0x00, 0x48, 0x85}};
constexpr routines::Routine kBinkDirectOpen{
    "bink direct open",
    0x0442EA70,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x48, 0x04, 0x00, 0x00,
     0x4C, 0x8D, 0xB4, 0x24, 0xA0, 0x01, 0x00, 0x00, 0x48, 0x89, 0xCF, 0xC5, 0xF9, 0xEF, 0xC0, 0x48,
     0x8D, 0x5C, 0x24, 0x70, 0x41, 0xB8, 0xA8, 0x02, 0x00, 0x00, 0x48, 0x89, 0xD6, 0x4C, 0x89, 0xF1}};

// Build 1.0.2.1 routines for club LED shader-slot binding (ext_id=34) and linear UNORM (0x1C) dynamic RTs.
// Normally 0x1435A56C0 populates ext34 on le_screen_b_club_* only when linked to a map light_spo parent;
// standalone spawned LED walls never get ext34 populated, so 0x1435A1BD0 skips binding the Bink texture.
constexpr routines::Routine kResolveEntity{
    "resolve entity",
    0x004372D0,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x83, 0x39,
     0x00, 0x0F, 0x84, 0x3F, 0x01, 0x00, 0x00, 0x8B, 0x05, 0x63, 0xEB, 0x00, 0x07, 0x48, 0x89, 0xCE,
     0x49, 0xBF, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x49, 0xBC, 0x00, 0x00, 0x00, 0x00}};
constexpr routines::Routine kGetModelExtension{
    "get model extension",
    0x04E8F430,
    {0xE9, 0x0B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
     0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0xE8, 0x3F, 0x00, 0x00,
     0x00, 0x48, 0x8B, 0x1F, 0x48, 0x85, 0xDB, 0x0F, 0x95, 0xC1, 0x20, 0xC1, 0x80, 0xF9, 0x01, 0x74}};
constexpr routines::Routine kEnsureExt34{
    "ensure model rt extension",
    0x01817010,
    {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x15, 0xE0, 0x78, 0x18, 0x08, 0x48, 0x8D, 0x79, 0x10,
     0x48, 0x89, 0xCE, 0x48, 0x89, 0xF9, 0xE8, 0x05, 0x84, 0x67, 0x03, 0x48, 0x85, 0xC0, 0x0F, 0x85,
     0xA9, 0x00, 0x00, 0x00, 0x8B, 0x15, 0xC2, 0x78, 0x18, 0x08, 0x48, 0x89, 0xF9, 0xE8, 0xEE, 0x83}};
constexpr routines::Routine kSetEntityRTInner{
    "set entity render targets inner",
    0x0260E570,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x68,
     0x48, 0x8B, 0xBC, 0x24, 0xD8, 0x00, 0x00, 0x00, 0x44, 0x8A, 0xA4, 0x24, 0xD0, 0x00, 0x00, 0x00,
     0x48, 0x89, 0xCE, 0x48, 0x8D, 0x0D, 0x26, 0x57, 0x05, 0x05, 0x45, 0x89, 0xCF, 0x44, 0x89, 0xC5}};
constexpr routines::Routine kGetScriptThreadId{
    "get script thread id",
    0x04F61E80,
    {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x7C, 0x24, 0x2C, 0x48, 0x89, 0xCE, 0x48,
     0x89, 0xF9, 0xE8, 0x69, 0x00, 0x00, 0x00, 0x8B, 0x0F, 0x31, 0xDB, 0x85, 0xC9, 0x74, 0x3F, 0xE8,
     0x8C, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x35, 0x8A, 0x80, 0x44, 0x03, 0x00, 0x00, 0x3C}};
constexpr uint32_t kExt34IdRva = 0x0999E8FCu;
constexpr uint32_t kSetShaderVarValueRva = 0x04F96890u;
// The game's host may have a hook of its own on it: a jump with a fill byte after it, then the rest of the routine.
constexpr routines::Routine kSetShaderVarValue{
    "shader value setter",
    kSetShaderVarValueRva,
    {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x84,
     0xD2, 0x0F, 0x84, 0x85, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x01, 0x48, 0x89, 0xCE, 0x0F, 0xB6, 0xD2,
     0x4C, 0x89, 0xCB, 0x4C, 0x89, 0xC7, 0xC1, 0xE2, 0x04, 0x48, 0x8B, 0x08, 0x48, 0x8B, 0x80, 0x88}};
constexpr uint32_t kLedPrimaryVarHash = 0xE5B043D3u;         // primary LED video sampler checked by 0x1435A57A9
constexpr uint32_t kEmissiveTexVarHash = 0xAD65ABA5u;        // EmissiveTexture fallback checked by 0x1435A579F
constexpr uint32_t kDiffuseTexVarHash = 0xC8E8C282u;         // DiffuseTex fallback for known LED screens
constexpr uint32_t kEmissiveMultiplierVarHash = 0x5EEBED48u; // joaat("emissiveMultiplier") float uniform (type=3)

// Carriers for custom local .bk2 files — pick less commonly used built-in movies first so club loops stay free.
constexpr const char* kCustomCarriers[] = {
    "tv/brnd_vl_idnt_cltr",
    "tv/brnd_vl_idnt_beac",
    "tv/brnd_vl_idnt_nght",
    "arcadegames/bfyb_idle_screen_bink",
    "arcadegames/tj_menu_bink_1440",
    "set_dressing/fleeca_digi",
    "set_dressing/eris_atri",
    "set_dressing/sb40_04_ext_day",
};

using BinkStreamOpenFn = uint8_t (*)(uintptr_t player, uintptr_t params, uint8_t try_lock);
using BinkDirectOpenFn = uint8_t (*)(uintptr_t player, uintptr_t params);
uint8_t OnBinkStreamOpen(uintptr_t player, uintptr_t params, uint8_t try_lock);
uint8_t OnBinkDirectOpen(uintptr_t player, uintptr_t params);
routines::Site g_bink_stream_site(kBinkStreamOpen, reinterpret_cast<void*>(&OnBinkStreamOpen), &game_clock::WorldSeconds);
routines::Site g_bink_direct_site(kBinkDirectOpen, reinterpret_cast<void*>(&OnBinkDirectOpen), &game_clock::WorldSeconds);

// A file of the person's own that waits for the game to open its carrier. It is taken off once the game has, so that the
// game's own movies are never replaced. The hooks run on the game's threads, where an exception would end it: they only copy
// and drop pointers to these.
struct CustomOverride {
  std::string label;
  std::string tail;   // lowercase carrier tail (e.g. "brnd_vl_idnt_cltr")
  ScreenVideoBytes bytes;
  std::atomic<bool> given{false};   // to the game, as it opened the carrier
};
using CustomOverridePtr = std::shared_ptr<CustomOverride>;
SRWLOCK g_override_lock = SRWLOCK_INIT;
std::vector<CustomOverridePtr> g_custom_overrides;

struct OverrideGuard {
  OverrideGuard() { AcquireSRWLockExclusive(&g_override_lock); }
  ~OverrideGuard() { ReleaseSRWLockExclusive(&g_override_lock); }
  OverrideGuard(const OverrideGuard&) = delete;
  OverrideGuard& operator=(const OverrideGuard&) = delete;
};

void DropOverride(const CustomOverridePtr& gone) {
  if (!gone) return;
  const OverrideGuard guard;
  g_custom_overrides.erase(std::remove(g_custom_overrides.begin(), g_custom_overrides.end(), gone), g_custom_overrides.end());
}

struct LedBindResult {
  bool drawable_ready = false;
  bool is_led_shader = false;
  bool ok = false;
  bool already_bound = false;
  uint8_t bound_count = 0;
  uint8_t shader[2] = {};
  uint8_t param[2] = {};
  uint32_t var_hash[2] = {};
};

bool LedRoutinesReady() {
  static const bool ready = [] {
    std::string why;
    const bool ok = game_image::Get().base != 0 && routines::There(kResolveEntity, &why) &&
                    routines::There(kGetModelExtension, &why) && routines::There(kEnsureExt34, &why);
    if (!ok) log::Line("scene props: LED shader binder unavailable (%s)", why.c_str());
    return ok;
  }();
  return ready;
}

bool LinearRtRoutinesReady() {
  static const bool ready = [] {
    std::string why;
    return game_image::Get().base != 0 && routines::There(kResolveEntity, &why) &&
           routines::There(kSetEntityRTInner, &why) && routines::There(kGetScriptThreadId, &why);
  }();
  return ready;
}

bool BrightnessRoutinesReady() {
  static const bool ready = [] {
    std::string why;
    const bool ok = game_image::Get().base != 0 && routines::There(kResolveEntity, &why) &&
                    routines::There(kGetModelExtension, &why) && routines::There(kSetShaderVarValue, &why);
    if (!ok) log::Line("scene props: screen brightness setter unavailable (%s)", why.c_str());
    return ok;
  }();
  return ready;
}

// Of the routines below that call the game's own: one of them faulted. On the script thread, as they are.
bool g_cut_off = false;

// One of them with the game's locks looked at before and, when it was cut off, what it took of them given back, as
// natives::Call does: the whole game waits for a lock that is kept.
template <typename Routine>
auto WithLocksKept(Routine&& routine) {
  constexpr game_lock::Lock kLocks[] = {game_lock::Lock::Looks, game_lock::Lock::Dressing, game_lock::Lock::Tasks, game_lock::Lock::Natives};
  LockSeen before[std::size(kLocks)];
  for (size_t i = 0; i < std::size(kLocks); ++i) before[i] = game_lock::Look(kLocks[i]);
  g_cut_off = false;
  const auto result = routine();
  if (g_cut_off) {
    uint32_t given = 0;
    for (size_t i = 0; i < std::size(kLocks); ++i) given += game_lock::GiveBack(before[i], kLocks[i]);
    static int said = 0;
    if (said++ < 8) log::Line("scene props: a routine for screens faulted, %u locks given back", given);
  }
  return result;
}

constexpr uint8_t kMostScreenShaders = 4;
struct EmissiveShaderHit {
  uintptr_t shader = 0;      // for this tick only
  uint16_t index = 0;        // its place in the model
  bool screen = false;       // else one that was only asked for
  uint8_t var_idx_1based = 0;
  float current_value = 1.0f;
};
struct EmissiveShaderList {
  uint8_t count = 0;
  EmissiveShaderHit hits[2 * kMostScreenShaders] = {};
};

// Pure-POD SEH helper: locates the screen/emissive grmShader(s) on an entity and their `emissiveMultiplier` (0x5EEBED48)
// variable index + current CPU constant buffer float value. Those at the places `also` are looked up besides.
EmissiveShaderList QueryScreenEmissivePod(uintptr_t base, const natives::Entity* ref, const uint16_t* also, uint8_t also_count) {
  EmissiveShaderList out{};
  if (!base || !ref) return out;
  using ResolveEntityFn = uintptr_t(__fastcall*)(const natives::Entity*);
  using GetModelExtFn = uintptr_t(__fastcall*)(uintptr_t ext_list, uint32_t ext_id);
  __try {
    const uintptr_t ent = reinterpret_cast<ResolveEntityFn>(base + kResolveEntity.rva)(ref);
    if (ent < 0x10000) return out;
    const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(ent + 0x20);
    const uintptr_t dh = *reinterpret_cast<const uintptr_t*>(ent + 0x28);
    if (mi < 0x10000 || dh < 0x10000) return out;
    const uintptr_t drw = *reinterpret_cast<const uintptr_t*>(dh + 0x08);
    if (drw < 0x10000) return out;
    const uintptr_t sg = *reinterpret_cast<const uintptr_t*>(drw + 0x10);
    if (sg < 0x10000) return out;
    const uintptr_t sh_arr = *reinterpret_cast<const uintptr_t*>(sg + 0x10);
    const uint16_t nsh = *reinterpret_cast<const uint16_t*>(sg + 0x18);
    if (sh_arr < 0x10000 || nsh == 0 || nsh > 256) return out;

    uint16_t shader_indices[2 * kMostScreenShaders] = {};
    uint8_t shader_count = 0, most = kMostScreenShaders;
    const auto add_shader_idx = [&](uint16_t si) {
      if (si >= nsh || shader_count >= most) return;
      for (uint8_t k = 0; k < shader_count; ++k) {
        if (shader_indices[k] == si) return;
      }
      shader_indices[shader_count++] = si;
    };

    // Prefer the exact screen shader indices bound in CExtensionRenderTarget (ext34) so TV bezels and LED frames stay untouched.
    const uint32_t ext34_id = *reinterpret_cast<const uint32_t*>(base + kExt34IdRva);
    if (ext34_id > 0 && ext34_id <= 0x3D) {
      const uintptr_t ext34 = reinterpret_cast<GetModelExtFn>(base + kGetModelExtension.rva)(mi + 0x10, ext34_id);
      if (ext34 >= 0x10000) {
        const auto* ext_bytes = reinterpret_cast<const uint8_t*>(ext34);
        for (size_t off : {0x18u, 0x28u, 0x38u, 0x48u}) {
          if (ext_bytes[off + 2] == 1) add_shader_idx(ext_bytes[off]);
        }
      }
    }

    // Fallback: any shader with 0xE5B043D3 (club LED video sampler) or 0xAD65ABA5 (EmissiveTexture).
    if (shader_count == 0) {
      for (uint16_t si = 0; si < nsh && shader_count < kMostScreenShaders; ++si) {
        const uintptr_t sh = *reinterpret_cast<const uintptr_t*>(sh_arr + static_cast<size_t>(si) * 8);
        if (sh < 0x10000) continue;
        const uintptr_t eff = *reinterpret_cast<const uintptr_t*>(sh);
        if (eff < 0x10000) continue;
        const uintptr_t eff0 = *reinterpret_cast<const uintptr_t*>(eff);
        if (eff0 < 0x10000) continue;
        const uint8_t nvars = *reinterpret_cast<const uint8_t*>(eff0 + 4);
        const uintptr_t vars = *reinterpret_cast<const uintptr_t*>(eff0 + 0x50);
        if (vars < 0x10000 || nvars == 0) continue;
        for (uint8_t vi = 0; vi < nvars; ++vi) {
          const uintptr_t entry = vars + static_cast<size_t>(vi) * 0x10;
          if (*reinterpret_cast<const uint8_t*>(entry + 0x0C) != 0) continue;
          const uint32_t h = *reinterpret_cast<const uint32_t*>(entry);
          if (h == kLedPrimaryVarHash || h == kEmissiveTexVarHash) {
            add_shader_idx(si);
            break;
          }
        }
      }
    }

    const uint8_t screens = shader_count;
    most = 2 * kMostScreenShaders;
    for (uint8_t k = 0; k < also_count; ++k) add_shader_idx(also[k]);

    for (uint8_t k = 0; k < shader_count; ++k) {
      const uintptr_t sh = *reinterpret_cast<const uintptr_t*>(sh_arr + static_cast<size_t>(shader_indices[k]) * 8);
      if (sh < 0x10000) continue;
      const uintptr_t eff = *reinterpret_cast<const uintptr_t*>(sh);
      if (eff < 0x10000) continue;
      const uintptr_t eff0 = *reinterpret_cast<const uintptr_t*>(eff);
      const uintptr_t meta = *reinterpret_cast<const uintptr_t*>(eff + 0xC88);
      const uintptr_t cpu_cbs = *reinterpret_cast<const uintptr_t*>(sh + 0x08);
      if (eff0 < 0x10000 || meta < 0x10000 || cpu_cbs < 0x10000) continue;
      const uint8_t nvars = *reinterpret_cast<const uint8_t*>(eff0 + 4);
      const uintptr_t vars = *reinterpret_cast<const uintptr_t*>(eff0 + 0x50);
      if (vars < 0x10000 || nvars == 0) continue;
      const uint16_t meta_cnt0 = *reinterpret_cast<const uint16_t*>(meta);
      for (uint8_t vi = 0; vi < nvars; ++vi) {
        const uintptr_t entry = vars + static_cast<size_t>(vi) * 0x10;
        if (*reinterpret_cast<const uint8_t*>(entry + 0x0C) != 3) continue;
        if (*reinterpret_cast<const uint32_t*>(entry) != kEmissiveMultiplierVarHash) continue;
        const uint16_t cb_idx = *reinterpret_cast<const uint16_t*>(entry + 8);
        const uint16_t vA = *reinterpret_cast<const uint16_t*>(entry + 0x0A);
        const uintptr_t rec = meta + static_cast<size_t>(meta_cnt0 + vA) * 24u;
        const uint16_t boff = *reinterpret_cast<const uint16_t*>(rec + 0x0C);
        const uintptr_t cpu_buf = *reinterpret_cast<const uintptr_t*>(cpu_cbs + static_cast<size_t>(cb_idx) * 8u);
        // One whose value cannot be read could not be put back.
        if (cpu_buf < 0x10000) break;
        const float cur = *reinterpret_cast<const float*>(cpu_buf + boff);
        if (!std::isfinite(cur)) break;
        EmissiveShaderHit& hit = out.hits[out.count++];
        hit.shader = sh;
        hit.index = shader_indices[k];
        hit.screen = k < screens;
        hit.var_idx_1based = static_cast<uint8_t>(vi + 1);
        hit.current_value = cur;
        break;
      }
    }
    return out;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_cut_off = true;
    return EmissiveShaderList{};
  }
}

bool WriteShaderFloatPod(uintptr_t base, uintptr_t shader, uint8_t var_idx_1based, float value) {
  if (!base || shader < 0x10000 || var_idx_1based == 0 || !std::isfinite(value)) return false;
  using SetShaderVarValueFn = void(__fastcall*)(uintptr_t sh, uint8_t var_idx_1based, const void* data, size_t size);
  __try {
    reinterpret_cast<SetShaderVarValueFn>(base + kSetShaderVarValueRva)(shader, var_idx_1based, &value, sizeof(value));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_cut_off = true;
    return false;
  }
}

// Pure-POD SEH helper: scans entity's drawable shaders (same 0xE5B043D3 / 0xAD65ABA5 logic as 0x1435A574B)
// and populates CExtensionRenderTarget (ext34) slot 0 so 0x1435A1BD0 binds the per-entity Bink texture.
LedBindResult BindDynamicLedShaderPod(uintptr_t base, const natives::Entity* ref) {
  LedBindResult out{};
  if (!base || !ref) return out;
  using ResolveEntityFn = uintptr_t(__fastcall*)(const natives::Entity*);
  using GetModelExtFn = uintptr_t(__fastcall*)(uintptr_t ext_list, uint32_t ext_id);
  using EnsureExt34Fn = void(__fastcall*)(uintptr_t model_info);
  __try {
    const uintptr_t ent = reinterpret_cast<ResolveEntityFn>(base + kResolveEntity.rva)(ref);
    if (ent < 0x10000) return out;
    const uintptr_t mi = *reinterpret_cast<const uintptr_t*>(ent + 0x20);
    const uintptr_t dh = *reinterpret_cast<const uintptr_t*>(ent + 0x28);
    if (mi < 0x10000 || dh < 0x10000) return out;
    const uintptr_t drw = *reinterpret_cast<const uintptr_t*>(dh + 0x08);
    if (drw < 0x10000) return out;
    const uintptr_t sg = *reinterpret_cast<const uintptr_t*>(drw + 0x10);
    if (sg < 0x10000) return out;
    const uintptr_t sh_arr = *reinterpret_cast<const uintptr_t*>(sg + 0x10);
    const uint16_t nsh = *reinterpret_cast<const uint16_t*>(sg + 0x18);
    if (sh_arr < 0x10000 || nsh == 0 || nsh > 256) return out;
    out.drawable_ready = true;

    const auto scan_for = [&](uint32_t target_hash, uint8_t max_hits) {
      for (uint16_t si = 0; si < nsh && out.bound_count < max_hits; ++si) {
        const uintptr_t sh = *reinterpret_cast<const uintptr_t*>(sh_arr + static_cast<size_t>(si) * 8);
        if (sh < 0x10000) continue;
        const uintptr_t eff = *reinterpret_cast<const uintptr_t*>(sh);
        if (eff < 0x10000) continue;
        const uintptr_t eff0 = *reinterpret_cast<const uintptr_t*>(eff);
        if (eff0 < 0x10000) continue;
        const uint8_t nvars = *reinterpret_cast<const uint8_t*>(eff0 + 4);
        const uintptr_t vars = *reinterpret_cast<const uintptr_t*>(eff0 + 0x50);
        if (vars < 0x10000 || nvars == 0) continue;
        for (uint8_t vi = 0; vi < nvars; ++vi) {
          const uintptr_t entry = vars + static_cast<size_t>(vi) * 0x10;
          if (*reinterpret_cast<const uint8_t*>(entry + 0x0C) != 0) continue;   // texture sampler only
          const uint32_t h = *reinterpret_cast<const uint32_t*>(entry);
          if (h == target_hash) {
            out.shader[out.bound_count] = static_cast<uint8_t>(si);
            out.param[out.bound_count] = vi;
            out.var_hash[out.bound_count] = h;
            ++out.bound_count;
            break;
          }
        }
      }
    };

    // Pass 1: primary club LED video sampler (0xE5B043D3); binds both screen faces on nine1nine_16x9.
    scan_for(kLedPrimaryVarHash, 2);
    // Pass 2: EmissiveTexture fallback (0xAD65ABA5) for LED walls without 0xE5B043D3.
    if (out.bound_count == 0) scan_for(kEmissiveTexVarHash, 2);
    if (out.bound_count > 0) out.is_led_shader = true;
    // Pass 3: DiffuseTex fallback.
    if (out.bound_count == 0) {
      scan_for(kDiffuseTexVarHash, 1);
      if (out.bound_count > 0) out.is_led_shader = true;
    }
    if (out.bound_count == 0) return out;

    const uint32_t ext34_id = *reinterpret_cast<const uint32_t*>(base + kExt34IdRva);
    if (ext34_id == 0 || ext34_id > 0x3D) return out;
    uintptr_t ext34 = reinterpret_cast<GetModelExtFn>(base + kGetModelExtension.rva)(mi + 0x10, ext34_id);
    if (ext34 < 0x10000) {
      reinterpret_cast<EnsureExt34Fn>(base + kEnsureExt34.rva)(mi);
      ext34 = reinterpret_cast<GetModelExtFn>(base + kGetModelExtension.rva)(mi + 0x10, ext34_id);
    }
    if (ext34 < 0x10000) return out;

    auto* ext_bytes = reinterpret_cast<uint8_t*>(ext34);
    if (ext_bytes[0x1A] == 1) {
      out.already_bound = true;
    } else {
      ext_bytes[0x18] = out.shader[0];
      ext_bytes[0x19] = out.param[0];
      ext_bytes[0x1A] = 1;
      if (out.bound_count >= 2 && ext_bytes[0x2A] == 0) {
        ext_bytes[0x28] = out.shader[1];
        ext_bytes[0x29] = out.param[1];
        ext_bytes[0x2A] = 1;
      }
    }
    // Ensure CDrawHandler draw gate (0x14008F63A: bits 0 and 1) calls vtable[+0x158] (0x1435A1BD0) every frame.
    auto* dh_flags = reinterpret_cast<uint8_t*>(dh + 0x123);
    *dh_flags |= 0x03u;
    out.ok = true;
    return out;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_cut_off = true;
    return LedBindResult{};
  }
}

// Pure-POD SEH helper: attaches a per-entity rtHash=0 render target using Nine1Nine's linear UNORM format
// (fmt0=0x1C, fmt1=0x1C, 1024x1024) instead of ENTITY::_SET_ENTITY_RENDER_TARGETS' darkened sRGB (0x1D).
bool AttachDynamicRtLinearPod(uintptr_t base, const natives::Entity* ref) {
  if (!base || !ref) return false;
  using ResolveEntityFn = uintptr_t(__fastcall*)(const natives::Entity*);
  using GetScriptThreadIdFn = void(__fastcall*)(int32_t* out_id);
  using SetEntityRTInnerFn = void(__fastcall*)(uintptr_t ent, const void* desc, uint64_t count, uint16_t tag,
                                               uint8_t flag, int64_t script_id);
  __try {
    const uintptr_t ent = reinterpret_cast<ResolveEntityFn>(base + kResolveEntity.rva)(ref);
    if (ent < 0x10000) return false;
    alignas(16) uint8_t desc[0x38] = {};
    *reinterpret_cast<uint32_t*>(desc + 0x08) = 0u;        // rtHash = 0
    *reinterpret_cast<uint32_t*>(desc + 0x18) = 0x1Cu;     // fmt0 = R8G8B8A8_UNORM
    *reinterpret_cast<uint32_t*>(desc + 0x1C) = 0x1Cu;     // fmt1 = R8G8B8A8_UNORM (linear, matches Nine1Nine & TVs)
    *reinterpret_cast<uint32_t*>(desc + 0x20) = 1024u;     // width
    *reinterpret_cast<uint32_t*>(desc + 0x24) = 1024u;     // height
    *reinterpret_cast<uint64_t*>(desc + 0x28) = 0xFFFF000000000000ull;
    int32_t thread_id = 0;
    reinterpret_cast<GetScriptThreadIdFn>(base + kGetScriptThreadId.rva)(&thread_id);
    reinterpret_cast<SetEntityRTInnerFn>(base + kSetEntityRTInner.rva)(ent, desc, 1u, 0x2Bu, 0u,
                                                                       static_cast<int64_t>(thread_id));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_cut_off = true;
    return false;
  }
}

struct RetiredBuffer {
  ULONGLONG retire_at = 0;
  ScreenVideoBytes bytes;
};
// The game reads a video from its memory a moment longer than it is told to play it. Never deleted, so that what is in here
// as the plugin goes stays for the game.
std::vector<RetiredBuffer>& g_retired_buffers = *new std::vector<RetiredBuffer>;

// Pure-POD SEH helpers (MSVC C2712 forbids __try in functions with C++ unwindable objects).
bool ReadBinkParamStrings(uintptr_t params, char path0[256], char path1[256]) {
  path0[0] = path1[0] = 0;
  if (params < 0x10000) return false;
  __try {
    const char* s0 = reinterpret_cast<const char*>(params);
    const char* s1 = reinterpret_cast<const char*>(params + 0x100);
    for (int i = 0; i < 255 && s0[i]; ++i) {
      const char c = s0[i];
      path0[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
      path0[i + 1] = 0;
    }
    for (int i = 0; i < 255 && s1[i]; ++i) {
      const char c = s1[i];
      path1[i] = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
      path1[i + 1] = 0;
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool WriteBinkMemPtr(uintptr_t params, uintptr_t next_ptr, uintptr_t* prev_ptr) {
  if (params < 0x10000) return false;
  __try {
    auto* slot = reinterpret_cast<uintptr_t*>(params + 0x298);
    if (prev_ptr) *prev_ptr = *slot;
    *slot = next_ptr;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

CustomOverridePtr MatchCustomOverride(uintptr_t params) {
  char path0[256], path1[256];
  if (!ReadBinkParamStrings(params, path0, path1)) return nullptr;
  const std::string_view v0(path0), v1(path1);
  if (v0.empty() && v1.empty()) return nullptr;
  const OverrideGuard guard;
  for (const CustomOverridePtr& one : g_custom_overrides) {
    if (v0.find(one->tail) != std::string_view::npos || v1.find(one->tail) != std::string_view::npos) return one;
  }
  return nullptr;
}

uint8_t OnBinkStreamOpen(uintptr_t player, uintptr_t params, uint8_t try_lock) {
  const routines::Passing<BinkStreamOpenFn> pass(&g_bink_stream_site);
  if (!pass.admitted()) return pass.AtItsAddress()(player, params, try_lock);
  const CustomOverridePtr custom = MatchCustomOverride(params);
  if (!custom) return pass.Original()(player, params, try_lock);
  uintptr_t prev = 0;
  const bool swapped = WriteBinkMemPtr(params, reinterpret_cast<uintptr_t>(custom->bytes->data()), &prev);
  if (swapped) custom->given.store(true);
  const uint8_t ok = pass.Original()(player, params, try_lock);
  if (swapped) WriteBinkMemPtr(params, prev, nullptr);
  if (ok) {
    DropOverride(custom);
    log::Line("scene props: injected custom bink \"%s\" (%zu bytes, stream)", custom->label.c_str(), custom->bytes->size());
  }
  return ok;
}

uint8_t OnBinkDirectOpen(uintptr_t player, uintptr_t params) {
  const routines::Passing<BinkDirectOpenFn> pass(&g_bink_direct_site);
  if (!pass.admitted()) return pass.AtItsAddress()(player, params);
  const CustomOverridePtr custom = MatchCustomOverride(params);
  if (!custom) return pass.Original()(player, params);
  uintptr_t prev = 0;
  const bool swapped = WriteBinkMemPtr(params, reinterpret_cast<uintptr_t>(custom->bytes->data()), &prev);
  if (swapped) custom->given.store(true);
  const uint8_t ok = pass.Original()(player, params);
  if (swapped) WriteBinkMemPtr(params, prev, nullptr);
  if (ok) {
    DropOverride(custom);
    log::Line("scene props: injected custom bink \"%s\" (%zu bytes, direct)", custom->label.c_str(), custom->bytes->size());
  }
  return ok;
}

std::string CarrierTail(std::string_view carrier) {
  const size_t slash = carrier.rfind('/');
  return std::string(slash == std::string_view::npos ? carrier : carrier.substr(slash + 1));
}

bool EnsureCustomBinkHooks(std::string* why) {
  if (!routines::In(g_bink_stream_site) && !routines::PutIn(&g_bink_stream_site, why)) return false;
  if (!routines::In(g_bink_direct_site)) {
    std::string direct_why;
    routines::PutIn(&g_bink_direct_site, &direct_why);   // optional fallback; stream path is primary
  }
  return true;
}

// Script array layout read by ENTITY::_SET_ENTITY_RENDER_TARGETS (0x143C24720):
// +0x10 = byte stride (8), +0x28 = element[0] (u32).
struct ScriptU32Array1 {
  uint64_t pad0[2] = {};
  uint32_t stride = 8;
  uint32_t pad1[5] = {};
  uint64_t value = 0;
};
static_assert(offsetof(ScriptU32Array1, stride) == 0x10);
static_assert(offsetof(ScriptU32Array1, value) == 0x28);

struct ActiveMovie {
  std::string key;
  uint32_t hash = 0;
  uint32_t open_hash = 0;     // in-game movie hash (or carrier hash for custom .bk2)
  CustomOverridePtr carried;  // for custom .bk2
  ScreenVideoBytes custom_bytes;
  int handle = -1;
  int load_state = 0;
  bool played_ready = false;
  int tries = 0;               // since it played last, or was asked for
  ULONGLONG failed_at = 0;
  ULONGLONG loading_ms = 0;    // of the ticks since it was opened
  ULONGLONG gone_ms = 0;       // and of those in a row without a movie behind its handle
  ULONGLONG unused_since = 0;  // no prop shows it; 0: one does
  std::string why;
  std::string logged;          // why, as it was logged last
  VideoPace pace;              // in an export
  bool held = false;           // stopped for it
  int pace_known = 0;          // whether its frame is read right: 1, or -1 for no
};

struct Made {
  Want want;
  uint32_t ticket = 0;       // the ask while the game makes it
  natives::Entity object;
  bool put = false;          // stands where `want` says, as far as it was told
  bool solid = true;         // as the game was told
  int asks = 0;              // failed in a row
  int lost = 0;              // times the game took it away
  ULONGLONG failed_at = 0;
  ULONGLONG looked_at = 0;
  std::string why;
  // Screen Bink video binding.
  int screen_slots = -1;       // -1 not queried yet, 0 none, >0 model render target slots
  uint32_t screen_rt0 = 0;     // model's slot-0 render target hash (0 for dynamic LED RTs)
  bool dynamic_rt_set = false; // dynamic rtHash=0 render target attached
  bool screen_rt_ready = false;
  bool led_shader_checked = false;
  bool led_shader_bound = false;
  int screen_rt_id = -1;       // script render target ID when >0 (direct-Bink RTs return -1)
  uint32_t bound_hash = 0;
  int bound_handle = -1;
  int bound_slots = 0;
  bool bound_ok = false;       // the game took it for one slot at least
  bool bound_ready = false;
  int rebind_tries = 0;
  ULONGLONG last_bind_at = 0;
  bool movie_playing = false;
  std::string movie_why;       // why it does not play; empty while it is loading
  uint32_t asked_hash = 0;     // the video wanted, and since when
  ULONGLONG asked_at = 0;
};

struct Box {
  bool known = false;   // asked for already
  bool usable = false;
  PropBox box;
};

std::mutex g_mutex;   // the editor and the commands read from other threads
std::map<int, Made> g_made;
std::map<uint64_t, Box> g_boxes;
std::map<uint32_t, ActiveMovie> g_movies;
ULONGLONG g_movies_stepped = 0;
std::vector<uint32_t> g_orphans;   // asks no longer wanted: what they make goes at once
int g_in_hand = 0;                 // the item the editor carries or moves
std::atomic<uint64_t> g_screen_movie_changes{0};
ScreenCatalogPtr g_screen_catalog;
ScreenCatalog g_screen_building;
double g_export_seconds = -1;   // of the film's scene, while an export is made; below 0 for none
std::set<std::string> g_screen_seen_models;
size_t g_screen_scan_cursor = 0;
bool g_screen_scan_done = false;

// How bright the screens of a model are by themselves, by the model and the shader's place in it, for as long as the plugin
// is there: a screen read while it is still brighter would be taken for the original. No address is kept. A value is only
// written through a shader found on an object of the model in the same tick.
struct Shade {
  float original = 1.0f;
  float now = 1.0f;   // as it was written last
};
constexpr float kNotKnown = -1.0f;   // a plugin before this one wrote it
constexpr float kWholeMap = 20000.0f;   // metres
std::map<std::pair<uint64_t, uint16_t>, Shade> g_shades;

bool SameShade(float a, float b) { return std::fabs(a - b) <= 1e-3f; }

// How bright a video is on the screens of one object, and with them of its model; none for the screens as they were. True
// when that is something else than before.
bool ShadeLocked(const natives::Entity& object, uint64_t model, std::optional<float> video) {
  // Changed before: these are looked up too, since another shader may count as the screen by now.
  uint16_t changed[kMostScreenShaders] = {};
  uint8_t changed_count = 0;
  for (auto it = g_shades.lower_bound({model, uint16_t{0}}); it != g_shades.end() && it->first.first == model; ++it) {
    if (!SameShade(it->second.now, it->second.original) && changed_count < kMostScreenShaders) changed[changed_count++] = it->first.second;
  }
  if (!video && changed_count == 0) return false;
  if (!object.valid() || !BrightnessRoutinesReady() || !game::Exists(object)) return false;
  const uintptr_t base = game_image::Get().base;
  const EmissiveShaderList found = WithLocksKept([&] { return QueryScreenEmissivePod(base, &object, changed, changed_count); });
  bool any = false;
  for (uint8_t i = 0; i < found.count; ++i) {
    const EmissiveShaderHit& hit = found.hits[i];
    Shade& shade = g_shades.try_emplace({model, hit.index}, Shade{hit.current_value, hit.current_value}).first->second;
    const float wanted = video && hit.screen ? ScreenLight(shade.original, *video) : shade.original;
    if (!SameShade(hit.current_value, wanted) &&
        !WithLocksKept([&] { return WriteShaderFloatPod(base, hit.shader, hit.var_idx_1based, wanted); })) {
      continue;
    }
    any = any || !SameShade(shade.now, wanted);
    shade.now = wanted;
  }
  return any;
}

// A prop that went while nothing of it was drawn, far from the camera, left its model as bright as it was: set back through
// any object of the model the game has.
void RestoreShadesLocked(const std::map<uint64_t, float>& told) {
  static ULONGLONG next = 0;
  static int looks = 0;
  std::set<uint64_t> models;
  for (const auto& [place, shade] : g_shades) {
    if (!SameShade(shade.now, shade.original) && !told.count(place.first)) models.insert(place.first);
  }
  if (models.empty()) {
    looks = 0;
    next = 0;
    return;
  }
  const ULONGLONG now = GetTickCount64();
  if (now < next) return;
  next = now + (++looks < 5 ? 1000 : 10000);
  const natives::Entity player = game::Player();
  float place[3];
  std::vector<pools::Near> there;
  if (!player.valid() || !game::Origin(player, place) ||
      !pools::Around(pools::Kind::Objects, place, kWholeMap, &there, nullptr, pools::kMostAtAll)) {
    return;
  }
  for (const pools::Near& one : there) {
    if (!models.count(one.model)) continue;
    const natives::Entity object = pools::ReferenceTo(one.number);
    if (game::Exists(object)) ShadeLocked(object, one.model, std::nullopt);
  }
}

void SyncScreenBrightnessLocked() {
  // The objects of a model share their shaders, so a model has one brightness: that of the prop with the lowest number that
  // is not at 1x. Only a screen that shows a video gets one: an empty one would glow.
  std::map<uint64_t, float> told;
  for (const auto& [item, made] : g_made) {
    if (!made.bound_ready) continue;
    const float times = ClampScreenBrightness(made.want.screen_brightness);
    const auto [first, added] = told.emplace(made.want.model, times);
    if (!added && SameShade(first->second, 1.0f)) first->second = times;
  }
  if (told.empty() && g_shades.empty()) return;
  bool any = false;   // on a screen that shows a video: only that needs the world to run for a moment
  for (const auto& [item, made] : g_made) {
    const auto found = told.find(made.want.model);
    const std::optional<float> video = found == told.end() ? std::nullopt : std::optional<float>(found->second);
    any = (ShadeLocked(made.object, made.want.model, video) && made.bound_ready) || any;
  }
  if (any) g_screen_movie_changes.fetch_add(1, std::memory_order_relaxed);
  RestoreShadesLocked(told);
}

void UnbindMovieLocked(Made& made, bool remove_rt) {
  if (made.bound_handle < 0 && made.bound_hash == 0) return;
  if (made.object.valid() && game::Exists(made.object)) {
    if (remove_rt && (made.screen_slots > 0 || made.dynamic_rt_set)) {
      const int slots = std::max(1, made.bound_slots);
      for (int slot = 0; slot < slots; ++slot) {
        natives::Call(kUpdateBinkMovieOnEntity, natives::Args().E(made.object).I(slot).I(-1));
      }
      natives::Call(kRemovePerEntityRenderTarget, natives::Args().E(made.object));
    }
  }
  made.bound_hash = 0;
  made.bound_handle = -1;
  made.bound_slots = 0;
  made.bound_ready = false;
  made.dynamic_rt_set = false;
  made.screen_rt_ready = false;
  made.screen_rt_id = -1;
  made.rebind_tries = 0;
  made.last_bind_at = 0;
  made.movie_playing = false;
  made.movie_why.clear();
}

// Every buffer that may have been given to the game goes this way. OpenMovieLocked made the room: without it a buffer the
// game still reads could be freed here.
void RetireBytesLocked(ActiveMovie& movie) {
  if (movie.custom_bytes) g_retired_buffers.push_back({GetTickCount64() + kRetireBufferMs, std::move(movie.custom_bytes)});
  movie.custom_bytes.reset();
}

// The movie behind the handle is gone, or goes: nothing is asked of that handle any more.
void ForgetMovieLocked(ActiveMovie& movie) {
  DropOverride(movie.carried);
  movie.carried.reset();
  RetireBytesLocked(movie);
  movie.handle = -1;
  movie.load_state = 0;
  movie.played_ready = movie.held = false;
  movie.pace = VideoPace{};
  movie.pace_known = 0;
  movie.open_hash = 0;
}

void ReleaseMovieLocked(ActiveMovie& movie) {
  if (movie.handle >= 0) {
    natives::Call(kStopBinkMovie, natives::Args().I(movie.handle));
    natives::Call(kReleaseBinkMovie, natives::Args().I(movie.handle));
    log::Line("scene props: released bink \"%s\" (0x%08X, handle %d)", movie.key.c_str(), movie.hash, movie.handle);
  }
  ForgetMovieLocked(movie);
}

// `shown` is what the Prop page says, `detail` is for the log, which has each reason once.
void VideoFails(ActiveMovie& movie, const char* shown, const std::string& detail) {
  RunWork([&] {
    movie.why = shown;
    const std::string said = detail.empty() ? movie.why : movie.why + " (" + detail + ")";
    if (movie.logged == said) return;
    log::Line("scene props: video \"%s\" (0x%08X): %s", movie.key.c_str(), movie.hash, said.c_str());
    movie.logged = said;
  });
}

bool CarrierBusyLocked(uint32_t carrier_hash) {
  return std::any_of(g_movies.begin(), g_movies.end(),
                     [&](const auto& one) { return one.second.handle >= 0 && one.second.open_hash == carrier_hash; });
}

// Of the memory there is, what a file may take: of what all of them may have, and of what is free.
uint64_t RoomForVideoLocked() {
  uint64_t held = 0;
  for (const auto& [hash, movie] : g_movies) held += movie.custom_bytes ? movie.custom_bytes->size() : 0;
  for (const RetiredBuffer& one : g_retired_buffers) held += one.bytes->size();
  const uint64_t left = held < kMostScreenVideosBytes ? kMostScreenVideosBytes - held : 0;
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  if (!GlobalMemoryStatusEx(&memory)) return left;
  const uint64_t free = std::min(memory.ullAvailPhys, memory.ullAvailPageFile);
  return std::min(left, free > kMemoryLeftFree ? free - kMemoryLeftFree : 0);
}

// Those no prop shows any more give their places back when they are needed, the longest unused first.
void MakeRoomAmongMoviesLocked() {
  for (;;) {
    size_t open = 0;
    ActiveMovie* idle = nullptr;
    for (auto& [hash, movie] : g_movies) {
      if (movie.handle < 0) continue;
      ++open;
      if (movie.unused_since && (!idle || movie.unused_since < idle->unused_since)) idle = &movie;
    }
    if (open < kMostScreenVideos || !idle) return;
    ReleaseMovieLocked(*idle);
  }
}

// A carrier that is ready without the file having gone into it shows its own video: that is not the one asked for.
bool NotTaken(const ActiveMovie& movie) { return movie.carried && !movie.carried->given.load(); }

// One attempt. May throw for want of memory: see EnsureMovieLocked.
void OpenMovieLocked(ActiveMovie& movie) {
  if (!natives::HandlerOf(kSetBinkMovieFromHash)) return VideoFails(movie, "Videos cannot be shown on screens here", "no native for it");
  MakeRoomAmongMoviesLocked();
  uint32_t open_hash = movie.hash;
  const bool custom = IsCustomScreenMovie(movie.key);
  if (custom) {
    std::string err;
    if (!EnsureCustomBinkHooks(&err)) return VideoFails(movie, "Videos from files cannot be shown here", err);
    const char* carrier = nullptr;
    for (const char* candidate : kCustomCarriers) {
      open_hash = ScreenMovieHash(candidate);
      if (CarrierBusyLocked(open_hash)) continue;
      carrier = candidate;
      break;
    }
    if (!carrier) return VideoFails(movie, "This video could not be opened", "all its places are taken");
    if (!movie.custom_bytes) {
      ScreenVideoFile file;
      std::string why;
      movie.custom_bytes = ReadScreenVideo({ui::HomeFolder(), ui::OtherHomeFolder()}, CustomScreenMovieFile(movie.key),
                                           RoomForVideoLocked(), &file, &why);
      if (!movie.custom_bytes) return VideoFails(movie, why.c_str(), {});
      log::Line("scene props: read \"%s\" (%zu bytes with padding, KB2%c, %u frames, %u x %u%s)", movie.key.c_str(),
                movie.custom_bytes->size(), file.revision, file.frames, file.width, file.height,
                file.table ? "" : ", its table of frames was not found");
    }
    g_retired_buffers.reserve(g_retired_buffers.size() + g_movies.size());   // RetireBytesLocked
    movie.carried = std::make_shared<CustomOverride>();
    movie.carried->label = ScreenMovieTitle(movie.key);
    movie.carried->tail = CarrierTail(carrier);
    movie.carried->bytes = movie.custom_bytes;
    const OverrideGuard guard;
    g_custom_overrides.push_back(movie.carried);
  }

  // Always one of its own: the game could give the handle of a movie it shows itself, and stopping it here would stop that.
  const natives::Result opened =
      natives::Call(kSetBinkMovieFromHash, natives::Args().U(open_hash).B(true).B(false).I(0).B(true).F(0.0f));
  const int handle = opened.ok ? opened.Int() : -1;
  if (handle < 0) {
    DropOverride(movie.carried);
    movie.carried.reset();
    const char* detail = opened.ok ? "the game gave no handle: no such movie, or its 8 are all in use" : "the call faulted";
    return VideoFails(movie, custom ? "This video could not be opened" : "The game has no video with this name", detail);
  }
  movie.handle = handle;
  movie.open_hash = open_hash;
  movie.failed_at = 0;
  movie.loading_ms = movie.gone_ms = 0;
  movie.why.clear();
  int initial_state = 1;
  if (natives::HandlerOf(kGetBinkMovieLoadState)) {
    const natives::Result state = natives::Call(kGetBinkMovieLoadState, natives::Args().I(handle));
    if (state.ok && state.Int() > 0 && !NotTaken(movie)) initial_state = state.Int();
  }
  movie.load_state = initial_state;
  movie.played_ready = false;
  // Keep video screen playback silent (visuals only).
  if (natives::HandlerOf(kSetBinkMovieAudioFrontend)) {
    natives::Call(kSetBinkMovieAudioFrontend, natives::Args().I(handle).B(false));
  }
  if (natives::HandlerOf(kSetBinkMovieVolume)) {
    natives::Call(kSetBinkMovieVolume, natives::Args().I(handle).F(0.0f));
  }
  natives::Call(kPlayBinkMovie, natives::Args().I(handle));
  log::Line("scene props: opened bink \"%s\" (0x%08X, open=0x%08X%s) -> handle %d (state %d, try %d)", movie.key.c_str(),
            movie.hash, open_hash, custom ? ", custom" : "", handle, initial_state, movie.tries);
}

ActiveMovie& EnsureMovieLocked(const std::string& key, uint32_t hash, ULONGLONG now) {
  ActiveMovie& movie = g_movies[hash];
  movie.key = key;
  movie.hash = hash;
  movie.unused_since = 0;
  if (movie.handle >= 0 || movie.tries >= kMostVideoTries) return movie;
  if (movie.failed_at && now - movie.failed_at < kAskAgainAfter) return movie;
  // Before the attempt: whatever ends it, the next one is not in the next tick. A tick that throws five times is left out,
  // and the free camera with it.
  movie.failed_at = now;
  ++movie.tries;
  char broke[kWhyRoom] = "";
  if (!RunWork([&] { OpenMovieLocked(movie); }, broke)) {
    DropOverride(movie.carried);
    movie.carried.reset();
    const bool memory = std::string_view(broke) == kNoMemory;
    VideoFails(movie, memory ? "There is not enough memory for this video" : "This video could not be opened", memory ? "" : broke);
  }
  // Read once for all tries, but not kept for one that is given up.
  if (movie.handle < 0 && movie.tries >= kMostVideoTries) RetireBytesLocked(movie);
  return movie;
}

// Where a video is, from the game's player of it (a table of the players, looked up by the number behind the handle).
struct PlayerNow {
  uint32_t frame = 0, frames = 0;
  float rate = 0;
};
constexpr uintptr_t kMovieOfHandle = 0x0AB42E40, kPlayers = 0x09165B98, kPlayerCount = 0x09187418, kPlayerSize = 0x940;
constexpr uint8_t kPlayerPlays = 9;

bool ReadPlayerPod(uintptr_t base, int handle, PlayerNow* out) {
  if (!base || handle < 0 || handle > 7) return false;
  __try {
    const uint32_t movie = *reinterpret_cast<const uint32_t*>(base + kMovieOfHandle + 4 * static_cast<uintptr_t>(handle));
    const int32_t count = *reinterpret_cast<const int32_t*>(base + kPlayerCount);
    if (movie == 0 || count <= 0 || count > 256) return false;
    for (int32_t i = 0; i < count; ++i) {
      const uintptr_t one = base + kPlayers + kPlayerSize * static_cast<uintptr_t>(i);
      if (*reinterpret_cast<const uint32_t*>(one + 0x4C8) != movie) continue;
      const uintptr_t player = *reinterpret_cast<const uintptr_t*>(one + 8);
      if (player < 0x10000 || *reinterpret_cast<const uint8_t*>(player + 0x1C4) != kPlayerPlays) return false;
      out->frame = *reinterpret_cast<const uint32_t*>(player + 0x1D0);
      out->rate = *reinterpret_cast<const float*>(player + 0x204);
      out->frames = *reinterpret_cast<const uint32_t*>(player + 0x208);
      return out->frame >= 1 && out->frame <= out->frames && out->frames >= 2 && out->rate >= 1.0f && out->rate <= 240.0f;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return false;
}

// In an export a video goes by the film's time (core/scene_props.h VideoPace), else by itself. It is only held when the
// game's own answer of how far it is agrees with the frame read here.
void PaceLocked(ActiveMovie& movie) {
  if (g_export_seconds < 0) {
    if (movie.held) natives::Call(kPlayBinkMovie, natives::Args().I(movie.handle));
    movie.held = false;
    movie.pace = VideoPace{};
    return;
  }
  PlayerNow now;
  if (movie.pace_known < 0 || !ReadPlayerPod(game_image::Get().base, movie.handle, &now)) return;
  if (movie.pace_known == 0) {
    const natives::Result far_on = natives::Call(kGetBinkMovieTime, natives::Args().I(movie.handle));
    const float whole = static_cast<float>(now.frames - 1), read = 100.0f * static_cast<float>(now.frame - 1) / whole;
    float off = far_on.ok ? std::fabs(far_on.Float() - read) : 100.0f;
    off = std::min(off, std::fabs(100.0f - off));   // it began anew in between
    movie.pace_known = far_on.ok && off <= 300.0f / whole + 0.05f ? 1 : -1;
    log::Line("scene props: bink \"%s\" is at frame %u of %u, %.2f a second (the game: %.2f %%): in an export it %s", movie.key.c_str(),
              now.frame, now.frames, now.rate, far_on.ok ? far_on.Float() : -1.0f,
              movie.pace_known > 0 ? "goes by the film" : "is left to itself");
    if (movie.pace_known < 0) return;
  }
  const bool runs = movie.pace.Runs(now.frame, now.frames, now.rate, g_export_seconds);
  if (runs != movie.held) return;
  natives::Call(runs ? kPlayBinkMovie : kStopBinkMovie, natives::Args().I(movie.handle));
  movie.held = !runs;
}

void StepMoviesLocked(ULONGLONG now) {
  g_retired_buffers.erase(
      std::remove_if(g_retired_buffers.begin(), g_retired_buffers.end(),
                     [&](const RetiredBuffer& r) { return now >= r.retire_at; }),
      g_retired_buffers.end());
  const ULONGLONG passed = g_movies_stepped ? std::min(now - g_movies_stepped, kLongestTickMs) : 0;
  g_movies_stepped = now;
  for (auto& [hash, movie] : g_movies) {
    if (movie.handle < 0) continue;
    const natives::Result state = natives::Call(kGetBinkMovieLoadState, natives::Args().I(movie.handle));
    movie.load_state = state.ok ? state.Int() : 0;
    const bool not_taken = movie.load_state >= 2 && NotTaken(movie);
    if (not_taken) movie.load_state = 1;
    if (movie.load_state >= 2) {
      movie.loading_ms = movie.gone_ms = 0;
      if (movie.played_ready) {
        PaceLocked(movie);
        continue;
      }
      natives::Call(kPlayBinkMovie, natives::Args().I(movie.handle));
      movie.played_ready = true;
      movie.tries = 0;
      movie.logged.clear();
      log::Line("scene props: bink \"%s\" (handle %d) ready and playing", movie.key.c_str(), movie.handle);
      continue;
    }
    movie.loading_ms += passed;
    movie.gone_ms = movie.load_state == 0 ? movie.gone_ms + passed : 0;
    const bool gone = movie.gone_ms >= kGoneAfterMs;
    if (!gone && movie.loading_ms < kLongestLoadMs) continue;
    // The number of one that played and is gone may be another movie's by now. One that never came is given back all the
    // same: the game has only 8, and may still read this one's memory.
    if (gone && movie.played_ready) ForgetMovieLocked(movie);
    else ReleaseMovieLocked(movie);
    movie.failed_at = now;
    VideoFails(movie, "This video could not be opened",
               not_taken ? "the game opened it without the file" : gone ? "the game let go of it" : "it was still loading after 30 s");
  }
}

void StepScreenScanLocked() {
  if (g_screen_scan_done) return;
  const PropListPtr offered = Offered();
  if (!offered || offered->props.empty() || !natives::HandlerOf(kGetRenderTargetNumOfModel) ||
      !natives::HandlerOf(kGetRenderTargetHashOfModel)) {
    g_screen_scan_done = true;
    g_screen_building.ready = true;
    g_screen_building.total = offered ? offered->props.size() : 0;
    g_screen_building.scanned = g_screen_building.total;
    g_screen_catalog = std::make_shared<const ScreenCatalog>(g_screen_building);
    return;
  }
  g_screen_building.total = offered->props.size();
  bool changed = false;
  const size_t limit = std::min(offered->props.size(), g_screen_scan_cursor + kScreenScanPerTick);
  for (; g_screen_scan_cursor < limit; ++g_screen_scan_cursor) {
    const std::string& model = offered->props[g_screen_scan_cursor].model;
    if (!ShowsVideo(model) || !g_screen_seen_models.insert(model).second) continue;
    if (IsLedScreenModel(model)) {
      g_screen_building.models.push_back(model);
      g_screen_building.rt0_hashes.push_back(0);
      changed = true;
      continue;
    }
    const uint64_t key = ModelKey(model);
    if (key == 0) continue;
    const natives::Result slots = natives::Call(kGetRenderTargetNumOfModel, natives::Args().U(key));
    if (!slots.ok || slots.Int() <= 0) continue;
    const natives::Result rt = natives::Call(kGetRenderTargetHashOfModel, natives::Args().U(key).I(0));
    const uint32_t rt0 = rt.ok ? static_cast<uint32_t>(rt.cells[0]) : 0;
    if (rt0 == 0) continue;
    g_screen_building.models.push_back(model);
    g_screen_building.rt0_hashes.push_back(rt0);
    changed = true;
  }
  g_screen_building.scanned = g_screen_scan_cursor;
  if (g_screen_scan_cursor >= offered->props.size()) {
    g_screen_scan_done = true;
    g_screen_building.ready = true;
    changed = true;
    log::Line("scene props: discovered %zu video screen models (of %zu listed)", g_screen_building.models.size(),
              offered->props.size());
  }
  if (changed) g_screen_catalog = std::make_shared<const ScreenCatalog>(g_screen_building);
}

void StepScreenMovieLocked(Made& made, ULONGLONG now, std::set<uint32_t>* used_movies) {
  if (!made.object.valid()) return;
  made.movie_playing = false;
  made.movie_why.clear();
  if (made.screen_slots < 0 && natives::HandlerOf(kGetRenderTargetNumOfModel)) {
    const natives::Result count = natives::Call(kGetRenderTargetNumOfModel, natives::Args().U(made.want.model));
    if (count.ok) {
      made.screen_slots = std::clamp(count.Int(), 0, kMostScreenSlots);
      made.screen_rt0 = 0;
      if (made.screen_slots > 0 && natives::HandlerOf(kGetRenderTargetHashOfModel)) {
        const natives::Result rt = natives::Call(kGetRenderTargetHashOfModel, natives::Args().U(made.want.model).I(0));
        if (rt.ok) made.screen_rt0 = static_cast<uint32_t>(rt.cells[0]);
      }
    }
  }
  if (made.want.screen_movie.empty()) {
    UnbindMovieLocked(made, true);
    made.asked_hash = 0;
    return;
  }
  const uint32_t hash = ScreenMovieHash(made.want.screen_movie);
  if (hash == 0) {
    UnbindMovieLocked(made, true);
    made.movie_why = "This video could not be opened";
    return;
  }
  if (made.asked_hash != hash) {
    made.asked_hash = hash;
    made.asked_at = now;
  }

  const bool has_video_rt = made.screen_slots > 0 && made.screen_rt0 != 0;
  const bool known_led = IsLedScreenModel(made.want.name);
  if (!ShowsVideo(made.want.name) || (!has_video_rt && !known_led)) {
    UnbindMovieLocked(made, true);
    made.movie_why = "No video can be shown on this object";
    return;
  }
  // For the LED walls (not in ModelRT_Defs, screen_slots == 0), inspect the drawable's shaders and populate ext34 slot 0
  // (same 0xE5B043D3 / 0xAD65ABA5 lookup as 0x1435A574B) so 0x1435A1BD0 binds the Bink texture on club LED walls
  // even without a Nine1Nine parent light_spo.
  if (known_led && made.screen_slots == 0 && !made.led_shader_bound && (!made.led_shader_checked || made.rebind_tries < kMaxRebindTries) &&
      LedRoutinesReady()) {
    const LedBindResult led = WithLocksKept([&] { return BindDynamicLedShaderPod(game_image::Get().base, &made.object); });
    if (led.drawable_ready) made.led_shader_checked = true;
    if (led.ok) {
      made.led_shader_bound = true;
      log::Line(
          "scene props: \"%s\" bound LED shader ext34 (slots=%u, sh0=%u var0=%u 0x%08X%s%s)",
          made.want.name.c_str(), led.bound_count, led.shader[0], led.param[0], led.var_hash[0],
          led.bound_count >= 2 ? " +sh1" : "", led.already_bound ? ", reused" : "");
    }
  }

  if (!used_movies->count(hash) && used_movies->size() >= kMostScreenVideos) {
    UnbindMovieLocked(made, true);
    made.movie_why = "Too many different videos at once (6 at most)";
    return;
  }
  used_movies->insert(hash);
  ActiveMovie& movie = EnsureMovieLocked(made.want.screen_movie, hash, now);
  if (movie.handle < 0) {
    if (made.bound_handle >= 0) UnbindMovieLocked(made, true);
    made.movie_why = movie.why;
    return;
  }
  const bool ready = movie.load_state >= 2;
  const bool handle_changed = made.bound_handle != movie.handle;
  const bool initial_bind = made.bound_hash != hash || handle_changed || (ready && !made.bound_ready);
  const bool retry_bind = !initial_bind && ready &&
                          (!made.bound_ok || !made.screen_rt_ready || (made.screen_slots == 0 && !made.led_shader_bound)) &&
                          made.rebind_tries < kMaxRebindTries && (now - made.last_bind_at >= kRebindEveryMs);
  if (initial_bind || retry_bind) {
    // Swapping movies on the same prop overwrites directly without tearing down the per-entity RT.
    if (initial_bind) made.rebind_tries = 0;
    else ++made.rebind_tries;
    // Light-emitter LED screens (le_screen_b_club_*, le_z_dn02b_clb_1_screen_01, etc.) are not in ModelRT_Defs
    // (screen_slots == 0); attach a linear UNORM (0x1C, 0x1C) dynamic rtHash=0 render target matching Nine1Nine.
    if (made.screen_slots == 0 && !made.dynamic_rt_set) {
      bool attached = false;
      if (LinearRtRoutinesReady()) {
        attached = WithLocksKept([&] { return AttachDynamicRtLinearPod(game_image::Get().base, &made.object); });
      }
      if (!attached && natives::HandlerOf(kSetEntityRenderTargets)) {
        ScriptU32Array1 rt_arr{}, h_arr{}, w_arr{};
        rt_arr.value = 0;
        h_arr.value = 1024;
        w_arr.value = 1024;
        const natives::Result dyn = natives::Call(
            kSetEntityRenderTargets,
            natives::Args()
                .E(made.object)
                .U(reinterpret_cast<uint64_t>(&rt_arr))
                .U(0)
                .U(reinterpret_cast<uint64_t>(&h_arr))
                .U(reinterpret_cast<uint64_t>(&w_arr))
                .I(1)
                .B(false)
                .B(false));
        attached = dyn.ok;
      }
      if (attached) made.dynamic_rt_set = true;
    }
    if (made.screen_slots == 0 && natives::HandlerOf(kSetEntityLights)) {
      natives::Call(kSetEntityLights, natives::Args().E(made.object).B(false));
    }
    if (natives::HandlerOf(kSkipDefaultRenderTargetOnEntity)) {
      natives::Call(kSkipDefaultRenderTargetOnEntity, natives::Args().E(made.object).B(false));
    }
    if (ready && !movie.held) natives::Call(kPlayBinkMovie, natives::Args().I(movie.handle));
    const int slots = made.screen_slots > 0 ? made.screen_slots : 1;
    bool any_entity_ok = false;
    uint32_t first_rt_hash = made.screen_rt0;
    for (int slot = 0; slot < slots; ++slot) {
      const natives::Result ent_ok =
          natives::Call(kUpdateBinkMovieOnEntity, natives::Args().E(made.object).I(slot).I(movie.handle));
      any_entity_ok = any_entity_ok || (ent_ok.ok && ent_ok.Bool());
      uint32_t rt_hash = 0;
      if (natives::HandlerOf(kGetRenderTargetHashOfModel)) {
        const natives::Result rt = natives::Call(kGetRenderTargetHashOfModel, natives::Args().U(made.want.model).I(slot));
        if (rt.ok) rt_hash = static_cast<uint32_t>(rt.cells[0]);
      }
      if (slot == 0 && rt_hash != 0) {
        first_rt_hash = rt_hash;
        made.screen_rt0 = rt_hash;
      }
    }
    if (natives::HandlerOf(kAttachBinkMovieToEntity)) {
      natives::Call(kAttachBinkMovieToEntity, natives::Args().I(movie.handle).E(made.object));
    }
    const bool prev_rt_ready = made.screen_rt_ready;
    const int prev_rt_id = made.screen_rt_id;
    bool rt_ready = false;
    if (natives::HandlerOf(kEntityIsRenderTargetOfTypeReady)) {
      const natives::Result r = natives::Call(kEntityIsRenderTargetOfTypeReady, natives::Args().E(made.object).I(0));
      if (r.ok) rt_ready = r.Bool();
    }
    uint32_t ent_rt0 = 0;
    if (natives::HandlerOf(kGetRenderTargetHashOfEntity)) {
      const natives::Result r = natives::Call(kGetRenderTargetHashOfEntity, natives::Args().E(made.object).I(0));
      if (r.ok) ent_rt0 = static_cast<uint32_t>(r.cells[0]);
    }
    int rt_id = -1;
    if ((first_rt_hash != 0 || made.dynamic_rt_set) && natives::HandlerOf(kGetEntityRenderTargetId)) {
      const natives::Result r =
          natives::Call(kGetEntityRenderTargetId, natives::Args().E(made.object).U(first_rt_hash));
      if (r.ok) rt_id = r.Int();
    }
    int lights_on = -1;
    if (natives::HandlerOf(kGetAreAnyEntityLightsOn)) {
      const natives::Result r = natives::Call(kGetAreAnyEntityLightsOn, natives::Args().E(made.object));
      if (r.ok) lights_on = r.Bool() ? 1 : 0;
    }
    made.bound_hash = hash;
    made.bound_handle = movie.handle;
    made.bound_slots = slots;
    made.bound_ready = ready;
    made.bound_ok = any_entity_ok;
    made.screen_rt_ready = rt_ready;
    made.screen_rt_id = rt_id;
    made.last_bind_at = now;
    if (ready && initial_bind) g_screen_movie_changes.fetch_add(1, std::memory_order_relaxed);
    if (initial_bind || rt_ready != prev_rt_ready || rt_id != prev_rt_id || made.rebind_tries == kMaxRebindTries) {
      log::Line(
          "scene props: \"%s\" %s bink \"%s\" (handle %d, state %d, slots %d, dyn_rt=%d, led_sh=%d, rt0 0x%08X, "
          "ent_rt0 0x%08X, rt_ready=%d, rt_id=%d, lights=%d, ent=%d, try=%d)",
          made.want.name.c_str(), initial_bind ? "bound" : "rebound", made.want.screen_movie.c_str(), movie.handle,
          movie.load_state, made.screen_slots, made.dynamic_rt_set ? 1 : 0, made.led_shader_bound ? 1 : 0,
          first_rt_hash, ent_rt0, rt_ready ? 1 : 0, rt_id, lights_on, any_entity_ok ? 1 : 0, made.rebind_tries);
    }
  }

  // Only draw into a script render target when the game explicitly exposes a positive RT ID; direct-Bink RTs return -1.
  if (ready && movie.handle >= 0 && made.screen_rt_id > 0 && natives::HandlerOf(kSetTextRenderId) &&
      natives::HandlerOf(kDrawBinkMovie)) {
    int default_id = 0;
    if (natives::HandlerOf(kGetDefaultScriptRenderTargetId)) {
      const natives::Result def = natives::Call(kGetDefaultScriptRenderTargetId);
      if (def.ok) default_id = def.Int();
    }
    natives::Call(kSetTextRenderId, natives::Args().I(made.screen_rt_id));
    natives::Call(kDrawBinkMovie,
                  natives::Args().I(movie.handle).F(0.5f).F(0.5f).F(1.0f).F(1.0f).F(0.0f).I(255).I(255).I(255).I(255));
    natives::Call(kSetTextRenderId, natives::Args().I(default_id));
  }
  if (!ready) return;
  // An LED wall gets its target a few ticks later. The log's line of each bind has what is missing.
  const bool settled = made.rebind_tries >= kMaxRebindTries;
  if (has_video_rt || (made.led_shader_bound && (made.screen_rt_ready || settled))) {
    made.movie_playing = true;
  } else if (settled) {
    made.movie_why = LedRoutinesReady() ? "This object has no screen" : "Videos cannot be shown on LED walls here";
  }
}

std::string PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  return LoadTextResource(own, L"PROPS");
}

// The game's box of a model, asked for once. On the script thread, with the lock held.
const Box& Measured(uint64_t model) {
  Box& box = g_boxes[model];
  if (box.known) return box;
  box.known = true;
  alignas(16) float low[8] = {}, high[8] = {};
  const natives::Result result = natives::Call(
      kGetModelDimensions,
      natives::Args().U(model).U(reinterpret_cast<uint64_t>(low)).U(reinterpret_cast<uint64_t>(high)));
  for (int i = 0; i < 3; ++i) {
    box.box.low[i] = low[i];
    box.box.high[i] = high[i];
  }
  box.usable = result.ok && UsableBox(box.box);
  return box;
}

void Delete(Made& made) {
  // While the object is there to reach its screens through. SyncScreenBrightnessLocked sets it again for the others of the model.
  ShadeLocked(made.object, made.want.model, std::nullopt);
  UnbindMovieLocked(made, true);
  if (made.object.valid() && game::Exists(made.object)) game::DeleteObject(&made.object);
  made.object = natives::Entity{};
  if (made.ticket) g_orphans.push_back(made.ticket);
  made.ticket = 0;
  made.put = false;
  made.screen_slots = -1;
  made.screen_rt0 = 0;
  made.dynamic_rt_set = false;
  made.screen_rt_ready = false;
  made.led_shader_checked = false;
  made.led_shader_bound = false;
  made.screen_rt_id = -1;
}

bool SamePlace(const Want& a, const Want& b) {
  for (int i = 0; i < 3; ++i) {
    if (a.position[i] != b.position[i]) return false;
  }
  return a.heading == b.heading && a.tilt[0] == b.tilt[0] && a.tilt[1] == b.tilt[1];
}

// Its foot where the film has it, turned, tilted and held there.
void Put(Made& made) {
  const Want& want = made.want;
  const Box& box = Measured(want.model);
  float origin[3] = {want.position[0], want.position[1], want.position[2]};
  if (box.usable) origin[1] += FootBelowOrigin(box.box, want.tilt);
  const float turn[3] = {want.tilt[0] * kRadians, want.tilt[1] * kRadians, want.heading * kRadians};
  game::PutOrigin(made.object, origin, turn[2]);
  game::SetTurn(made.object, turn);
  game::Freeze(made.object, true);
  made.put = true;
}

// Its object is out of the game, and what was bound to that with it.
void ForgetObject(Made& made) {
  made.object = natives::Entity{};
  made.put = false;
  made.dynamic_rt_set = false;
  made.screen_rt_ready = false;
  made.led_shader_checked = false;
  made.led_shader_bound = false;
  made.screen_rt_id = -1;
  made.bound_hash = 0;
  made.bound_handle = -1;
  made.bound_slots = 0;
  made.bound_ready = false;
  made.rebind_tries = 0;
  made.last_bind_at = 0;
  made.movie_playing = false;
  made.movie_why.clear();
}

void Ask(Made& made, ULONGLONG now, size_t* in_flight_props) {
  if (made.want.model == 0) {
    made.why = "it has no model";
    return;
  }
  if (made.asks >= kMostAsks || (made.failed_at && now - made.failed_at < kAskAgainAfter)) return;
  if (spawn::Busy() || *in_flight_props >= kAtOnce) return;
  std::string error;
  made.ticket = spawn::AskObject(made.want.model, game::ToGame(made.want.position), &error);
  if (made.ticket) {
    ++(*in_flight_props);
    return;
  }
  // If the global spawn pool dipped transiently full, defer without burning a permanent retry.
  if (spawn::Busy()) return;
  made.failed_at = now;
  ++made.asks;
  made.why = error;
  log::Line("scene props: %s not asked for: %s", made.want.name.c_str(), error.c_str());
}

void TakeTicket(Made& made, ULONGLONG now) {
  const spawn::Ticket ticket = spawn::Look(made.ticket, false);
  if (ticket.stage == spawn::Stage::kRunning) return;
  spawn::Look(made.ticket, true);
  made.ticket = 0;
  if (ticket.stage != spawn::Stage::kDone || !ticket.entity.valid()) {
    made.failed_at = now;
    ++made.asks;
    made.why = ticket.error.empty() ? "the game did not make it" : ticket.error;
    log::Line("scene props: %s not made: %s", made.want.name.c_str(), made.why.c_str());
    return;
  }
  made.object = ticket.entity;
  made.why.clear();
  made.asks = 0;
  made.failed_at = 0;
  made.looked_at = now;
  made.put = false;
  made.screen_slots = -1;
  made.screen_rt0 = 0;
  made.dynamic_rt_set = false;
  made.screen_rt_ready = false;
  made.led_shader_checked = false;
  made.led_shader_bound = false;
  made.screen_rt_id = -1;
  made.asked_hash = 0;
  made.bound_hash = 0;
  made.bound_handle = -1;
  made.bound_slots = 0;
  made.bound_ready = false;
  made.rebind_tries = 0;
  made.last_bind_at = 0;
  // The film's, or the game may clear it away with the street's things.
  natives::Call(kSetEntityAsMissionEntity, natives::Args().E(made.object).B(true).B(true));
  made.solid = made.want.solid;
  game::Collides(made.object, made.solid);
  // Asked for before its model was loaded, the size may not have been there to give: Put asks again.
  if (Box& box = g_boxes[made.want.model]; !box.usable) box.known = false;
}

void StepOne(Made& made, ULONGLONG now, std::set<uint32_t>* used_movies, std::vector<Made*>* to_ask) {
  if (made.object.valid() && now - made.looked_at >= kLookEvery) {
    made.looked_at = now;
    if (!game::Exists(made.object)) {
      ForgetObject(made);
      made.failed_at = now;
      ++made.lost;
      log::Line("scene props: the game took %s away (%d)", made.want.name.c_str(), made.lost);
    }
  }
  if (made.ticket) TakeTicket(made, now);
  if (!made.object.valid()) {
    if (!made.ticket) to_ask->push_back(&made);
    return;
  }
  if (made.solid != made.want.solid) {
    made.solid = made.want.solid;
    game::Collides(made.object, made.solid);
  }
  if (!made.put) Put(made);
  StepScreenMovieLocked(made, now, used_movies);
}

std::string Text(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    if (static_cast<unsigned char>(c) >= 32) out += c;
  }
  return out;
}

}  // namespace

void Keep(const std::vector<Want>& wants, double export_seconds) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_export_seconds = export_seconds;
  StepScreenScanLocked();
  for (auto& [model, box] : g_boxes) {
    if (!box.known) Measured(model);
  }
  const ULONGLONG now = GetTickCount64();
  StepMoviesLocked(now);
  std::set<int> wanted;
  std::set<uint32_t> used_movies, wanted_movies;
  // First what the scene no longer wants, so that another scene's videos find their places in the same tick.
  for (const Want& want : wants) {
    if (!want.screen_movie.empty()) wanted_movies.insert(ScreenMovieHash(want.screen_movie));
  }
  for (auto& [hash, movie] : g_movies) {
    if (!movie.unused_since && !wanted_movies.count(hash)) movie.unused_since = now;
  }
  std::vector<Made*> to_ask;
  to_ask.reserve(wants.size());
  for (const Want& want : wants) {
    wanted.insert(want.item);
    Made& made = g_made[want.item];
    if (made.want.model != want.model) {
      Delete(made);
      made = Made{};
    } else if (!SamePlace(made.want, want)) {
      made.put = false;
      made.asks = 0;
    }
    made.want = want;
    StepOne(made, now, &used_movies, &to_ask);
  }
  for (auto it = g_made.begin(); it != g_made.end();) {
    if (wanted.count(it->first)) {
      ++it;
      continue;
    }
    Delete(it->second);
    it = g_made.erase(it);
  }
  // Launch unspawned scene props nearest to the camera first so foreground props appear immediately on crowded streets.
  if (!to_ask.empty()) {
    size_t in_flight_props = 0;
    for (const auto& [item_id, made] : g_made) {
      (void)item_id;
      if (made.ticket != 0) ++in_flight_props;
    }
    const fly::State view = fly::Get();
    float cam_at[3] = {view.position[0], view.position[1], view.position[2]};
    if (!view.flying) game::Where(game::Player(), cam_at, nullptr);
    const auto dist_sq = [&](const Made* m) {
      const float dx = m->want.position[0] - cam_at[0];
      const float dz = m->want.position[2] - cam_at[2];
      return dx * dx + dz * dz;
    };
    std::sort(to_ask.begin(), to_ask.end(), [&](const Made* a, const Made* b) { return dist_sq(a) < dist_sq(b); });
    for (Made* made : to_ask) {
      if (spawn::Busy() || in_flight_props >= kAtOnce) break;
      Ask(*made, now, &in_flight_props);
    }
  }
  SyncScreenBrightnessLocked();
  for (auto it = g_movies.begin(); it != g_movies.end();) {
    ActiveMovie& movie = it->second;
    const bool used = used_movies.count(it->first) != 0;
    if (used) movie.unused_since = 0;
    else if (!movie.unused_since) movie.unused_since = now;
    if (used || now - movie.unused_since < kKeepUnusedMs) {
      ++it;
      continue;
    }
    ReleaseMovieLocked(movie);
    it = g_movies.erase(it);
  }
  for (size_t i = 0; i < g_orphans.size();) {
    const spawn::Ticket ticket = spawn::Look(g_orphans[i], false);
    if (ticket.stage == spawn::Stage::kRunning) {
      ++i;
      continue;
    }
    spawn::Look(g_orphans[i], true);
    natives::Entity made = ticket.entity;
    if (made.valid() && game::Exists(made)) game::DeleteObject(&made);
    g_orphans.erase(g_orphans.begin() + static_cast<ptrdiff_t>(i));
  }
}

Status Of(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  Status status;
  const auto found = g_made.find(item);
  if (found == g_made.end()) return status;
  const Made& made = found->second;
  status.there = made.object.valid();
  status.why = status.there ? std::string() : made.why;
  status.making = !status.there && made.want.model != 0 && made.asks < kMostAsks;
  status.has_screen = IsLedScreenModel(made.want.name) ||
                      (made.screen_slots > 0 && made.screen_rt0 != 0 && ShowsVideo(made.want.name));
  status.movie_playing = made.movie_playing;
  status.movie_why = made.movie_why;
  return status;
}

ScreenCatalogPtr ScreenModels() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_screen_catalog) {
    static const ScreenCatalogPtr kEmpty = std::make_shared<const ScreenCatalog>();
    return kEmpty;
  }
  return g_screen_catalog;
}

uint64_t ScreenMovieChanges() { return g_screen_movie_changes.load(std::memory_order_relaxed); }

bool AnyToCome() {
  std::lock_guard<std::mutex> lock(g_mutex);
  const ULONGLONG now = GetTickCount64();
  for (const auto& [item, made] : g_made) {
    if (!made.object.valid() && made.want.model != 0 && made.asks < kMostAsks) return true;
    const bool loading = made.object.valid() && made.asked_hash != 0 && !made.movie_playing && made.movie_why.empty();
    if (loading && now - made.asked_at < kExportWaitsMs) return true;
  }
  return false;
}

void AskAgain(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_made.find(item);
  if (found == g_made.end()) return;
  found->second.asks = 0;
  found->second.failed_at = 0;
  if (!found->second.want.screen_movie.empty()) {
    const uint32_t hash = ScreenMovieHash(found->second.want.screen_movie);
    if (const auto movie = g_movies.find(hash); movie != g_movies.end()) {
      movie->second.failed_at = 0;
      movie->second.tries = 0;
      movie->second.logged.clear();
      movie->second.why.clear();
    }
    found->second.asked_hash = 0;
    found->second.bound_ready = false;
    found->second.rebind_tries = 0;
    found->second.last_bind_at = 0;
  }
}

void SetInHand(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_in_hand = item;
}

bool InHand(const natives::Entity& object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_in_hand ? g_made.find(g_in_hand) : g_made.end();
  return found != g_made.end() && object.valid() && found->second.object.a == object.a && found->second.object.b == object.b;
}

int ItemOf(const natives::Entity& object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& [item, made] : g_made) {
    if (object.valid() && made.object.a == object.a && made.object.b == object.b) return item;
  }
  return 0;
}

natives::Entity ObjectOf(int item) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_made.find(item);
  return found == g_made.end() ? natives::Entity{} : found->second.object;
}

bool MakeAnew(const natives::Entity& object) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (auto& [item, made] : g_made) {
    if (!object.valid() || made.object.a != object.a || made.object.b != object.b) continue;
    natives::Entity gone = made.object;
    game::DeleteObject(&gone);
    ForgetObject(made);
    made.asks = 0;
    made.failed_at = 0;
    return true;
  }
  return false;
}

PropListPtr Offered() {
  static const PropListPtr list = std::make_shared<const PropList>(ReadPropList(PackedList()));
  return list;
}

bool BoxOf(uint64_t model, PropBox* box) {
  if (model == 0) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_boxes.size() >= kMostBoxes && !g_boxes.count(model)) return false;
  const Box& known = g_boxes[model];
  if (!known.usable) return false;
  *box = known.box;
  return true;
}

std::string State(bool places) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::string out = "{\"ok\":true,\"props\":[";
  bool first = true;
  for (const auto& [item, made] : g_made) {
    const auto box = g_boxes.find(made.want.model);
    const bool sized = box != g_boxes.end() && box->second.usable;
    char line[1280];
    std::snprintf(line, sizeof line,
                  "%s{\"item\":%d,\"name\":\"%s\",\"model\":\"0x%016llX\",\"there\":%s,\"asking\":%s,\"failed\":%d,\"lost\":%d,"
                  "\"why\":\"%s\",\"solid\":%s,\"screen_movie\":\"%s\",\"screen_brightness\":%.2f,"
                  "\"screen_slots\":%d,\"rt0\":\"0x%08X\",\"rt_ready\":%s,"
                  "\"led_shader\":%s,\"rt_id\":%d,\"movie_handle\":%d,\"movie_playing\":%s,\"movie_why\":\"%s\",\"foot\":[%.3f,%.3f,%.3f],"
                  "\"heading\":%.2f,\"tilt\":[%.2f,%.2f],\"size\":[%.3f,%.3f,%.3f],\"foot_below_origin\":%.3f",
                  first ? "" : ",", item, Text(made.want.name).c_str(), static_cast<unsigned long long>(made.want.model),
                  made.object.valid() ? "true" : "false", made.ticket ? "true" : "false", made.asks, made.lost,
                  Text(made.why).c_str(), made.solid ? "true" : "false", Text(made.want.screen_movie).c_str(),
                  ClampScreenBrightness(made.want.screen_brightness),
                  made.screen_slots, made.screen_rt0, made.screen_rt_ready ? "true" : "false",
                  made.led_shader_bound ? "true" : "false", made.screen_rt_id,
                  made.bound_handle, made.movie_playing ? "true" : "false", Text(made.movie_why).c_str(),
                  made.want.position[0], made.want.position[1], made.want.position[2], made.want.heading,
                  made.want.tilt[0], made.want.tilt[1],
                  sized ? box->second.box.high[0] - box->second.box.low[0] : 0.0f,
                  sized ? box->second.box.high[1] - box->second.box.low[1] : 0.0f,
                  sized ? box->second.box.high[2] - box->second.box.low[2] : 0.0f,
                  sized ? FootBelowOrigin(box->second.box, made.want.tilt) : 0.0f);
    out += line;
    float origin[3] = {}, turn[3] = {};
    if (places && made.object.valid() && game::Origin(made.object, origin) && game::Turn(made.object, turn)) {
      std::snprintf(line, sizeof line, ",\"origin\":[%.3f,%.3f,%.3f],\"turn\":[%.2f,%.2f,%.2f]", origin[0], origin[1],
                    origin[2], turn[0] / kRadians, turn[1] / kRadians, turn[2] / kRadians);
      out += line;
    }
    out += "}";
    first = false;
  }
  return out + "],\"orphans\":" + std::to_string(g_orphans.size()) + "}";
}

void RemoveAllNow(std::vector<LeftEntity>* left) {
  std::string error;
  const bool ran = script_tick::Run(
      [] {
        std::lock_guard<std::mutex> lock(g_mutex);
        size_t count = 0;
        for (auto& one : g_made) {
          count += one.second.object.valid() ? 1 : 0;
          Delete(one.second);
        }
        g_made.clear();
        for (auto& [hash, movie] : g_movies) ReleaseMovieLocked(movie);
        g_movies.clear();
        if (count) log::Line("scene props: %zu taken out of the game", count);
      },
      script_tick::kLeavingWaitMs, &error);
  if (ran) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const auto& one : g_made) {
    if (!one.second.object.valid()) continue;
    LeftEntity entity;
    entity.object = true;
    entity.a = one.second.object.a;
    entity.b = one.second.object.b;
    entity.model = one.second.want.model;
    left->push_back(entity);
  }
  // The game plays these on: what it reads them from stays as well.
  std::string open;
  std::vector<int> handles;
  for (auto& [hash, movie] : g_movies) {
    if (movie.handle >= 0) {
      open += (open.empty() ? "" : ", ") + std::to_string(movie.handle);
      handles.push_back(movie.handle);
    }
    RetireBytesLocked(movie);
  }
  g_movies.clear();
  if (!open.empty()) {
    log::Line("scene props: videos stay open in the game: handles %s", open.c_str());
    // Closed after all, should the scripts run again before the plugin is out: the game has room for eight.
    script_tick::Post([handles] {
      for (const int handle : handles) {
        natives::Call(kStopBinkMovie, natives::Args().I(handle));
        natives::Call(kReleaseBinkMovie, natives::Args().I(handle));
      }
      log::Line("scene props: %zu videos closed after all", handles.size());
    });
  }
  if (!left->empty()) log::Line("scene props: %zu stay in the game (for the next plugin to take out): %s", left->size(), error.c_str());
}

std::vector<LeftScreen> ScreensLeft() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<LeftScreen> out;
  for (const auto& [place, shade] : g_shades) {
    if (!SameShade(shade.now, shade.original)) out.push_back({place.first, place.second, shade.original});
  }
  return out;
}

void TakeOverScreens(const std::vector<LeftScreen>& left) {
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const LeftScreen& one : left) {
    g_shades.insert_or_assign({one.model, static_cast<uint16_t>(one.shader)}, Shade{one.original, kNotKnown});
  }
}

void ScreenAsItWas(const natives::Entity& object, uint64_t model) {
  std::lock_guard<std::mutex> lock(g_mutex);
  ShadeLocked(object, model, std::nullopt);
}

bool RemoveHooks() {
  {
    const OverrideGuard guard;
    g_custom_overrides.clear();
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    size_t bytes = 0;
    for (const RetiredBuffer& one : g_retired_buffers) bytes += one.bytes->size();
    if (bytes) log::Line("scene props: the memory of %zu videos stays for the game (%zu MB)", g_retired_buffers.size(), bytes >> 20);
  }
  const bool a = routines::TakeOut(&g_bink_stream_site);
  const bool b = routines::TakeOut(&g_bink_direct_site);
  return a && b;
}

}  // namespace gta6d::scene_props
