#include "core/light_track.h"

#include <string>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/own_light.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

namespace {

Item Lamp(std::vector<int> keys, std::vector<uint8_t> switches) {
  Item light;
  light.id = 7;
  light.kind = ItemKind::Light;
  light.keys = std::move(keys);
  light.switches = std::move(switches);
  return light;
}

// Before its first key a light is as the level has it: the film asks nothing of it.
void BeforeItsFirstKeyALightIsTheLevels() {
  const Item light = Lamp({30, 90}, {0, 1});
  CHECK_EQ(LightAt(light, 0), kLightAsTheLevelHasIt);
  CHECK_EQ(LightAt(light, 29), kLightAsTheLevelHasIt);
}

// From a key on, the light is as that key says, until the next key.
void FromAKeyOnALightIsAsItSays() {
  const Item light = Lamp({30, 90}, {0, 1});
  CHECK_EQ(LightAt(light, 30), 0);
  CHECK_EQ(LightAt(light, 89), 0);
  CHECK_EQ(LightAt(light, 90), 1);
  CHECK_EQ(LightAt(light, 100000), 1);
}

// A light with no keys, and anything that is no light, are always the level's.
void NoKeysOrNoLightIsTheLevels() {
  CHECK_EQ(LightAt(Lamp({}, {}), 50), kLightAsTheLevelHasIt);
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.keys = {0};
  CHECK_EQ(LightAt(camera, 10), kLightAsTheLevelHasIt);
}

// A key whose switch was lost (a file with fewer switches than keys) reads as on: the light shows.
void AKeyWithoutASwitchIsOn() {
  const Item light = Lamp({10, 20}, {0});
  CHECK_EQ(LightAt(light, 15), 0);
  CHECK_EQ(LightAt(light, 25), 1);
}

// Kinds have names for files and commands, and titles for the editor.
void KindsHaveNamesAndTitles() {
  for (const LightKind kind :
       {LightKind::Lamp, LightKind::Spot, LightKind::Sphere, LightKind::Panel, LightKind::Tube, LightKind::Own}) {
    LightKind back = LightKind::Tube;
    CHECK(LightKindFromName(LightKindName(kind), &back));
    CHECK(back == kind);
    CHECK(std::string(LightKindTitle(kind)).size() > 3);
  }
  LightKind none = LightKind::Spot;
  CHECK(!LightKindFromName("torch", &none));
  CHECK(none == LightKind::Spot);
}

// Keying a light at the playhead: a new key, or the key there switched; one undo step each.
void KeyingALightAtThePlayhead() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Light, "Lamp 1");
  doc.SetPlayhead(30);
  CHECK(doc.KeyLight(id, false));
  doc.SetPlayhead(90);
  CHECK(doc.KeyLight(id, true));
  doc.SetPlayhead(30);
  CHECK(doc.KeyLight(id, true));   // switches the key that is there
  const Item* light = doc.selected();
  CHECK(light && light->keys == std::vector<int>({30, 90}));
  CHECK(light && light->switches == std::vector<uint8_t>({1, 1}));
  CHECK(!doc.KeyLight(id, true));   // already so: nothing to do, no undo step
  CHECK(doc.Undo());
  light = doc.selected();
  CHECK(light && light->switches == std::vector<uint8_t>({0, 1}));
  // Only a light takes them.
  const int camera = doc.AddItem(ItemKind::Camera, "Camera 2");
  CHECK(!doc.KeyLight(camera, true));
}

// On at the playhead shines there also when the light is off for the whole film, in one step of undo.
void KeyingAHiddenLightShowsIt() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Light, "Light 1");
  Item* light = doc.EditItem(id, "Hide light");
  light->light = LightKind::Own;
  light->hidden = true;
  doc.SetPlayhead(30);
  CHECK(!OwnLightOn(*doc.selected(), 30));
  CHECK(doc.KeyLight(id, true));
  const Item* shown = doc.selected();
  CHECK(OwnLightOn(*shown, 30) && OwnLightOn(*shown, 90) && !OwnLightOn(*shown, 29) && !OwnLightOn(*shown, 0));
  CHECK(shown->keys == std::vector<int>({0, 30}) && shown->switches == std::vector<uint8_t>({0, 1}));
  CHECK(doc.Undo() && doc.selected()->hidden && doc.selected()->keys.empty());
  // At the start it needs no key before it; with keys of its own it follows those again.
  doc.SetPlayhead(0);
  CHECK(doc.KeyLight(id, true) && doc.selected()->keys == std::vector<int>({0}) && OwnLightOn(*doc.selected(), 0));
  doc.EditItem(id, "Hide light")->hidden = true;
  CHECK(doc.KeyLight(id, true) && !doc.selected()->hidden && doc.selected()->keys == std::vector<int>({0}));
  CHECK(!doc.KeyLight(id, true));   // on there already
  // Off leaves it hidden, and a light of the level's stays left to the level.
  doc.EditItem(id, "Hide light")->hidden = true;
  CHECK(doc.KeyLight(id, false) && doc.selected()->hidden);
  const int lamp = doc.AddItem(ItemKind::Light, "Lamp 1");
  doc.EditItem(lamp, "Leave light to the level")->hidden = true;
  CHECK(doc.KeyLight(lamp, true) && doc.selected()->hidden && doc.selected()->keys == std::vector<int>({0}));
}

