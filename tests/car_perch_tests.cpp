#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/actor_copy.h"
#include "core/car_perch.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/game_performances.h"
#include "core/ride.h"
#include "core/underneath.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float within) { return std::fabs(a - b) <= within; }

// Lines straight down along a Cavalcade XL's middle, every 0.2 m from 2.8 m behind its origin, as the game's rays met
// it on 2026-12-18 (an SUV: its back rises straight to the roof; the windshield's glass lets a line through to the
// dashboard).
VehicleShape Cavalcade() {
  std::vector<float> along = {-1, 1.0f};
  for (int i = 0; i < 17; ++i) along.push_back(1.84f);  // -2.4 .. 0.8
  for (float h : {1.5f, 1.40f, 1.36f, 1.32f, 1.29f, 1.27f, 1.25f, 1.18f}) along.push_back(h);  // 1.0 .. 2.4
  along.push_back(-1);
  const std::vector<float> across = {1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.70f, 1.6f, -1};
  return ShapeFromLines(along, -2.8f, 0.2f, across, 0.1f, 1.04f, 0.607f);
}

// A Tailgater S: a saloon with a trunk.
VehicleShape Tailgater() {
  const std::vector<float> along = {-1,   -1,   1.05f, 1.06f, 1.07f, 1.08f, 1.12f, 1.25f, 1.40f, 1.41f, 1.41f, 1.41f, 1.41f,
                                    1.41f, 1.41f, 1.2f, 0.99f, 0.96f, 0.93f, 0.9f, 0.86f, 0.82f, 0.78f, 0.74f, -1};
  const std::vector<float> across = {1.41f, 1.41f, 1.41f, 1.41f, 1.41f, 1.41f, 1.30f, -1};
  return ShapeFromLines(along, -2.6f, 0.2f, across, 0.1f, 0.89f, 0.37f);
}

void TestTheShapeOfAnSuv() {
  const VehicleShape shape = Cavalcade();
  CHECK(shape.known);
  CHECK(Near(shape.front, 2.5f, 0.01f) && Near(shape.back, -2.7f, 0.01f));
  CHECK(Near(shape.roof, 1.84f, 0.001f));
  CHECK(Near(shape.roof_along, -0.8f, 0.01f) && shape.roof_length > 3.0f);
  CHECK(Near(shape.roof_side, 0.75f, 0.01f));
  CHECK(Near(shape.hood, 1.255f, 0.01f));
  CHECK(shape.trunk == 0);  // its back rises to the roof: nothing to sit on there
  const PerchKind* trunk = FindPerch("trunk");
  CHECK(trunk && !PerchFits(*trunk, shape));
  // A roof too high to lean over.
  CHECK(!PerchFits(*FindPerch("roof-lean-right"), shape));
}

// Where the game showed an actor sitting on it right.
void TestThePlacesMeasuredInTheGame() {
  const float feet_below = 1.0f;
  const VehicleShape cavalcade = Cavalcade();
  const PerchPlace hood = PlaceOn(*FindPerch("hood"), cavalcade, feet_below);
  CHECK(Near(hood.across, 0, 0.001f) && Near(hood.along, 2.2f, 0.06f) && Near(hood.up, 0.873f, 0.02f) && hood.turn == 0);
  const PerchPlace lean = PlaceOn(*FindPerch("hood-lean"), cavalcade, feet_below);
  CHECK(Near(lean.along, 2.85f, 0.06f) && Near(lean.up, 0.393f, 0.01f));
  const PerchPlace stand = PlaceOn(*FindPerch("roof"), cavalcade, feet_below);
  CHECK(Near(stand.along, -0.7f, 0.15f) && Near(stand.up, 1.64f, 0.02f));
  const PerchPlace edge = PlaceOn(*FindPerch("roof-right"), cavalcade, feet_below);
  CHECK(Near(edge.across, 0.75f, 0.06f) && Near(edge.up, 1.463f, 0.02f));
  CHECK(Near(edge.turn, -3.14159f / 2, 0.001f));  // facing out, the legs over the side
  const PerchPlace other_edge = PlaceOn(*FindPerch("roof-left"), cavalcade, feet_below);
  CHECK(Near(other_edge.across, -edge.across, 0.001f) && Near(other_edge.turn, -edge.turn, 0.001f));

  const VehicleShape tailgater = Tailgater();
  CHECK(tailgater.trunk > 1.0f && tailgater.trunk < 1.1f);
  const PerchPlace trunk = PlaceOn(*FindPerch("trunk"), tailgater, feet_below);
  CHECK(Near(trunk.along, -1.9f, 0.06f) && Near(trunk.up, 0.92f, 0.02f) && Near(trunk.turn, 3.14159f, 0.001f));
  const PerchPlace over = PlaceOn(*FindPerch("roof-lean-left"), tailgater, feet_below);
  CHECK(Near(over.across, -1.24f, 0.01f) && Near(over.up, 0.63f, 0.01f) && Near(over.turn, -3.14159f / 2, 0.001f));
  CHECK(PerchFits(*FindPerch("roof-lean-left"), tailgater) && PerchFits(*FindPerch("hood"), tailgater));
}

