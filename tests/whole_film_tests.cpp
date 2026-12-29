#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_play.h"
#include "core/camera_moves.h"
#include "core/day_time.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/layer_people.h"
#include "core/light_place.h"
#include "core/performance.h"
#include "core/scene_props.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr const char* kFile = "0123456789abcdef";
constexpr const char* kSeatFile = "fedcba9876543210";
constexpr int kWalker = 2, kCar = 3, kDriver = 4, kPasser = 5, kFollows = 6, kPoints = 7, kPlain = 8, kTable = 9, kLamp = 10;

Item Of(int id, ItemKind kind, const char* name) {
  Item item;
  item.id = id;
  item.kind = kind;
  item.name = name;
  return item;
}

Walk TakeFrom(int start, float seconds, const char* file, float from) {
  Walk walk;
  walk.start = start;
  for (int i = 0; i <= 4; ++i) {
    BodyKey key;
    key.seconds = seconds * static_cast<float>(i) / 4;
    key.place = {static_cast<float>(i), 0.0f, 2.0f * static_cast<float>(i)};
    key.heading = 0.25f * static_cast<float>(i);
    walk.take.push_back(key);
    walk.points.push_back(key.place);
  }
  walk.body.file = file;
  walk.body.from = from;
  return walk;
}

LookKey At(int frame, float value) {
  LookKey key;
  key.frame = frame;
  key.value = value;
  return key;
}

// Something of everything a film can have: a camera, recorded people on foot and in a car, a passer-by, lights that go with
// them, props, overlays, keys of the time of day and of the LUT.
Film Everything() {
  Film film;
  film.title = "Everything";
  film.fps = kFps;
  film.world.hour = 17.5f;
  film.world.clock_runs = 0;
  film.look.kept = true;
  film.look.set["contrast"] = 12;
  film.look.lut = "warm.cube";
  Shot shot;
  shot.id = 100;
  shot.name = "Scene";
  shot.length = 600;
  shot.hour_keys = {At(0, 22.0f), At(300, 1.0f), At(599, 6.0f)};   // through midnight
  for (LookKey& key : shot.hour_keys) key.ease = KeyEase::Linear;
  shot.lut_keys = {At(0, 100.0f), At(400, 20.0f)};

  Item camera = Of(1, ItemKind::Camera, "Camera 1");
  shot.items.push_back(camera);

  Item walker = Of(kWalker, ItemKind::Actor, "Walker");
  walker.kit = "a_m_test";
  walker.marked = true;
  walker.walks = {TakeFrom(60, 8.0f, kFile, 1.5f)};
  walker.walks[0].body.track = 3;
  shot.items.push_back(walker);

  Item car = Of(kCar, ItemKind::Vehicle, "Car");
  car.kit = "testcar";
  car.marked = true;
  car.position[0] = 5;
  shot.items.push_back(car);

  Item driver = Of(kDriver, ItemKind::Actor, "Driver");
  driver.kit = "a_f_test";
  driver.marked = true;
  driver.rides = kCar;
  driver.rides_from = 30;
  driver.rides_until = 500;
  driver.seat_body.file = kSeatFile;
  driver.seat_body.on = false;
  driver.seat_body_at = 30;
  shot.items.push_back(driver);

  Item passer = Of(kPasser, ItemKind::Actor, "Passer-by");
  passer.kit = "a_m_passer";
  passer.marked = true;
  passer.passing = true;
  passer.walks = {TakeFrom(0, 1.0f, kFile, 0.0f)};
  shot.items.push_back(passer);

  Item follows = Of(kFollows, ItemKind::Light, "Goes with the passer-by");
  follows.light = LightKind::Own;
  follows.marked = true;
  follows.light_follow = kPasser;
  follows.light_target = kWalker;
  follows.light_shape = LightShape::Spot;
  follows.light_offset[1] = 2.5f;
  follows.position[0] = 9;
  shot.items.push_back(follows);

  Item points = Of(kPoints, ItemKind::Light, "Goes with the car");
  points.light = LightKind::Own;
  points.marked = true;
  points.light_follow = kCar;
  points.light_turns = false;
  points.light_shape = LightShape::Soft;
  points.light_width = 2;
  points.light_shadows = false;
  points.light_bright_keys = {At(0, 0.0f), At(120, 1.0f)};
  shot.items.push_back(points);

  Item plain = Of(kPlain, ItemKind::Light, "Light");
  plain.light = LightKind::Own;
  plain.marked = true;
  shot.items.push_back(plain);

  Item table = Of(kTable, ItemKind::Prop, "Table");
  table.kit = "prop_test_table";
  table.marked = true;
  table.position[2] = 4;
  table.tilt[0] = 10;
  table.solid = false;
  table.screen_movie = "file:stage loop.bk2";
  table.screen_brightness = 12.5f;
  shot.items.push_back(table);
  Item lamp = Of(kLamp, ItemKind::Prop, "Lamp");
  lamp.kit = "prop_test_lamp";
  lamp.marked = true;
  lamp.hidden = true;
  shot.items.push_back(lamp);

  Overlay burn = NewOverlay(shot, kFps, ReadyOverlays(OverlayKind::FilmBurn).first[1].look, 2.5f, 150);
  burn.ready = ReadyOverlays(OverlayKind::FilmBurn).first[1].id;
  burn.amount_keys = {At(150, 0.0f), At(200, 100.0f), At(299, 30.0f)};
  burn.mirror_y = true;
  AddOverlay(&shot, burn);
  AddOverlay(&shot, NewOverlay(shot, kFps, ReadyOverlays(OverlayKind::Dust).first->look, 0, 0));
  film.shots.push_back(shot);
  return film;
}