// Moving and removing keys keeps each key's switch with it.
void KeysKeepTheirSwitchesWhenMovedOrRemoved() {
  Document doc(GameFilm());
  const int id = doc.AddItem(ItemKind::Light, "Lamp 1");
  for (const auto& [frame, on] : std::vector<std::pair<int, bool>>{{10, false}, {20, true}, {30, false}}) {
    doc.SetPlayhead(frame);
    doc.KeyLight(id, on);
  }
  CHECK(doc.MoveKey(id, 10, 25));   // the off key now sits between the on and the last off
  const Item* light = doc.selected();
  CHECK(light && light->keys == std::vector<int>({20, 25, 30}));
  CHECK(light && light->switches == std::vector<uint8_t>({1, 0, 0}));
  CHECK(doc.MoveKeys(id, {20, 25}, 30) == 30);
  light = doc.selected();
  CHECK(light && light->keys == std::vector<int>({30, 50, 55}));
  CHECK(light && light->switches == std::vector<uint8_t>({0, 1, 0}));
  CHECK(doc.RemoveKeys(id, {50}) == 1);
  light = doc.selected();
  CHECK(light && light->switches == std::vector<uint8_t>({0, 0}));
  CHECK(doc.RemoveKey(id, 30));
  light = doc.selected();
  CHECK(light && light->keys == std::vector<int>({55}));
  CHECK(light && light->switches == std::vector<uint8_t>({0}));
}

// A light is saved with the film and read back: its kind, its place, its keys and their switches.
void ALightIsSavedWithTheFilm() {
  Film film = GameFilm();
  Item light;
  light.id = 9;
  light.kind = ItemKind::Light;
  light.name = "Lamp over the door";
  light.light = LightKind::Sphere;
  light.position[0] = -951.0f;
  light.position[1] = 201.6f;
  light.position[2] = 171.8f;
  light.keys = {30, 90};
  light.switches = {0, 1};
  film.shots[0].items.push_back(light);
  Film back;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &back, &error));
  const Item* read = nullptr;
  for (const Item& item : back.shots[0].items) {
    if (item.kind == ItemKind::Light) read = &item;
  }
  CHECK(read != nullptr);
  if (!read) return;
  CHECK(read->light == LightKind::Sphere);
  CHECK(read->name == "Lamp over the door");
  CHECK(read->position[0] == -951.0f && read->position[2] == 171.8f);
  CHECK(read->keys == std::vector<int>({30, 90}));
  CHECK(read->switches == std::vector<uint8_t>({0, 1}));
}

// A file with fewer switches than keys (or none) reads every key without one as on; switches
// follow their keys when the file has them out of order, and of two keys on one frame the later
// wins with its switch.
void AFileWithMissingOrUnorderedSwitchesReadsSafely() {
  const std::string text = R"({"format": "gta6-director-film", "version": 1, "fps": 60, "shots": [{"id": 1, "length": 600,
    "items": [{"id": 3, "kind": "light", "light": "tube", "keys": [90, 30, 30, 60], "switches": [0, 1, 0]}]}]})";
  Film film;
  std::string error;
  CHECK(FilmFromText(text, &film, &error));
  const Item& light = film.shots[0].items[0];
  CHECK(light.light == LightKind::Tube);
  CHECK(light.keys == std::vector<int>({30, 60, 90}));
  CHECK(light.switches == std::vector<uint8_t>({0, 1, 0}));
  // An unknown kind of light is read as a lamp: the film still opens.
  const std::string odd = R"({"format": "gta6-director-film", "version": 1, "shots": [{"items": [{"kind": "light", "light": "torch", "keys": [5]}]}]})";
  CHECK(FilmFromText(odd, &film, &error));
  CHECK(film.shots[0].items[0].light == LightKind::Lamp);
  CHECK(film.shots[0].items[0].switches == std::vector<uint8_t>({1}));
}

}  // namespace

int main() {
  BeforeItsFirstKeyALightIsTheLevels();
  FromAKeyOnALightIsAsItSays();
  NoKeysOrNoLightIsTheLevels();
  AKeyWithoutASwitchIsOn();
  KindsHaveNamesAndTitles();
  KeyingALightAtThePlayhead();
  KeyingAHiddenLightShowsIt();
  KeysKeepTheirSwitchesWhenMovedOrRemoved();
  ALightIsSavedWithTheFilm();
  AFileWithMissingOrUnorderedSwitchesReadsSafely();
  return test::Finish("light_track_tests");
}
