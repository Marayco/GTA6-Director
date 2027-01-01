// A film as a .gta6film file: written and read back exactly, and the rules the reader holds a file
// to, or puts it right by.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "check.h"
#include "core/act_clips.h"
#include "core/dress_times.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/place_state.h"

using namespace gta6d;

namespace {

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The same float, down to the sign of a zero.
bool Exact(float a, float b) { return a == b && std::signbit(a) == std::signbit(b); }

bool Same(const CameraView& a, const CameraView& b) {
  for (int i = 0; i < 3; ++i) {
    if (!Exact(a.position[i], b.position[i])) return false;
  }
  if (a.anchored != b.anchored || !Exact(a.anchor_heading, b.anchor_heading)) return false;
  for (int i = 0; i < 3; ++i) {
    if (!Exact(a.anchor[i], b.anchor[i])) return false;
  }
  return Exact(a.yaw, b.yaw) && Exact(a.pitch, b.pitch) && Exact(a.roll, b.roll) && Exact(a.fov, b.fov) &&
         a.ease == b.ease;
}

bool Same(const Clip& a, const Clip& b) {
  return a.start == b.start && a.length == b.length && a.label == b.label && Exact(a.speed, b.speed) &&
         a.reverse == b.reverse && a.in == b.in && a.hold == b.hold;
}

bool Same(const Walk& a, const Walk& b) {
  if (a.start != b.start || a.gait != b.gait || a.points.size() != b.points.size()) return false;
  if (!(a.gait_keys == b.gait_keys)) return false;
  if (!Exact(a.curve, b.curve) || !Exact(a.pace, b.pace)) return false;
  if (a.name != b.name || a.take.size() != b.take.size()) return false;
  for (size_t i = 0; i < a.take.size(); ++i) {
    if (!Exact(a.take[i].seconds, b.take[i].seconds) || !Exact(a.take[i].heading, b.take[i].heading)) return false;
    for (size_t k = 0; k < 3; ++k) {
      if (!Exact(a.take[i].place[k], b.take[i].place[k])) return false;
    }
  }
  for (size_t i = 0; i < a.points.size(); ++i) {
    for (size_t k = 0; k < 3; ++k) {
      if (!Exact(a.points[i][k], b.points[i][k])) return false;
    }
  }
  for (size_t k = 0; k < 3; ++k) {
    if (!Exact(a.apart_place[k], b.apart_place[k])) return false;
  }
  return a.apart == b.apart && Exact(a.apart_heading, b.apart_heading);
}

bool Same(const Drive& a, const Drive& b) {
  if (a.start != b.start || a.points.size() != b.points.size() || !Exact(a.curve, b.curve) || !Exact(a.speed, b.speed) ||
      a.rolling_start != b.rolling_start || a.rolling_end != b.rolling_end || a.as_a_car != b.as_a_car) {
    return false;
  }
  if (a.name != b.name || a.take.size() != b.take.size()) return false;
  for (size_t i = 0; i < a.take.size(); ++i) {
    if (!Exact(a.take[i].seconds, b.take[i].seconds) || !Exact(a.take[i].heading, b.take[i].heading)) return false;
    for (size_t k = 0; k < 3; ++k) {
      if (!Exact(a.take[i].place[k], b.take[i].place[k])) return false;
    }
  }
  for (size_t i = 0; i < a.points.size(); ++i) {
    for (size_t k = 0; k < 3; ++k) {
      if (!Exact(a.points[i][k], b.points[i][k])) return false;
    }
  }
  return true;
}

bool Same(const Item& a, const Item& b) {
  if (a.id != b.id || a.kind != b.kind || a.name != b.name || a.detail != b.detail || a.tape != b.tape ||
      a.hidden != b.hidden || a.locked != b.locked || a.keys != b.keys || a.clips.size() != b.clips.size() ||
      a.views.size() != b.views.size() || a.animation != b.animation || a.hud != b.hud || a.kit != b.kit ||
      a.walks.size() != b.walks.size() || a.drives.size() != b.drives.size() || a.rig != b.rig ||
      a.subject != b.subject) {
    return false;
  }
  for (size_t i = 0; i < a.walks.size(); ++i) {
    if (!Same(a.walks[i], b.walks[i])) return false;
  }
  for (size_t i = 0; i < a.drives.size(); ++i) {
    if (!Same(a.drives[i], b.drives[i])) return false;
  }
  for (size_t i = 0; i < a.clips.size(); ++i) {
    if (!Same(a.clips[i], b.clips[i])) return false;
  }
  for (size_t i = 0; i < a.views.size(); ++i) {
    if (!Same(a.views[i], b.views[i])) return false;
  }
  for (int i = 0; i < 3; ++i) {
    if (!Exact(a.position[i], b.position[i])) return false;
  }
  return a.marked == b.marked && Exact(a.heading, b.heading) && a.faced == b.faced && Exact(a.speed, b.speed) && Exact(a.focal_mm, b.focal_mm) &&
         Exact(a.aperture, b.aperture) && Exact(a.focus_m, b.focus_m) && Exact(a.shake, b.shake) &&
         Exact(a.time_of_day, b.time_of_day) && Exact(a.fog, b.fog) && Exact(a.time_scale, b.time_scale);
}

bool Same(const Shot& a, const Shot& b) {
  if (a.id != b.id || a.name != b.name || a.length != b.length || a.note != b.note ||
      a.items.size() != b.items.size()) {
    return false;
  }
  for (size_t i = 0; i < a.items.size(); ++i) {
    if (!Same(a.items[i], b.items[i])) return false;
  }
  return true;
}

bool Same(const Film& a, const Film& b) {
  if (a.title != b.title || a.fps != b.fps || a.shots.size() != b.shots.size()) return false;
  for (size_t i = 0; i < a.shots.size(); ++i) {
    if (!Same(a.shots[i], b.shots[i])) return false;
  }
  return true;
}

CameraView Seen(float x, float y, float z, float yaw, float pitch, float roll, float fov) {
  CameraView view;
  view.position[0] = x;
  view.position[1] = y;
  view.position[2] = z;
  view.yaw = yaw;
  view.pitch = pitch;
  view.roll = roll;
  view.fov = fov;
  return view;
}

Item NewItem(int id, ItemKind kind, const char* name) {
  Item item;
  item.id = id;
  item.kind = kind;
  item.name = name;
  return item;
}

// A film in the form the editor keeps, with something in every field: two shots, the first with a
// camera that has three keys and their views, an actor with clips, a vehicle and the world. The
// floats run from the smallest to the largest a float has, a negative zero among them.
Film Sample() {
  constexpr float kMost = std::numeric_limits<float>::max();
  constexpr float kLeast = std::numeric_limits<float>::denorm_min();
  Film film;
  film.title = "Night \"raid\"\\take 2\n\xC3\xA9t\xC3\xA9";
  film.fps = 30;

  Shot first;
  first.id = 1;
  first.name = "Opening";
  first.length = 240;
  first.note = "Wide, then in.\tSlow.";

  Item camera = NewItem(2, ItemKind::Camera, "A camera");
  camera.detail = "35 mm, dolly back";
  camera.tape = 4;
  camera.locked = true;
  camera.keys = {0, 60, 239};
  camera.views = {Seen(0.1f, 1.62f, -3.75f, 0.5f, -0.25f, 0.0f, 55.0f),
                  Seen(1.0f / 3.0f, 123456.789f, -0.0f, -3.14159265f, 1e-3f, 0.125f, 40.0f),
                  Seen(kMost, -kMost, kLeast, 6.02214076e23f, -1e-7f, 2.0f, 150.0f)};
  camera.views[1].ease = KeyEase::EaseIn;
  camera.views[2].ease = KeyEase::Hold;
  camera.clips = {{0, 240, "Dolly back"}};
  camera.focal_mm = 50.0f;
  camera.aperture = 2.8f;
  camera.focus_m = 6.5f;
  camera.shake = 0.35f;

  Item lead = NewItem(3, ItemKind::Actor, "Lead");
  lead.detail = "Rifleman, front of column";
  lead.hidden = true;
  lead.keys = {10, 40};
  lead.clips = {{0, 150, "Patrol walk"}, {150, 60, "Halt, raise fist"}, {-5, 0, ""}};
  lead.position[0] = 12.4f;
  lead.position[1] = -0.0f;
  lead.position[2] = -3.0f;
  lead.marked = true;
  lead.heading = 85.0f;
  lead.faced = true;
  lead.kit = "Game/GlacierSP/Kits/Mission01/Gameplay/PDAISC_Squad_Assault_M01";   // the kind of soldier he is
  lead.animation = "Animations/Glacier/Assets/3P/A_3P_Stand_Walk_01";
  lead.speed = 1.25f;
  // His walks: the path of each, and walking or running.
  Walk out;
  out.start = 20;
  out.points = {{14.5f, 0.25f, -3.0f}, {14.5f, -0.0f, 2.125f}};
  Walk back;
  back.start = 400;
  back.gait = Gait::Run;
  back.points = {{12.4f, 0.0f, -3.0f}};
  lead.walks = {out, back};

  Item heli = NewItem(4, ItemKind::Vehicle, "Helicopter");
  heli.tape = 3;
  heli.keys = {96, 228};
  heli.clips = {{96, 132, "Low pass"}};
  heli.position[1] = 40.0f;
  heli.heading = 110.0f;
  heli.speed = 1.2f;
  // Its drives: a
  // drawn flight at its own speed, starting at speed, and one recorded by hand.
  Drive pass;
  pass.start = 96;
  pass.points = {{30.5f, 42.0f, -0.0f}, {-kMost, 1e-3f, kLeast}};
  pass.curve = 0.875f;
  pass.rolling_start = true;
  Drive flown;
  flown.start = 300;
  flown.name = "Drive 1";
  BodyKey off;
  off.place = {1.0f, 40.0f, 2.0f};
  off.heading = -1.5f;
  BodyKey on;
  on.seconds = 2.25f;
  on.place = {9.5f, 41.25f, -6.0f};
  on.heading = 3.0f;
  flown.take = {off, on};
  heli.drives = {pass, flown};

  Item world = NewItem(5, ItemKind::World, "World");
  world.tape = 6;
  world.keys = {0};
  world.time_of_day = 6.25f;
  world.fog = 0.3f;
  world.time_scale = 0.5f;
  world.hud = true;
  first.items = {camera, lead, heli, world};

  Shot second;
  second.id = 7;
  second.name = "Close";
  second.length = 1;
  Item other = NewItem(6, ItemKind::Camera, "B camera");   // ids need not follow the film's order
  other.tape = -3;
  second.items = {other};

  film.shots = {first, second};
  return film;
}

// The film `text` holds. When it does not read: a film without shots and with a rate of 0, which
// no check expects.
Film Opened(const std::string& text) {
  Film film;
  std::string error;
  if (FilmFromText(text, &film, &error)) return film;
  Film none;
  none.fps = 0;
  return none;
}

// A shot of the film, or a default one when it has no such shot, so that a film that did not read
// fails the checks rather than the program.
const Shot& ShotOf(const Film& film, size_t index) {
  static const Shot none{};
  return index < film.shots.size() ? film.shots[index] : none;
}

// An item of a shot, or a default one when there is no such item.
const Item& ItemOf(const Film& film, size_t shot, size_t index) {
  static const Item none{};
  const Shot& in = ShotOf(film, shot);
  return index < in.items.size() ? in.items[index] : none;
}

// A film's text around one shot: `fields` are the shot's, `items` its items.
std::string OneShot(const std::string& items, const std::string& fields = "\"id\": 1, \"length\": 100") {
  return "{\"format\": \"gta6-director-film\", \"version\": 1, \"fps\": 60, \"shots\": [{" + fields + ", \"items\": [" +
         items + "]}]}";
}

// A film's text with these fields before its one shot, which is empty.
std::string WithFields(const std::string& fields) {
  return "{\"format\": \"gta6-director-film\", " + fields + "\"shots\": [{}]}";
}

// A camera's view, told apart from the others by where it is.
std::string ViewAt(int x) { return "{\"position\": [" + std::to_string(x) + ", 0, 0]}"; }

void TestAFilmComesBackAsItWas() {
  const Film film = Sample();
  const std::string text = FilmToText(film);
  CHECK(text.find("{\n  \"format\": \"gta6-director-film\",\n  \"version\": 1,\n") == 0);   // what it is, first
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error) && error.empty());
  CHECK(Same(film, back));
  CHECK(FilmToText(back) == text);
}

void TestTheGameFilmComesBack() {
  const Film film = GameFilm();
  Film back;
  std::string error;
  CHECK(FilmFromText(FilmToText(film), &back, &error) && Same(film, back));
  // With nowhere to put the film or the reason, a text still reads, or not.
  CHECK(FilmFromText(FilmToText(film), nullptr, nullptr) && !FilmFromText("{}", nullptr, nullptr));
}

// The hour, weather... the film was set up in: only what was set of it is kept, and a file's nonsense is left out.
void TestTheFilmsWorldIsKept() {
  CHECK(FilmToText(GameFilm()).find("\"world\"") == std::string::npos);
  Film film = GameFilm(), back;
  film.world.hour = 21.5f;
  film.world.clock_runs = 0;
  film.world.weather = "am_clear";
  CHECK(FilmFromText(FilmToText(film), &back, nullptr) && back.world == film.world);
  CHECK(back.world.wetness < 0 && back.world.people < 0 && back.world.parked < 0);
  film.world = FilmWorld();
  film.world.weather = "own";
  film.world.wetness = 0.0f;
  film.world.people = 1;
  film.world.parked = 0;
  CHECK(FilmFromText(FilmToText(film), &back, nullptr) && back.world == film.world && back.world.hour < 0 && back.world.clock_runs < 0);
  CHECK(FilmFromText(WithFields("\"world\": {\"hour\": 30, \"weather\": \"frogs\", \"wetness\": -2}, "), &back, nullptr));
  CHECK(back.world.empty());
  CHECK(FilmFromText(WithFields("\"world\": 7, "), &back, nullptr) && back.world.empty());

  // Set in an open film it is no undo step, the film counts as changed, and no undo brings another world back.
  Document doc(GameFilm());
  doc.EditShot("Rename")->name = "Night";
  doc.MarkSaved();
  FilmWorld night;
  night.hour = 23.0f;
  CHECK(doc.SetWorld(night) && doc.dirty() && doc.UndoLabel() == "Rename");
  CHECK(!doc.SetWorld(night));
  CHECK(doc.Undo() && doc.film().world == night && doc.Redo() && doc.film().world == night);
}

// The Look page's values without a key were lost with the film: they are in its file, and one saved before they were
// says so (nothing is kept), so that opening it changes nothing on the page.
void TestTheFilmsLookIsKept() {
  CHECK(FilmToText(GameFilm()).find("\"look\"") == std::string::npos);
  Film film = GameFilm(), back;
  film.look.kept = true;   // as the page begins
  CHECK(FilmFromText(FilmToText(film), &back, nullptr) && back.look == film.look && back.look.kept);
  film.look.set = {{"contrast", 38.0f}, {"vignette-on", 1.0f}, {"grain", 2.5f}};
  CHECK(FilmFromText(FilmToText(film), &back, nullptr) && back.look == film.look);
  CHECK(FilmFromText(WithFields("\"look\": {\"contrast\": \"much\", \"exposure\": -0.5}, "), &back, nullptr));
  CHECK(back.look.kept && back.look.set.size() == 1 && back.look.set["exposure"] == -0.5f);
  CHECK(FilmFromText(WithFields("\"look\": 7, "), &back, nullptr) && !back.look.kept);

  Document doc(GameFilm());
  doc.EditShot("Rename")->name = "Night";
  doc.MarkSaved();
  CHECK(doc.SetLook(film.look) && doc.dirty() && doc.UndoLabel() == "Rename" && !doc.SetLook(film.look));
  CHECK(doc.Undo() && doc.film().look == film.look && doc.Redo() && doc.film().look == film.look);
}