// A van's nose rises straight from its bumper: no hood to sit on.
void TestAVanHasNoHood() {
  std::vector<float> along = {-1, 1.2f};
  for (int i = 0; i < 20; ++i) along.push_back(2.2f);
  for (float h : {2.1f, 1.9f, 1.5f, 1.0f}) along.push_back(h);
  along.push_back(-1);
  const VehicleShape van = ShapeFromLines(along, -2.6f, 0.2f, {2.2f, 2.2f, 2.2f, 2.2f, 2.2f, 2.2f, 2.2f, 2.2f, -1}, 0.1f, 1.0f, 0.5f);
  CHECK(van.known && van.hood == 0);
  CHECK(!PerchFits(*FindPerch("hood"), van) && !PerchFits(*FindPerch("hood-lean"), van));
  CHECK(PerchFits(*FindPerch("roof"), van));
  // Lines that met nothing: no shape, no spots.
  const VehicleShape none = ShapeFromLines({-1, -1, -1}, 0, 0.2f, {}, 0.1f, 1.0f, 0.5f);
  CHECK(!none.known);
  for (const PerchKind& kind : PerchKinds()) CHECK(!PerchFits(kind, none));
}

// Two cars measured in the game: the Cavalcade's tailgate standing open, level at 2.2 m behind its roof, and a
// Cypher with its bonnet up. The roof is the roof, and an open bonnet is no hood to sit on.
void TestOpenLidsAreNoRoofOrHood() {
  std::vector<float> along = {-1, 2.21f, 2.20f, 2.19f, 1.0f};   // the tailgate, open, from -3.4 m; the bumper
  for (int i = 0; i < 17; ++i) along.push_back(1.84f);           // the roof, -2.4 .. 0.8
  for (float h : {1.5f, 1.40f, 1.36f, 1.32f, 1.29f, 1.27f, 1.25f, 1.18f}) along.push_back(h);
  along.push_back(-1);
  const std::vector<float> across = {1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.84f, 1.70f, 1.6f, -1};
  const VehicleShape cavalcade = ShapeFromLines(along, -3.4f, 0.2f, across, 0.1f, 1.04f, 0.607f);
  CHECK(Near(cavalcade.roof, 1.84f, 0.001f) && Near(cavalcade.roof_along, -0.8f, 0.01f) && cavalcade.roof_length > 3.0f);
  CHECK(Near(cavalcade.roof_side, 0.75f, 0.01f) && Near(cavalcade.hood, 1.255f, 0.01f));
  // The Cypher: its trunk at 1.05 m, its roof 1.41 m from -1.0 to 0.2, the windshield's glass, its bonnet raised
  // steeply to 2.05 m over the front (rising through the roof's height just past the glass).
  const std::vector<float> cypher = {-1,    1.05f, 1.04f, 1.04f, 1.05f, 1.10f, 1.25f, 1.41f, 1.41f, 1.41f, 1.41f, 1.41f,
                                     1.41f, 1.41f, 1.2f,  0.95f, 1.4f,  1.7f,  2.05f, 1.6f,  1.2f,  0.85f, -1};
  const VehicleShape sports = ShapeFromLines(cypher, -2.4f, 0.2f, {1.41f, 1.41f, 1.41f, 1.41f, 1.41f, -1}, 0.1f, 0.95f, 0.34f);
  CHECK(Near(sports.roof, 1.41f, 0.01f) && Near(sports.roof_length, 1.4f, 0.01f) && Near(sports.roof_along, -0.4f, 0.01f));
  CHECK(sports.hood == 0 && !PerchFits(*FindPerch("hood"), sports));
  CHECK(sports.trunk > 1.0f && PerchFits(*FindPerch("trunk"), sports));
  // A sunroof's glass lets two lines through to the cabin: the roof goes on past them.
  std::vector<float> sunroof = {-1, 1.0f, 1.84f, 1.84f, 1.84f, 1.3f, 1.25f, 1.84f, 1.84f, 1.84f, 1.84f, 1.3f, 1.2f, -1};
  const VehicleShape glass = ShapeFromLines(sunroof, -1.4f, 0.2f, {1.84f, 1.84f, 1.84f, 1.84f, -1}, 0.1f, 1.0f, 0.6f);
  CHECK(Near(glass.roof, 1.84f, 0.001f) && Near(glass.roof_length, 1.8f, 0.01f));
}

