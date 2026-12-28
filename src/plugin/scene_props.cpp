#include "plugin/scene_props.h"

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
#include <mutex>
#include <set>

#include "core/model_key.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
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
constexpr uint64_t kReleaseBinkMovie = 0x1F33DC2C833FD48Bull;                  // (i32 handle)
constexpr uint64_t kSetBinkMovieAudioFrontend = 0xAC491CAF5FD9421Cull;         // (i32 handle, bool frontend)
constexpr uint64_t kSetBinkMovieVolume = 0x1EB7555E83290BD6ull;                // (i32 handle, f32 linearGain)
constexpr uint64_t kGetRenderTargetNumOfModel = 0xBB2B5BD41887D70Dull;         // (u64 model) -> u32
constexpr uint64_t kGetRenderTargetHashOfModel = 0x667EB624B4425D48ull;        // (u64 model, i32 slot) -> u32
constexpr uint64_t kUpdateBinkMovieOnEntity = 0xB385BE27CFC70B7Aull;           // (Entity, i32 slot, i32 handle) -> bool
constexpr uint64_t kUpdateBinkMovieOnModel = 0x8355B9036B837360ull;            // (u64 model, i32 slot, i32 handle) -> bool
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

// Two at a time: the film's people and vehicles are asked for through the same few places.
constexpr size_t kAtOnce = 2;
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
constexpr size_t kMaxCustomBinkBytes = 512u * 1024u * 1024u;
constexpr ULONGLONG kRetireBufferMs = 4000;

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
// Verified starting at +5 (0x04F96895) because compatibility layers may place a 5-byte hook at 0x04F96890.
constexpr routines::Routine kSetShaderVarValueBody{
    "grmShader SetVarValue body",
    0x04F96895,
    {0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x84, 0xD2, 0x0F, 0x84, 0x85, 0x00,
     0x00, 0x00, 0x48, 0x8B, 0x01, 0x48, 0x89, 0xCE, 0x0F, 0xB6, 0xD2, 0x4C, 0x89, 0xCB, 0x4C, 0x89,
     0xC7, 0xC1, 0xE2, 0x04, 0x48, 0x8B, 0x08, 0x48, 0x8B, 0x80, 0x88, 0x0C, 0x00, 0x00, 0x48, 0x8B}};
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

SRWLOCK g_override_lock = SRWLOCK_INIT;
struct CustomOverride {
  std::string label;
  std::shared_ptr<const std::vector<uint8_t>> bytes;
  int pending_opens = 1;   // consumed once opened so built-in movies on the same carrier are never hijacked
};
// Keyed by lowercase carrier tail (e.g. "brnd_vl_idnt_cltr").
std::map<std::string, CustomOverride> g_custom_overrides;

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
                    routines::There(kGetModelExtension, &why) && routines::There(kSetShaderVarValueBody, &why);
    if (!ok) log::Line("scene props: screen brightness setter unavailable (%s)", why.c_str());
    return ok;
  }();
  return ready;
}

struct EmissiveShaderHit {
  uintptr_t shader = 0;
  uint8_t var_idx_1based = 0;
  float current_value = 1.0f;
};
struct EmissiveShaderList {
  uint8_t count = 0;
  EmissiveShaderHit hits[4] = {};
};

// Pure-POD SEH helper: locates the screen/emissive grmShader(s) on an entity and their `emissiveMultiplier` (0x5EEBED48)
// variable index + current CPU constant buffer float value.
EmissiveShaderList QueryScreenEmissivePod(uintptr_t base, const natives::Entity* ref) {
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

    uint16_t shader_indices[4] = {};
    uint8_t shader_count = 0;
    const auto add_shader_idx = [&](uint16_t si) {
      if (si >= nsh || shader_count >= 4) return;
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
      for (uint16_t si = 0; si < nsh && shader_count < 4; ++si) {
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

    for (uint8_t k = 0; k < shader_count && out.count < 4; ++k) {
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
        float cur = 1.0f;
        if (cpu_buf >= 0x10000) {
          const float read_v = *reinterpret_cast<const float*>(cpu_buf + boff);
          if (std::isfinite(read_v)) cur = read_v;
        }
        EmissiveShaderHit& hit = out.hits[out.count++];
        hit.shader = sh;
        hit.var_idx_1based = static_cast<uint8_t>(vi + 1);
        hit.current_value = cur;
        break;
      }
    }
    return out;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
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
    return false;
  }
}