void TestTheFileAsWritten() {
  // Every field written out, here for the film the editor starts with. A number that is not
  // whole has nine significant digits: the float 2.8 is 2.79999995.
  const std::string expected =
      "{\n"
      "  \"format\": \"gta6-director-film\",\n"
      "  \"version\": 1,\n"
      "  \"features\": 9,\n"
      "  \"title\": \"\",\n"
      "  \"fps\": 60,\n"
      "  \"shots\": [\n"
      "    {\n"
      "      \"id\": 1,\n"
      "      \"name\": \"Scene\",\n"
      "      \"length\": 600,\n"
      "      \"note\": \"\",\n"
      "      \"items\": [\n"
      "        {\n"
      "          \"id\": 2,\n"
      "          \"kind\": \"camera\",\n"
      "          \"name\": \"Camera 1\",\n"
      "          \"detail\": \"\",\n"
      "          \"tape\": 4,\n"
      "          \"hidden\": false,\n"
      "          \"locked\": false,\n"
      "          \"keys\": [],\n"
      "          \"views\": [],\n"
      "          \"clips\": [],\n"
      "          \"position\": [0, 0, 0],\n"
      "          \"marked\": false,\n"
      "          \"heading\": 0,\n"
      "          \"faced\": false,\n"
      "          \"kit\": \"\",\n"
      "          \"animation\": \"\",\n"
      "          \"speed\": 1,\n"
      "          \"focal_mm\": 35,\n"
      "          \"aperture\": 2.79999995,\n"
      "          \"focus_m\": 5,\n"
      "          \"shake\": 0,\n"
      "          \"time_of_day\": 12,\n"
      "          \"fog\": 0,\n"
      "          \"time_scale\": 1,\n"
      "          \"hud\": false\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  CHECK(FilmToText(GameFilm()) == expected);
}

void TestOnlyAFilmIsRead() {
  Film film;
  film.title = "as it was";
  std::string error;
  CHECK(!FilmFromText("{\"format\": \"something-else\", \"shots\": [{}]}", &film, &error));
  CHECK(error == "not a GTA6 Director film");
  error.clear();
  CHECK(!FilmFromText("{\"shots\": [{}]}", &film, &error) && error == "not a GTA6 Director film");
  error.clear();
  CHECK(!FilmFromText("[\"gta6-director-film\"]", &film, &error) && error == "not a GTA6 Director film");
  // Text that is not JSON: the reason says where it goes wrong.
  CHECK(!FilmFromText("{\"format\": \"gta6-director-film\",\n \"shots\": [}", &film, &error));
  CHECK(error == "not a GTA6 Director film (line 2, column 12: expected a value)");
  CHECK(!FilmFromText("", &film, &error) && Has(error, "not a GTA6 Director film") && Has(error, "line 1, column 1"));
  CHECK(film.title == "as it was" && film.shots.empty());   // untouched
}

void TestANewerFilmIsRefused() {
  Film film;
  std::string error;
  CHECK(!FilmFromText("{\"format\": \"gta6-director-film\", \"version\": 2, \"shots\": [{}]}", &film, &error));
  CHECK(error == "made by a newer GTA6 Director (format version 2)" && film.shots.empty());
  CHECK(FilmFromText("{\"format\": \"gta6-director-film\", \"version\": 1, \"shots\": [{}]}", &film, &error));
  CHECK(FilmFromText(WithFields(""), &film, &error));   // no version: the first
}

// Regression: a film of a later director opened as any other, and saved it lost what this one does not know.
void TestAFilmWithMoreInItSaysSo() {
  Film film;
  std::string error;
  bool newer = true;
  CHECK(FilmFromText(FilmToText(GameFilm()), &film, &error, nullptr, &newer) && !newer);   // this director's own
  newer = true;
  CHECK(FilmFromText(WithFields(""), &film, &error, nullptr, &newer) && !newer);           // from before films said so
  // The director before this one knew 8 and has no sirens, radios and reloads: it must not take this one's films for its own.
  // What it wrote itself opens here as any film does.
  newer = true;
  CHECK(FilmFromText(WithFields("\"version\": 1, \"features\": 8, "), &film, &error, nullptr, &newer) && !newer);
  constexpr int kBefore = 8;
  const std::string written = FilmToText(GameFilm());
  const size_t says = written.find("\"features\": ");
  CHECK(says != std::string::npos && std::atoi(written.c_str() + says + 12) > kBefore);
  CHECK(FilmFromText(WithFields("\"version\": 1, \"features\": 1000, "), &film, &error, nullptr, &newer) && newer);
  CHECK(film.shots.size() == 1);   // it opens all the same
  newer = false;
  CHECK(!FilmFromText(WithFields("\"version\": 2, "), &film, &error, nullptr, &newer) && newer);
  CHECK(!FilmFromText("{", &film, &error, nullptr, &newer) && !newer);
}

// Regression: a length past the largest int, by hand or by a damaged file, and the timeline was never done
// drawing its first ruler. No time in a film is past the longest one can be.
void TestNoFilmIsLongerThanFilmsAre() {
  const auto length = [](const std::string& items, const std::string& fields) { return ShotOf(Opened(OneShot(items, fields)), 0).length; };
  CHECK(length("", "\"id\": 1, \"length\": 1e10") == kMostFilmFrames);
  CHECK(length("", "\"id\": 1, \"length\": 216000") == 216000);   // an hour is as it was
  const std::string plain = "\"id\": 1, \"length\": 100";
  CHECK(length("{\"id\": 2, \"keys\": [5, 2147483646]}", plain) == 100);
  CHECK(length("", plain + ", \"look_keys\": {\"exposure\": [{\"frame\": 1e300, \"value\": 1}]}") == 100);
  CHECK(length("", plain + ", \"speed_keys\": [{\"frame\": 2147483647, \"speed\": 0.5}]") == 100);
  CHECK(length("{\"id\": 2, \"kind\": \"light\", \"light\": \"own\", \"bright_keys\": [{\"frame\": 2147483647, \"value\": 1}]}", plain) == 100);
  CHECK(length("{\"id\": 2, \"keys\": [" + std::to_string(kMostFilmFrames - 1) + "]}", plain) == kMostFilmFrames);
  const Film film = Opened(OneShot("{\"id\": 2, \"clips\": [{\"start\": 1e12, \"length\": 1e12, \"label\": \"far\"}], "
                                   "\"walks\": [{\"start\": 1e12, \"take\": [[0, 0, 0, 0, 0], [1, 1, 0, 0, 0], [1e30, 2, 0, 0, 0]]}]}"));
  const Item& actor = ItemOf(film, 0, 0);
  CHECK(actor.clips.size() == 1 && actor.clips[0].start == kMostFilmFrames && actor.clips[0].length == kMostFilmFrames);
  CHECK(actor.walks.size() == 1 && actor.walks[0].start == kMostFilmFrames && actor.walks[0].take.size() == 2);
}

// Regression: some 45 minutes of recorded traffic was saved, and was then too large to be opened.
void TestAnHourOfRecordingFitsInAFilm() {
  Film film = GameFilm();
  Item& camera = film.shots[0].items[0];
  // A minute of the player's view, sixty times a second, with places as they are in the game.
  for (int i = 0; i < 3600; ++i) {
    PlayedView seen;
    seen.frame = i * 1.0000371;
    for (int k = 0; k < 3; ++k) seen.position[k] = -1234.56789f + 0.0371f * static_cast<float>(i * (k + 1));
    seen.yaw = 1.2345678f;
    seen.pitch = -0.1234567f;
    seen.roll = 0.0123456f;
    seen.fov = 49.123456f;
    camera.played.push_back(seen);
  }
  const std::string text = FilmToText(film);
  // An hour of it, and three times as much again for the vehicles and the people around.
  CHECK(text.size() * 60 * 4 < kMostFilmBytes);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error) && back.shots[0].items[0].played.size() == 3600);
}

void TestAFilmNeedsShots() {
  Film film;
  std::string error;
  for (const char* shots : {"", "\"shots\": [], ", "\"shots\": {}, ", "\"shots\": null, "}) {
    error.clear();
    CHECK(!FilmFromText(std::string("{") + shots + "\"format\": \"gta6-director-film\"}", &film, &error));
    CHECK(error == "the film has no shots");
  }
  CHECK(!FilmFromText("{\"format\": \"gta6-director-film\", \"shots\": [{}, 3]}", &film, &error));
  CHECK(error == "shot 2 is not an object" && film.shots.empty());
}

void TestAnUnknownKindIsNamed() {
  Film film;
  std::string error;
  CHECK(!FilmFromText(OneShot("{\"id\": 2, \"kind\": \"camera\"}, {\"id\": 3, \"kind\": \"drone\"}"), &film, &error));
  CHECK(error == "unknown item kind \"drone\" (shot 1, item 2)");
  CHECK(!FilmFromText(OneShot("{\"kind\": 3}"), &film, &error) && error == "unknown item kind 3 (shot 1, item 1)");
  CHECK(!FilmFromText(OneShot("{\"id\": 2}, \"camera\""), &film, &error));
  CHECK(error == "item 2 of shot 1 is not an object" && film.shots.empty());
  // An item that does not say what it is is an actor, as an item starts out.
  const Film plain = Opened(OneShot("{\"id\": 2}"));
  CHECK(ItemOf(plain, 0, 0).id == 2 && ItemOf(plain, 0, 0).kind == ItemKind::Actor);
  const Film four = Opened(OneShot("{\"id\": 2, \"kind\": \"actor\"}, {\"id\": 3, \"kind\": \"vehicle\"}, "
                                   "{\"id\": 4, \"kind\": \"camera\"}, {\"id\": 5, \"kind\": \"world\"}"));
  CHECK(ShotOf(four, 0).items.size() == 4 && ItemOf(four, 0, 0).kind == ItemKind::Actor &&
        ItemOf(four, 0, 1).kind == ItemKind::Vehicle && ItemOf(four, 0, 2).kind == ItemKind::Camera &&
        ItemOf(four, 0, 3).kind == ItemKind::World);
}

void TestKeysAreSortedWithTheirViews() {
  const Film film = Opened(OneShot("{\"id\": 2, \"kind\": \"camera\", \"keys\": [60, 0, 30, 60], \"views\": [" +
                                   ViewAt(1) + ", " + ViewAt(2) + ", " + ViewAt(3) + ", " + ViewAt(4) +
                                   "]}, {\"id\": 3, \"keys\": [5, 1, 5]}"));
  const Item& camera = ItemOf(film, 0, 0);
  CHECK(camera.keys == std::vector<int>({0, 30, 60}));
  // Each key keeps the view it came with; of the two at 60, the later in the file wins.
  CHECK(camera.views.size() == 3 && camera.views[0].position[0] == 2.0f && camera.views[1].position[0] == 3.0f &&
        camera.views[2].position[0] == 4.0f);
  CHECK(ItemOf(film, 0, 1).keys == std::vector<int>({1, 5}) && ItemOf(film, 0, 1).views.empty());
}

void TestViewsAreMadeToMatchTheKeys() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"camera\", \"keys\": [0, 10, 20], \"views\": [{\"position\": [7, 0, 0], \"fov\": 40}]}, "
      "{\"id\": 3, \"kind\": \"camera\", \"keys\": [5], \"views\": [{\"fov\": 30}, {\"fov\": 20}]}, "
      "{\"id\": 4, \"kind\": \"camera\", \"keys\": [5], \"views\": [12]}, "
      "{\"id\": 5, \"kind\": \"actor\", \"keys\": [5], \"views\": [{\"fov\": 30}]}"));
  const CameraView blank{};
  // Too few: a default view for each key without one.
  const Item& few = ItemOf(film, 0, 0);
  CHECK(few.keys.size() == 3 && few.views.size() == 3 && few.views[0].position[0] == 7.0f && few.views[0].fov == 40.0f);
  CHECK(few.views.size() == 3 && Same(few.views[1], blank) && Same(few.views[2], blank));
  // Too many: the view without a key goes.
  const Item& many = ItemOf(film, 0, 1);
  CHECK(many.keys.size() == 1 && many.views.size() == 1 && many.views[0].fov == 30.0f);
  // A view that is not an object is a default one.
  const Item& odd = ItemOf(film, 0, 2);
  CHECK(odd.keys.size() == 1 && odd.views.size() == 1 && Same(odd.views[0], blank));
  // Nothing but a camera has views.
  const Item& actor = ItemOf(film, 0, 3);
  CHECK(actor.keys.size() == 1 && actor.views.empty());
}

void TestKeysThatAreNotFramesAreDropped() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"camera\", \"keys\": [-5, 0, 10, \"x\", null], "
      "\"views\": [{\"fov\": 1}, {\"fov\": 2}, {\"fov\": 3}, {\"fov\": 4}, {\"fov\": 5}]}"));
  const Item& camera = ItemOf(film, 0, 0);
  // A key before frame 0, or one that is not a number, goes, and its view with it.
  CHECK(camera.keys == std::vector<int>({0, 10}));
  CHECK(camera.views.size() == 2 && camera.views[0].fov == 2.0f && camera.views[1].fov == 3.0f);
}

void TestAKeyPastTheEndLengthensTheShot() {
  // OneShot's shot is 100 frames long.
  CHECK(ShotOf(Opened(OneShot("{\"id\": 2, \"keys\": [0, 150]}")), 0).length == 151);
  CHECK(ShotOf(Opened(OneShot("{\"id\": 2, \"keys\": [100]}")), 0).length == 101);
  CHECK(ShotOf(Opened(OneShot("{\"id\": 2, \"keys\": [99]}")), 0).length == 100);
  // A shot is a frame long at least, and then as long as its keys need.
  CHECK(ShotOf(Opened(OneShot("", "\"id\": 1, \"length\": 0")), 0).length == 1);
  CHECK(ShotOf(Opened(OneShot("", "\"id\": 1, \"length\": -40")), 0).length == 1);
  CHECK(ShotOf(Opened(OneShot("{\"id\": 2, \"keys\": [3]}", "\"id\": 1, \"length\": -40")), 0).length == 4);
}

void TestBadIdsGetNewOnes() {
  const Film film = Opened(
      "{\"format\": \"gta6-director-film\", \"shots\": ["
      "{\"id\": 0, \"items\": [{\"id\": 5}, {\"id\": 5}, {\"id\": -1}]}, "
      "{\"id\": 3, \"items\": [{\"id\": 3}, {}]}]}");
  // The first to have an id keeps it. The others get new ones above the largest in the file, 5, in
  // the order they come: the shot without one, the second 5, the -1, the second 3, the one without.
  CHECK(film.shots.size() == 2);
  CHECK(ShotOf(film, 0).id == 6 && ItemOf(film, 0, 0).id == 5 && ItemOf(film, 0, 1).id == 7 &&
        ItemOf(film, 0, 2).id == 8);
  CHECK(ShotOf(film, 1).id == 3 && ItemOf(film, 1, 0).id == 9 && ItemOf(film, 1, 1).id == 10);
  // Up against the largest int there is no id above it: the lowest that is free instead.
  const Film top = Opened(
      "{\"format\": \"gta6-director-film\", \"shots\": [{\"id\": 2147483647, "
      "\"items\": [{\"id\": 2147483647}, {\"id\": 1}]}]}");
  CHECK(ShotOf(top, 0).id == 2147483647 && ItemOf(top, 0, 0).id == 2 && ItemOf(top, 0, 1).id == 1);
}

