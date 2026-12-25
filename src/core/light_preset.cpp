#include "core/light_preset.h"

#include <algorithm>
#include <cmath>

#include "core/own_light.h"
#include "core/studio_light.h"

namespace gta6d {
namespace {

constexpr LightPresetInfo kPresets[kLightPresets] = {
    {LightPreset::Stage, "stage", "Stage Light", "Strong key light", kStageLightTitle, LightShape::Spot, 20, 60, 30, 0.10f},
    {LightPreset::Reflector, "reflector", "Reflector", "Bounces surrounding light", kReflectorTitle, LightShape::Soft, 20, 60, 30, 0.10f},
    {LightPreset::Flash, "flash", "Camera Flash", "Light focused on the subject", kFlashTitle, LightShape::Spot, 10, 80, 196, 0.13f},
    {LightPreset::Ring, "ring", "Ring Light", "Bright, soft light for portraits", kRingLightTitle, LightShape::Spot, 10, 80, 197, 0.19f},
    {LightPreset::Softbox, "softbox", "Softbox", "Soft fill light", kSoftboxTitle, LightShape::Soft, 20, 60, 30, 0.10f},
    {LightPreset::Bulb, "bulb", "Bulb", "Shines every way", kBulbTitle, LightShape::Point, 20, 60, 34, 0.47f},
};

// What a light begins with, whatever it is.
struct Start {
  float bright, reach, inner, outer, size, hue, saturation;
  uint32_t colour;
};
Start StartOf(LightPreset preset) {
  if (const LightPresetInfo* info = LightPresetOf(preset)) {
    return {kPresetBright, kPresetRange * kStudioReachMost, info->inner, info->outer, kPresetSize, info->hue, info->saturation,
            ColourOf({info->hue, info->saturation, 1})};
  }
  const Item plain{};
  const HueSat colour = HueSatOf(plain.light_colour);
  return {plain.light_bright, plain.light_reach, plain.light_cone * (1 - plain.light_edge), plain.light_cone, plain.light_width,
          colour.hue, colour.saturation, plain.light_colour};
}

bool Same(float a, float b) { return std::abs(a - b) < 0.005f; }

void SetAngles(Item* light, float inner, float outer) {
  light->light_cone = std::clamp(outer, kConeLeast, kConeMost);
  light->light_edge = std::clamp(1.0f - std::clamp(inner, 0.0f, light->light_cone) / light->light_cone, 0.0f, 1.0f);
}

}  // namespace

const LightPresetInfo& LightPresetAt(int index) { return kPresets[std::clamp(index, 0, kLightPresets - 1)]; }

const LightPresetInfo* LightPresetOf(LightPreset preset) {
  for (const LightPresetInfo& info : kPresets) {
    if (info.preset == preset) return &info;
  }
  return nullptr;
}

bool LightPresetFromWord(std::string_view word, LightPreset* out) {
  for (const LightPresetInfo& info : kPresets) {
    if (word != info.word) continue;
    if (out) *out = info.preset;
    return true;
  }
  return false;
}

LightPreset NextLightPreset(LightPreset from, int by) {
  if (from == LightPreset::None) return kPresets[by < 0 ? kLightPresets - 1 : 0].preset;
  for (int i = 0; i < kLightPresets; ++i) {
    if (kPresets[i].preset == from) return kPresets[((i + by) % kLightPresets + kLightPresets) % kLightPresets].preset;
  }
  return kPresets[0].preset;
}

const char* LightKindTitle(const Item& light) {
  if (const LightPresetInfo* info = LightPresetOf(light.light_preset)) return info->name;
  return light.light_shape == LightShape::Spot ? "Spot" : light.light_shape == LightShape::Soft ? "Soft panel" : "Point light";
}

const char* LightKindSays(const Item& light) {
  if (const LightPresetInfo* info = LightPresetOf(light.light_preset)) return info->says;
  return light.light_shape == LightShape::Spot   ? "A beam, with shadows"
         : light.light_shape == LightShape::Soft ? "A soft sheet of light, with shadows"
                                                 : "Shines every way, through everything, without shadows";
}

bool HasBeam(const Item& light) { return light.light_shape == LightShape::Spot; }
bool HasSheet(const Item& light) { return light.light_shape == LightShape::Soft; }
bool HasDirection(const Item& light) { return light.light_shape != LightShape::Point; }

void TakePreset(Item* light, LightPreset preset) {
  const LightPresetInfo* info = LightPresetOf(preset);
  if (!info || light->light_preset == preset) return;
  const Start was = StartOf(light->light_preset), now = StartOf(preset);
  if (Same(light->light_bright, was.bright)) light->light_bright = now.bright;
  if (Same(light->light_reach, was.reach)) light->light_reach = now.reach;
  const float inner = InnerAngle(*light), outer = light->light_cone;
  const float new_outer = Same(outer, was.outer) ? now.outer : outer;
  SetAngles(light, Same(inner, was.inner) ? now.inner : inner, new_outer);
  if (Same(light->light_width, was.size) && Same(light->light_height, was.size)) light->light_width = light->light_height = now.size;
  if (light->light_colour == was.colour) {
    light->light_colour = now.colour;
    light->light_hue = now.hue;
    light->light_saturation = now.saturation;
  }
  light->light_preset = preset;
  light->light_shape = info->shape;
}

void RestorePreset(Item* light, int frame) {
  const Start start = StartOf(light->light_preset);
  light->light_bright = start.bright;
  light->light_reach = start.reach;
  SetAngles(light, start.inner, start.outer);
  light->light_width = light->light_height = start.size;
  light->light_roll = 0;
  light->light_colour = start.colour;
  light->light_hue = start.hue;
  light->light_saturation = start.saturation;
  light->light_shadows = true;
  light->light_mode = LightMode::Everything;
  const float values[kLightValueCount] = {light->light_bright, light->light_reach, static_cast<float>(light->light_colour)};
  for (int i = 0; i < kLightValueCount; ++i) {
    std::vector<LookKey>& keys = LightKeysOf(*light, static_cast<LightValue>(i));
    if (!keys.empty()) SetLookKey(&keys, frame, values[i]);
  }
}

void TakeShape(Item* light, LightShape shape) {
  light->light_preset = LightPreset::None;
  light->light_shape = shape;
}

float InnerAngle(const Item& light) { return light.light_cone * (1.0f - std::clamp(light.light_edge, 0.0f, 1.0f)); }

void SetInnerAngle(Item* light, float degrees) { SetAngles(light, std::max(degrees, kInnerLeast), light->light_cone); }

void SetOuterAngle(Item* light, float degrees) { SetAngles(light, InnerAngle(*light), degrees); }

float OuterAngleMost(const Item& light) {
  return light.light_preset == LightPreset::None || light.light_cone > kPresetConeMost ? kConeMost : kPresetConeMost;
}

float SheetSize(const Item& light) { return std::max(light.light_width, light.light_height); }

void SetSheetSize(Item* light, float metres) {
  const float was = std::max(SheetSize(*light), kSheetLeast);
  const float to = std::clamp(metres, kSheetLeast, kSheetMost);
  light->light_width = std::clamp(light->light_width * to / was, kSheetLeast, kSheetMost);
  light->light_height = std::clamp(light->light_height * to / was, kSheetLeast, kSheetMost);
}

float RangeMost(const Item& light) { return IsStudioLight(light) ? kStudioReachMost : kLightReachMost; }
float RangeShare(const Item& light, float metres) { return std::clamp(metres / RangeMost(light), 0.0f, 1.0f); }
float RangeMetres(const Item& light, float share) {
  return std::clamp(share * RangeMost(light), kLightReachLeast, RangeMost(light));
}

HueSat HueSatOf(uint32_t rgb) {
  const float r = static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, g = static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
              b = static_cast<float>(rgb & 0xFF) / 255.0f;
  const float most = std::max({r, g, b}), least = std::min({r, g, b}), span = most - least;
  HueSat out{0, most > 0 ? span / most : 0, most};
  if (span <= 0) return out;
  const float sixth = most == r ? (g - b) / span : most == g ? (b - r) / span + 2 : (r - g) / span + 4;
  out.hue = sixth < 0 ? (sixth + 6) * 60 : sixth * 60;
  return out;
}

uint32_t ColourOf(const HueSat& colour) {
  const float turned = std::fmod(std::fmod(colour.hue, 360.0f) + 360.0f, 360.0f) / 60.0f;
  const float s = std::clamp(colour.saturation, 0.0f, 1.0f), v = std::clamp(colour.value, 0.0f, 1.0f);
  const auto part = [&](float n) {
    const float k = std::fmod(n + turned, 6.0f);
    return static_cast<uint32_t>(std::lround((v - v * s * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f)) * 255.0f));
  };
  return part(5) << 16 | part(3) << 8 | part(1);
}