// The lines the plugin cast down onto the person's four cars in the game on 2026-12-18 (gta6director.log, "perch:"):
// the Cavalcade XL with its tailgate open and a glass roof, the Cypher with its bonnet up, a Tailgater S and a Neon.
std::vector<float> Lines(const char* text) {
  std::vector<float> out;
  std::stringstream in(text);
  float one = 0;
  while (in >> one) out.push_back(one);
  return out;
}

void TestTheCarsSeenInTheGame() {
  const VehicleShape cavalcade = ShapeFromLines(
      Lines("2.19 2.21 2.21 0.78 1.99 1.87 1.87 1.87 1.87 1.87 1.87 1.88 0.46 0.46 0.45 0.44 1.01 1.03 1.81 1.75 1.36 1.36 1.34 1.35 "
            "1.33 1.31 1.28 1.25 1.19 -1.00 -1.00 -1.00 -1.00"),
      -3.13f, 0.2f, {}, 0.1f, 1.03f, 0.61f);
  CHECK(Near(cavalcade.roof, 1.87f, 0.02f) && cavalcade.roof_length >= 2.8f - 1e-3f);
  CHECK(Near(cavalcade.roof_along, -0.8f, 0.2f));   // its roof is from -2.2 to 0.6 (rays every 0.2 m by hand)
  CHECK(Near(cavalcade.hood, 1.257f, 0.01f) && cavalcade.trunk == 0);
  const VehicleShape cypher = ShapeFromLines(
      Lines("-1.00 -1.00 0.62 1.03 1.05 1.07 1.07 1.01 1.33 1.37 1.40 1.41 1.40 1.39 1.35 1.26 1.02 1.00 1.31 1.61 1.84 2.05 0.82 "
            "0.79 0.72 -1.00 -1.00 -1.00 -1.00"),
      -2.71f, 0.2f, {}, 0.1f, 0.85f, 0.34f);
  CHECK(Near(cypher.roof, 1.38f, 0.02f) && Near(cypher.roof_along, -0.41f, 0.01f) && cypher.roof_length < 2.0f);
  CHECK(cypher.hood == 0 && Near(cypher.trunk, 1.05f, 0.03f));   // its bonnet stands open
  const VehicleShape tailgater = ShapeFromLines(
      Lines("-1.00 -1.00 0.61 1.05 1.08 1.07 1.06 1.30 1.36 1.40 1.42 1.42 1.42 1.42 1.40 1.37 0.83 0.99 1.00 0.99 0.97 0.94 0.91 "
            "0.84 0.75 -1.00 -1.00 -1.00 -1.00"),
      -2.72f, 0.2f, {}, 0.1f, 0.88f, 0.37f);
  CHECK(Near(tailgater.roof, 1.39f, 0.03f) && Near(tailgater.trunk, 1.06f, 0.02f) && Near(tailgater.hood, 0.86f, 0.03f));
  const VehicleShape neon = ShapeFromLines(
      Lines("-1.00 -1.00 -1.00 0.88 0.92 0.96 0.96 0.96 0.96 1.22 1.25 1.27 1.30 1.29 1.28 1.26 1.21 1.14 0.86 0.86 0.84 0.82 0.79 "
            "0.75 0.69 0.60 0.48 -1.00 -1.00 -1.00"),
      -2.85f, 0.2f, {}, 0.1f, 0.82f, 0.63f);
  CHECK(Near(neon.roof, 1.26f, 0.03f) && neon.trunk > 0.9f && neon.hood > 0.5f);
}