void TestNumbersThatAreNotFiniteAreDefaults() {
  constexpr float kInfinity = std::numeric_limits<float>::infinity();
  constexpr float kNotANumber = std::numeric_limits<float>::quiet_NaN();
  Film film = GameFilm();
  Item& camera = film.shots[0].items[0];
  camera.keys = {0};
  CameraView view;
  view.position[1] = 3.5f;
  view.yaw = kInfinity;
  view.fov = kNotANumber;
  camera.views = {view};
  camera.speed = -kInfinity;
  camera.focal_mm = kNotANumber;
  // JSON has no such numbers: they are written as null, and null reads as the field's default.
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"yaw\": null") && Has(text, "\"fov\": null") && Has(text, "\"speed\": null") &&
        Has(text, "\"focal_mm\": null"));
  const Film opened = Opened(text);
  const Item& back = ItemOf(opened, 0, 0);
  CHECK(back.id == 2 && back.views.size() == 1 && back.views[0].position[1] == 3.5f && back.views[0].yaw == 0.0f &&
        back.views[0].fov == 55.0f);
  CHECK(back.speed == 1.0f && back.focal_mm == 35.0f);
  // Written by hand: null, and a number too large for a float, are the defaults as well.
  const Film by_hand = Opened(
      "{\"format\": \"gta6-director-film\", \"fps\": null, \"shots\": [{\"length\": null, \"items\": [{\"kind\": "
      "\"world\", \"tape\": null, \"time_of_day\": null, \"fog\": 1e300, \"time_scale\": -1e39, \"hud\": null}]}]}");
  CHECK(by_hand.fps == 60 && ShotOf(by_hand, 0).length == 240);
  const Item& world = ItemOf(by_hand, 0, 0);
  CHECK(world.kind == ItemKind::World && world.tape == 0 && world.time_of_day == 12.0f && world.fog == 0.0f &&
        world.time_scale == 1.0f && !world.hud);
}

void TestTheRateIsHeldInRange() {
  CHECK(Opened(WithFields("\"fps\": 0, ")).fps == 1);
  CHECK(Opened(WithFields("\"fps\": -30, ")).fps == 1);
  CHECK(Opened(WithFields("\"fps\": 1000, ")).fps == 240);
  CHECK(Opened(WithFields("\"fps\": 23.976, ")).fps == 24);
  CHECK(Opened(WithFields("\"fps\": 24, ")).fps == 24);
  CHECK(Opened(WithFields("\"fps\": \"fast\", ")).fps == 60);   // not a number: the default
  CHECK(Opened(WithFields("")).fps == 60);                       // none given: the game's rate
}

void TestMissingFieldsAreDefaults() {
  const Film film = Opened(
      "{\"format\": \"gta6-director-film\", \"shots\": [{\"items\": [{\"kind\": \"camera\", \"keys\": [0], "
      "\"name\": \"  two  spaces  \"}]}]}");
  CHECK(film.title.empty() && film.fps == 60 && film.shots.size() == 1);
  const Shot& shot = ShotOf(film, 0);
  CHECK(shot.id == 1 && shot.name.empty() && shot.length == 240 && shot.note.empty() && shot.items.size() == 1);
  const Item& camera = ItemOf(film, 0, 0);
  const Item defaults{};
  CHECK(camera.id == 2 && camera.kind == ItemKind::Camera && camera.name == "  two  spaces  ");   // kept as it is
  CHECK(camera.detail.empty() && camera.tape == defaults.tape && !camera.hidden && !camera.locked &&
        camera.clips.empty());
  CHECK(camera.keys == std::vector<int>({0}) && camera.views.size() == 1 && Same(camera.views[0], CameraView{}));
  CHECK(Exact(camera.position[0], 0.0f) && Exact(camera.position[1], 0.0f) && Exact(camera.position[2], 0.0f));
  CHECK(!camera.marked && Exact(camera.heading, defaults.heading) && !camera.faced && camera.animation.empty() && Exact(camera.speed, defaults.speed));
  CHECK(camera.kit.empty());   // a film from before actors had a kind: none, so none is made
  CHECK(Exact(camera.focal_mm, defaults.focal_mm) && Exact(camera.aperture, defaults.aperture) &&
        Exact(camera.focus_m, defaults.focus_m) && Exact(camera.shake, defaults.shake));
  CHECK(Exact(camera.time_of_day, defaults.time_of_day) && Exact(camera.fog, defaults.fog) &&
        Exact(camera.time_scale, defaults.time_scale) && camera.hud == defaults.hud);
}

void TestClipsAreKeptAsTheyAre() {
  const Film film =
      Opened(OneShot("{\"id\": 2, \"clips\": [{\"start\": 150, \"length\": -3, \"label\": \"Halt\"}, 7, {}]}"));
  const Item& actor = ItemOf(film, 0, 0);
  // In their order and as they are; what is not a clip is left out.
  CHECK(actor.clips.size() == 2 && actor.clips[0].start == 150 && actor.clips[0].length == -3 &&
        actor.clips[0].label == "Halt" && actor.clips[1].start == 0 && actor.clips[1].length == 0 &&
        actor.clips[1].label.empty());
}

// A clip of the animation browser is kept by the clip's path, never by where the game holds it: a
// film opened again (or in another session of the game) looks the path up afresh.
void TestAnAnimationClipIsKeptByItsPath() {
  Film film = GameFilm();
  Item actor;
  actor.id = 7;
  actor.kind = ItemKind::Actor;
  actor.name = "Actor 1";
  const std::string path = "Animations/Glacier/Assets/3P/Locomotion/Stand/A_3P_Stand_Idle_01";
  actor.clips = {{30, 188, path}, {218, 90, "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Back_01"}};
  film.shots[0].items.push_back(actor);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"label\": \"" + path + "\""));
  CHECK(!Has(text, "0x"));   // no address of the game's
  const Film back = Opened(text);
  const Item& again = ItemOf(back, 0, 1);
  CHECK(again.clips.size() == 2 && again.clips[0].label == path && again.clips[0].start == 30 && again.clips[0].length == 188);
  CHECK(again.clips.size() == 2 && again.clips[1].label == "AI_3P_SP_Rifle_Alert_Stand_React_Explosion_From_Back_01");
}

// A clip's speed, direction, in point and freeze frame are kept with it; a clip that has none of them
// is written as clips were before they existed, and a film from before reads them as none.
void TestAClipsSettingsAreWrittenAndRead() {
  Film film = GameFilm();
  Item actor = NewItem(3, ItemKind::Actor, "Lead");
  Clip plain;
  plain.start = 10;
  plain.length = 40;
  plain.label = "Kneel";
  Clip set = plain;
  set.start = 60;
  set.speed = 0.25f;
  set.reverse = true;
  set.in = 45;
  set.hold = true;
  actor.clips = {plain, set};
  film.shots[0].items.push_back(actor);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"speed\": 0.25") && Has(text, "\"reverse\": true") && Has(text, "\"in\": 45") &&
        Has(text, "\"hold\": true"));
  const Film back = Opened(text);
  const Item& read = ItemOf(back, 0, 1);
  CHECK(read.clips.size() == 2 && Same(read.clips[0], plain) && Same(read.clips[1], set));
  // The plain one says none of them.
  Film only = GameFilm();
  Item one = NewItem(3, ItemKind::Actor, "Lead");
  one.clips = {plain};
  only.shots[0].items.push_back(one);
  const std::string plain_text = FilmToText(only);
  CHECK(!Has(plain_text, "\"reverse\"") && !Has(plain_text, "\"in\"") && !Has(plain_text, "\"hold\""));
  CHECK(Has(plain_text, "\"label\": \"Kneel\"\n"));   // its last field, as before
  // Read with care: a speed past the ends is held to them, one that is no number or no speed is 1, an
  // in point before the cue's start is its start.
  const Film odd = Opened(OneShot(
      "{\"id\": 2, \"clips\": [{\"start\": 0, \"length\": 10, \"label\": \"A\", \"speed\": 99, \"in\": -4},"
      "{\"start\": 20, \"length\": 10, \"label\": \"B\", \"speed\": \"fast\", \"reverse\": 1},"
      "{\"start\": 40, \"length\": 10, \"label\": \"C\", \"speed\": 0},"
      "{\"start\": 60, \"length\": 10, \"label\": \"D\", \"speed\": 0.01}]}"));
  const Item& clips = ItemOf(odd, 0, 0);
  CHECK(clips.clips.size() == 4);
  if (clips.clips.size() == 4) {
    CHECK(Exact(clips.clips[0].speed, kFastestClipSpeed) && clips.clips[0].in == 0);
    CHECK(Exact(clips.clips[1].speed, 1.0f) && !clips.clips[1].reverse);
    CHECK(Exact(clips.clips[2].speed, 1.0f));
    CHECK(Exact(clips.clips[3].speed, kSlowestClipSpeed));
  }
}

void TestAnActorsWalksAreWrittenAndRead() {
  Film film = GameFilm();
  Item actor = NewItem(3, ItemKind::Actor, "Lead");
  Walk walk;
  walk.start = 30;
  walk.gait = Gait::Run;
  walk.points = {{1.5f, 0.0f, -2.0f}, {4.0f, 0.5f, 6.25f}};
  actor.walks = {walk};
  film.shots[0].items.push_back(actor);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"walks\": [") && Has(text, "\"gait\": \"run\"") && Has(text, "\"start\": 30"));
  const Film back = Opened(text);
  const Item& read = ItemOf(back, 0, 1);
  CHECK(read.walks.size() == 1 && Same(read.walks[0], walk));
  // A straight walk at the gait's own pace says neither; a curved one at a gentler pace says both.
  CHECK(!Has(text, "\"curve\"") && !Has(text, "\"pace\""));
  actor.walks[0].curve = 0.75f;
  actor.walks[0].pace = 0.5f;
  film.shots[0].items.back() = actor;
  const std::string shaped = FilmToText(film);
  CHECK(Has(shaped, "\"curve\": 0.75") && Has(shaped, "\"pace\": 0.5"));
  CHECK(Same(ItemOf(Opened(shaped), 0, 1).walks[0], actor.walks[0]));
  // An item with no walks writes none: a film without them reads as it was written before walks.
  CHECK(!Has(FilmToText(GameFilm()), "walks"));
  // Crouched.
  actor.walks[0].gait = Gait::Crouch;
  film.shots[0].items.back() = actor;
  const std::string crouched = FilmToText(film);
  CHECK(Has(crouched, "\"gait\": \"crouch\""));
  CHECK(ItemOf(Opened(crouched), 0, 1).walks[0].gait == Gait::Crouch);
  // Gait keys (core/walk.h GaitKey): written with the walk, read back in order, none written when there are none.
  CHECK(!Has(crouched, "gait_keys"));
  actor.walks[0].gait = Gait::Walk;
  actor.walks[0].gait_keys = {{240, Gait::Crouch}, {90, Gait::Run}};
  film.shots[0].items.back() = actor;
  const std::string keyed = FilmToText(film);
  CHECK(Has(keyed, "\"gait_keys\": [") && Has(keyed, "\"at\": 90") && Has(keyed, "\"gait\": \"crouch\""));
  const Film keyed_back = Opened(keyed);
  const std::vector<GaitKey>& keys = ItemOf(keyed_back, 0, 1).walks[0].gait_keys;
  CHECK(keys.size() == 2 && (keys[0] == GaitKey{90, Gait::Run}) && (keys[1] == GaitKey{240, Gait::Crouch}));
  // What is no key is left out, none sits before frame 1, two at a frame are one.
  const Film odd = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"actor\", \"walks\": [{\"start\": 0, \"gait\": \"walk\", \"points\": [[1, 0, 1]], "
      "\"gait_keys\": [{\"at\": 60, \"gait\": \"run\"}, 5, {\"at\": 0, \"gait\": \"crouch\"}, {\"at\": 60, \"gait\": \"crouch\"}, "
      "{\"at\": 30, \"gait\": \"sprint\"}]}]}"));
  const std::vector<GaitKey>& left = ItemOf(odd, 0, 0).walks[0].gait_keys;
  CHECK(left.size() == 2 && (left[0] == GaitKey{1, Gait::Crouch}) && (left[1] == GaitKey{60, Gait::Crouch}));
}

// A take (a walk the person recorded) is written as its keys, [seconds, x, y, z, heading] each, with its
// name; nothing of a drawn walk's.
void TestAnActorsTakeIsWrittenAndRead() {
  Film film = GameFilm();
  Item actor = NewItem(3, ItemKind::Actor, "Lead");
  Walk take;
  take.start = 40;
  take.name = "Take 2";
  BodyKey a;
  a.seconds = 0;
  a.place = {1.25f, 2.0f, -3.0f};
  a.heading = 0.5f;
  BodyKey b;
  b.seconds = 0.375f;
  b.place = {1.5f, 2.0625f, -3.5f};
  b.heading = -2.75f;
  take.take = {a, b};
  actor.walks = {take};
  film.shots[0].items.push_back(actor);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"take\": [") && Has(text, "\"name\": \"Take 2\"") && Has(text, "\"start\": 40"));
  CHECK(!Has(text, "\"points\"") && !Has(text, "\"gait\"") && !Has(text, "\"apart\""));
  const Film back = Opened(text);
  const Item& read = ItemOf(back, 0, 1);
  CHECK(read.walks.size() == 1 && Same(read.walks[0], take));

  // One with a place of its own keeps it; what is no place and heading is none.
  Walk& placed = film.shots[0].items.back().walks[0];
  placed.apart = true;
  placed.apart_place = {12.5f, -0.25f, 300.0f};
  placed.apart_heading = -1.5f;
  const std::string with = FilmToText(film);
  CHECK(Has(with, "\"apart\": ["));
  const Film again = Opened(with);
  CHECK(ItemOf(again, 0, 1).walks.size() == 1 && Same(ItemOf(again, 0, 1).walks[0], placed));
  for (const char* odd : {"[1, 2, 3]", "[1, 2, 3, \"x\"]", "4", "{}"}) {
    const Film none = Opened(OneShot("{\"id\": 2, \"kind\": \"actor\", \"walks\": [{\"take\": [[0, 0, 0, 0, 0], [1, 2, 0, 0, 1]], \"apart\": " +
                                     std::string(odd) + "}]}"));
    CHECK(ItemOf(none, 0, 0).walks.size() == 1 && !ItemOf(none, 0, 0).walks[0].apart);
  }

  // Keys that are not five numbers, or do not come after the one before, are left out; a take left
  // with fewer than two keys is no walk at all.
  const Film odd = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"actor\", \"walks\": ["
      "{\"start\": 10, \"name\": \"Take 1\", \"take\": [[0, 0, 0, 0, 0], [0.5, 1, 0, 0], \"x\", [0.25, 1, 0, 0, 0],"
      " [1, 2, 0, 0, 1]]},"
      "{\"start\": 50, \"take\": [[0, 0, 0, 0, 0]]}]}"));
  const Item& actor_read = ItemOf(odd, 0, 0);
  CHECK(actor_read.walks.size() == 1);
  if (actor_read.walks.size() == 1) {
    const Walk& w = actor_read.walks[0];
    CHECK(w.take.size() == 3 && w.name == "Take 1");
    if (w.take.size() == 3) CHECK(Exact(w.take[1].seconds, 0.25f) && Exact(w.take[2].heading, 1.0f));
  }
}

