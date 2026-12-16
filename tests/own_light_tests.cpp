#include "core/own_light.h"

#include <cmath>
#include <string>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"

// The film's own lights: the city's game
// draws a light where a script asks for one, so the film has lights of its own there.

using namespace gta6d;

namespace {

bool Near(float a, float b, float slack) { return std::fabs(a - b) <= slack; }

Item OwnLight(std::vector<int> keys, std::vector<uint8_t> switches) {
  Item light;
  light.id = 7;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.keys = std::move(keys);
  light.switches = std::move(switches);
  return light;
}

CameraView View(float yaw, float pitch) {
  CameraView view;
  view.position[0] = -1780.5f;
  view.position[1] = 7.5f;
  view.position[2] = 1900.5f;
  view.yaw = yaw;
  view.pitch = pitch;
  view.fov = 50.0f;
  return view;
}

// Nothing in the level says what a light of the film's own is before its first key: it is on.
void ItIsOnWhereNoKeySaysOtherwise() {
  CHECK(OwnLightOn(OwnLight({}, {}), 0));
  CHECK(OwnLightOn(OwnLight({}, {}), 5000));
  const Item keyed = OwnLight({120, 300}, {0, 1});
  CHECK(OwnLightOn(keyed, 0));
  CHECK(OwnLightOn(keyed, 119));
  CHECK(!OwnLightOn(keyed, 120));
  CHECK(!OwnLightOn(keyed, 299));
  CHECK(OwnLightOn(keyed, 300));
}

// Hidden on its track it lights nothing; and one of the level's lamps is never the film's to draw.
void HiddenOrTheLevelsItIsNotDrawn() {
  Item hidden = OwnLight({}, {});
  hidden.hidden = true;
  CHECK(!OwnLightOn(hidden, 10));
  Item lamp = OwnLight({0}, {1});
  lamp.light = LightKind::Lamp;
  CHECK(!OwnLightOn(lamp, 10));
  Item camera = OwnLight({}, {});
  camera.kind = ItemKind::Camera;
  CHECK(!OwnLightOn(camera, 10));
}

// How bright the film has it, in the game's measure: from a glow at night to
// what shows by day, each step as much again as the one before.
void BrightnessIsTheGamesMeasureByEqualSteps() {
  CHECK(Near(LightPower(0.0f), 30.0f, 0.01f));
  CHECK(Near(LightPower(1.0f), 300000.0f, 50.0f));
  CHECK(Near(LightPower(0.5f), 3000.0f, 1.0f));
  CHECK(LightPower(0.3f) > 400.0f && LightPower(0.3f) < 550.0f);   // a new light: a person at night
  CHECK(LightPower(-2.0f) == LightPower(0.0f));
  CHECK(LightPower(7.0f) == LightPower(1.0f));
  for (float bright = 0.0f; bright < 0.95f; bright += 0.1f) {
    CHECK(Near(LightPower(bright + 0.1f) / LightPower(bright), 2.512f, 0.01f));
    CHECK(Near(LightBrightOfPower(LightPower(bright)), bright, 0.001f));
  }
  CHECK(LightBrightOfPower(0.0f) == 0.0f);
  CHECK(LightBrightOfPower(1e9f) == 1.0f);
}

// A colour is one of the row's by its name, or six hex digits; anything else leaves it as it was.
void AColourByItsNameOrItsDigits() {
  uint32_t rgb = 0x123456;
  CHECK(LightColourFromText("warm", &rgb) && rgb == 0xFFD6A5);
  CHECK(LightColourFromText("Red", &rgb) && rgb == 0xFF3B30);
  CHECK(LightColourFromText("#2f6bff", &rgb) && rgb == 0x2F6BFF);
  CHECK(LightColourFromText("00FF80", &rgb) && rgb == 0x00FF80);
  for (const char* bad : {"", "#", "mauve", "12345", "1234567", "GG0000", "#12345Z"}) {
    uint32_t kept = 0xABCDEF;
    CHECK(!LightColourFromText(bad, &kept));
    CHECK(kept == 0xABCDEF);
  }
  for (const LightColour& colour : kLightColours) {
    uint32_t back = 0;
    CHECK(LightColourFromText(colour.name, &back) && back == colour.rgb);
  }
  CHECK(kLightColourCount == 8);
  CHECK(Item{}.light_colour == 0xFFD6A5);   // a new light is the row's Warm
}

// A new light is in the middle of the picture, three and a half metres in front of the camera,
// whichever way the camera looks.
void ANewLightIsInFrontOfTheCamera() {
  for (const float yaw : {0.0f, 1.2f, 3.14159f, -2.0f}) {
    for (const float pitch : {0.0f, -0.42f, 0.5f}) {
      const CameraView view = View(yaw, pitch);
      float at[3];
      NewLightPlace(view, at);
      const float dx = at[0] - view.position[0], dy = at[1] - view.position[1], dz = at[2] - view.position[2];
      CHECK(Near(std::sqrt(dx * dx + dy * dy + dz * dz), kNewLightMetres, 0.001f));
      float u = 0, v = 0;
      CHECK(PictureOf(view, 1.6f, at, &u, &v));
      CHECK(Near(u, 0.5f, 0.001f) && Near(v, 0.5f, 0.001f));
    }
  }
}

// Dragged in the picture, a light is under the pointer and as far in front of the camera as it was.
void ADraggedLightStaysAsFarInFront() {
  const CameraView view = View(3.14159f, -0.42f);
  const float aspect = 1.6f;
  float from[3];
  NewLightPlace(view, from);
  float origin[3], forward[3];
  RayThrough(view, aspect, 0.5f, 0.5f, origin, forward);
  for (const float u : {0.1f, 0.5f, 0.83f}) {
    for (const float v : {0.2f, 0.5f, 0.9f}) {
      float to[3];
      CHECK(DragLight(view, aspect, u, v, from, to));
      float pu = 0, pv = 0;
      CHECK(PictureOf(view, aspect, to, &pu, &pv));
      CHECK(Near(pu, u, 0.001f) && Near(pv, v, 0.001f));
      float depth = 0;
      for (int i = 0; i < 3; ++i) depth += (to[i] - origin[i]) * forward[i];
      CHECK(Near(depth, kNewLightMetres, 0.002f));
    }
  }
  // Where it was is where a drag that goes nowhere leaves it.
  float same[3];
  CHECK(DragLight(view, aspect, 0.5f, 0.5f, from, same));
  CHECK(Near(same[0], from[0], 0.001f) && Near(same[1], from[1], 0.001f) && Near(same[2], from[2], 0.001f));
  // One behind the camera cannot be dragged: there is no place in the picture for it.
  float behind[3], out[3] = {1, 2, 3};
  for (int i = 0; i < 3; ++i) behind[i] = origin[i] - forward[i] * 2.0f;
  CHECK(!DragLight(view, aspect, 0.5f, 0.5f, behind, out));
  CHECK(out[0] == 1 && out[1] == 2 && out[2] == 3);
}

// What it is like is kept in the film's file, and a file from a hand that wrote too much is read
// within what a light can be.
void ItIsSavedWithTheFilm() {
  Film film = GameFilm();
  Item light = OwnLight({120, 300}, {0, 1});
  light.id = 9;
  light.name = "Light 1";
  light.position[0] = -1780.5f;
  light.position[1] = 5.5f;
  light.position[2] = 1909.0f;
  light.light_colour = 0x2F6BFF;
  light.light_bright = 0.62f;
  light.light_reach = 24.5f;
  film.shots[0].items.push_back(light);
  const std::string text = FilmToText(film);
  CHECK(text.find("\"own\"") != std::string::npos);
  CHECK(text.find("#2F6BFF") != std::string::npos);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error));
  const Item* read = nullptr;
  for (const Item& item : back.shots[0].items) {
    if (item.kind == ItemKind::Light) read = &item;
  }
  CHECK(read != nullptr);
  if (!read) return;
  CHECK(read->light == LightKind::Own);
  CHECK(read->light_colour == 0x2F6BFF);
  CHECK(Near(read->light_bright, 0.62f, 0.0001f));
  CHECK(Near(read->light_reach, 24.5f, 0.0001f));
  CHECK(read->position[0] == -1780.5f && read->position[1] == 5.5f && read->position[2] == 1909.0f);
  CHECK(read->keys == std::vector<int>({120, 300}));
  CHECK(read->switches == std::vector<uint8_t>({0, 1}));

  std::string wild = text;
  const auto put = [&](const std::string& from, const std::string& to) {
    const size_t at = wild.find(from);
    CHECK(at != std::string::npos);
    if (at != std::string::npos) wild.replace(at, from.size(), to);
  };
  put("#2F6BFF", "sky");
  put("24.5", "900");
  Film odd;
  CHECK(FilmFromText(wild, &odd, &error));
  for (const Item& item : odd.shots[0].items) {
    if (item.kind != ItemKind::Light) continue;
    CHECK(item.light_colour == Item{}.light_colour);   // no colour it knows: a new light's
    CHECK(item.light_reach == kLightReachMost);
    CHECK(item.light_bright >= 0.0f && item.light_bright <= 1.0f);
  }
}

