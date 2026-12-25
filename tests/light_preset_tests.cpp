// The photo mode's six lights as the film has them (core/light_preset.h): what a new one is, what a change of preset keeps,
// its measures and back, colours that do not move by themselves, and films with and without them.

#include "core/light_preset.h"

#include <cmath>
#include <string>

#include "check.h"
#include "core/film_io.h"
#include "core/model_key.h"
#include "core/own_light.h"
#include "core/studio_light.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float within = 0.01f) { return std::abs(a - b) <= within; }

Item NewLight(LightPreset preset) {
  Item light;
  light.id = 1;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.name = "Light";
  TakePreset(&light, preset);
  return light;
}

void TheSixInTheirOrder() {
  const char* names[] = {"Stage Light", "Reflector", "Camera Flash", "Ring Light", "Softbox", "Bulb"};
  const char* titles[] = {"stagelight", "reflector", "cameraflash", "ringlight", "softbox", "bulb"};
  for (int i = 0; i < kLightPresets; ++i) {
    const LightPresetInfo& info = LightPresetAt(i);
    CHECK(std::string(info.name) == names[i] && LightPresetOf(info.preset) == &info);
    CHECK(info.title == Joaat(std::string("photomode_lightpreset_") + titles[i]));
    LightPreset read = LightPreset::None;
    CHECK(LightPresetFromWord(info.word, &read) && read == info.preset);
    CHECK(NextLightPreset(info.preset, 1) == LightPresetAt((i + 1) % kLightPresets).preset);
    CHECK(NextLightPreset(NextLightPreset(info.preset, 1), -1) == info.preset);
  }
  CHECK(LightPresetOf(LightPreset::None) == nullptr && !LightPresetFromWord("lamp", nullptr));
  CHECK(NextLightPreset(LightPreset::None, 1) == LightPreset::Stage && NextLightPreset(LightPreset::None, -1) == LightPreset::Bulb);
}

void WhatANewOneIs() {
  const Item stage = NewLight(LightPreset::Stage);
  CHECK(HasBeam(stage) && !HasSheet(stage) && stage.light_bright == 0.5f && Near(InnerAngle(stage), 20) && stage.light_cone == 60);
  CHECK(Near(RangeShare(stage, stage.light_reach), 0.24f) && Near(stage.light_reach, 12) && IsStudioLight(stage));
  const Item flash = NewLight(LightPreset::Flash);
  CHECK(Near(InnerAngle(flash), 10) && flash.light_cone == 80 && Near(LightHueSat(flash, flash.light_colour).hue, 196));
  const Item sheet = NewLight(LightPreset::Reflector);
  CHECK(HasSheet(sheet) && !HasBeam(sheet) && sheet.light_width == 0.75f && sheet.light_height == 0.75f && HasDirection(sheet));
  const Item bulb = NewLight(LightPreset::Bulb);
  CHECK(!HasBeam(bulb) && !HasSheet(bulb) && !HasDirection(bulb) && IsStudioLight(bulb));
  CHECK(Near(LightHueSat(bulb, bulb.light_colour).saturation, 0.47f) && LightHueSat(bulb, bulb.light_colour).hue == 34);
}

void AnotherPresetKeepsWhatWasChanged() {
  // Nothing changed: all of the new one's own, there and back, also by way of one without a beam.
  Item light = NewLight(LightPreset::Stage);
  TakePreset(&light, LightPreset::Bulb);
  TakePreset(&light, LightPreset::Ring);
  CHECK(Near(InnerAngle(light), 10) && light.light_cone == 80 && light.light_hue == 197);
  TakePreset(&light, LightPreset::Stage);
  CHECK(Near(InnerAngle(light), 20) && light.light_cone == 60 && light.light_colour == NewLight(LightPreset::Stage).light_colour);
  // An intensity, an angle and a colour that were changed.
  light.light_bright = 0.8f;
  SetInnerAngle(&light, 5);
  light.light_colour = ChooseHueSat(&light, light.light_colour, 300, 0.7f);
  light.light_pitch = -12;
  TakePreset(&light, LightPreset::Softbox);
  TakePreset(&light, LightPreset::Flash);
  CHECK(light.light_bright == 0.8f && Near(InnerAngle(light), 5) && light.light_cone == 80 && light.light_pitch == -12);
  CHECK(light.light_hue == 300 && LightHueSat(light, light.light_colour).saturation == 0.7f);
  RestorePreset(&light, 0);
  CHECK(light.light_bright == 0.5f && Near(InnerAngle(light), 10) && light.light_hue == 196 && light.light_pitch == -12);
  CHECK(light.light_bright_keys.empty() && light.light_reach_keys.empty() && light.light_colour_keys.empty());
  // One that changes over the film has them at the frame asked for, and what is keyed elsewhere stays.
  SetLookKey(&light.light_bright_keys, 10, 0.9f);
  SetLookKey(&light.light_colour_keys, 40, static_cast<float>(0xFF0000));
  RestorePreset(&light, 40);
  CHECK(LightBrightAt(light, 40) == 0.5f && LightBrightAt(light, 10) == 0.9f && light.light_bright_keys.size() == 2);
  CHECK(LightColourAt(light, 40) == NewLight(LightPreset::Flash).light_colour && light.light_colour_keys.size() == 1 && light.light_reach_keys.empty());
  // An older light becomes one: a new light's own values where it had those of a new light then.
  Item old;
  old.kind = ItemKind::Light;
  old.light = LightKind::Own;
  old.light_reach = 7;
  TakePreset(&old, LightPreset::Stage);
  CHECK(old.light_bright == 0.5f && old.light_reach == 7 && old.light_cone == 60 && HasBeam(old));
  TakeShape(&old, LightShape::Point);
  CHECK(old.light_preset == LightPreset::None && !IsStudioLight(old) && std::string(LightKindTitle(old)) == "Point light");
}