void TestWalksAreReadInOrderAndWhatIsNotAWalkIsLeftOut() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"actor\", \"walks\": ["
      "{\"start\": 300, \"gait\": \"walk\", \"points\": [[1, 0, 1]]},"
      "{\"start\": -20, \"gait\": \"crawl\", \"points\": [[2, 0, 2], \"far\", [3, 0], 4]},"
      "7,"
      "{\"start\": 100, \"points\": []}]}"));
  const Item& actor = ItemOf(film, 0, 0);
  CHECK(actor.walks.size() == 3);
  if (actor.walks.size() == 3) {
    // By their starts; none before the first frame; a gait no version knows walks.
    CHECK(actor.walks[0].start == 0 && actor.walks[1].start == 100 && actor.walks[2].start == 300);
    CHECK(actor.walks[0].gait == Gait::Walk && actor.walks[2].gait == Gait::Walk);
    // A point is three numbers: one short of them is made up with 0, one that is not a list goes.
    CHECK(actor.walks[0].points.size() == 2 && Exact(actor.walks[0].points[1][0], 3.0f) &&
          Exact(actor.walks[0].points[1][2], 0.0f));
    CHECK(actor.walks[1].points.empty());
  }
}

// A vehicle's drives (core/drive.h): written with the vehicle, read back exactly, each field by its
// name; a drive recorded by hand as its keys and name only, as a walk's take is.
void TestAVehiclesDrivesAreWrittenAndRead() {
  Film film = GameFilm();
  Item tank = NewItem(3, ItemKind::Vehicle, "M1 Abrams");
  tank.kit = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/Vehicle_Abrams_SP";
  tank.position[0] = 10.0f;
  tank.heading = 90.0f;
  Drive drive;
  drive.start = 30;
  drive.points = {{20.0f, 1.5f, -4.0f}, {35.25f, 2.0f, 8.0f}};
  drive.curve = 0.25f;
  drive.speed = 11.5f;
  drive.rolling_end = true;
  tank.drives = {drive};
  film.shots[0].items.push_back(tank);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"drives\": [") && Has(text, "\"start\": 30") && Has(text, "\"curve\": 0.25") &&
        Has(text, "\"speed\": 11.5") && Has(text, "\"rolling_end\": true") && Has(text, "\"rolling_start\": false"));
  const Film opened = Opened(text);
  const Item& read = ItemOf(opened, 0, 1);
  CHECK(read.kind == ItemKind::Vehicle && read.drives.size() == 1);
  if (read.drives.size() == 1) CHECK(Same(read.drives[0], drive));
  // Its own speed (0) and the default curve are written as they are: the kind's speed is the reader's.
  tank.drives[0].speed = 0;
  tank.drives[0].curve = kDriveCurve;
  film.shots[0].items.back() = tank;
  const Film reopened = Opened(FilmToText(film));
  const Item& plain = ItemOf(reopened, 0, 1);
  CHECK(plain.drives.size() == 1 && Exact(plain.drives[0].speed, 0.0f) && Exact(plain.drives[0].curve, kDriveCurve));

  // Recorded by hand: its name and keys, nothing of a drawn drive's.
  Drive driven;
  driven.start = 200;
  driven.name = "Drive 2";
  BodyKey a;
  a.place = {10.0f, 0.0f, 0.0f};
  a.heading = 1.5f;
  BodyKey b;
  b.seconds = 1.75f;
  b.place = {30.0f, 0.5f, -2.0f};
  b.heading = 1.25f;
  driven.take = {a, b};
  tank.drives.push_back(driven);
  film.shots[0].items.back() = tank;
  const std::string taken = FilmToText(film);
  CHECK(Has(taken, "\"name\": \"Drive 2\"") && Has(taken, "\"take\": ["));
  const Film retaken = Opened(taken);
  const Item& back = ItemOf(retaken, 0, 1);
  CHECK(back.drives.size() == 2);
  if (back.drives.size() == 2) CHECK(Same(back.drives[1], driven) && back.drives[1].points.empty());
}

// Only an item that has drives writes them: a film without any is written exactly as before drives,
// a vehicle without one included (TestTheFileAsWritten holds the rest of that text).
// A vehicle's cues (core/vehicle_cue.h): written with the vehicle, read back, put in order, an unknown kind
// left out; a film without any writes none, and a cue on anything but a vehicle is not read.
void TestAVehiclesCuesAreWrittenAndRead() {
  Film film = GameFilm();
  Item tank = NewItem(3, ItemKind::Vehicle, "M1 Abrams");
  CHECK(!Has(FilmToText(film), "cues"));
  tank.cues = {{400, VehicleCueKind::Explode}, {120, VehicleCueKind::Explode}};
  film.shots[0].items.push_back(tank);
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"cues\": [") && Has(text, "\"frame\": 120") && Has(text, "\"kind\": \"explode\""));
  const Film opened = Opened(text);
  const Item& read = ItemOf(opened, 0, 1);
  CHECK(read.cues.size() == 2 && read.cues[0].frame == 120 && read.cues[1].frame == 400);
  const Film odd = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"vehicle\", \"cues\": [{\"frame\": 90, \"kind\": \"explode\"}, "
      "{\"frame\": 50, \"kind\": \"sink\"}, {\"frame\": -4, \"kind\": \"explode\"}, 7]},"
      "{\"id\": 3, \"kind\": \"actor\", \"cues\": [{\"frame\": 10, \"kind\": \"explode\"}]}"));
  CHECK(ItemOf(odd, 0, 0).cues.size() == 2 && ItemOf(odd, 0, 0).cues[0].frame == 0 && ItemOf(odd, 0, 0).cues[1].frame == 90);
  CHECK(ItemOf(odd, 0, 1).cues.empty());
}

// When a recording saw its vehicle blow up is written with its drive: the rows after it are its wreck's, those after a blast the
// person set are not. A film from before that was written has it worked out: the engine off to the end, and thrown all the same.
void TestAFilmKnowsARecordedBlast() {
  Film film = GameFilm();
  const int fps = film.fps;
  Item car = NewItem(3, ItemKind::Vehicle, "Van");
  Drive drive;
  drive.start = 30;
  drive.name = "Take 1";
  for (int i = 0; i <= 12; ++i) {
    BodyKey key;
    key.seconds = static_cast<float>(i) * 0.5f;
    key.place = {i > 4 ? static_cast<float>(i - 4) * 0.4f : 0.0f, i == 5 ? 0.8f : 0.0f, 0.0f};
    drive.take.push_back(key);
  }
  drive.engine_off = {1.0f, 6.0f};
  drive.blown = 2.0f;
  car.drives = {drive};
  film.shots[0].items.push_back(car);
  Item& there = film.shots[0].items.back();
  const auto opened = [&](bool old) {
    std::string text = FilmToText(film);
    const size_t at = text.find("\"blown\"");
    CHECK(at != std::string::npos);
    if (old && at != std::string::npos) text.replace(at, 7, "\"other\"");
    const Film read = Opened(text);
    return ItemOf(read, 0, 1).drives.front().blown;
  };
  CHECK(Exact(opened(false), 2.0f));
  there.cues = {{30 + 2 * fps, VehicleCueKind::Explode}};
  CHECK(Exact(opened(false), 2.0f) && std::fabs(opened(true) - 2.0f) < 0.01f);
  // Set by hand on a recording that has none: that is written too, and is not worked out again.
  there.drives[0].blown = -1;
  CHECK(Exact(opened(false), -1.0f));
  // Of an old film: its engine ran on, or it stood when it was blown up.
  there.drives[0].engine_off.clear();
  CHECK(Exact(opened(true), -1.0f));
  there.drives[0].engine_off = {1.0f, 4.0f};
  CHECK(Exact(opened(true), -1.0f));
  there.drives[0].engine_off = {2.1f, 6.0f};
  CHECK(std::fabs(opened(true) - 2.0f) < 0.01f);
  there.cues = {{30 + fps / 2, VehicleCueKind::Explode}};
  there.drives[0].engine_off = {0.0f, 6.0f};
  CHECK(Exact(opened(true), -1.0f));
  // Of an old film that was cut to begin with it: in the first frame of its drive it is still to be seen, and not over (0).
  there.drives[0].take.erase(there.drives[0].take.begin(), there.drives[0].take.begin() + 4);
  for (BodyKey& key : there.drives[0].take) key.seconds -= 2.0f;
  there.drives[0].engine_off = {0.0f, 4.0f};
  there.cues = {{30, VehicleCueKind::Explode}};
  CHECK(Exact(opened(true), kGoesUpAtOnce));
  // What a film that was cut says of it is read as it is written.
  for (const float blown : {kGoesUpAtOnce, 0.0f, kNotSeenToLie}) {
    there.drives[0].blown = blown;
    CHECK(Exact(opened(false), blown));
  }
  // A film without explosions and without recorded ones is written as before.
  there.cues.clear();
  CHECK(!Has(FilmToText(film), "blown"));
}

// A vehicle's engine is on unless the film says off: only an engine switched off is written, and a film
// without the word reads every engine on. Fails if an older film's helicopters come back with still rotors.
void TestAVehiclesEngineIsWrittenOnlyWhenOff() {
  Film film = GameFilm();
  Item heli = NewItem(3, ItemKind::Vehicle, "UH-60 Black Hawk");
  CHECK(heli.engine);
  film.shots[0].items.push_back(heli);
  CHECK(!Has(FilmToText(film), "engine"));
  CHECK(ItemOf(Opened(FilmToText(film)), 0, 1).engine);
  CHECK(!Has(FilmToText(film), "spin_out"));
  film.shots[0].items.back().spin_out = 415;
  CHECK(ItemOf(Opened(FilmToText(film)), 0, 1).spin_out == 415);
  film.shots[0].items.back().engine = false;
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"engine\": false"));
  CHECK(!ItemOf(Opened(text), 0, 1).engine);
  CHECK(ItemOf(Opened(OneShot("{\"id\": 2, \"kind\": \"vehicle\"}")), 0, 0).engine);
}

void TestAFilmWithoutDrivesWritesNone() {
  CHECK(!Has(FilmToText(GameFilm()), "drives"));
  CHECK(!Has(FilmToText(GameFilm()), "rolling"));
  Film film = GameFilm();
  Item car = NewItem(3, ItemKind::Vehicle, "Marauder");
  car.position[2] = 4.0f;
  film.shots[0].items.push_back(car);
  const std::string text = FilmToText(film);
  CHECK(!Has(text, "drives") && !Has(text, "rolling"));
  CHECK(ItemOf(Opened(text), 0, 1).drives.empty());
}

// A drive is read by its fields' names, and what does not fit is put right: by their starts (none before
// frame 0), the curve inside 0..1 (the default when it is no number), the speed inside 0..400 m/s (its
// kind's own when it is no number), a take of fewer than two keys left out, a point short of three
// numbers made up with 0.
void TestDrivesAreReadInOrderAndHeldInRange() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"vehicle\", \"drives\": ["
      "{\"start\": 500, \"points\": [[1, 0, 1]], \"curve\": 7, \"speed\": 9000},"
      "{\"start\": -20, \"points\": [[2, 0, 2], \"far\", [3, 0], 4], \"curve\": -1, \"speed\": -5,"
      " \"rolling_start\": true},"
      "7,"
      "{\"start\": 100, \"points\": [], \"curve\": \"round\", \"speed\": null},"
      "{\"start\": 50, \"name\": \"Drive 1\", \"take\": [[0, 0, 0, 0, 0]]},"
      "{\"start\": 60, \"name\": \"Drive 2\", \"take\": [[0, 0, 0, 0, 0], [0.5, 1, 0, 0, 0], [0.25, 2, 0, 0, 0]]}]}"));
  const Item& vehicle = ItemOf(film, 0, 0);
  CHECK(vehicle.drives.size() == 4);
  if (vehicle.drives.size() == 4) {
    const std::vector<Drive>& d = vehicle.drives;
    CHECK(d[0].start == 0 && d[1].start == 60 && d[2].start == 100 && d[3].start == 500);
    CHECK(Exact(d[0].curve, 0.0f) && Exact(d[0].speed, 0.0f) && d[0].rolling_start && !d[0].rolling_end);
    CHECK(d[0].points.size() == 2 && Exact(d[0].points[1][0], 3.0f) && Exact(d[0].points[1][2], 0.0f));
    // The take keeps its keys that come one after another; the third, earlier than the second, goes.
    CHECK(d[1].name == "Drive 2" && d[1].take.size() == 2);
    CHECK(Exact(d[2].curve, kDriveCurve) && Exact(d[2].speed, 0.0f) && d[2].points.empty());
    CHECK(Exact(d[3].curve, 1.0f) && Exact(d[3].speed, 400.0f));
  }
}

// The directors up to 0.2.9 took the Police Maverick for a car, and so they drew its drives (Drive::as_a_car): in their films those stay
// that, saved again too. What was recorded of it is as it was, and what is drawn from now on is a flight. Fails when a film of theirs
// has the helicopter going up over the roofs its drive goes under.
void TestTheDrivesDrawnForThePolicesHelicopterStayOnTheGround() {
  const auto with = [](const std::string& features, const std::string& kit) {
    return "{\"format\": \"gta6-director-film\", \"version\": 1, " + features + "\"fps\": 60, \"shots\": [{\"id\": 1, \"length\": 900, \"items\": ["
           "{\"id\": 2, \"kind\": \"vehicle\", \"kit\": \"" + kit + "\", \"drives\": ["
           "{\"start\": 0, \"points\": [[1, 0, 1]]},"
           "{\"start\": 300, \"name\": \"Recording 1\", \"take\": [[0, 0, 0, 0, 0, 0.5, 0.5], [2, 1, 9, 0, 0, 0.5, 0.5]]}]}]}]}";
  };
  const std::string police = "Vehicles/Emergency & Military/polmav/Police Maverick";
  for (const char* before : {"", "\"features\": 7, ", "\"features\": 8, "}) {
    const Film old = Opened(with(before, police));
    const Item& item = ItemOf(old, 0, 0);
    CHECK(item.drives.size() == 2 && item.drives[0].as_a_car && !item.drives[1].as_a_car);
    const std::string again = FilmToText(old);
    CHECK(Has(again, "\"features\": 9") && Has(again, "\"as_a_car\": true"));
    const Film reopened = Opened(again);
    const Item& kept = ItemOf(reopened, 0, 0);
    CHECK(kept.drives.size() == 2 && kept.drives[0].as_a_car && !kept.drives[1].as_a_car);
    // The others went as they go.
    for (const char* other : {"Vehicles/Helicopters/maverick/Maverick", "Vehicles/Emergency & Military/riot/Police Riot"}) {
      const Film film = Opened(with(before, other));
      CHECK(ItemOf(film, 0, 0).drives.size() == 2 && !ItemOf(film, 0, 0).drives[0].as_a_car && !Has(FilmToText(film), "as_a_car"));
    }
  }
  const Film now = Opened(with("\"features\": 9, ", police));
  CHECK(ItemOf(now, 0, 0).drives.size() == 2 && !ItemOf(now, 0, 0).drives[0].as_a_car && !Has(FilmToText(now), "as_a_car"));
}

// Only a vehicle drives: "drives" on another kind of item is left out, and the rest of that item is
// read as it would be without it (as a build from before drives reads every item: by name).
void TestDrivesOfAnythingButAVehicleAreLeftOut() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"actor\", \"name\": \"Lead\", \"kit\": \"k\","
      " \"drives\": [{\"start\": 5, \"points\": [[1, 0, 1]]}],"
      " \"walks\": [{\"start\": 7, \"gait\": \"run\", \"points\": [[2, 0, 2]]}], \"heading\": 45}"));
  const Item& actor = ItemOf(film, 0, 0);
  CHECK(actor.kind == ItemKind::Actor && actor.drives.empty());
  CHECK(actor.name == "Lead" && actor.kit == "k" && Exact(actor.heading, 45.0f));
  CHECK(actor.walks.size() == 1 && actor.walks[0].start == 7 && actor.walks[0].gait == Gait::Run);
}