void TestTheMarkersAndTheWorld() {
  const VehicleShape cavalcade = Cavalcade();
  float marker[3];
  PerchMarker(*FindPerch("hood"), cavalcade, marker);
  CHECK(Near(marker[1], 2.15f, 0.01f) && Near(marker[2], cavalcade.hood, 0.001f));
  PerchMarker(*FindPerch("side-right"), cavalcade, marker);
  CHECK(marker[0] > 1.04f && marker[2] == 0);  // on the ground, out from the body
  // Facing 0 a vehicle looks along -z, its right is +x.
  const float ground[3] = {10, 3, 20};
  const float local[3] = {1, 2, 0.5f};
  float world[3];
  PerchToWorld(local, ground, 0, world);
  CHECK(Near(world[0], 11, 1e-4f) && Near(world[1], 3.5f, 1e-4f) && Near(world[2], 18, 1e-4f));
  // A quarter turn left: it looks along -x, its right is -z.
  PerchToWorld(local, ground, 3.14159265f / 2, world);
  CHECK(Near(world[0], 8, 1e-4f) && Near(world[2], 19, 1e-4f));
}

void TestTheKindsAndTheirPoses() {
  CHECK(FindPerch("hood") && !FindPerch("bonnet") && !FindPerch(""));
  CHECK(PerchPose(*FindPerch("trunk"), false) == "Performances/On a car/Sit on the trunk (Man)");
  CHECK(PerchPose(*FindPerch("trunk"), true) == "Performances/On a car/Sit on the trunk (Woman)");
  // Every key is its own, and a side's twin is on the other side.
  for (const PerchKind& kind : PerchKinds()) {
    int same = 0;
    for (const PerchKind& other : PerchKinds()) same += std::string(kind.key) == other.key;
    CHECK(same == 1);
    CHECK(kind.lowest < kind.highest);
  }
  // Each pose is in the shipped list of performances.
  std::ifstream file("data/performances.txt", std::ios::binary);
  CHECK(file.good());
  std::stringstream text;
  text << file.rdbuf();
  const std::vector<GamePerformance> list = ParsePerformances(text.str());
  for (const PerchKind& kind : PerchKinds()) {
    CHECK(FindPerformance(list, PerchPose(kind, false)) != nullptr);
    CHECK(FindPerformance(list, PerchPose(kind, true)) != nullptr);
  }
}

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items)
    if (item.id == id) return &item;
  return nullptr;
}