void TheBeamAndTheSheet() {
  Item light = NewLight(LightPreset::Ring);
  SetOuterAngle(&light, 40);
  CHECK(light.light_cone == 40 && Near(InnerAngle(light), 10));
  SetOuterAngle(&light, 5);   // takes the inner one along
  CHECK(light.light_cone == 5 && Near(InnerAngle(light), 5));
  SetOuterAngle(&light, 90);
  CHECK(light.light_cone == 90 && Near(InnerAngle(light), 5));
  SetInnerAngle(&light, 300);
  CHECK(Near(InnerAngle(light), 90) && light.light_cone == 90);
  SetInnerAngle(&light, 0);
  CHECK(Near(InnerAngle(light), 1));
  CHECK(OuterAngleMost(light) == 90);
  light.light_cone = 120;
  CHECK(OuterAngleMost(light) == kConeMost);
  // A thousand small moves of one do not move the other.
  Item steady = NewLight(LightPreset::Stage);
  for (int i = 0; i < 1000; ++i) SetOuterAngle(&steady, 30.0f + static_cast<float>(i % 60));
  CHECK(Near(InnerAngle(steady), 20, 0.02f));

  Item sheet = NewLight(LightPreset::Softbox);
  sheet.light_width = 2;
  sheet.light_height = 1;
  CHECK(SheetSize(sheet) == 2);
  SetSheetSize(&sheet, 3);
  CHECK(sheet.light_width == 3 && sheet.light_height == 1.5f);
  SetSheetSize(&sheet, 99);
  CHECK(sheet.light_width == kSheetMost && sheet.light_height == 3);
}

void TheRange() {
  const Item light = NewLight(LightPreset::Stage);
  CHECK(RangeMetres(light, 0) == 1 && RangeMetres(light, 1) == 50 && Near(RangeMetres(light, RangeShare(light, 33)), 33));
  Item old;
  old.kind = ItemKind::Light;
  old.light = LightKind::Own;
  CHECK(RangeMetres(old, 1) == 60 && RangeShare(old, 60) == 1);
  old.light_shape = LightShape::Spot;
  CHECK(RangeShare(old, 60) == 1);   // it shines no farther than the game's studio lights do
}

void ColoursDoNotDrift() {
  // Every colour a file may have is the colour its own hue and saturation make.
  int wrong = 0;
  for (uint32_t rgb = 0; rgb <= 0xFFFFFF; rgb += 997) wrong += ColourOf(HueSatOf(rgb)) != rgb;
  CHECK(wrong == 0);
  CHECK(ColourOf({0, 1, 1}) == 0xFF0000 && ColourOf({360, 1, 1}) == 0xFF0000 && ColourOf({120, 1, 1}) == 0x00FF00 && ColourOf({240, 1, 1}) == 0x0000FF);
  // What was chosen is what is shown, on a white too, for as long as the colour is the one it made.
  Item light = NewLight(LightPreset::Stage);
  light.light_colour = ChooseHueSat(&light, light.light_colour, 211, 0);
  CHECK(light.light_colour == 0xFFFFFF && LightHueSat(light, light.light_colour).hue == 211);
  light.light_colour = ChooseHueSat(&light, light.light_colour, 211, 0.03f);
  const HueSat now = LightHueSat(light, light.light_colour);
  CHECK(now.hue == 211 && now.saturation == 0.03f);
  light.light_colour = 0xFF3B30;
  CHECK(LightHueSat(light, light.light_colour).hue < 10 && LightHueSat(light, light.light_colour).saturation > 0.8f);
  // A darker colour stays as dark while its hue goes round.
  light.light_colour = ChooseHueSat(&light, 0x3CD35A, 200, 0.5f);
  CHECK(Near(HueSatOf(light.light_colour).value, 0xD3 / 255.0f));
  CHECK(ChooseHueSat(&light, 0x000000, 0, 1) == 0xFF0000);
}