void TestAKeysEaseIsWrittenByName() {
  Film film = GameFilm();
  Item& camera = film.shots[0].items[0];
  camera.keys = {0, 30};
  camera.views.resize(2);
  camera.views[1].ease = KeyEase::EaseOut;
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"ease\": \"smooth\"") && Has(text, "\"ease\": \"ease-out\""));
  const Film back = Opened(text);
  CHECK(ItemOf(back, 0, 0).views.size() == 2 && ItemOf(back, 0, 0).views[0].ease == KeyEase::Smooth &&
        ItemOf(back, 0, 0).views[1].ease == KeyEase::EaseOut);
}

void TestAnEaseThatIsNoneIsSmooth() {
  // A film from before keys had an ease, and eases no version knows: flown as they always were.
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"camera\", \"keys\": [0, 10, 20, 30, 40], \"views\": [{\"fov\": 40}, "
      "{\"fov\": 41, \"ease\": \"hold\"}, {\"fov\": 42, \"ease\": \"bouncy\"}, {\"fov\": 43, \"ease\": 3}, "
      "{\"fov\": 44, \"ease\": \"LINEAR\"}]}"));
  const Item& camera = ItemOf(film, 0, 0);
  CHECK(camera.views.size() == 5);
  if (camera.views.size() == 5) {
    CHECK(camera.views[0].ease == KeyEase::Smooth && camera.views[1].ease == KeyEase::Hold);
    CHECK(camera.views[2].ease == KeyEase::Smooth && camera.views[3].ease == KeyEase::Smooth &&
          camera.views[4].ease == KeyEase::Smooth);
    CHECK(camera.views[4].fov == 44.0f);                 // the rest of such a view is kept
  }
}

// A camera that works with an actor (core/camera_rig.h): its way, its actor and where he stood at each
// of its keys, written only where there is something to say.
void TestACamerasRigIsWrittenAndRead() {
  Film film = GameFilm();
  Item actor = NewItem(50, ItemKind::Actor, "Actor 1");
  actor.marked = true;
  film.shots[0].items.push_back(actor);
  Item& camera = film.shots[0].items[0];
  const std::string own = FilmToText(film);
  CHECK(!Has(own, "\"rig\"") && !Has(own, "\"subject\"") && !Has(own, "\"anchor\""));
  camera.rig = CameraRig::Follow;
  camera.subject = 50;
  camera.keys = {0, 30};
  camera.views = {Seen(1, 2, 3, 0.5f, -0.25f, 0, 50), Seen(4, 5, 6, 1, 0, 0, 40)};
  camera.views[0].anchored = true;
  camera.views[0].anchor[0] = -0.0f;
  camera.views[0].anchor[1] = 1.5f;
  camera.views[0].anchor[2] = -1234.5678f;
  camera.views[0].anchor_heading = 2.75f;
  const std::string text = FilmToText(film);
  CHECK(Has(text, "\"rig\": \"follow\"") && Has(text, "\"subject\": 50") && Has(text, "\"anchor\": ["));
  const Film back = Opened(text);
  CHECK(Same(back, film));
  const Item& read = ItemOf(back, 0, 0);
  CHECK(read.rig == CameraRig::Follow && read.subject == 50 && read.views.size() == 2);
  if (read.views.size() == 2) {
    CHECK(read.views[0].anchored && !read.views[1].anchored);
    CHECK(Exact(read.views[0].anchor[2], -1234.5678f) && Exact(read.views[0].anchor_heading, 2.75f));
  }
  for (CameraRig rig : {CameraRig::Watch, CameraRig::Eyes}) {
    camera.rig = rig;
    CHECK(ItemOf(Opened(FilmToText(film)), 0, 0).rig == rig);
  }
  // Its own camera that remembers its actor keeps him.
  camera.rig = CameraRig::Own;
  const Film kept = Opened(FilmToText(film));
  CHECK(ItemOf(kept, 0, 0).rig == CameraRig::Own && ItemOf(kept, 0, 0).subject == 50);
}

void TestAFilmFromBeforeRigsFliesItsOwnPaths() {
  const Film film = Opened(OneShot(
      "{\"id\": 2, \"kind\": \"camera\", \"keys\": [0, 10], \"views\": [{\"fov\": 40}, {\"fov\": 41}]}, "
      "{\"id\": 3, \"kind\": \"actor\", \"marked\": true}"));
  const Item& camera = ItemOf(film, 0, 0);
  CHECK(camera.rig == CameraRig::Own && camera.subject == 0 && camera.views.size() == 2);
  if (camera.views.size() == 2) CHECK(!camera.views[0].anchored && !camera.views[1].anchored);
}

// A rig whose subject is not an actor or a vehicle of its shot, or of a way no version knows, is a camera of its own; an
// anchor that is not four numbers is none. One on a vehicle lost it on every opening until 2026-12-22: a camera behind a car
// stood still in the reopened film.
void TestARigWithoutItsActorIsItsOwn() {
  const Film film = Opened(
      "{\"format\": \"gta6-director-film\", \"version\": 1, \"fps\": 60, \"shots\": ["
      "{\"id\": 1, \"length\": 100, \"items\": ["
      "{\"id\": 2, \"kind\": \"camera\", \"rig\": \"watch\", \"subject\": 3}, "
      "{\"id\": 3, \"kind\": \"vehicle\"}, "
      "{\"id\": 4, \"kind\": \"camera\", \"rig\": \"follow\", \"subject\": 9}, "
      "{\"id\": 5, \"kind\": \"camera\", \"rig\": \"unknown\", \"subject\": 6}, "
      "{\"id\": 6, \"kind\": \"actor\"}, "
      "{\"id\": 7, \"kind\": \"camera\", \"rig\": \"eyes\", \"subject\": 8, \"keys\": [0, 10, 20], \"views\": ["
      "{\"anchor\": [1, 2]}, {\"anchor\": [1, 2, \"x\", 4]}, {\"anchor\": [1, 2, 3, 0.5]}]}, "
      "{\"id\": 11, \"kind\": \"camera\", \"rig\": \"follow\", \"subject\": 4}]}, "
      "{\"id\": 10, \"length\": 100, \"items\": [{\"id\": 8, \"kind\": \"actor\"}]}]}");
  CHECK(film.shots.size() == 2);
  CHECK(ItemOf(film, 0, 0).rig == CameraRig::Watch && ItemOf(film, 0, 0).subject == 3);   // a vehicle
  CHECK(ItemOf(film, 0, 6).rig == CameraRig::Own && ItemOf(film, 0, 6).subject == 0);   // another camera
  CHECK(ItemOf(film, 0, 2).rig == CameraRig::Own && ItemOf(film, 0, 2).subject == 0);   // no one
  CHECK(ItemOf(film, 0, 3).rig == CameraRig::Own && ItemOf(film, 0, 3).subject == 6);   // no such way
  const Item& eyes = ItemOf(film, 0, 5);
  CHECK(eyes.rig == CameraRig::Own && eyes.subject == 0);   // an actor of another shot
  CHECK(eyes.views.size() == 3);
  if (eyes.views.size() == 3) {
    CHECK(!eyes.views[0].anchored && !eyes.views[1].anchored && eyes.views[2].anchored);
    CHECK(eyes.views[2].anchor[2] == 3.0f && eyes.views[2].anchor_heading == 0.5f);
  }
}

// A recording made before 2026-12-22 noted the player view of each picture a tick late (StampAsDrawn). A camera carried 5 m
// behind a car at 12 m/s over uneven frames, one of them without a tick: opened, it is beside the car to the centimetre at
// each of its moments, where as written it was up to 60 cm off. One written since is read as it is, and so is a phone's.
void TestAnOlderPlayerViewIsPutWhereItWasDrawn() {
  constexpr double kGaps[] = {2.0, 2.2, 1.9, 2.0, 3.0, 2.0, 1.8, 4.1, 2.1, 2.0, 2.4, 1.9};   // frames of 60
  const auto car = [](double frame) { return 12.0 * frame / 60.0; };
  Film film = Opened(OneShot("{\"id\": 2, \"kind\": \"camera\"}"));
  Item* const camera = &film.shots[0].items[0];
  double tick = 0, drawn = -2.0;
  for (size_t i = 0; i <= std::size(kGaps); ++i) {
    PlayedView seen;
    seen.frame = tick;
    seen.position[0] = static_cast<float>(car(drawn) - 5.0);
    seen.fov = 50;
    camera->played.push_back(seen);
    if (i == std::size(kGaps)) break;
    drawn = kGaps[i] > 4 ? tick + 2.05 : tick;   // where the tick is missing the picture before is a later one
    tick += kGaps[i];
  }
  const auto worst = [&](const Item& of) {
    double most = 0;
    for (const PlayedView& seen : of.played) most = std::max(most, std::fabs(seen.position[0] + 5.0 - car(seen.frame)));
    return most;
  };
  CHECK(worst(*camera) > 0.55);
  std::string text = FilmToText(film);
  const Film since = Opened(text);
  CHECK(ItemOf(since, 0, 0).played.size() == camera->played.size() && std::fabs(worst(ItemOf(since, 0, 0)) - worst(*camera)) < 1e-5);
  const std::string mark = "\"played_as_drawn\": true";
  const size_t at = text.find(mark);
  CHECK(at != std::string::npos);
  if (at == std::string::npos) return;
  text.replace(at, mark.size(), "\"played_as_drawn\": false");
  const Film older = Opened(text);
  CHECK(ItemOf(older, 0, 0).played.size() == camera->played.size() - 1);
  CHECK(ItemOf(older, 0, 0).played.front().frame == 0);
  CHECK(worst(ItemOf(older, 0, 0)) < 0.02);
  text.insert(text.find("\"played_as_drawn\""), "\"phone_walk\": true, ");
  const Film phone = Opened(text);
  CHECK(ItemOf(phone, 0, 0).played.size() == camera->played.size());
}

void TestLookAndSpeedCurvesRoundTrip() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  SetLookKey(&shot.dof_focus_keys, 0, 5.0f, KeyEase::Smooth);
  SetLookKey(&shot.dof_focus_keys, 120, 22.5f, KeyEase::Ease);
  SetLookKey(&shot.dof_blur_keys, 0, 0.8f, KeyEase::Linear);
  SetLookKey(&shot.exposure_keys, 60, -1.25f, KeyEase::Hold);
  SetLookKey(&shot.fade_keys, 0, 1.0f, KeyEase::EaseOut);
  SetLookKey(&shot.fade_keys, 30, 0.0f, KeyEase::EaseIn);
  // The picture's own values, keyed by the diamonds of the Look page (2026-12-15).
  SetLookKey(&shot.brightness_keys, 10, -0.4f, KeyEase::Linear);
  SetLookKey(&shot.sharpness_keys, 20, 2.5f, KeyEase::Smooth);
  SetLookKey(&shot.vignette_keys, 0, 0.0f, KeyEase::Ease);
  SetLookKey(&shot.vignette_keys, 90, 1.75f, KeyEase::Ease);
  SetLookKey(&shot.grain_keys, 45, 6.5f, KeyEase::Hold);
  shot.markers[35] = "First cut";
  shot.capture_in = 20;
  shot.capture_out = 97;
  shot.items.front().camera_bone = 3;
  shot.HoldSpan(46, 66);
  SetLookKey(&shot.temperature_keys, 50, -35);
  SetLookKey(&shot.shadow_tint_keys, 5, -60);
  SetLookKey(&shot.highlight_tint_keys, 6, 45);
  SetLookKey(&shot.matte_keys, 7, 50);
  SetLookKey(&shot.fisheye_keys, 55, 85);
  SetLookKey(&shot.contrast_keys, 50, 40);
  SetSpeedKey(&shot.speed_keys, 0, 1.0f, KeyEase::Ease);
  SetSpeedKey(&shot.speed_keys, 60, 0.25f, KeyEase::Ease);
  SetSpeedKey(&shot.speed_keys, 120, 1.0f, KeyEase::Ease);
  Item focused;
  focused.id = 3;
  focused.kind = ItemKind::Actor;
  shot.items.push_back(focused);
  shot.dof_focus_actor = 3;
  shot.focus_seconds = 0.67f;
  shot.focus_offset = -0.24f;
  shot.focus_u = 0.75f;
  shot.focus_v = 0.3f;
  shot.dof_enabled = true;
  shot.focus_metres = 12.34f;
  shot.blur_amount = 0.8f;
  shot.bokeh_radius = 15.f;
  shot.bokeh_highlights = 0.75f;
  shot.bokeh_blades = 6;

  const std::string text = FilmToText(film);
  CHECK(text.find("look_keys") != std::string::npos);
  CHECK(text.find("speed_keys") != std::string::npos);
  CHECK(text.find("dof_focus_actor") != std::string::npos);
  const Film back = Opened(text);
  CHECK(back.shots.size() == 1);
  const Shot& out = back.shots[0];
  CHECK(out.markers == shot.markers && out.freezes == shot.freezes);
  CHECK(out.capture_in == 20 && out.capture_out == 97);
  CHECK(out.items.front().camera_bone == 3);
  CHECK(out.dof_focus_keys.size() == 2 && out.dof_focus_keys[1].frame == 120 && out.dof_focus_keys[1].ease == KeyEase::Ease);
  CHECK(std::fabs(out.dof_focus_keys[1].value - 22.5f) < 1e-4f);
  CHECK(out.dof_blur_keys.size() == 1 && out.dof_blur_keys[0].ease == KeyEase::Linear);
  CHECK(out.exposure_keys.size() == 1 && out.exposure_keys[0].ease == KeyEase::Hold);
  CHECK(out.fade_keys.size() == 2 && std::fabs(out.fade_keys[0].value - 1.0f) < 1e-4f);
  CHECK(out.brightness_keys.size() == 1 && out.brightness_keys[0].frame == 10 && std::fabs(out.brightness_keys[0].value + 0.4f) < 1e-4f);
  CHECK(out.sharpness_keys.size() == 1 && std::fabs(out.sharpness_keys[0].value - 2.5f) < 1e-4f);
  CHECK(out.vignette_keys.size() == 2 && out.vignette_keys[1].frame == 90 && std::fabs(out.vignette_keys[1].value - 1.75f) < 1e-4f);
  CHECK(out.grain_keys.size() == 1 && out.grain_keys[0].ease == KeyEase::Hold && std::fabs(out.grain_keys[0].value - 6.5f) < 1e-4f);
  for (int i = 0; i < kLookChannelCount; ++i) {
    const LookChannel channel = static_cast<LookChannel>(i);
    CHECK(LookKeysOf(out, channel).size() == LookKeysOf(shot, channel).size());
  }
  CHECK(out.shadow_tint_keys.size() == 1 && out.shadow_tint_keys[0].value == -60 && out.highlight_tint_keys[0].value == 45 &&
        out.matte_keys[0].value == 50);
  CHECK(out.speed_keys.size() == 3 && std::fabs(out.speed_keys[1].speed - 0.25f) < 1e-4f);
  CHECK(out.dof_focus_actor == 3);
  CHECK(out.optical_pull);
  CHECK(out.bokeh_radius == 15 && out.bokeh_highlights == 0.75f && out.bokeh_blades == 6);
  CHECK(Exact(out.focus_seconds, shot.focus_seconds) && Exact(out.focus_offset, shot.focus_offset));
  CHECK(Exact(out.focus_u, shot.focus_u) && Exact(out.focus_v, shot.focus_v));
  CHECK(out.dof_enabled && Exact(out.focus_metres, shot.focus_metres) && Exact(out.blur_amount, shot.blur_amount));

  // A film without curves omits the keys cleanly for backward compatibility.
  const std::string plain = FilmToText(GameFilm());
  CHECK(plain.find("look_keys") == std::string::npos);
  CHECK(plain.find("speed_keys") == std::string::npos);
  CHECK(plain.find("dof_focus_actor") == std::string::npos);
}