// A lamp of the level's in a film says nothing of colour or reach: its file is as it was before.
void ALevelsLampIsWrittenAsBefore() {
  Film film = GameFilm();
  Item lamp = OwnLight({30}, {1});
  lamp.light = LightKind::Lamp;
  film.shots[0].items.push_back(lamp);
  const std::string text = FilmToText(film);
  CHECK(text.find("\"reach\"") == std::string::npos);
  CHECK(text.find("\"bright\"") == std::string::npos);
}

// The first key the timeline's diamond gives one of them is Off: it was on until there.
void ItsFirstKeyByTheDiamondIsOff() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Light, "Light 1");
  if (Item* edit = doc.EditItem(id, "Add light")) edit->light = LightKind::Own;
  doc.SetPlayhead(60);
  CHECK(doc.ToggleKey());
  const Item* light = doc.selected();
  CHECK(light && light->switches == std::vector<uint8_t>({0}));
  CHECK(light && OwnLightOn(*light, 59) && !OwnLightOn(*light, 60));
  doc.SetPlayhead(90);
  CHECK(doc.ToggleKey());
  light = doc.selected();
  CHECK(light && light->switches == std::vector<uint8_t>({0, 1}));
  CHECK(light && OwnLightOn(*light, 90));
}

}  // namespace

int main() {
  ItIsOnWhereNoKeySaysOtherwise();
  HiddenOrTheLevelsItIsNotDrawn();
  BrightnessIsTheGamesMeasureByEqualSteps();
  AColourByItsNameOrItsDigits();
  ANewLightIsInFrontOfTheCamera();
  ADraggedLightStaysAsFarInFront();
  ItIsSavedWithTheFilm();
  ALevelsLampIsWrittenAsBefore();
  ItsFirstKeyByTheDiamondIsOff();
  return test::Finish("own_light_tests");
}