// Pure-POD SEH helper: scans entity's drawable shaders (same 0xE5B043D3 / 0xAD65ABA5 logic as 0x1435A574B)
// and populates CExtensionRenderTarget (ext34) slot 0 so 0x1435A1BD0 binds the per-entity Bink texture.
LedBindResult BindDynamicLedShaderPod(uintptr_t base, const natives::Entity* ref, bool allow_diffuse_fallback) {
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
    // Pass 3: DiffuseTex fallback only for known club LED screen models.
    if (out.bound_count == 0 && allow_diffuse_fallback) {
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
    return false;
  }
}

struct RetiredBuffer {
  ULONGLONG retire_at = 0;
  std::shared_ptr<const std::vector<uint8_t>> bytes;
};
std::vector<RetiredBuffer> g_retired_buffers;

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

std::shared_ptr<const std::vector<uint8_t>> MatchCustomOverride(uintptr_t params, std::string* matched_label,
                                                                std::string* matched_tail) {
  char path0[256], path1[256];
  if (!ReadBinkParamStrings(params, path0, path1)) return nullptr;
  const std::string_view v0(path0), v1(path1);
  if (v0.empty() && v1.empty()) return nullptr;
  std::shared_ptr<const std::vector<uint8_t>> hit;
  AcquireSRWLockShared(&g_override_lock);
  for (const auto& [tail, ov] : g_custom_overrides) {
    if (ov.pending_opens <= 0) continue;
    if (v0.find(tail) != std::string_view::npos || v1.find(tail) != std::string_view::npos) {
      hit = ov.bytes;
      if (matched_label) *matched_label = ov.label;
      if (matched_tail) *matched_tail = tail;
      break;
    }
  }
  ReleaseSRWLockShared(&g_override_lock);
  return hit;
}

void ConsumeCustomOverride(const std::string& tail) {
  if (tail.empty()) return;
  AcquireSRWLockExclusive(&g_override_lock);
  if (const auto it = g_custom_overrides.find(tail); it != g_custom_overrides.end()) {
    if (--it->second.pending_opens <= 0) g_custom_overrides.erase(it);
  }
  ReleaseSRWLockExclusive(&g_override_lock);
}

uint8_t OnBinkStreamOpen(uintptr_t player, uintptr_t params, uint8_t try_lock) {
  const routines::Passing<BinkStreamOpenFn> pass(&g_bink_stream_site);
  if (!pass.admitted()) return pass.AtItsAddress()(player, params, try_lock);
  std::string label, tail;
  const auto custom = MatchCustomOverride(params, &label, &tail);
  if (!custom) return pass.Original()(player, params, try_lock);
  uintptr_t prev = 0;
  const bool swapped = WriteBinkMemPtr(params, reinterpret_cast<uintptr_t>(custom->data()), &prev);
  const uint8_t ok = pass.Original()(player, params, try_lock);
  if (swapped) WriteBinkMemPtr(params, prev, nullptr);
  if (ok) {
    ConsumeCustomOverride(tail);
    log::Line("scene props: injected custom bink \"%s\" (%zu bytes, stream)", label.c_str(), custom->size());
  }
  return ok;
}