void TestActorAimTargetRoundTrip() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  const int cam_id = shot.items.front().id;
  Item a = NewItem(3, ItemKind::Actor, "Actor 1");
  a.aim_target = cam_id;  // Camera 1
  Item b = NewItem(4, ItemKind::Actor, "Actor 2");
  b.aim_has_point = true;
  b.aim_point[0] = 10.0f;
  b.aim_point[1] = 2.0f;
  b.aim_point[2] = -5.0f;
  Item stale = NewItem(5, ItemKind::Actor, "Actor 3");
  stale.aim_target = 999;  // nonexistent target should clear on load
  shot.items.push_back(a);
  shot.items.push_back(b);
  shot.items.push_back(stale);
  const std::string text = FilmToText(film);
  CHECK(text.find("aim_target") != std::string::npos);
  CHECK(text.find("aim_point") != std::string::npos);
  const Film back = Opened(text);
  const auto find = [&](int id) -> const Item* {
    for (const Item& one : back.shots[0].items)
      if (one.id == id) return &one;
    return nullptr;
  };
  CHECK(find(3) && find(3)->aim_target == cam_id && !find(3)->aim_has_point);
  CHECK(find(4) && find(4)->aim_target == 0 && find(4)->aim_has_point && std::fabs(find(4)->aim_point[2] - (-5.0f)) < 1e-4f);
  CHECK(find(5) && find(5)->aim_target == 0);
}

// An actor's outfit is kept by its number; a film without one is written as before actors had any,
// only an actor has one, and a number below none is none.
// The last enemy of a shoot-out was deleted: the next actor gets its number. Fails if anything of the film still names it when it is
// opened, for then it is shot at, watched, or drawn into a fight. What names somebody who is there stays.
void TestNobodyIsNamedWhoIsGone() {
  Film film = GameFilm();
  Shot& shot = film.shots.front();
  shot.items.clear();
  Item shooter = NewItem(3, ItemKind::Actor, "Shooter");
  for (const int target : {4, 9, 5}) {
    GunAim aim;
    aim.from = target * 20;
    aim.until = aim.from + 10;
    aim.target = target;
    shooter.gun.aims.push_back(aim);
    GunShot fired;
    fired.frame = aim.from + 5;
    fired.target = target;
    shooter.gun.shots.push_back(fired);
  }
  std::sort(shooter.gun.aims.begin(), shooter.gun.aims.end(), [](const GunAim& a, const GunAim& b) { return a.from < b.from; });
  std::sort(shooter.gun.shots.begin(), shooter.gun.shots.end(), [](const GunShot& a, const GunShot& b) { return a.frame < b.frame; });
  const std::string act = "fight";
  for (const int other : {4, 9}) {
    Clip clip;
    clip.label = ActClipLabel(act, other);
    clip.start = other * 30;
    clip.length = 20;
    shooter.clips.push_back(clip);
  }
  Item dead = NewItem(4, ItemKind::Actor, "Dead");
  dead.dies_at = 100;
  dead.killed_by = 9;
  Item other_dead = dead;
  other_dead.id = 6;
  other_dead.killed_by = 3;
  shot.items = {shooter, dead, other_dead, NewItem(5, ItemKind::Vehicle, "Car")};
  shot.dof_focus_actor = 9;
  Film read = Opened(FilmToText(film));
  const Shot& now = read.shots.front();
  CHECK(now.items.size() == 4 && now.items[0].gun.aims.size() == 3 && now.items[0].gun.shots.size() == 3);
  if (now.items.size() != 4 || now.items[0].gun.aims.size() != 3 || now.items[0].gun.shots.size() != 3) return;
  const Gunplay& gun = now.items[0].gun;
  CHECK(gun.aims[0].target == 4 && gun.aims[1].target == 0 && gun.aims[2].target == 0);   // 80 at the dead one, 100 at the car, 180 at who is gone
  CHECK(gun.shots[0].target == 4 && gun.shots[1].target == 0 && gun.shots[2].target == 0);
  CHECK(now.items[0].clips.size() == 1 && now.items[0].clips[0].label == ActClipLabel(act, 4));
  CHECK(now.items[1].killed_by == 0 && now.items[1].dies_at == 100 && now.items[2].killed_by == 3);
  CHECK(now.dof_focus_actor == 0);
  for (const int focus : {-1, 5, 4}) {   // the pin, a car, an actor
    film.shots.front().dof_focus_actor = focus;
    CHECK(Opened(FilmToText(film)).shots.front().dof_focus_actor == focus);
  }
}

// Three of a fight are taken out: the film being edited says what it says when it is opened again. Fails if it still names them: the
// weapon stays down in the editor and is raised in the queue's video, and an act with nobody holds a recorded body still.
void TestTheEditorAndTheFileForgetTheSame() {
  Film film = GameFilm();
  Shot& shot = film.shots.front();
  shot.items.clear();
  Item shooter = NewItem(3, ItemKind::Actor, "Shooter");
  Item dead = NewItem(8, ItemKind::Actor, "Dead");
  dead.dies_at = 100;
  dead.killed_by = 4;
  for (const int target : {4, 5, 6, 8}) {
    GunAim aim;
    aim.from = target * 20;
    aim.until = aim.from + 10;
    aim.target = target;
    aim.at[0] = static_cast<float>(target);
    shooter.gun.aims.push_back(aim);
    GunShot fired;
    fired.frame = aim.from + 5;
    fired.target = target;
    fired.at[0] = static_cast<float>(target);
    shooter.gun.shots.push_back(fired);
    Clip clip;
    clip.label = ActClipLabel("fight", target);
    clip.start = target * 30;
    clip.length = 20;
    shooter.clips.push_back(clip);
  }
  shot.items = {shooter, NewItem(4, ItemKind::Actor, "A"), NewItem(5, ItemKind::Actor, "B"), NewItem(6, ItemKind::Actor, "C"), dead};
  shot.dof_focus_actor = 4;
  Document doc(film);
  const auto as_the_file = [&] {
    const std::string text = FilmToText(doc.film());
    return FilmToText(Opened(text)) == text;
  };
  const std::string before = FilmToText(doc.film());
  CHECK(as_the_file());
  CHECK(doc.RemoveItem(4, "Remove A"));
  const auto shooter_now = [&]() -> const Item& { return doc.shot().items.front(); };
  CHECK(as_the_file());
  CHECK(shooter_now().gun.aims[0].target == 0 && shooter_now().gun.aims[0].at[0] == 4.0f && shooter_now().gun.aims[1].target == 5);
  CHECK(shooter_now().gun.shots[0].target == 0 && shooter_now().gun.shots[0].at[0] == 4.0f && shooter_now().gun.shots[1].target == 5);
  CHECK(shooter_now().clips.size() == 3 && shooter_now().clips.front().label == ActClipLabel("fight", 5));
  CHECK(doc.shot().items.back().killed_by == 0 && doc.shot().items.back().dies_at == 100 && doc.shot().dof_focus_actor == 0);
  // The other two at once, as the editor takes out all that are picked.
  Shot* edit = doc.EditShot("Remove actors");
  edit->items.erase(edit->items.begin() + 1, edit->items.begin() + 3);
  NobodyNamedWhoIsGone(edit);
  CHECK(as_the_file());
  CHECK(shooter_now().gun.aims.size() == 4 && shooter_now().gun.aims[2].target == 0 && shooter_now().gun.aims[3].target == 8);
  CHECK(shooter_now().clips.size() == 1 && shooter_now().clips.front().label == ActClipLabel("fight", 8));
  CHECK(doc.Undo() && doc.Undo() && !doc.CanUndo() && FilmToText(doc.film()) == before);   // one step each, and all of it is back
}

void TestAnActorsOutfitIsWrittenAndRead() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  CHECK(FilmToText(film).find("\"outfit\"") == std::string::npos);
  Item dressed = NewItem(3, ItemKind::Actor, "Actor 1");
  dressed.outfit = 26;
  Item plain = NewItem(4, ItemKind::Actor, "Actor 2");
  shot.items.push_back(dressed);
  shot.items.push_back(plain);
  shot.items.front().outfit = 7;   // a camera's is not written
  const std::string text = FilmToText(film);
  CHECK(text.find("\"outfit\": 26") != std::string::npos);
  CHECK(text.find("\"outfit\": 7") == std::string::npos);
  const Film back = Opened(text);
  const auto find = [&](int id) -> const Item* {
    for (const Item& one : back.shots[0].items)
      if (one.id == id) return &one;
    return nullptr;
  };
  CHECK(find(3) && find(3)->outfit == 26);
  CHECK(find(4) && find(4)->outfit == 0);
  CHECK(back.shots[0].items.front().outfit == 0);
  std::string below = text;
  below.replace(below.find("\"outfit\": 26"), 12, "\"outfit\": -3");
  const Film mended = Opened(below);
  for (const Item& one : mended.shots[0].items) CHECK(one.outfit == 0);
  // Which one the film gave by itself, only where that is the one it has.
  CHECK(text.find("outfit_given") == std::string::npos);
  shot.items[1].outfit_given = 26;
  shot.items[2].outfit = 5;
  shot.items[2].outfit_given = 9;
  const Film given = Opened(FilmToText(film));
  CHECK(given.shots[0].items[1].outfit_given == 26 && given.shots[0].items[2].outfit_given == 0);
  // A film from before that was said: of a recording's people it was the film, of one added by hand the person.
  shot.items[1].outfit_given = shot.items[2].outfit_given = 0;
  shot.items[2].passing = true;
  std::string old = FilmToText(film);
  const std::string features = "\"features\": 9";
  CHECK(old.find(features) != std::string::npos && old.find("outfit_given") == std::string::npos);
  old.replace(old.find(features), features.size(), "\"features\": 8");
  const Film before = Opened(old);
  CHECK(before.shots[0].items[1].outfit == 26 && before.shots[0].items[1].outfit_given == 0);
  CHECK(before.shots[0].items[2].outfit == 5 && before.shots[0].items[2].outfit_given == 5);
}

// In a film of 0.2.9 a lead has the clothes of the recording over a look that was theirs by chance: they go on over the first
// one, and what was taken off of the other is forgotten. Everybody else keeps what they have, and so does a film of today.
void TestALeadOfAnOldFilmIsInTheirFirstLook() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  const auto add = [&](int id, const char* kit, int outfit, bool dress) -> Item& {
    Item one = NewItem(id, ItemKind::Actor, "Actor");
    one.kit = kit;
    one.outfit = outfit;
    if (dress) one.dress = {DressPiece{0x601}, DressPiece{0xEC4BD2DEu}};
    one.undress = {0x700};
    shot.items.push_back(one);
    return shot.items.back();
  };
  add(3, "player_story000_00", 44, true).stands_in = true;
  add(4, "player_story000_01", 178, true).passing = true;
  add(5, "player_story000_01", 178, false).passing = true;   // no clothes were read
  add(6, "player_story000_00", 44, true).custom = true;      // dressed by hand
  add(7, "a_m_y_aa_hiphop_casual_mixed_mid_00", 178, true).passing = true;
  const std::string text = FilmToText(film);
  const Film now = Opened(text);
  for (size_t i = 1; i < now.shots[0].items.size(); ++i) {
    CHECK(now.shots[0].items[i].outfit == shot.items[i].outfit && now.shots[0].items[i].undress == shot.items[i].undress);
  }
  std::string old = text;
  const std::string features = "\"features\": 9";
  CHECK(old.find(features) != std::string::npos);
  old.replace(old.find(features), features.size(), "\"features\": 8");
  const Film before = Opened(old);
  CHECK(before.shots[0].items.size() == shot.items.size());
  for (const Item& one : before.shots[0].items) {
    if (one.id == 3 || one.id == 4) {
      CHECK(one.outfit == 1 && one.outfit_given == 1 && one.undress.empty() && one.dress.size() == 2);
    } else if (one.id >= 5) {
      CHECK(one.outfit == (one.id == 6 ? 44 : 178) && one.undress.size() == 1);
    }
  }
  // Saved by this version it says so, and stays.
  const Film again = Opened(FilmToText(before));
  CHECK(again.shots[0].items[1].outfit == 1 && again.shots[0].items[1].outfit_given == 1);
}

// The clothes a recorded actor changes into, and when: a film without any is the same text as before there were some.
void TestTheClothesAnActorChangesIntoAreWrittenAndRead() {
  Film film = GameFilm();
  Item lead = NewItem(3, ItemKind::Actor, "Lucia");
  lead.outfit = lead.outfit_given = 2;
  lead.dress = {DressPiece{0x601}, DressPiece{0x602, 5}};
  film.shots[0].items.push_back(lead);
  const std::string plain = FilmToText(film);
  CHECK(plain.find("dress_sets") == std::string::npos && plain.find("dress_at") == std::string::npos);
  Item& it = film.shots[0].items.back();
  it.dress_sets.resize(2);
  it.dress_sets[0].dress = {DressPiece{0x701, 9}, DressPiece{0x702}};
  it.dress_sets[0].undress = {0x44};
  it.dress_sets[0].dress_parts = {{0x702, 0x55}};
  it.dress_sets[0].outfit = it.dress_sets[0].outfit_given = 5;
  it.dress_sets[1].dress = {DressPiece{0x801}};
  it.dress_sets[1].outfit = 6;
  CHECK(FilmToText(film) == plain);   // no change to any of them
  it.dress_at = {{0, 2}, {1368.45, 0}, {2000.0625, 1}};
  const std::string text = FilmToText(film);
  CHECK(text.find("1368.45") != std::string::npos);
  const Film back = Opened(text);
  const Item& read = back.shots[0].items.back();
  CHECK(read.dress == lead.dress && read.outfit == 2 && read.dress_sets.size() == 2 && read.dress_at.size() == 3);
  if (read.dress_sets.size() != 2 || read.dress_at.size() != 3) return;
  for (size_t i = 0; i < 2; ++i) {
    const DressSet &is = read.dress_sets[i], &was = it.dress_sets[i];
    CHECK(is.dress == was.dress && is.undress == was.undress && is.dress_parts == was.dress_parts && is.outfit == was.outfit &&
          is.outfit_given == was.outfit_given);
  }
  CHECK(read.dress_at[0].frame == 0 && read.dress_at[0].set == 2 && read.dress_at[1].frame == 1368.45 && read.dress_at[1].set == 0 &&
        std::fabs(read.dress_at[2].frame - 2000.0625) < 0.00051 && read.dress_at[2].set == 1);
  CHECK(FilmToText(back) == text);
  // A C Actor has one set of clothes.
  it.custom = true;
  CHECK(FilmToText(film).find("dress_at") == std::string::npos);
}

