// The chosen light's lamp in the picture (core/light_lamp.h): in its place, with the parts its kind has, and nothing of it
// thrown across the picture where it is beside, behind or all round the camera.

#include "core/light_lamp.h"

#include <cmath>
#include <initializer_list>

#include "check.h"
#include "core/light_preset.h"

using namespace gta6d;

namespace {

constexpr float kWide = 16.0f / 9.0f;

Item NewLight(LightPreset preset) {
  Item light;
  light.id = 1;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  TakePreset(&light, preset);
  return light;
}
LightAim At(float x, float y, float z, float yaw = 0, float pitch = 0) {
  LightAim aim;
  aim.position[0] = x;
  aim.position[1] = y;
  aim.position[2] = z;
  aim.yaw = yaw;
  aim.pitch = pitch;
  return aim;
}
int Dots(const LampPicture& picture) {
  int count = 0;
  for (const LampLine& line : picture.lines) count += line.dots ? static_cast<int>(line.uv.size() / 2) : 0;
  return count;
}
int Closed(const LampPicture& picture) {
  int count = 0;
  for (const LampLine& line : picture.lines) count += line.closed;
  return count;
}

// Every plate convex and clockwise (a fisheye bends them), every number a place not far beside the picture.
bool Sound(const LampPicture& picture, bool bent = false) {
  bool ok = true;
  const auto near = [&](const std::vector<float>& uv) {
    ok = ok && uv.size() % 2 == 0 && !uv.empty();
    for (const float at : uv) ok = ok && std::isfinite(at) && at > -2.6f && at < 3.6f;
  };
  for (const LampLine& line : picture.lines) {
    near(line.uv);
    ok = ok && line.metre > 0 && std::isfinite(line.metre) && (line.dots || line.uv.size() >= 4);
  }
  for (const LampPlate& plate : picture.plates) {
    near(plate.uv);
    const size_t n = plate.uv.size() / 2;
    ok = ok && n >= 3;
    for (size_t i = 0; ok && !bent && i < n; ++i) {
      const size_t j = (i + 1) % n, k = (i + 2) % n;
      const float turn = (plate.uv[2 * j] - plate.uv[2 * i]) * (plate.uv[2 * k + 1] - plate.uv[2 * j + 1]) -
                         (plate.uv[2 * j + 1] - plate.uv[2 * i + 1]) * (plate.uv[2 * k] - plate.uv[2 * j]);
      ok = ok && turn > -1e-4f;
    }
  }
  return ok;
}

void EachKindHasItsParts() {
  const CameraView view;   // at the origin, along -z
  const LightAim aim = At(0.3f, 0.2f, -3, 0.6f, -0.2f);
  const LampPicture stage = LampInPicture(view, kWide, NewLight(LightPreset::Stage), aim, 0);
  CHECK(Sound(stage) && Dots(stage) >= 14 && Closed(stage) == 5);   // four flaps and the outer circle
  CHECK(stage.plates.size() >= 6 && stage.plates.size() <= 7);      // the flaps and the box's sides that face the camera
  const LampPicture ring = LampInPicture(view, kWide, NewLight(LightPreset::Ring), aim, 0);
  CHECK(Sound(ring) && Dots(ring) > 0 && Closed(ring) == 5 && ring.plates.size() == 64);
  for (const LightPreset preset : {LightPreset::Softbox, LightPreset::Reflector}) {
    const LampPicture sheet = LampInPicture(view, kWide, NewLight(preset), aim, 0);
    CHECK(Sound(sheet) && Dots(sheet) == 0 && !sheet.plates.empty());
  }
  const LampPicture bulb = LampInPicture(view, kWide, NewLight(LightPreset::Bulb), aim, 0);
  CHECK(Sound(bulb) && bulb.lines.size() == 30 && bulb.plates.size() >= 4 && bulb.plates.size() <= 12);
}

void ItIsWhereTheLightIs() {
  const CameraView view;
  const LampPicture picture = LampInPicture(view, kWide, NewLight(LightPreset::Softbox), At(0, 0, -3), 0);
  // The sheet's front, 0.75 m at 3 m, facing away: its width in the picture is what a ruler there would have.
  float least = 1, most = 0;
  for (const LampLine& line : picture.lines) {
    if (line.uv.size() != 4) continue;
    for (size_t i = 0; i < line.uv.size(); i += 2) {
      least = std::min(least, line.uv[i]);
      most = std::max(most, line.uv[i]);
    }
  }
  const float want = 0.75f / (2 * 3 * std::tan(view.fov * 0.00872664626f) * kWide);
  CHECK(std::abs(most - least - want) < 0.002f && std::abs(most + least - 1) < 0.002f);
  CHECK(std::abs(picture.lines[0].metre * 2 * 3 * std::tan(view.fov * 0.00872664626f) - 1) < 0.15f);
  // Far away a lamp is still large enough to see.
  const LampPicture away = LampInPicture(view, kWide, NewLight(LightPreset::Bulb), At(0, 0, -200), 0);
  float low = 1, high = 0;
  for (const LampLine& line : away.lines) {
    for (size_t i = 1; i < line.uv.size(); i += 2) {
      low = std::min(low, line.uv[i]);
      high = std::max(high, line.uv[i]);
    }
  }
  CHECK(high - low > 0.02f && high - low < 0.05f);
}

void BesideBehindAndAllRoundTheCamera() {
  CameraView view;
  for (int i = 0; i < kLightPresets; ++i) {
    const Item light = NewLight(LightPresetAt(i).preset);
    for (const float fisheye : {0.0f, 0.8f}) {
      view.fisheye = fisheye;
      // Behind: nothing of the lamp; what it shines on may still be in front.
      CHECK(LampInPicture(view, kWide, light, At(0, 0, 5), 0).plates.empty());
      // Where the camera is and as it looks: no plate over the picture, the circles in its middle.
      const LampPicture at_us = LampInPicture(view, kWide, light, At(0, 0, 0), 0);
      CHECK(at_us.plates.empty() && Sound(at_us, true) && Dots(at_us) == (HasBeam(light) ? Dots(at_us) : 0));
      if (HasBeam(light)) CHECK(Dots(at_us) >= 14 && Closed(at_us) == 1);
      // Every place close by and every way: always sound.
      int wrong = 0;
      for (float x = -1.2f; x <= 1.2f; x += 0.4f) {
        for (float z = -1.4f; z <= 1.2f; z += 0.4f) {
          for (float yaw = -3; yaw <= 3; yaw += 1.1f) wrong += !Sound(LampInPicture(view, kWide, light, At(x, 0.3f * x + 0.1f, z, yaw, x), 0), fisheye > 0);
        }
      }
      CHECK(wrong == 0);
    }
  }
}

void AWideAndANarrowBeam() {
  const CameraView view;
  Item light = NewLight(LightPreset::Stage);
  for (const float whole : {5.0f, 60.0f, 90.0f, 150.0f}) {
    SetOuterAngle(&light, whole);
    CHECK(Sound(LampInPicture(view, kWide, light, At(0, 0, -4, 1.2f), 0)));
  }
  // One angle for both: one circle, no dots on it.
  light.light_edge = 0;
  CHECK(Dots(LampInPicture(view, kWide, light, At(0, 0, -4, 1.2f), 0)) == 0);
}

}  // namespace

int main() {
  EachKindHasItsParts();
  ItIsWhereTheLightIs();
  BesideBehindAndAllRoundTheCamera();
  AWideAndANarrowBeam();
  return test::Finish("light_lamp_tests");
}
