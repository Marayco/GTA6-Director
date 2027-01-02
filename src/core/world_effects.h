#pragma once

// On-demand cinematic effects placed on the timeline (fireworks, smoke/fog/steam, fire, sparks/welding,
// non-destructive & native explosions/flashbangs, water fountains/splashes, blowing leaves/flying cash,
// and bonus cinematic FX). Every PTFX asset, effect rule name, loop/one-shot mode, evolution parameter,
// and explosion tag in the catalog is statically verified against GTA VI build 1.0.2.1.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

enum class EffectCategory : uint8_t {
  Fireworks = 0,
  Smoke,
  Fire,
  Sparks,
  Explosions,
  Water,
  LeavesCash,
  Bonus,
  Count,
};
inline constexpr int kEffectCategoryCount = static_cast<int>(EffectCategory::Count);

enum class EffectKind : uint8_t {
  PtfxLooped = 0,  // ptxEffectRule m_numLoops == -1 -> START_PARTICLE_FX_LOOPED_*
  PtfxOnce,        // ptxEffectRule m_numLoops == 0  -> START_PARTICLE_FX_NON_LOOPED_* (repeatable over duration!)
  ScriptFire,      // START_SCRIPT_FIRE / START_ENTITY_FIRE with deterministic rewind cleanup
  Explosion,       // ADD_EXPLOSION with verified explosion_tag (0..67)
  Lightning,       // FORCE_LIGHTNING_AT_COORD (0x2E86A683986BCAC8)
};

enum class EffectAttachBone : uint8_t {
  Root = 0,             // World / entity origin (root)
  Head,                 // Actor head / Vehicle roof
  ChestOrRoof,          // Actor chest / Vehicle roof center
  LeftHandOrFront,      // Actor left hand / Vehicle hood/bonnet
  RightHandOrExhaust,   // Actor right hand / Vehicle exhaust/rear
  Count,
};
inline constexpr int kEffectAttachBoneCount = static_cast<int>(EffectAttachBone::Count);

struct EffectPreset {
  const char* id = "";
  const char* title = "";
  const char* detail = "";
  EffectCategory category = EffectCategory::Fireworks;
  EffectKind kind = EffectKind::PtfxLooped;
  const char* asset = "core";     // "core" for always-resident core-11, or on-demand .ypt name
  const char* rule = "";          // exact top-level ptxEffectRule name
  int explosion_tag = -1;         // 0..67 for ADD_EXPLOSION or firework boom pairing; -1 none
  int default_duration = 180;     // default duration in frames at 60 fps (0 = single one-shot)
  float default_scale = 1.0f;
  uint8_t default_color[3] = {255, 255, 255};
  bool default_tint = false;
  const char* intensity_evo = ""; // verified ptxEvolutionList parameter driven by intensity
  bool resident = true;           // true = always resident (zero streaming wait)
  bool firework_audio = false;    // pair with native Type 21 firework boom when audible
  bool cycle_colors = false;      // cycle festive colors across multi-burst firework duration
};

struct WorldEffect {
  int id = 0;
  int frame = 0;                     // start frame (scene frames)
  int duration = 0;                  // 0 = one-shot; >0 = active frames [frame, frame + duration]
  std::string preset;                // EffectPreset::id
  float at[3] = {0.0f, 0.0f, 0.0f};  // world coords (director Y-up) or local offset when attach_item != 0
  float rotation[3] = {0.0f, 0.0f, 0.0f};  // pitch, roll, yaw in degrees
  float scale = 1.0f;                // 0.1..10.0
  uint8_t color[3] = {255, 255, 255};
  bool tint = false;                 // apply custom RGB tint
  float intensity = 1.0f;            // 0.05..2.0 (drives alpha / evolution / repeat density)
  int attach_item = 0;               // Item::id (Actor, Vehicle, Prop); 0 = world coordinates
  EffectAttachBone attach_bone = EffectAttachBone::Root;
  bool audible = true;               // native sound for explosions & fireworks
  float shake = 0.5f;                // camera shake for explosions (0..2)
};

inline constexpr int kMostWorldEffects = 200;
inline constexpr float kLeastEffectScale = 0.1f;
inline constexpr float kMostEffectScale = 10.0f;
inline constexpr float kLeastEffectIntensity = 0.05f;
inline constexpr float kMostEffectIntensity = 2.0f;
inline constexpr int kMaxEffectDurationFrames = 60 * 120;  // 2 minutes at 60 fps

const std::vector<EffectPreset>& EffectCatalog();
const EffectPreset* FindEffectPreset(std::string_view id);
const char* EffectCategoryName(EffectCategory category);
const char* EffectAttachBoneName(EffectAttachBone bone, bool vehicle = false);
uint32_t EffectCategoryColor(EffectCategory category);  // 0xRRGGBB accent tint for UI/timeline

// Builds a new WorldEffect pre-populated with the preset's verified defaults.
WorldEffect MakeWorldEffect(std::string_view preset_id, int frame, const float at[3], int fps = 60);

// Returns a fresh positive id unused by `effects`.
int NextEffectId(const std::vector<WorldEffect>& effects);

void SortEffects(std::vector<WorldEffect>* effects);

// Inserts or updates a WorldEffect, clamping values and sorting by frame (preserving id).
// Returns its index in `effects`, or -1 on invalid coordinates / cap reached.
int PlaceEffect(std::vector<WorldEffect>* effects, WorldEffect one, int replace_index = -1);

// Moves an existing effect by id to a new start frame (preserving duration & identity).
// Returns its new index, or -1 if not found.
int MoveEffect(std::vector<WorldEffect>* effects, int effect_id, int new_frame);

// Resizes an existing effect's duration in frames (clamped to [0, kMaxEffectDurationFrames]).
bool ResizeEffect(std::vector<WorldEffect>* effects, int effect_id, int new_duration);

// Removes an effect by id.
bool RemoveEffect(std::vector<WorldEffect>* effects, int effect_id);

// Trims effects to the [first, end) frame range, cropping spans that overlap the cut.
void TrimEffects(std::vector<WorldEffect>* effects, int first, int end);

// Indices of effects currently active at `frame` (duration > 0 and frame in [e.frame, e.frame + e.duration]).
std::vector<size_t> ActiveEffectsAt(const std::vector<WorldEffect>& effects, double frame);

// Returns whether `effect` should trigger a one-shot burst when playback steps from `before` to `now`.
// For multi-burst one-shot effects (duration > 0, e.g. firework barrage), fires staggered bursts every
// `interval_frames` across [frame, frame + duration] and outputs the 0-based burst index.
bool EffectBurstTriggered(const WorldEffect& effect, double before, double now, int fps, int* burst_index = nullptr);

// Festive firework RGB color cycle for multi-burst shows when user hasn't locked a single tint.
void FireworkCycleColor(int index, float out_rgb[3]);

}  // namespace gta6d