// Whatever of it is broken goes by itself, and the film opens.
void TestABrokenChangeOfClothesIsLeftOut() {
  const auto read = [](const std::string& sets, const std::string& at, const char* more = "") {
    Film film;
    std::string error;
    CHECK(FilmFromText("{\"format\": \"gta6-director-film\", \"version\": 1, \"title\": \"t\", \"fps\": 24, \"shots\": [{\"id\": 1, \"name\": \"s\", "
                       "\"length\": 1000, \"items\": [{\"id\": 2, \"kind\": \"actor\", \"name\": \"A\", \"dress\": [[1, 9]], \"dress_sets\": " +
                           sets + ", \"dress_at\": " + at + more + "}]}]}",
                       &film, &error));
    CHECK(film.shots.size() == 1 && film.shots[0].items.size() == 1);
    return film.shots.empty() || film.shots[0].items.empty() ? Item{} : film.shots[0].items[0];
  };
  const auto wears = [](const Item& they, double frame) {
    const int set = DressSetAt(they, frame);
    const std::vector<DressPiece>& dress = set == 0 ? they.dress : they.dress_sets[static_cast<size_t>(set - 1)].dress;
    return dress.empty() ? 0 : dress[0].item;
  };
  const std::string sets = "[{\"dress\": [[11, 9]]}, 5, {\"dress\": [[13, 9]]}]";
  // The second is no set: the third is the third still.
  Item they = read(sets, "[[100, 1], [150, 2], [200, 3]]");
  CHECK(wears(they, 99) == 1 && wears(they, 100) == 11 && wears(they, 160) == 11 && wears(they, 200) == 13 && they.dress_sets.size() == 2);
  for (const char* broken : {"7", "{}", "[]", "[100]", "[100, 1, 2]", "[\"a\", 1]", "[100, \"b\"]", "[-1, 1]", "[1e30, 1]", "[1e8, 1]", "[100, 4]", "[100, 1.5]",
                             "[100, -1]", "[100, 1e30]"}) {
    they = read(sets, std::string("[") + broken + ", [300, 3]]");
    CHECK(they.dress_at.size() == 1 && they.dress_sets.size() == 1 && wears(they, 299) == 1 && wears(they, 300) == 13);
  }
  they = read(sets, "[[100, 1], [100, 3], [50, 3], [200, 3]]");
  CHECK(they.dress_at.size() == 2 && wears(they, 60) == 1 && wears(they, 199) == 11 && wears(they, 200) == 13);
  std::string many = "[{\"dress\": [[11, 9]]}";
  for (int i = 0; i < 20; ++i) many += ", {\"dress\": [[12, 9]]}";
  they = read(many + "]", "[[100, 8], [200, 9], [300, 1]]");
  CHECK(wears(they, 250) == 12 && wears(they, 300) == 11 && they.dress_at.size() == 2);
  // Only the clothes nobody puts on, and what is no list.
  for (const Item& none : {read(sets, "[]"), read("5", "[[100, 1]]"), read(sets, "{}"), read(sets, "[[0, 0]]"), read(sets, "[[100, 1]]", ", \"custom\": true")}) {
    CHECK(none.dress_at.empty() && none.dress_sets.empty() && none.dress.size() == 1 && none.dress[0].item == 1);
  }
  // The actor's own are never worn: those that are, are their own, and of more those worn longest in the shot's frames.
  they = read(sets, "[[0, 3]]");
  CHECK(they.dress_at.empty() && they.dress_sets.empty() && wears(they, 0) == 13);
  they = read(sets, "[[0, 1], [990, 3]]");
  CHECK(they.dress.size() == 1 && they.dress[0].item == 11 && they.dress_sets.size() == 1 && wears(they, 989) == 11 && wears(they, 990) == 13);
}

// An actor's weapon (core/weapon_names.h) is kept by its path; a film without one is written as
// before actors had any, and only an actor has one.
void TestAnActorsWeaponIsWrittenAndRead() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  CHECK(FilmToText(film).find("\"weapon\"") == std::string::npos);
  Item armed = NewItem(3, ItemKind::Actor, "Actor 1");
  armed.weapon = "Common/Hardware/Weapons/MG/M250/M250_Ability";
  Item plain = NewItem(4, ItemKind::Actor, "Actor 2");
  shot.items.push_back(armed);
  shot.items.push_back(plain);
  const std::string text = FilmToText(film);
  CHECK(text.find("\"weapon\": \"Common/Hardware/Weapons/MG/M250/M250_Ability\"") != std::string::npos);
  const Film back = Opened(text);
  const auto find = [&](int id) -> const Item* {
    for (const Item& one : back.shots[0].items)
      if (one.id == id) return &one;
    return nullptr;
  };
  CHECK(find(3) && find(3)->weapon == "Common/Hardware/Weapons/MG/M250/M250_Ability");
  CHECK(find(4) && find(4)->weapon.empty());
  // What is not text is no weapon, and a camera has none.
  Film odd;
  std::string error;
  CHECK(FilmFromText("{\"format\": \"gta6-director-film\", \"version\": 1, \"title\": \"t\", \"fps\": 24, "
                     "\"shots\": [{\"id\": 1, \"name\": \"s\", \"length\": 10, \"items\": ["
                     "{\"id\": 2, \"kind\": \"actor\", \"name\": \"Lead\", \"weapon\": 7},"
                     "{\"id\": 3, \"kind\": \"camera\", \"name\": \"Cam\", \"weapon\": \"Common/Hardware/Weapons/MG/M250/M250_Ability\"}]}]}",
                     &odd, &error));
  CHECK(odd.shots.size() == 1 && odd.shots[0].items.size() == 2);
  if (odd.shots.size() == 1 && odd.shots[0].items.size() == 2) {
    CHECK(odd.shots[0].items[0].weapon.empty());
    CHECK(odd.shots[0].items[1].weapon.empty());
  }
}

void TestClipUpperBodyRoundTrip() {
  Film film = GameFilm();
  Item lead = NewItem(3, ItemKind::Actor, "Lead");
  Clip plain{0, 120, "Performances/Gestures/Wave"};
  Clip layered{120, 180, "Performances/Gestures/Flex"};
  layered.upper_body = true;
  lead.clips = {plain, layered};
  film.shots[0].items.push_back(lead);

  const std::string text = FilmToText(film);
  CHECK(text.find("\"upper_body\": true") != std::string::npos);

  Film loaded;
  std::string error;
  CHECK(FilmFromText(text, &loaded, &error));
  const Item* back = nullptr;
  for (const Item& item : loaded.shots[0].items) {
    if (item.id == 3) back = &item;
  }
  CHECK(back != nullptr && back->clips.size() == 2);
  if (back && back->clips.size() == 2) {
    CHECK(!back->clips[0].upper_body);
    CHECK(back->clips[1].upper_body);
  }
}

// Numbers past what a float holds: a player view's moment goes, a joint keeps what it had.
// Which map pieces and insides were switched on as it was recorded is written beside the film: read again it is the same, a film
// without it is written as before, and one with it is of the same version, so that an older editor opens it and passes it over.
void TestHowTheInsidesStoodIsWrittenAndRead() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const std::string without = FilmToText(doc.film());
  auto record = std::make_shared<PlaceRecord>();
  record->seconds = 12.5;
  record->on = {{0x1111, 0}, {0x92345678ABCDEF01ull, 1}};
  record->changes = {{0.25, {0x1111, 3}}, {7.031, {0xFFFFFFFF00000001ull, 0}}};
  InsideSeen bank;
  bank.name = 0xFEDCBA9876543210ull;
  bank.middle[0] = -1353.6f, bank.middle[1] = 5.1f, bank.middle[2] = -804.03f;
  bank.asked_at[0] = -1360.25f, bank.asked_at[1] = 6.7f, bank.asked_at[2] = -811.9f;
  bank.reach = 31.7f;
  bank.piece = 123456;
  bank.state = 3;
  bank.off = true;
  bank.sets = {7, 4000000000u};
  bank.furniture_read = true;
  InsideSeen bare = bank, unread = bank;
  bare.sets.clear(), unread.sets.clear();
  unread.furniture_read = false;
  record->insides = {{0.5, "camera", {}}, {1.75, "Lucia", bank}, {2, "Lucia", bare}, {3, "Lucia", unread}};
  record->lamps = {{1.75, {LampKey(0xFEDCBA98, 7), 0}}, {4.5, {LampKey(0xFEDCBA98, 7), kGroupOff}}};
  doc.EditShot("Places")->places = {{0, false, -30, record}, {ann, true, 600, record}, {77, true, 0, record}, {77, false, 0, record}};
  const std::string text = FilmToText(doc.film());
  CHECK(Has(text, "world_places") && !Has(without, "world_places"));
  Film film;
  std::string error;
  bool newer = true;
  CHECK(FilmFromText(text, &film, &error, nullptr, &newer) && !newer && FilmToText(film) == text);
  const std::vector<WorldPlace>& read = film.shots[0].places;
  CHECK(read.size() == 3);   // not a take of nobody's
  if (read.size() != 3) return;
  CHECK(read[0].from == -30 && !read[0].take && read[0].by == 0 && read[1].from == 600 && read[1].take && read[1].by == ann && read[2].by == 0);
  const PlaceRecord& kept = *read[1].kept;
  CHECK(kept.seconds == 12.5 && kept.on.size() == 2 && kept.on[1].key == 0x92345678ABCDEF01ull && kept.on[1].state == 1);
  CHECK(kept.changes.size() == 2 && kept.changes[0].now.state == 3 && kept.changes[1].seconds == 7.031 && kept.changes[1].now.key == 0xFFFFFFFF00000001ull);
  CHECK(kept.insides.size() == 4 && kept.insides[0].who == "camera" && kept.insides[0].inside.name == 0);
  const InsideSeen& inside = kept.insides[1].inside;
  CHECK(kept.insides[1].seconds == 1.75 && kept.insides[1].who == "Lucia" && StandsAlike(inside, bank) && Exact(inside.middle[2], bank.middle[2]));
  for (int i = 0; i < 3; ++i) CHECK(Exact(inside.asked_at[i], bank.asked_at[i]));
  CHECK(Exact(inside.reach, bank.reach) && inside.piece == bank.piece && inside.state == 3);
  CHECK(inside.furniture_read && kept.insides[2].inside.furniture_read && kept.insides[2].inside.sets.empty() && !kept.insides[3].inside.furniture_read);
  CHECK(kept.lamps.size() == 2 && kept.lamps[0].seconds == 1.75 && kept.lamps[0].now.on() && kept.lamps[1].seconds == 4.5 &&
        kept.lamps[1].now.key == LampKey(0xFEDCBA98, 7) && kept.lamps[1].now.state == kGroupOff);
  // What cannot be is not read, and the film is all the same.
  const auto with = [&](const std::string& entry) {
    std::string made = without;
    made.insert(made.find("\"items\""), "\"world_places\": [" + entry + "], ");
    Film out;
    CHECK(FilmFromText(made, &out, &error));
    const size_t has = out.shots[0].places.size();
    out.shots[0].places.clear();
    CHECK(FilmToText(out) == without);
    return has;
  };
  CHECK(with(R"({"seconds": 5, "groups_on": "00000000000011110 00000000000022221"})") == 1);
  CHECK(with(R"({"seconds": 5, "groups_on": "00000000000022220 00000000000011110"})") == 0);   // not by their keys
  CHECK(with(R"({"seconds": 5, "groups_on": "00000000000011113"})") == 0);                      // one that is off
  CHECK(with(R"({"seconds": 5, "groups_on": "00000000000011114"})") == 0);
  CHECK(with(R"({"seconds": 5, "groups_on": "11110"})") == 0);
  CHECK(with(R"({"seconds": -5, "groups_on": "00000000000011110"})") == 0);
  CHECK(with(R"({"seconds": 5, "groups_changed": "2000 00000000000011110 3000 00000000000011113"})") == 1);
  CHECK(with(R"({"seconds": 5, "groups_changed": "3000 00000000000011110 2000 00000000000011113"})") == 0);
  CHECK(with(R"({"seconds": 5, "groups_changed": "2000 00000000000011110 3000"})") == 0);
  CHECK(with(R"({"seconds": 5, "groups_changed": "2.5 00000000000011110"})") == 0);
  CHECK(with(R"({"seconds": 5, "lamps": "2000 00000000000011110 3000 00000000000011113"})") == 1);
  CHECK(with(R"({"seconds": 5, "lamps": "3000 00000000000011110 2000 00000000000011113"})") == 0);
  CHECK(with(R"({"seconds": 5, "lamps": "2000"})") == 0);
  CHECK(with(R"({"seconds": 5, "insides": [{"at": 1, "who": "camera"}]})") == 1);
  CHECK(with(R"({"seconds": 5, "insides": [{"at": 1}]})") == 0);
  CHECK(with(R"({"seconds": 5, "insides": [{"at": 1, "who": "camera", "name": "0000000000000001", "place": [1, 2, 3], "asked_at": [1, 2, 4], "reach": 9}]})") == 1);
  CHECK(with(R"({"seconds": 5, "insides": [{"at": 1, "who": "camera", "name": "0000000000000001", "place": [1, 2], "asked_at": [1, 2, 4], "reach": 9}]})") == 0);
  CHECK(with(R"({"seconds": 5, "insides": [{"at": 1, "who": "camera", "name": "0000000000000001", "place": [1, 2, 3], "asked_at": [1, 2], "reach": 9}]})") == 0);
  // A film written before it was told where somebody was keeps its insides, and all else with them.
  CHECK(with(R"({"seconds": 5, "groups_on": "00000000000011110", "insides": [{"at": 1, "who": "camera", "name": "0000000000000001", "place": [1, 2, 3], "reach": 9}]})") == 1);
  CHECK(with(R"({"seconds": 5})") == 0);
  // One inside that cannot be read goes alone: the groups and the insides beside it stay, and it is counted.
  {
    std::string made = without;
    made.insert(made.find("\"items\""), R"("world_places": [{"seconds": 5, "groups_on": "00000000000011110", "groups_changed": "2000 00000000000011113",
      "insides": [{"at": 1, "who": "camera"}, {"at": 2, "who": "Lucia", "name": "0000000000000001", "place": [1, 2], "reach": 9}, {"at": 3, "who": "Lucia"}]}], )");
    Film out;
    CHECK(FilmFromText(made, &out, &error) && out.shots[0].places.size() == 1);
    if (out.shots[0].places.size() != 1) return;
    const PlaceRecord& has = *out.shots[0].places[0].kept;
    CHECK(has.on.size() == 1 && has.changes.size() == 1 && has.insides.size() == 2 && has.insides[1].seconds == 3 && has.unread == 1);
    CHECK(!Has(FilmToText(out), "unread"));
  }
  CHECK(with(R"({"take": true, "seconds": 5, "groups_on": "00000000000011110"}, 5, "a", null, [])") == 0);
}

void TestThingWaysAndPlaceLightingRoundTrip() {
  Film film = GameFilm();
  Shot& shot = film.shots[0];
  const std::string plain = FilmToText(film);
  CHECK(plain.find("\"thing_ways\"") == std::string::npos);
  CHECK(plain.find("\"timecycles\"") == std::string::npos);
  CHECK(plain.find("\"lamp_presets\"") == std::string::npos);

  ThingWay cab;
  cab.frame = 30;
  cab.model = 0x123456789ABCDEF0ull;
  cab.kind = kThingWayElevatorCab;
  cab.tag = 0xCAFEBABEu;
  cab.stays = true;
  cab.keys = {
      {0.0f, {10.5f, 20.25f, -3.5f}, {0.0f, 0.0f, 0.0f, 1.0f}, true},
      {2.5f, {10.5f, 32.0f, -3.5f}, {0.0f, 0.7071f, 0.0f, 0.7071f}, true},
  };
  shot.thing_ways.push_back(cab);

  auto place = std::make_shared<PlaceRecord>();
  place->seconds = 10.0;
  place->timecycles = {{0.5, 0x11223344u, 0.75f}, {3.0, 0u, 1.0f}};
  place->lamp_presets = {{1.25, 0xAABBCCDDu, 0x55667788u}, {5.5, 0xAABBCCDDu, 0u}};
  shot.places.push_back({0, false, 0, place});

  const std::string text = FilmToText(film);
  CHECK(text.find("\"thing_ways\"") != std::string::npos);
  CHECK(text.find("\"timecycles\"") != std::string::npos);
  CHECK(text.find("\"lamp_presets\"") != std::string::npos);

  const Film back = Opened(text);
  CHECK(back.shots.size() == 1 && back.shots[0].thing_ways.size() == 1);
  if (back.shots.size() == 1 && back.shots[0].thing_ways.size() == 1) {
    const ThingWay& got = back.shots[0].thing_ways[0];
    CHECK(got.frame == 30 && got.model == cab.model && got.kind == kThingWayElevatorCab && got.tag == cab.tag && got.stays);
    CHECK(got.keys.size() == 2 && std::fabs(got.keys[1].at[1] - 32.0f) < 1e-2f && got.keys[1].shown);
  }
  CHECK(back.shots.size() == 1 && back.shots[0].places.size() == 1 && back.shots[0].places[0].kept != nullptr);
  if (back.shots.size() == 1 && back.shots[0].places.size() == 1 && back.shots[0].places[0].kept) {
    const PlaceRecord& got = *back.shots[0].places[0].kept;
    CHECK(got.timecycles.size() == 2 && got.timecycles[0].hash == 0x11223344u && std::fabs(got.timecycles[0].strength - 0.75f) < 1e-3f &&
          got.timecycles[1].hash == 0u);
    CHECK(got.lamp_presets.size() == 2 && got.lamp_presets[0].target == 0xAABBCCDDu && got.lamp_presets[0].preset == 0x55667788u &&
          got.lamp_presets[1].preset == 0u);
  }
  CHECK(FilmToText(back) == text);
}