HueSat LightHueSat(const Item& light, uint32_t rgb) {
  HueSat now = HueSatOf(rgb & 0xFFFFFFu);
  if (light.light_hue < 0) return now;
  const HueSat chosen{light.light_hue, light.light_saturation, now.value};
  return ColourOf(chosen) == (rgb & 0xFFFFFFu) ? chosen : now;
}

uint32_t ChooseHueSat(Item* light, uint32_t rgb, float hue, float saturation) {
  // A black has no hue to show: it becomes as bright as a new light's colour.
  const float value = HueSatOf(rgb).value;
  light->light_hue = std::clamp(hue, 0.0f, 360.0f);
  light->light_saturation = std::clamp(saturation, 0.0f, 1.0f);
  return ColourOf({light->light_hue, light->light_saturation, value > 0 ? value : 1.0f});
}

void NewPresetPlace(const CameraView& view, float position[3], float* yaw, float* pitch) {
  constexpr float kAway = 2.6f, kLitAway = 4.5f;   // metres
  float origin[3], side[3], ahead[3], to[3];
  RayThrough(view, 1.0f, 0.24f, 0.27f, origin, side);
  RayThrough(view, 1.0f, 0.5f, 0.5f, origin, ahead);
  for (int i = 0; i < 3; ++i) position[i] = origin[i] + side[i] * kAway;
  for (int i = 0; i < 3; ++i) to[i] = origin[i] + ahead[i] * kLitAway - position[i];
  *yaw = std::atan2(-to[0], -to[2]);
  *pitch = std::atan2(to[1], std::hypot(to[0], to[2]));
}

}  // namespace gta6d