// What goes on under the clips: the vehicle's pose or a performance of its own, and the gestures laid over it.
void TestGesturesGoOverWhatIsUnderneath() {
  const char* point = "Performances/Gestures/Make a point, angry, in front (Man) 1";
  const char* sit = "Performances/On a car/Sit on the hood (Man)";
  const char* lean = "Performances/Sitting and leaning/Lean back on a wall (Man)";
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  doc.EditItem(ann, "clips")->clips = {{0, 10, point}, {10, 10, sit}, {20, 10, "Scenes/Lean/Wall Back"}, {30, 10, point}};
  doc.EndGesture();
  const auto over = [&] {
    std::string out;
    for (const Clip& clip : Find(doc, ann)->clips) out += clip.upper_body ? 'o' : '-';
    return out;
  };
  CHECK(UnderneathOf(doc.shot(), *Find(doc, ann)).empty() && !GesturesGoOver(*Find(doc, ann)));
  // Standing on the roof they have their whole body; leaning on the hood their gestures go over it, in the same step.
  CHECK(PerchActor(&doc, ann, car, "roof"));
  CHECK(over() == "----" && UnderneathOf(doc.shot(), *Find(doc, ann)) == "Stand on the roof");
  CHECK(PerchActor(&doc, ann, car, "hood-lean"));
  CHECK(over() == "o--o" && UnderneathOf(doc.shot(), *Find(doc, ann)) == "Lean back on the hood");
  CHECK(doc.Undo());
  CHECK(over() == "----" && Find(doc, ann)->perch_spot == "roof");
  // A performance of its own comes before the spot's pose; only a performance can be one.
  CHECK(PutUnderneath(&doc, ann, lean));
  CHECK(over() == "o--o" && UnderneathOf(doc.shot(), *Find(doc, ann)) == lean);
  CHECK(!PutUnderneath(&doc, ann, lean) && !PutUnderneath(&doc, ann, "Scenes/Lean/Wall Back") && !PutUnderneath(&doc, car, lean));
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error));
  for (const Item& item : read.shots[0].items) CHECK(item.under == (item.id == ann ? lean : ""));
  CHECK(PutUnderneath(&doc, ann, ""));
  CHECK(Find(doc, ann)->under.empty() && over() == "o--o");
  CHECK(FilmToText(doc.film()).find("\"under\"") == std::string::npos);
  // Over and over by the film's time: its own from the film's start, two on a vehicle at other moments.
  Item one, two;
  one.id = 1;
  two.id = 2;
  one.under = lean;
  CHECK(std::fabs(UnderneathPhase(one, 0, 4)) < 1e-6 && std::fabs(UnderneathPhase(one, 9, 4) - 0.25) < 1e-6);
  one.under.clear();
  CHECK(std::fabs(UnderneathPhase(one, 9, 4) - UnderneathPhase(two, 9, 4)) > 0.05);
  CHECK(UnderneathPhase(one, 9, 0) == 0);
}

// The film keeps who is on which vehicle where: one undo step each, one actor a spot, never riding it too.
void TestTheFilmKeepsWhoIsOnAVehicle() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const int bob = doc.AddItem(ItemKind::Actor, "Bob");
  CHECK(PerchLabel(doc.shot(), *Find(doc, ann)) == "On foot");
  CHECK(PerchActor(&doc, ann, car, "hood"));
  CHECK(Find(doc, ann)->perch == car && Find(doc, ann)->perch_spot == "hood");
  CHECK(VehiclePerchedOn(doc.shot(), *Find(doc, ann)) == Find(doc, car));
  CHECK(PerchLabel(doc.shot(), *Find(doc, ann)) == "Banshee, sit on the hood");
  CHECK(!PerchActor(&doc, ann, car, "hood"));          // there already
  CHECK(!PerchActor(&doc, ann, car, "bonnet"));        // no such spot
  CHECK(!PerchActor(&doc, ann, ann, "roof"));          // no vehicle
  // Bob on the same spot: Ann goes back to her mark, in the same step.
  CHECK(PerchActor(&doc, bob, car, "hood"));
  CHECK(Find(doc, ann)->perch == 0 && Find(doc, bob)->perch == car);
  CHECK(PercherOn(doc.shot(), car, "hood") == bob && PercherOn(doc.shot(), car, "hood", bob) == 0);
  CHECK(doc.Undo());
  CHECK(Find(doc, ann)->perch == car && Find(doc, bob)->perch == 0);
  CHECK(doc.Redo());
  // Seated, it is off the hood; put on the roof, out of the seat.
  CHECK(SeatActor(&doc, bob, car, 1));
  CHECK(Find(doc, bob)->perch == 0 && Find(doc, bob)->rides == car);
  CHECK(PerchActor(&doc, bob, car, "roof"));
  CHECK(Find(doc, bob)->rides == 0 && Find(doc, bob)->perch_spot == "roof");
  CHECK(PerchActor(&doc, bob, 0, std::string()));
  CHECK(Find(doc, bob)->perch == 0 && Find(doc, bob)->perch_spot.empty());
  CHECK(!PerchActor(&doc, bob, 0, std::string()));     // off already
}