// What a shot was made with that was out of the hand by then is written beside the shots, whose rows stay as older versions
// read them; a film without it is read as before.
void TestAThrowIsWrittenAndRead() {
  const std::string head = R"({"format": "gta6-director-film", "version": 1, "shots": [{"items": [{"id": 1, "kind": "actor", "gun": {"held": [[0, 77], [30, 0]], "shots": [[10, 0, 1, 2, 3], [30, 0, 4, 5, 6]])";
  const auto shots = [](const std::string& text) {
    Film film;
    std::string error;
    CHECK(FilmFromText(text, &film, &error));
    for (const Shot& shot : film.shots) {
      if (!shot.items.empty()) return shot.items[0].gun.shots;
    }
    return std::vector<GunShot>{};
  };
  const std::vector<GunShot> old = shots(head + "}}]}]}");
  CHECK(old.size() == 2 && old[0].weapon == 0 && old[1].weapon == 0);
  const std::vector<GunShot> odd = shots(head + R"(, "thrown": [[30, -1], [30], "a", [31, 5], [10, 1.5], [30, 4294967296]]}}]}]})");
  CHECK(odd.size() == 2 && odd[0].weapon == 0 && odd[1].weapon == 0);
  Film film;
  std::string error;
  CHECK(FilmFromText(head + R"(, "thrown": [[30, 1366995952]]}}]}]})", &film, &error));
  const std::string text = FilmToText(film);
  CHECK(text.find("thrown") != std::string::npos);
  const std::vector<GunShot> again = shots(text);
  CHECK(again.size() == 2 && again[0].weapon == 0 && again[1].weapon == 1366995952u && again[1].at[0] == 4);
  CHECK(FilmFromText(head + "}}]}]}", &film, &error) && FilmToText(film).find("thrown") == std::string::npos);
  CHECK(FilmToText(film).find("landed") == std::string::npos && !old[1].landed.known());
  // Where it went off, with its throw; what is no such row is left out.
  const std::vector<GunShot> landed = shots(head + R"(, "landed": [[10, 1, 2, 3, 0, 4], [10, 1, 2, 3, 1], [10, 1, 2, 3, 1, 1.5], [30, 7, 8, 9, 1.5, -1]]}}]}]})");
  CHECK(landed.size() == 2 && !landed[0].landed.known() && landed[1].landed.known() && landed[1].landed.blast == -1);
  CHECK(FilmFromText(head + R"(, "landed": [[30, 7, 8, 9, 1.5, 3]]}}]}]})", &film, &error));
  const std::vector<GunShot> written = shots(FilmToText(film));
  CHECK(written.size() == 2 && !written[0].landed.known() && written[1].landed.at[2] == 9 && written[1].landed.after == 1.5f && written[1].landed.blast == 3);
}

// The game numbers its notes of damaged vehicles anew each time it runs: a film's number is read in the run that wrote it.
void TestADamageNoteIsOfOneRun() {
  Film film;
  film.shots.emplace_back();
  Item car;
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  Drive drive;
  drive.take = {{0, 0, 0, 0, 0}, {1, 2, 0, 0, 0}};
  drive.condition = 7;
  drive.found = {0.5f, 0.25f, true};
  car.drives.push_back(drive);
  film.shots[0].items.push_back(car);
  NameTheRun(13411234567890);
  const std::string text = FilmToText(Opened(FilmToText(film)));
  Film back = Opened(text);
  CHECK(ItemOf(back, 0, 0).drives.size() == 1 && ItemOf(back, 0, 0).drives[0].condition == 7 && ItemOf(back, 0, 0).drives[0].found == drive.found);
  CHECK(FilmToText(back) == text);
  NameTheRun(13411234567891);
  back = Opened(text);
  CHECK(ItemOf(back, 0, 0).drives.size() == 1 && ItemOf(back, 0, 0).drives[0].condition == 0 && ItemOf(back, 0, 0).drives[0].found == DamageLook{});
  NameTheRun(0);
}

void TestNumbersPastAFloatAreLeftOut() {
  const Film film = Opened(OneShot("{\"id\": 2, \"kind\": \"camera\", \"played\": [[0, 1, 2, 3, 0, 0, 0, 50], [1, 1, 2, 3, 1e300, 0, 0, 50], "
                                   "[2, 1, 2, 3, 0, 0, 0, 50]]}, {\"id\": 3, \"kind\": \"actor\", \"pose\": [{\"joint\": \"head\", \"keys\": "
                                   "[{\"frame\": 0, \"turn\": [1e300, 5, 0]}]}]}"));
  const Shot& shot = ShotOf(film, 0);
  CHECK(shot.items.size() >= 2 && shot.items[0].played.size() == 2);
  int joints = 0;
  for (const Item& item : shot.items) {
    for (const PoseTrack& track : item.pose) {
      for (const PoseKey& key : track.keys) {
        ++joints;
        CHECK(key.turn[0] == 0.0f && key.turn[1] == 5.0f);
      }
    }
  }
  CHECK(joints == 1);
}

void TestOpeningViewOf() {
  CameraView view;
  float focus[3] = {};
  bool lock = false;
  // Empty game film has no scene location yet.
  CHECK(!OpeningViewOf(GameFilm().shots[0], 2, &view, focus, &lock));

  // Unkeyed camera + placed actor (like leftoff.gta6film): frames the actor in front of them.
  {
    Film film = GameFilm();
    Item actor = NewItem(3, ItemKind::Actor, "C Actor 1");
    actor.marked = true;
    actor.position[0] = 2125.86f;
    actor.position[1] = 2.41f;
    actor.position[2] = -404.83f;
    actor.faced = true;
    actor.heading = 112.87f;
    film.shots[0].items.push_back(actor);
    CHECK(OpeningViewOf(film.shots[0], 2, &view, focus, &lock));
    CHECK(!lock);
    CHECK(std::fabs(focus[0] - 2125.86f) < 1e-2f && std::fabs(focus[2] - (-404.83f)) < 1e-2f);
    CHECK(view.position[1] > actor.position[1] + 1.0f);
    const float dx = view.position[0] - actor.position[0];
    const float dz = view.position[2] - actor.position[2];
    const float dist = std::sqrt(dx * dx + dz * dz);
    CHECK(dist > 4.0f && dist < 7.0f);
  }

  // Keyed preferred camera: uses its opening key and locks camera view.
  {
    Film film = GameFilm();
    Item& cam = film.shots[0].items[0];
    CameraView k0;
    k0.position[0] = -6956.5f;
    k0.position[1] = 10.0f;
    k0.position[2] = 6402.9f;
    k0.yaw = 0.5f;
    k0.fov = 38.0f;
    cam.keys = {0};
    cam.views = {k0};
    CHECK(OpeningViewOf(film.shots[0], cam.id, &view, focus, &lock));
    CHECK(lock);
    CHECK(std::fabs(view.position[0] - k0.position[0]) < 1e-3f);
    CHECK(std::fabs(view.fov - 38.0f) < 1e-3f);
  }
}

}  // namespace

int main() {
  {
    // Another title and another LUT in a film's text: all else stays letter for letter.
    gta6d::Film film = gta6d::GameFilm();
    film.title = "The \"night\" \\ watch";
    std::string title = "x", lut = "x", named;
    CHECK(gta6d::ReadFilmNames(gta6d::FilmToText(film), &title, &lut) && title == film.title && lut.empty());
    film.look.lut = "Dusk.cube";
    const std::string text = gta6d::FilmToText(film);
    CHECK(gta6d::ReadFilmNames("\xEF\xBB\xBF" + text, &title, &lut) && title == film.title && lut == "Dusk.cube");
    CHECK(gta6d::WithFilmNames(text, "", "", &named) && named == text);
    film.title = "Caf\xC3\xA9 \t1";
    film.look.lut = "Dusk 2.cube";
    CHECK(gta6d::WithFilmNames(text, film.title, film.look.lut, &named) && named == gta6d::FilmToText(film));
    // As another program, or a newer director, may write it: the names inside other things are not the film's.
    const std::string odd = "{ \"look\":{\"x\":[{\"lut_file\":\"no\"}],\"lut_file\":\"a.cube\"},\"later\":{\"title\":\"}\\\"\"},\"format\":\"gta6-director-film\",\"title\":\"One\"}";
    CHECK(gta6d::ReadFilmNames(odd, &title, &lut) == true && title == "One" && lut == "a.cube");
    CHECK(gta6d::WithFilmNames(odd, "Two", "b.cube", &named) &&
          named == "{ \"look\":{\"x\":[{\"lut_file\":\"no\"}],\"lut_file\":\"b.cube\"},\"later\":{\"title\":\"}\\\"\"},\"format\":\"gta6-director-film\",\"title\":\"Two\"}");
    named = "kept";
    for (const std::string& bad : {std::string(), std::string("no film"), std::string("{"), std::string("{\"title\":\"a\"}"), text.substr(0, 12)}) {
      CHECK(!gta6d::ReadFilmNames(bad, &title, &lut) && !gta6d::WithFilmNames(bad, "a", "b", &named) && named == "kept");
    }
  }
  {
    // The videos on its screens under other names, the rest letter for letter.
    const std::string before = "{\"format\":\"gta6-director-film\",\"screen_movie\":\"no\",\"shots\":[ {\"items\":[{\"screen_movie\" : \"file:a.bk2\",\"new\":[1,{\"x\":\"]\"}]},"
                               "{\"kind\":\"actor\"},{\"screen_movie\":\"tv/one\"}]},{\"items\":[]},{\"items\":[{\"screen_movie\":\"file:b.bk2\"}]}],\"later\":2}";
    std::string named, seen;
    const auto each = [&](const std::string& written) {
      seen += written + ";";
      return written == "file:a.bk2" ? std::string("file:\"\xC3\x9C.bk2") : written == "file:b.bk2" ? std::string("file:c.bk2") : written;
    };
    CHECK(gta6d::WithScreenVideos(before, each, &named) && seen == "file:a.bk2;tv/one;file:b.bk2;");
    std::string wanted = before;
    wanted.replace(wanted.find("\"file:a.bk2\""), 12, "\"file:\\\"\xC3\x9C.bk2\"");
    wanted.replace(wanted.find("file:b.bk2"), 10, "file:c.bk2");
    CHECK(named == wanted);
    named = "kept";
    CHECK(!gta6d::WithScreenVideos("{\"shots\":[{\"items\":[{\"screen_movie\":\"file:a.bk2\"}]}]}", each, &named) && named == "kept");
    const std::string cut = before.substr(0, 150);   // nothing is read past its end, or changed
    CHECK(gta6d::WithScreenVideos(cut, each, &named) && named == cut);
  }
  {
    gta6d::Document doc(gta6d::GameFilm());
    doc.SetFilePath("scene.gta6film");
    doc.MarkRecovered();
    CHECK(doc.dirty());
    doc.MarkSaved();
    CHECK(!doc.dirty());
    gta6d::Film film;
    std::string name, error;
    CHECK(gta6d::FilmFromText(gta6d::FilmToText(doc.film(), &doc.file_path()), &film, &error, &name));
    CHECK(name == "scene.gta6film");
    CHECK(gta6d::FilmToText(film).find("recovery_file") == std::string::npos);
    doc = gta6d::Document(gta6d::GameFilm());
    CHECK(doc.file_path().empty());
    CHECK(gta6d::FilmFromText(gta6d::FilmToText(doc.film(), &doc.file_path()), &film, &error, &name));
    CHECK(name.empty());
  }
  TestAFilmComesBackAsItWas();
  TestTheGameFilmComesBack();
  TestTheFilmsWorldIsKept();
  TestTheFilmsLookIsKept();
  TestTheFileAsWritten();
  TestOnlyAFilmIsRead();
  TestANewerFilmIsRefused();
  TestAFilmWithMoreInItSaysSo();
  TestNoFilmIsLongerThanFilmsAre();
  TestAnHourOfRecordingFitsInAFilm();
  TestAFilmNeedsShots();
  TestAnUnknownKindIsNamed();
  TestKeysAreSortedWithTheirViews();
  TestViewsAreMadeToMatchTheKeys();
  TestKeysThatAreNotFramesAreDropped();
  TestAKeyPastTheEndLengthensTheShot();
  TestBadIdsGetNewOnes();
  TestNumbersThatAreNotFiniteAreDefaults();
  TestTheRateIsHeldInRange();
  TestMissingFieldsAreDefaults();
  TestClipsAreKeptAsTheyAre();
  TestAnAnimationClipIsKeptByItsPath();
  TestAClipsSettingsAreWrittenAndRead();
  TestAnActorsWalksAreWrittenAndRead();
  TestAnActorsTakeIsWrittenAndRead();
  TestWalksAreReadInOrderAndWhatIsNotAWalkIsLeftOut();
  TestAnActorsWeaponIsWrittenAndRead();
  TestAnActorsOutfitIsWrittenAndRead();
  TestALeadOfAnOldFilmIsInTheirFirstLook();
  TestTheClothesAnActorChangesIntoAreWrittenAndRead();
  TestABrokenChangeOfClothesIsLeftOut();
  TestAVehiclesDrivesAreWrittenAndRead();
  TestAVehiclesCuesAreWrittenAndRead();
  TestAFilmKnowsARecordedBlast();
  TestAVehiclesEngineIsWrittenOnlyWhenOff();
  TestAFilmWithoutDrivesWritesNone();
  TestDrivesAreReadInOrderAndHeldInRange();
  TestTheDrivesDrawnForThePolicesHelicopterStayOnTheGround();
  TestDrivesOfAnythingButAVehicleAreLeftOut();
  TestAKeysEaseIsWrittenByName();
  TestAnEaseThatIsNoneIsSmooth();
  TestACamerasRigIsWrittenAndRead();
  TestAFilmFromBeforeRigsFliesItsOwnPaths();
  TestARigWithoutItsActorIsItsOwn();
  TestAnOlderPlayerViewIsPutWhereItWasDrawn();
  TestLookAndSpeedCurvesRoundTrip();
  TestActorAimTargetRoundTrip();
  TestNobodyIsNamedWhoIsGone();
  TestTheEditorAndTheFileForgetTheSame();
  TestClipUpperBodyRoundTrip();
  TestOpeningViewOf();
  TestNumbersPastAFloatAreLeftOut();
  TestADamageNoteIsOfOneRun();
  TestAThrowIsWrittenAndRead();
  TestHowTheInsidesStoodIsWrittenAndRead();
  TestThingWaysAndPlaceLightingRoundTrip();
  return test::Finish("film_io_tests");
}