void InTheFile() {
  Film film;
  film.shots.resize(1);
  film.shots[0].items.push_back(NewLight(LightPreset::Reflector));
  Item& light = film.shots[0].items[0];
  light.light_roll = 35;
  light.light_mode = LightMode::Surroundings;
  light.light_colour = ChooseHueSat(&light, light.light_colour, 90, 0);
  film.shots[0].items.push_back(NewLight(LightPreset::Bulb));
  film.shots[0].items[1].id = 2;
  Film back;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &back, &error));
  Film again;
  CHECK(FilmFromText(FilmToText(back), &again, &error) && FilmToText(again) == FilmToText(back));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 2);
  if (back.shots.empty() || back.shots[0].items.size() != 2) return;
  const Item& read = back.shots[0].items[0];
  CHECK(read.light_preset == LightPreset::Reflector && HasSheet(read) && read.light_roll == 35 && read.light_hue == 90 && read.light_saturation == 0);
  CHECK(read.light_mode == LightMode::Surroundings && back.shots[0].items[1].light_mode == LightMode::Everything);
  // A bulb keeps what it is as another preset.
  Item bulb = back.shots[0].items[1];
  TakePreset(&bulb, LightPreset::Stage);
  CHECK(Near(InnerAngle(bulb), 20) && bulb.light_cone == 60);

  // Another version's preset is the shape it says, and a film without presets has none.
  std::string text = FilmToText(film);
  for (size_t at = 0; (at = text.find("\"reflector\"")) != std::string::npos;) text.replace(at, 11, "\"laser\"");
  CHECK(FilmFromText(text, &back, &error) && back.shots[0].items[0].light_preset == LightPreset::None && HasSheet(back.shots[0].items[0]));
  Item old;
  old.id = 3;
  old.kind = ItemKind::Light;
  old.light = LightKind::Own;
  old.light_shape = LightShape::Spot;
  film.shots[0].items = {old};
  const std::string plain = FilmToText(film);
  for (const char* name : {"\"preset\"", "\"hue\"", "\"saturation\"", "\"rotate\""}) CHECK(plain.find(name) == std::string::npos);
  CHECK(FilmFromText(plain, &back, &error) && back.shots[0].items[0].light_preset == LightPreset::None);
  CHECK(back.shots[0].items[0].light_cone == 50 && back.shots[0].items[0].light_bright == 0.3f && back.shots[0].items[0].light_hue < 0);
}

void ANewOneIsInThePicture() {
  for (const float fov : {8.0f, 30.0f, 55.0f, 110.0f}) {
    CameraView view;
    view.position[0] = 100;
    view.position[1] = 30;
    view.yaw = 2.1f;
    view.pitch = -0.3f;
    view.fov = fov;
    float at[3], yaw = 0, pitch = 0;
    NewPresetPlace(view, at, &yaw, &pitch);
    float uv[2] = {-1, -1};
    CHECK(PictureOf(view, 16.0f / 9.0f, at, &uv[0], &uv[1]) && uv[0] > 0.1f && uv[0] < 0.5f && uv[1] > 0.1f && uv[1] < 0.5f);
    // It shines at what is in the middle.
    float ahead[3], origin[3], to[3] = {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
    RayThrough(view, 1, 0.5f, 0.5f, origin, ahead);
    float along = 0, off = 0;
    for (int i = 0; i < 3; ++i) along += (origin[i] + ahead[i] * 4.5f - at[i]) * to[i];
    for (int i = 0; i < 3; ++i) off += std::abs(at[i] + to[i] * along - origin[i] - ahead[i] * 4.5f);
    CHECK(along > 1 && off < 0.01f);
  }
}

}  // namespace

int main() {
  TheSixInTheirOrder();
  WhatANewOneIs();
  AnotherPresetKeepsWhatWasChanged();
  TheBeamAndTheSheet();
  TheRange();
  ColoursDoNotDrift();
  InTheFile();
  ANewOneIsInThePicture();
  return test::Finish("light_preset_tests");
}