bool SameLayers(const OverlayLayers& a, const OverlayLayers& b) {
  if (a.count != b.count) return false;
  for (int i = 0; i < a.count; ++i) {
    for (int f = 0; f < 32; ++f) {
      if (std::fabs(a.layer[i][f] - b.layer[i][f]) > 1e-4f) return false;
    }
  }
  return true;
}

const Item* Find(const Shot& shot, int id) {
  for (const Item& item : shot.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

Film Read(const std::string& text) {
  Film film;
  std::string error;
  CHECK(FilmFromText(text, &film, &error));
  CHECK(error.empty());
  return film;
}

void TestSavedOpenedAndSavedAgain() {
  const std::string text = FilmToText(Everything());
  const Film read = Read(text);
  CHECK(FilmToText(read) == text);
  const Shot& shot = read.shots[0];
  CHECK(shot.items.size() == 10 && shot.hour_keys.size() == 3 && shot.lut_keys.size() == 2);
  CHECK(read.look.lut == "warm.cube" && read.world.hour == 17.5f);
  CHECK(Find(shot, kWalker)->walks[0].body.file == kFile && Find(shot, kWalker)->walks[0].body.track == 3);
  CHECK(Find(shot, kDriver)->seat_body.file == kSeatFile && !Find(shot, kDriver)->seat_body.on);
  CHECK(Find(shot, kFollows)->light_follow == kPasser && Find(shot, kFollows)->light_target == kWalker);
  CHECK(Find(shot, kPoints)->light_shape == LightShape::Soft && !Find(shot, kPoints)->light_turns);
  CHECK(Find(shot, kTable)->tilt[0] == 10 && !Find(shot, kTable)->solid && Find(shot, kLamp)->hidden);
  CHECK(Find(shot, kTable)->screen_movie == "file:stage loop.bk2" && Find(shot, kTable)->screen_brightness == 12.5f);
  CHECK(Find(shot, kLamp)->screen_movie.empty() && Find(shot, kLamp)->screen_brightness == 1.0f);
  CHECK(MovementFilesOf(read).size() == 2);
  CHECK(shot.overlays.size() == 2 && shot.overlays[0].amount_keys.size() == 3 && shot.overlays[0].mirror_y && shot.overlays[1].to_end);
  for (const double frame : {0.0, 160.25, 250.0, 599.0}) {
    CHECK(SameLayers(OverlayLayersAt(shot, frame, kFps, 0), OverlayLayersAt(Everything().shots[0], frame, kFps, 0)));
  }
}

void TestTrimmed() {
  Film film = Everything();
  const Shot before = film.shots[0];
  float hour_then = 0;
  CHECK(SampleHour(before.hour_keys, 180, &hour_then));
  CHECK(TrimShot(&film.shots[0], 180, 479, kFps, MeasuredGaits()));
  const Shot& shot = film.shots[0];
  CHECK(shot.length == 300);
  for (const double frame : {0.0, 60.0, 119.0, 120.0, 299.0}) {
    float was = 0, is = 0;
    CHECK(SampleHour(before.hour_keys, frame + 180, &was) && SampleHour(shot.hour_keys, frame, &is));
    CHECK(HoursApart(was, is) < 0.01f);
  }
  // Of an overlay cut in two by the trim the rest goes on as it was, and one to the end still ends there.
  CHECK(shot.overlays.size() == 2 && shot.overlays[0].first == 0 && shot.overlays[0].length == 120 && shot.overlays[0].skip == 30);
  CHECK(shot.overlays[1].to_end && shot.overlays[1].length == 300 && !KeepClipsToTheEnd(&film.shots[0]));
  for (const int key : {200, 299}) {
    OverlayLayers now = OverlayLayersAt(shot, key - 180, kFps, 0), then = OverlayLayersAt(before, key, kFps, 0);
    now.layer[1][3] = then.layer[1][3] = 0;   // how far through it is: the one to the end has a nearer end
    CHECK(SameLayers(now, then));
  }
  // The recorded movement goes on where the takes do.
  const Item* walker = Find(shot, kWalker);
  CHECK(walker && walker->walks.size() == 1 && walker->walks[0].start == 0);
  CHECK(std::fabs(walker->walks[0].body.from - 3.5f) < 1e-4f && walker->walks[0].body.track == 3);
  const Item* driver = Find(shot, kDriver);
  CHECK(driver && driver->rides == kCar && driver->rides_from == 0 && driver->rides_until == 320);
  CHECK(driver->seat_body_at == 0 && std::fabs(driver->seat_body.from - 2.5f) < 1e-4f && !driver->seat_body.on);
  // Props and lights stand as they did; a light whose passer-by is gone stays where it is put by itself.
  CHECK(Find(shot, kTable) && Find(shot, kTable)->tilt[0] == 10 && Find(shot, kTable)->position[2] == 4 && Find(shot, kLamp));
  CHECK(!Find(shot, kPasser));
  const Item* alone = Find(shot, kFollows);
  PlanSource source;
  source.fps = kFps;
  const LightAim aim = LightAimAt(shot, *alone, 10, source);
  CHECK(!aim.with && aim.position[0] == 9);
  CHECK(Find(shot, kPoints)->light_follow == kCar && Find(shot, kPoints)->light_bright_keys.size() == 1);

  // Opened again it is the same film: what named the one who is gone names nobody, and shines as it did.
  const std::string text = FilmToText(film);
  const Film again = Read(text);
  const LightAim after = LightAimAt(again.shots[0], *Find(again.shots[0], kFollows), 10, source);
  CHECK(after.position[0] == aim.position[0] && after.yaw == aim.yaw && after.pitch == aim.pitch);
  CHECK(FilmToText(Read(FilmToText(again))) == FilmToText(again));
}

void TestUndoAcrossEverything() {
  Document doc(Everything());
  std::vector<std::string> steps{FilmToText(doc.film())};
  std::vector<std::function<void()>> edits;
  edits.push_back([&] {   // a light dragged
    for (int i = 0; i < 5; ++i) doc.EditItem(kPlain, "Move light", "drag-light")->position[0] = static_cast<float>(i);
    doc.EndGesture();
  });
  edits.push_back([&] {   // a prop carried, a light's value changed while it is, and the prop put down
    const int id = doc.AddItem(ItemKind::Prop, "Chair", "place-prop", false);
    doc.EditItem(id, "Add prop", "place-prop")->kit = "prop_test_chair";
    doc.EditItem(id, "Add prop", "place-prop")->position[0] = 3;
    doc.EndGesture();
  });
  edits.push_back([&] {   // a camera move, changed in its window
    CameraView start;
    start.position[2] = 10;
    ReadyMove move;
    MoveKeys keys;
    std::string error;
    CHECK(MakeReadyMove(start, move, 0, 120, kFps, {}, &keys, &error));
    Item camera = Of(0, ItemKind::Camera, "Push in");
    camera.keys = keys.frames;
    camera.views = keys.views;
    const int id = doc.AddCopy(camera, "Add camera move", "camera-move");
    move.amount *= 2;
    CHECK(MakeReadyMove(start, move, 0, 120, kFps, {}, &keys, &error));
    doc.AmendItem(id, [&](Item* item) {
      item->keys = keys.frames;
      item->views = keys.views;
    });
    doc.EndGesture();
  });
  edits.push_back([&] { doc.SetHour(6.25f, 17.5f, "hour"); doc.EndGesture(); });
  edits.push_back([&] { doc.EditFilm("LUT")->look.lut = "cold.cube"; });
  edits.push_back([&] { CHECK(PlayRealMovement(&doc, kWalker, kFile, false)); doc.EndGesture(); });
  edits.push_back([&] {
    std::vector<LookKey>& hours = doc.EditShot("Hour key")->hour_keys;
    hours.insert(hours.end() - 1, At(450, 3.0f));
  });
  edits.push_back([&] {   // an overlay dragged, one split and one taken away
    for (int i = 0; i < 5; ++i) MoveOverlay(OverlayOf(doc.EditShot("Move overlay", "drag-overlay"), 1), 150 + i);
    doc.EndGesture();
  });
  edits.push_back([&] { CHECK(SplitOverlay(doc.EditShot("Split overlay"), 1, 220) == 3); });
  edits.push_back([&] { CHECK(RemoveOverlay(doc.EditShot("Remove overlay"), 2)); });
  edits.push_back([&] { CHECK(TrimShot(doc.EditShot("Trim"), 60, 500, kFps, MeasuredGaits())); });
  for (const auto& edit : edits) {
    edit();
    steps.push_back(FilmToText(doc.film()));
    CHECK(steps.back() != steps[steps.size() - 2]);
  }
  for (size_t i = steps.size() - 1; i-- > 0;) {
    CHECK(doc.Undo());
    CHECK(FilmToText(doc.film()) == steps[i]);
  }
  CHECK(!doc.CanUndo());
  for (size_t i = 1; i < steps.size(); ++i) {
    CHECK(doc.Redo());
    CHECK(FilmToText(doc.film()) == steps[i]);
  }
  CHECK(!doc.CanRedo());

  // What has no undo of its own (the weather, a value of the Look page) leaves the LUT, the hour and the props of each step.
  FilmWorld world = doc.film().world;
  world.wetness = 0.5f;
  CHECK(doc.SetWorld(world));
  FilmLook look = doc.film().look;
  look.set["contrast"] = 30;
  CHECK(doc.SetLook(look));
  while (doc.Undo()) {}
  CHECK(doc.film().look.lut == "warm.cube" && doc.film().look.set.at("contrast") == 30);
  CHECK(doc.film().world.hour == 17.5f && doc.film().world.wetness == 0.5f);
  CHECK(PropsIn(doc.shot()) == 2);
}

// Whom a still's layers cut out of all that: people and vehicles, never a prop or a light.
void TestCutOutOfAStill() {
  Shot shot = Everything().shots[0];
  const auto at = [&](double frame, const std::vector<int>& who) { return CutOutAt(shot, who, frame, kFps, GaitTable{}); };
  CHECK(at(30, {}) == (std::set<int>{kWalker, kCar, kDriver, kPasser}));
  CHECK(at(200, {}) == (std::set<int>{kWalker, kCar, kDriver}));   // the passer-by's take is over
  // The car takes its driver with it while he sits in it, whether he moves as recorded there or not.
  CHECK(at(200, {kCar}) == (std::set<int>{kCar, kDriver}));
  CHECK(at(10, {kCar}) == std::set<int>{kCar} && at(550, {kCar}) == std::set<int>{kCar});
  CHECK(at(200, {kDriver}) == std::set<int>{kDriver});
  CHECK(at(200, {kTable, kPoints}).empty());
  for (Item& item : shot.items) item.hidden = item.hidden || item.id == kWalker;
  CHECK(at(200, {}) == (std::set<int>{kCar, kDriver}));
}

// A film of version 0.1.0: read, and written with nothing of the later fields in it.
void TestAFilmFromBefore() {
  Film film = Everything();
  film.look.lut.clear();
  Shot& shot = film.shots[0];
  shot.hour_keys.clear();
  shot.lut_keys.clear();
  shot.overlays.clear();
  std::vector<Item> items;
  for (Item item : shot.items) {
    if (item.kind == ItemKind::Prop) continue;
    item.seat_body = {};
    item.seat_body_at = 0;
    for (Walk& walk : item.walks) walk.body = {};
    item.light_follow = item.light_target = 0;
    item.light_shape = LightShape::Point;
    items.push_back(item);
  }
  shot.items = items;
  std::string text = FilmToText(film);
  for (const char* later : {"hour", "lut", "movement", "follows", "shape", "shines", "tilt", "solid", "offset", "prop", "overlay",
                            "screen_movie", "screen_brightness"}) {
    const bool world_hour = std::string(later) == "hour";   // the World page's, as 0.1.0 has it
    CHECK(world_hour || text.find(later) == std::string::npos);
  }
  const std::string now = "\"features\": 9", then = "\"features\": 4";
  CHECK(text.find(now) != std::string::npos);
  if (text.find(now) == std::string::npos) return;
  std::string old = text;
  old.replace(old.find(now), now.size(), then);
  bool newer = true;
  Film read;
  std::string error;
  CHECK(FilmFromText(old, &read, &error, nullptr, &newer) && !newer);
  CHECK(FilmToText(read) == text);
}

}  // namespace

int main() {
  TestSavedOpenedAndSavedAgain();
  TestTrimmed();
  TestUndoAcrossEverything();
  TestCutOutOfAStill();
  TestAFilmFromBefore();
  return test::Finish("whole_film_tests");
}