void TestASavedFilmKeepsThem() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const int bob = doc.AddItem(ItemKind::Actor, "Bob");
  CHECK(PerchActor(&doc, ann, car, "roof-left"));
  const std::string text = FilmToText(doc.film());
  CHECK(text.find("\"perch_spot\": \"roof-left\"") != std::string::npos);
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == ann) CHECK(item.perch == car && item.perch_spot == "roof-left");
    if (item.id == bob) CHECK(item.perch == 0 && item.perch_spot.empty());
  }
  // On what is no vehicle of the shot, or on a spot another has, it is read on its mark.
  Film bad = doc.film();
  for (Item& item : bad.shots[0].items) {
    if (item.id == bob) {
      item.perch = car;
      item.perch_spot = "roof-left";
    }
  }
  Film mended;
  CHECK(FilmFromText(FilmToText(bad), &mended, &error));
  int on = 0;
  for (const Item& item : mended.shots[0].items) on += item.perch == car ? 1 : 0;
  CHECK(on == 1);
  bad = doc.film();
  bad.shots[0].items.erase(std::remove_if(bad.shots[0].items.begin(), bad.shots[0].items.end(), [&](const Item& item) { return item.id == car; }),
                           bad.shots[0].items.end());
  CHECK(FilmFromText(FilmToText(bad), &mended, &error));
  for (const Item& item : mended.shots[0].items) CHECK(item.perch == 0 && item.perch_spot.empty());
  // A film without one is written as before.
  Document plain(GameFilm());
  plain.AddItem(ItemKind::Actor, "Cy");
  CHECK(FilmToText(plain.film()).find("perch") == std::string::npos);
}

// One actor a spot: a copy of an actor on a hood stands beside it instead, and a copy of the shot has the copy of the actor
// on the copy of the vehicle (it pointed at the first shot's vehicle and was lost on the next load).
void TestCopiesKeepOneActorASpot() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  CHECK(PerchActor(&doc, ann, car, "hood"));
  const Item copy = CopyOfActor(*Find(doc, ann), {1.0f, 0.0f, 0.0f});
  CHECK(copy.perch == 0 && copy.perch_spot.empty());
  CHECK(doc.DuplicateShot());
  const Item* car_copy = nullptr;
  const Item* ann_copy = nullptr;
  for (const Item& item : doc.shot().items) {
    if (item.name == "Banshee") car_copy = &item;
    if (item.name == "Ann") ann_copy = &item;
  }
  CHECK(car_copy && ann_copy && car_copy->id != car && ann_copy->id != ann);
  CHECK(car_copy && ann_copy && ann_copy->perch == car_copy->id && ann_copy->perch_spot == "hood");
  CHECK(ann_copy && VehiclePerchedOn(doc.shot(), *ann_copy) == car_copy);
}

}  // namespace

int main() {
  TestTheFilmKeepsWhoIsOnAVehicle();
  TestGesturesGoOverWhatIsUnderneath();
  TestCopiesKeepOneActorASpot();
  TestASavedFilmKeepsThem();
  TestTheShapeOfAnSuv();
  TestThePlacesMeasuredInTheGame();
  TestAVanHasNoHood();
  TestOpenLidsAreNoRoofOrHood();
  TestTheCarsSeenInTheGame();
  TestTheMarkersAndTheWorld();
  TestTheKindsAndTheirPoses();
  return test::Finish("car_perch_tests");
}