uint8_t OnBinkDirectOpen(uintptr_t player, uintptr_t params) {
  const routines::Passing<BinkDirectOpenFn> pass(&g_bink_direct_site);
  if (!pass.admitted()) return pass.AtItsAddress()(player, params);
  std::string label, tail;
  const auto custom = MatchCustomOverride(params, &label, &tail);
  if (!custom) return pass.Original()(player, params);
  uintptr_t prev = 0;
  const bool swapped = WriteBinkMemPtr(params, reinterpret_cast<uintptr_t>(custom->data()), &prev);
  const uint8_t ok = pass.Original()(player, params);
  if (swapped) WriteBinkMemPtr(params, prev, nullptr);
  if (ok) {
    ConsumeCustomOverride(tail);
    log::Line("scene props: injected custom bink \"%s\" (%zu bytes, direct)", label.c_str(), custom->size());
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

std::filesystem::path ResolveCustomBinkPath(const std::string& raw_file) {
  const std::filesystem::path given = std::filesystem::u8path(raw_file);
  if (given.is_absolute()) return given;
  const auto probe = [&](const std::string& home) -> std::filesystem::path {
    if (home.empty()) return {};
    const std::filesystem::path base = std::filesystem::u8path(home);
    for (const char* sub : {"Screens", "Videos"}) {
      const std::filesystem::path candidate = base / sub / given;
      std::error_code ec;
      if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    }
    return {};
  };
  if (const auto hit = probe(ui::HomeFolder()); !hit.empty()) return hit;
  if (const auto hit = probe(ui::OtherHomeFolder()); !hit.empty()) return hit;
  if (!ui::HomeFolder().empty()) return std::filesystem::u8path(ui::HomeFolder()) / "Screens" / given;
  return given;
}

std::shared_ptr<const std::vector<uint8_t>> LoadCustomBinkFile(const std::string& raw_file, std::string* why) {
  const std::filesystem::path resolved = ResolveCustomBinkPath(raw_file);
  std::error_code ec;
  if (!std::filesystem::is_regular_file(resolved, ec)) {
    *why = "file not found: " + resolved.u8string();
    return nullptr;
  }
  const uintmax_t size = std::filesystem::file_size(resolved, ec);
  if (ec || size < 64) {
    *why = "custom .bk2 file is empty or unreadable";
    return nullptr;
  }
  if (size > kMaxCustomBinkBytes) {
    *why = "custom .bk2 file is larger than 512 MB";
    return nullptr;
  }
  std::ifstream in(resolved, std::ios::binary);
  if (!in) {
    *why = "could not open custom .bk2 file";
    return nullptr;
  }
  auto bytes = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(size));
  if (!in.read(reinterpret_cast<char*>(bytes->data()), static_cast<std::streamsize>(size))) {
    *why = "failed reading custom .bk2 file";
    return nullptr;
  }
  const bool is_bink2 = (*bytes)[0] == 'K' && (*bytes)[1] == 'B' && (*bytes)[2] == '2';
  const bool is_bink1 = (*bytes)[0] == 'B' && (*bytes)[1] == 'I' && (*bytes)[2] == 'K';
  if (!is_bink2 && !is_bink1) {
    *why = "not a Bink (.bk2) file — convert video to Bink 2 (.bk2) with RAD Video Tools";
    return nullptr;
  }
  return bytes;
}

// Light-emitter club/stage LED screen models that bind via dynamic rtHash=0 render targets
// (verified against the game's LightSpo linked LED screen table and Nine1Nine live memory).
bool IsKnownLedScreenModel(std::string_view model) {
  constexpr std::string_view kKnown[] = {
      "le_screen_b_club_large_a_01",
      "le_screen_b_club_large_b_01",
      "le_screen_b_club_small_a_01",
      "le_screen_b_club_nine1nine_16x9_01",
      "le_z_dn02b_clb_1_screen_01",
      "le_z_sb01_screen_vip_01",
      "le_screen_diodes_large_01a",
      "le_screen_b_megamundo_02a",
      "le_screen_b_ocean_view_hotel_04a",
      "le_screen_b_sb_13_bld2_structure1a",
      "le_screen_b_sb_40_tower2_01",
  };
  for (const std::string_view s : kKnown) {
    if (model == s) return true;
  }
  return false;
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
  std::string carrier_tail;   // non-empty for custom .bk2 overrides
  std::shared_ptr<const std::vector<uint8_t>> custom_bytes;
  int handle = -1;
  int load_state = 0;
  bool played_ready = false;
  ULONGLONG failed_at = 0;
  std::string why;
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
  bool bound_ready = false;
  bool bound_model_fallback = false;
  int rebind_tries = 0;
  ULONGLONG last_bind_at = 0;
  bool movie_playing = false;
  std::string movie_why;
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
std::vector<uint32_t> g_orphans;   // asks no longer wanted: what they make goes at once
int g_in_hand = 0;                 // the item the editor carries or moves
std::atomic<uint64_t> g_screen_movie_changes{0};
ScreenCatalogPtr g_screen_catalog;
ScreenCatalog g_screen_building;
std::set<std::string> g_screen_seen_models;
size_t g_screen_scan_cursor = 0;
bool g_screen_scan_done = false;

struct ShaderEmissiveState {
  uint8_t var_idx_1based = 0;
  float base_value = 1.0f;
  float applied_value = 1.0f;
};
// Tracks authored emissiveMultiplier per grmShader* so brightness overrides restore cleanly.
std::map<uintptr_t, ShaderEmissiveState> g_shader_emissive;

void SyncScreenBrightnessLocked() {
  if (!BrightnessRoutinesReady()) return;
  const uintptr_t base = game_image::Get().base;
  std::map<uintptr_t, std::pair<uint8_t, float>> desired;
  for (const auto& [item, made] : g_made) {
    if (!made.object.valid()) continue;
    const float mult = ClampScreenBrightness(made.want.screen_brightness);
    const bool wants_override = std::fabs(mult - 1.0f) > 1e-3f;
    if (!wants_override && made.want.screen_movie.empty()) continue;
    const EmissiveShaderList found = QueryScreenEmissivePod(base, &made.object);
    for (uint8_t i = 0; i < found.count; ++i) {
      const EmissiveShaderHit& h = found.hits[i];
      auto [it, inserted] = g_shader_emissive.emplace(
          h.shader, ShaderEmissiveState{h.var_idx_1based, h.current_value, h.current_value});
      if (inserted) it->second.var_idx_1based = h.var_idx_1based;
      const float base_em = it->second.base_value > 0.01f ? it->second.base_value : 1.0f;
      const float target = wants_override ? (base_em * mult) : it->second.base_value;
      auto dit = desired.find(h.shader);
      if (dit == desired.end() || (wants_override && target > dit->second.second)) {
        desired[h.shader] = {h.var_idx_1based, target};
      }
    }
  }
  bool any_changed = false;
  for (auto it = g_shader_emissive.begin(); it != g_shader_emissive.end();) {
    const uintptr_t sh = it->first;
    ShaderEmissiveState& st = it->second;
    const auto dit = desired.find(sh);
    const float want_val = dit != desired.end() ? dit->second.second : st.base_value;
    if (std::fabs(st.applied_value - want_val) > 1e-3f) {
      if (WriteShaderFloatPod(base, sh, st.var_idx_1based, want_val)) {
        st.applied_value = want_val;
        any_changed = true;
      }
    }
    if (dit == desired.end() && std::fabs(st.applied_value - st.base_value) <= 1e-3f) {
      it = g_shader_emissive.erase(it);
    } else {
      ++it;
    }
  }
  if (any_changed) g_screen_movie_changes.fetch_add(1, std::memory_order_relaxed);
}

void RestoreAllScreenBrightnessLocked() {
  if (!BrightnessRoutinesReady() || g_shader_emissive.empty()) {
    g_shader_emissive.clear();
    return;
  }
  const uintptr_t base = game_image::Get().base;
  for (const auto& [sh, st] : g_shader_emissive) {
    if (std::fabs(st.applied_value - st.base_value) > 1e-3f) {
      WriteShaderFloatPod(base, sh, st.var_idx_1based, st.base_value);
    }
  }
  g_shader_emissive.clear();
}

void UnbindMovieLocked(Made& made, bool remove_rt) {
  if (made.bound_handle < 0 && made.bound_hash == 0) return;
  if (made.object.valid() && game::Exists(made.object)) {
    if (remove_rt && (made.screen_slots > 0 || made.dynamic_rt_set)) {
      const int slots = std::max(1, made.bound_slots);
      for (int slot = 0; slot < slots; ++slot) {
        natives::Call(kUpdateBinkMovieOnEntity, natives::Args().E(made.object).I(slot).I(-1));
        if (made.bound_model_fallback) {
          natives::Call(kUpdateBinkMovieOnModel, natives::Args().U(made.want.model).I(slot).I(-1));
        }
      }
      natives::Call(kRemovePerEntityRenderTarget, natives::Args().E(made.object));
    }
  }
  made.bound_hash = 0;
  made.bound_handle = -1;
  made.bound_slots = 0;
  made.bound_ready = false;
  made.bound_model_fallback = false;
  made.dynamic_rt_set = false;
  made.screen_rt_ready = false;
  made.screen_rt_id = -1;
  made.rebind_tries = 0;
  made.last_bind_at = 0;
  made.movie_playing = false;
  made.movie_why.clear();
}

void ReleaseMovieLocked(ActiveMovie& movie) {
  if (movie.handle >= 0) {
    natives::Call(kStopBinkMovie, natives::Args().I(movie.handle));
    natives::Call(kReleaseBinkMovie, natives::Args().I(movie.handle));
    log::Line("scene props: released bink \"%s\" (0x%08X, handle %d)", movie.key.c_str(), movie.hash, movie.handle);
    movie.handle = -1;
    movie.load_state = 0;
    movie.played_ready = false;
  }
  if (!movie.carrier_tail.empty()) {
    AcquireSRWLockExclusive(&g_override_lock);
    g_custom_overrides.erase(movie.carrier_tail);
    ReleaseSRWLockExclusive(&g_override_lock);
    movie.carrier_tail.clear();
  }
  if (movie.custom_bytes) {
    // Keep BINKFROMMEMORY buffer alive briefly while Bink's worker thread finishes BinkClose.
    g_retired_buffers.push_back({GetTickCount64() + kRetireBufferMs, std::move(movie.custom_bytes)});
  }
  movie.open_hash = 0;
}

bool CarrierBusyLocked(uint32_t carrier_hash, const std::string& tail) {
  for (const auto& [h, other] : g_movies) {
    if (other.handle < 0) continue;
    if (other.open_hash == carrier_hash || other.carrier_tail == tail) return true;
  }
  return false;
}

ActiveMovie& EnsureMovieLocked(const std::string& key, uint32_t hash, ULONGLONG now) {
  ActiveMovie& movie = g_movies[hash];
  movie.key = key;
  movie.hash = hash;
  if (movie.handle >= 0) return movie;
  if (movie.failed_at && now - movie.failed_at < kAskAgainAfter) return movie;
  if (!natives::HandlerOf(kSetBinkMovieFromHash)) {
    movie.failed_at = now;
    movie.why = "this game build has no Bink screen native";
    return movie;
  }

  uint32_t open_hash = hash;
  bool force_new = false;
  std::string chosen_tail;
  std::shared_ptr<const std::vector<uint8_t>> custom_bytes;

  if (IsCustomScreenMovie(key)) {
    std::string err;
    if (!EnsureCustomBinkHooks(&err)) {
      movie.failed_at = now;
      movie.why = "custom .bk2 hook unavailable: " + err;
      log::Line("scene props: custom bink \"%s\" failed: %s", key.c_str(), movie.why.c_str());
      return movie;
    }
    custom_bytes = LoadCustomBinkFile(CustomScreenMovieFile(key), &err);
    if (!custom_bytes) {
      movie.failed_at = now;
      movie.why = err;
      log::Line("scene props: custom bink \"%s\" failed: %s", key.c_str(), err.c_str());
      return movie;
    }
    const char* carrier = nullptr;
    for (const char* candidate : kCustomCarriers) {
      const uint32_t ch = ScreenMovieHash(candidate);
      const std::string tail = CarrierTail(candidate);
      if (!CarrierBusyLocked(ch, tail)) {
        carrier = candidate;
        open_hash = ch;
        chosen_tail = tail;
        break;
      }
    }
    if (!carrier) {
      movie.failed_at = now;
      movie.why = "all 8 Bink video slots are already in use";
      return movie;
    }
    force_new = true;
    AcquireSRWLockExclusive(&g_override_lock);
    g_custom_overrides[chosen_tail] = {ScreenMovieTitle(key), custom_bytes, 1};
    ReleaseSRWLockExclusive(&g_override_lock);
  } else {
    // If a custom .bk2 is currently using this built-in hash as its carrier, force a separate Bink slot so the
    // built-in movie does not alias the custom movie's handle.
    for (const auto& [other_hash, other] : g_movies) {
      if (other.handle >= 0 && !other.carrier_tail.empty() && other.open_hash == open_hash) {
        force_new = true;
        break;
      }
    }
  }

  const natives::Result opened =
      natives::Call(kSetBinkMovieFromHash, natives::Args().U(open_hash).B(force_new).B(false).I(0).B(true).F(0.0f));
  const int handle = opened.ok ? opened.Int() : -1;
  if (handle < 0) {
    if (!chosen_tail.empty()) {
      AcquireSRWLockExclusive(&g_override_lock);
      g_custom_overrides.erase(chosen_tail);
      ReleaseSRWLockExclusive(&g_override_lock);
    }
    movie.failed_at = now;
    movie.why = opened.ok ? "video not found (or max 8 videos active)" : "failed to open video";
    log::Line("scene props: bink \"%s\" (0x%08X) failed: %s", key.c_str(), hash, movie.why.c_str());
    return movie;
  }
  int initial_state = 1;
  if (natives::HandlerOf(kGetBinkMovieLoadState)) {
    const natives::Result state = natives::Call(kGetBinkMovieLoadState, natives::Args().I(handle));
    if (state.ok && state.Int() > 0) initial_state = state.Int();
  }
  movie.open_hash = open_hash;
  movie.carrier_tail = chosen_tail;
  movie.custom_bytes = std::move(custom_bytes);
  movie.handle = handle;
  movie.load_state = initial_state;
  movie.played_ready = initial_state >= 2;
  movie.failed_at = 0;
  movie.why.clear();
  // Keep video screen playback silent (visuals only).
  if (natives::HandlerOf(kSetBinkMovieAudioFrontend)) {
    natives::Call(kSetBinkMovieAudioFrontend, natives::Args().I(handle).B(false));
  }
  if (natives::HandlerOf(kSetBinkMovieVolume)) {
    natives::Call(kSetBinkMovieVolume, natives::Args().I(handle).F(0.0f));
  }
  natives::Call(kPlayBinkMovie, natives::Args().I(handle));
  log::Line("scene props: opened bink \"%s\" (0x%08X, open=0x%08X%s) -> handle %d (state %d)", key.c_str(), hash,
            open_hash, chosen_tail.empty() ? "" : ", custom", handle, initial_state);
  return movie;
}

void StepMoviesLocked(ULONGLONG now) {
  g_retired_buffers.erase(
      std::remove_if(g_retired_buffers.begin(), g_retired_buffers.end(),
                     [&](const RetiredBuffer& r) { return now >= r.retire_at; }),
      g_retired_buffers.end());
  for (auto& [hash, movie] : g_movies) {
    if (movie.handle < 0) continue;
    const natives::Result state = natives::Call(kGetBinkMovieLoadState, natives::Args().I(movie.handle));
    movie.load_state = state.ok ? state.Int() : 0;
    if (movie.load_state >= 2 && !movie.played_ready) {
      natives::Call(kPlayBinkMovie, natives::Args().I(movie.handle));
      movie.played_ready = true;
      log::Line("scene props: bink \"%s\" (handle %d) ready and playing", movie.key.c_str(), movie.handle);
    }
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
    if (!g_screen_seen_models.insert(model).second) continue;
    if (IsKnownLedScreenModel(model)) {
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
    return;
  }
  const uint32_t hash = ScreenMovieHash(made.want.screen_movie);
  if (hash == 0) {
    UnbindMovieLocked(made, true);
    made.movie_why = "invalid video path";
    return;
  }

  const bool has_video_rt = made.screen_slots > 0 && made.screen_rt0 != 0;
  const bool known_led = IsKnownLedScreenModel(made.want.name);
  // For models not in ModelRT_Defs (screen_slots == 0), inspect the drawable's shaders and populate ext34 slot 0
  // (same 0xE5B043D3 / 0xAD65ABA5 lookup as 0x1435A574B) so 0x1435A1BD0 binds the Bink texture on club LED walls
  // even without a Nine1Nine parent light_spo.
  if (made.screen_slots == 0 && !made.led_shader_bound && (!made.led_shader_checked || made.rebind_tries < kMaxRebindTries) &&
      LedRoutinesReady()) {
    const LedBindResult led = BindDynamicLedShaderPod(game_image::Get().base, &made.object, known_led);
    if (led.drawable_ready) made.led_shader_checked = true;
    if (led.ok) {
      made.led_shader_bound = true;
      log::Line(
          "scene props: \"%s\" bound LED shader ext34 (slots=%u, sh0=%u var0=%u 0x%08X%s%s)",
          made.want.name.c_str(), led.bound_count, led.shader[0], led.param[0], led.var_hash[0],
          led.bound_count >= 2 ? " +sh1" : "", led.already_bound ? ", reused" : "");
    }
  }

  const bool wants_video_rt = has_video_rt || made.led_shader_bound || known_led;
  if (!wants_video_rt) {
    if (made.screen_slots == 0 && !made.led_shader_checked && LedRoutinesReady()) {
      made.movie_playing = false;
      made.movie_why = "loading video";
      return;
    }
    if (made.bound_handle >= 0) UnbindMovieLocked(made, true);
    made.movie_playing = false;
    made.movie_why = "model has no video screen";
    return;
  }

  used_movies->insert(hash);
  ActiveMovie& movie = EnsureMovieLocked(made.want.screen_movie, hash, now);
  if (movie.handle < 0) {
    if (made.bound_handle >= 0) UnbindMovieLocked(made, true);
    made.movie_playing = false;
    made.movie_why = movie.why;
    return;
  }
  const bool ready = movie.load_state >= 2;
  const bool handle_changed = made.bound_handle != movie.handle;
  const bool initial_bind = made.bound_hash != hash || handle_changed || (ready && !made.bound_ready);
  const bool retry_bind = !initial_bind && ready &&
                          (!made.screen_rt_ready || (made.screen_slots == 0 && !made.led_shader_bound)) &&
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
        attached = AttachDynamicRtLinearPod(game_image::Get().base, &made.object);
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
    if (ready) natives::Call(kPlayBinkMovie, natives::Args().I(movie.handle));
    const int slots = made.screen_slots > 0 ? made.screen_slots : 1;
    bool any_entity_ok = false;
    bool any_model_ok = false;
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
      if (!any_entity_ok && made.screen_slots > 0 && natives::HandlerOf(kUpdateBinkMovieOnModel)) {
        const natives::Result mod_ok =
            natives::Call(kUpdateBinkMovieOnModel, natives::Args().U(made.want.model).I(slot).I(movie.handle));
        any_model_ok = any_model_ok || (mod_ok.ok && mod_ok.Bool());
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
    made.bound_model_fallback = !any_entity_ok && any_model_ok;
    made.screen_rt_ready = rt_ready;
    made.screen_rt_id = rt_id;
    made.last_bind_at = now;
    if (ready && initial_bind) g_screen_movie_changes.fetch_add(1, std::memory_order_relaxed);
    if (initial_bind || rt_ready != prev_rt_ready || rt_id != prev_rt_id || made.rebind_tries == kMaxRebindTries) {
      log::Line(
          "scene props: \"%s\" %s bink \"%s\" (handle %d, state %d, slots %d, dyn_rt=%d, led_sh=%d, rt0 0x%08X, "
          "ent_rt0 0x%08X, rt_ready=%d, rt_id=%d, lights=%d, ent=%d, mod=%d, try=%d)",
          made.want.name.c_str(), initial_bind ? "bound" : "rebound", made.want.screen_movie.c_str(), movie.handle,
          movie.load_state, made.screen_slots, made.dynamic_rt_set ? 1 : 0, made.led_shader_bound ? 1 : 0,
          first_rt_hash, ent_rt0, rt_ready ? 1 : 0, rt_id, lights_on, any_entity_ok ? 1 : 0, any_model_ok ? 1 : 0,
          made.rebind_tries);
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
  made.movie_playing = ready;
  if (!ready) {
    made.movie_why = "loading video";
  } else if (has_video_rt || (made.screen_rt_ready && made.led_shader_bound)) {
    made.movie_why.clear();
  } else {
    made.movie_why = made.led_shader_bound ? "dynamic LED shader bound (waiting for render target)"
                                           : "dynamic LED RT attached (shader slot not found)";
  }
}

std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PROPS", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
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

void Ask(Made& made, ULONGLONG now) {
  if (made.want.model == 0) {
    made.why = "it has no model";
    return;
  }
  if (made.asks >= kMostAsks || (made.failed_at && now - made.failed_at < kAskAgainAfter)) return;
  if (spawn::Busy() || spawn::InFlight() >= kAtOnce) return;
  std::string error;
  made.ticket = spawn::AskObject(made.want.model, game::ToGame(made.want.position), &error);
  if (made.ticket) return;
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
  made.bound_hash = 0;
  made.bound_handle = -1;
  made.bound_slots = 0;
  made.bound_ready = false;
  made.bound_model_fallback = false;
  made.rebind_tries = 0;
  made.last_bind_at = 0;
  // The film's, or the game may clear it away with the street's things.
  natives::Call(kSetEntityAsMissionEntity, natives::Args().E(made.object).B(true).B(true));
  made.solid = made.want.solid;
  game::Collides(made.object, made.solid);
  // Asked for before its model was loaded, the size may not have been there to give: Put asks again.
  if (Box& box = g_boxes[made.want.model]; !box.usable) box.known = false;
}

void StepOne(Made& made, ULONGLONG now, std::set<uint32_t>* used_movies) {
  if (made.object.valid() && now - made.looked_at >= kLookEvery) {
    made.looked_at = now;
    if (!game::Exists(made.object)) {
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
      made.bound_model_fallback = false;
      made.rebind_tries = 0;
      made.last_bind_at = 0;
      made.movie_playing = false;
      made.failed_at = now;
      ++made.lost;
      log::Line("scene props: the game took %s away (%d)", made.want.name.c_str(), made.lost);
    }
  }
  if (made.ticket) TakeTicket(made, now);
  if (!made.object.valid()) {
    if (!made.ticket) Ask(made, now);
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

void Keep(const std::vector<Want>& wants) {
  std::lock_guard<std::mutex> lock(g_mutex);
  StepScreenScanLocked();
  for (auto& [model, box] : g_boxes) {
    if (!box.known) Measured(model);
  }
  const ULONGLONG now = GetTickCount64();
  StepMoviesLocked(now);
  std::set<int> wanted;
  std::set<uint32_t> used_movies;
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
    StepOne(made, now, &used_movies);
  }
  for (auto it = g_made.begin(); it != g_made.end();) {
    if (wanted.count(it->first)) {
      ++it;
      continue;
    }
    Delete(it->second);
    it = g_made.erase(it);
  }
  SyncScreenBrightnessLocked();
  for (auto it = g_movies.begin(); it != g_movies.end();) {
    if (used_movies.count(it->first)) {
      ++it;
      continue;
    }
    ReleaseMovieLocked(it->second);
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
  status.screen_slots = made.screen_slots;
  status.screen_rt_hash = made.screen_rt0;
  status.screen_rt_ready = made.screen_rt_ready;
  status.led_shader_bound = made.led_shader_bound;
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
  for (const auto& [item, made] : g_made) {
    if (!made.object.valid() && made.want.model != 0 && made.asks < kMostAsks) return true;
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
    if (const auto movie = g_movies.find(hash); movie != g_movies.end()) movie->second.failed_at = 0;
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
        RestoreAllScreenBrightnessLocked();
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
  g_movies.clear();
  if (!left->empty()) log::Line("scene props: %zu stay in the game (for the next plugin to take out): %s", left->size(), error.c_str());
}

bool RemoveHooks() {
  AcquireSRWLockExclusive(&g_override_lock);
  g_custom_overrides.clear();
  ReleaseSRWLockExclusive(&g_override_lock);
  const bool a = routines::TakeOut(&g_bink_stream_site);
  const bool b = routines::TakeOut(&g_bink_direct_site);
  return a && b;
}

}  // namespace gta6d::scene_props
