// What stands around an actor (core/surroundings.h): boxes of a made-up street met by lines as the game's would
// meet them, the scenes that fit each thing, and where the actor stands to play one against it.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/surroundings.h"

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))

using namespace gta6d;

namespace {

struct Box {
  float min[3];
  float max[3];
  bool vehicle = false;
  uint64_t entity = 0;
};

// The first box a segment meets (the ground is one too), with the face's normal.
RayHit Meet(const std::vector<Box>& boxes, const float from[3], const float to[3]) {
  RayHit best;
  float best_t = 2.0f;
  for (const Box& box : boxes) {
    float enter = 0, leave = 1;
    int axis = -1;
    float sign = 0;
    bool miss = false;
    for (int k = 0; k < 3 && !miss; ++k) {
      const float d = to[k] - from[k];
      if (std::fabs(d) < 1e-9f) {
        if (from[k] < box.min[k] || from[k] > box.max[k]) miss = true;
        continue;
      }
      float t0 = (box.min[k] - from[k]) / d, t1 = (box.max[k] - from[k]) / d;
      float s = -1;
      if (t0 > t1) {
        std::swap(t0, t1);
        s = 1;
      }
      if (t0 > enter) {
        enter = t0;
        axis = k;
        sign = s;
      }
      leave = std::min(leave, t1);
      if (enter > leave) miss = true;
    }
    if (miss || axis < 0 || enter >= best_t) continue;
    best_t = enter;
    best.hit = true;
    for (int k = 0; k < 3; ++k) {
      best.point[k] = from[k] + (to[k] - from[k]) * enter;
      best.normal[k] = 0;
    }
    best.normal[axis] = sign;
    best.vehicle = box.vehicle;
    best.entity = box.entity;
  }
  return best;
}

const Box kGround{{-50, -1, -50}, {50, 0, 50}};

std::vector<Surround> Scan(std::vector<Box> boxes) {
  boxes.push_back(kGround);
  const float feet[3] = {0, 0, 0};
  return ScanSurroundings(feet, [&](const float from[3], const float to[3]) { return Meet(boxes, from, to); });
}

const Surround* Find(const std::vector<Surround>& all, SurroundKind kind) {
  for (const Surround& s : all) {
    if (s.kind == kind) return &s;
  }
  return nullptr;
}

float Apart(float a, float b) {
  float d = std::fmod(std::fabs(a - b), 360.0f);
  return d > 180.0f ? 360.0f - d : d;
}

void OpenGround() { CHECK(Scan({}).empty()); }

void AWallAhead() {
  // A wall 0.8 m ahead (heading 0 looks along -z), across the whole way.
  const std::vector<Surround> all = Scan({Box{{-5, 0, -1.0f}, {5, 3, -0.8f}}});
  CHECK(all.size() == 1);
  const Surround* wall = Find(all, SurroundKind::Wall);
  CHECK(wall != nullptr);
  if (!wall) return;
  CHECK(Apart(wall->bearing, 0) < 0.01f);
  CHECK_NEAR(wall->distance, 0.8f, 1e-3f);
  CHECK(Apart(wall->facing, 180) < 0.01f);   // its face looks back along +z
  CHECK(wall->width >= 3 * 22.5f);           // it fills a good part of the circle
  // Its back to it: a third of a metre out from the face, facing away.
  float place[3], heading = 0;
  const float feet[3] = {0, 0, 0};
  PlaceAgainst(*wall, SceneSide::Back, 0.32f, feet, place, &heading);
  CHECK_NEAR(place[2], -0.48f, 1e-3f);
  CHECK_NEAR(place[0], 0.0f, 1e-3f);
  CHECK(Apart(heading, 180) < 0.01f);
  // Facing it.
  PlaceAgainst(*wall, SceneSide::Front, 0.45f, feet, place, &heading);
  CHECK(Apart(heading, 0) < 0.01f);
  // On its left: the wall is to the actor's left, so the actor looks along +x (heading 270).
  PlaceAgainst(*wall, SceneSide::Left, 0.36f, feet, place, &heading);
  CHECK(Apart(heading, 270) < 0.01f);
  PlaceAgainst(*wall, SceneSide::Right, 0.36f, feet, place, &heading);
  CHECK(Apart(heading, 90) < 0.01f);
}

void ACarBeside() {
  // A car's side 0.6 m away along +x (heading 270), its roof at 1.35 m.
  const std::vector<Surround> all = Scan({Box{{0.6f, 0.2f, -2}, {2.6f, 1.35f, 2}, true}});
  const Surround* car = Find(all, SurroundKind::Vehicle);
  CHECK(car != nullptr);
  if (!car) return;
  CHECK(Apart(car->bearing, 270) < 0.01f);
  CHECK_NEAR(car->distance, 0.6f, 1e-3f);
  CHECK_NEAR(car->top, 1.35f, 0.01f);
  CHECK(std::string(SurroundName(car->kind)) == "Car");
  CHECK(Find(all, SurroundKind::Wall) == nullptr);
}

void ARailingBehind() {
  // A rail at waist height 0.6 m behind (+z, heading 180) on nothing: lines under and over it pass.
  const std::vector<Surround> all = Scan({Box{{-3, 0.95f, 0.6f}, {3, 1.05f, 0.65f}}});
  const Surround* rail = Find(all, SurroundKind::Railing);
  CHECK(rail != nullptr);
  if (!rail) return;
  CHECK(Apart(rail->bearing, 180) < 0.01f);
  CHECK_NEAR(rail->distance, 0.6f, 1e-3f);
  CHECK(Find(all, SurroundKind::Table) == nullptr);
}

void ATableAhead() {
  // A table top at 0.75 m, 0.7 m ahead and 0.9 m deep.
  const std::vector<Surround> all = Scan({Box{{-0.5f, 0.72f, -1.6f}, {0.5f, 0.78f, -0.7f}}});
  const Surround* table = Find(all, SurroundKind::Table);
  CHECK(table != nullptr);
  if (!table) return;
  CHECK(Apart(table->bearing, 0) < 0.01f);
  CHECK_NEAR(table->top, 0.78f, 0.01f);
  CHECK(Find(all, SurroundKind::Ledge) == nullptr);
}

void ALedgeBehind() {
  // A low wall to sit on, 0.5 m high, 0.5 m behind, a metre deep.
  const std::vector<Surround> all = Scan({Box{{-2, 0, 0.5f}, {2, 0.5f, 1.5f}}});
  const Surround* ledge = Find(all, SurroundKind::Ledge);
  CHECK(ledge != nullptr);
  if (!ledge) return;
  CHECK(Apart(ledge->bearing, 180) < 0.01f);
  CHECK_NEAR(ledge->top, 0.5f, 0.01f);
  CHECK(Apart(ledge->facing, 0) < 0.01f);   // its face looks along -z, at the feet
}

void ACurbBeside() {
  const std::vector<Surround> all = Scan({Box{{1.0f, 0, -3}, {5, 0.15f, 3}}});
  const Surround* curb = Find(all, SurroundKind::Curb);
  CHECK(curb != nullptr);
  if (!curb) return;
  CHECK(Apart(curb->bearing, 270) < 0.01f);
  CHECK_NEAR(curb->top, 0.15f, 0.01f);
}

// A car's long side right beside the feet is seen at a slant on both hands: one thing, by its entity and by its
// face's way (live, 2026-12-17: Hank fitted 0.32 m from the Carbonizzare had two "Car" chips).
void ALongSideClose() {
  const std::vector<Surround> cars = Scan({Box{{0.35f, 0.2f, -2.2f}, {2.3f, 1.3f, 2.2f}, true, 7}});
  CHECK(cars.size() == 1);
  if (!cars.empty()) {
    CHECK(cars[0].kind == SurroundKind::Vehicle);
    CHECK(Apart(cars[0].bearing, 270) < 0.01f);
    CHECK(cars[0].width >= 135.0f);
  }
  // A wall of the map (no entity) as close: the same, by its face's way.
  const std::vector<Surround> walls = Scan({Box{{0.3f, 0, -5}, {0.6f, 3, 5}}});
  CHECK(walls.size() == 1);
  // Two walls at a corner are two things.
  const std::vector<Surround> corner = Scan({Box{{0.5f, 0, -5}, {0.8f, 3, 5}}, Box{{-5, 0, 0.6f}, {0.5f, 3, 0.9f}}});
  CHECK(corner.size() == 2);
}

// The foot of a post (a line at ankle height meets it, none higher, and no top is found past its face) is no curb
// (live, 2026-12-17: two "Curb" chips round a sign's foot by the blue fence).
void NoCurbWithoutATop() {
  // A round foot 0.15 m high, as thin as a line past its face finds no top: made of a box too narrow to be met
  // from above 0.12 m past it.
  const std::vector<Surround> all = Scan({Box{{-0.05f, 0, -0.62f}, {0.05f, 0.15f, -0.55f}}});
  CHECK(Find(all, SurroundKind::Curb) == nullptr);
}

// A tarp on a fence: its face's normals tilt this way and that by its folds; the face is still turned as the fence
// runs (live, 2026-12-17: Wall Back turned Hank 44 degrees off the blue fence).
void AFoldedFace() {
  std::vector<Box> boxes = {Box{{0.9f, 0, -5}, {1.0f, 2.5f, 5}}, kGround};
  const float feet[3] = {0, 0, 0};
  const std::vector<Surround> all = ScanSurroundings(feet, [&](const float from[3], const float to[3]) {
    RayHit hit = Meet(boxes, from, to);
    if (hit.hit && hit.normal[1] < 0.5f) {
      // Folds: the normal turned by up to 40 degrees, by where it was met.
      const float turn = 0.7f * std::sin(hit.point[2] * 7.0f + hit.point[1] * 3.0f);
      const float x = hit.normal[0], z = hit.normal[2];
      hit.normal[0] = x * std::cos(turn) - z * std::sin(turn);
      hit.normal[2] = x * std::sin(turn) + z * std::cos(turn);
    }
    return hit;
  });
  const Surround* wall = Find(all, SurroundKind::Wall);
  CHECK(wall != nullptr);
  if (wall) CHECK(Apart(wall->facing, 90) < 5.0f);   // its face looks along -x
}

// A low curb, 10 cm (live, 2026-12-17: a 14 cm curb a metre away was not seen when the feet were taken 3 cm over the
// ground; the lowest line went over it at 12 cm).
void ALowCurb() {
  const std::vector<Surround> all = Scan({Box{{0.9f, 0, -3}, {5, 0.10f, 3}}});
  const Surround* curb = Find(all, SurroundKind::Curb);
  CHECK(curb != nullptr);
  if (curb) CHECK_NEAR(curb->top, 0.10f, 0.01f);
}

void SeveralNearestFirst() {
  const std::vector<Surround> all = Scan({Box{{-5, 0, -1.4f}, {5, 3, -1.2f}},         // a wall ahead, 1.2 m
                                          Box{{0.5f, 0.2f, -0.6f}, {2.5f, 1.4f, 0.6f}, true}});   // a car at 0.5 m
  CHECK(all.size() >= 2);
  if (all.size() >= 2) {
    CHECK(all[0].kind == SurroundKind::Vehicle);
    CHECK(all[0].distance <= all[1].distance);
  }
  CHECK(Find(all, SurroundKind::Wall) != nullptr);
}

void ScenesThatFit() {
  const std::vector<std::string> paths = {
      "Scenes/Dance/Stand Dance Techno Med (Female, Male)",
      "Scenes/Lean/Wall Back (Female, Male)",
      "Scenes/Lean/Wall On Left (Female, Male) #1",
      "Scenes/Lean/Railing Front (Female, Male) #1",
      "Scenes/Lean/Railing On Back (Female, Male)",
      "Scenes/Smoke & Drink/Lean Bar On Back Drink (Female, Male)",
      "Scenes/Lean/Counter (Female, Male)",
      "Scenes/Sit/Ledge (Female, Male) #1",
      "Scenes/Sit/Ledge Pool (Female, Male) #1",
      "Scenes/Sit/Curb (Female, Male)",
      "Scenes/Sit/Steps (Female, Male)",
      "Scenes/Sit/Chair At Table (Female, Male) #1",
      "Scenes/Sit/Ground Back on Wall Generic (Female, Male) #1",
      "Scenes/Stand/Browse Table (Female, Male)",
      "Scenes/Animals/Lean Wall Back Dog",
  };
  Surround wall;
  wall.kind = SurroundKind::Wall;
  const std::vector<std::string> on_wall = ScenesFor(wall, paths);
  CHECK(on_wall.size() == 3);
  if (on_wall.size() == 3) {
    CHECK(on_wall[0] == "Scenes/Lean/Wall Back (Female, Male)");
    CHECK(on_wall[1] == "Scenes/Lean/Wall On Left (Female, Male) #1");
    CHECK(on_wall[2] == "Scenes/Sit/Ground Back on Wall Generic (Female, Male) #1");
  }
  Surround car;
  car.kind = SurroundKind::Vehicle;
  car.top = 1.35f;
  const std::vector<std::string> on_car = ScenesFor(car, paths);
  CHECK(std::find(on_car.begin(), on_car.end(), "Scenes/Lean/Railing On Back (Female, Male)") != on_car.end());
  CHECK(std::find(on_car.begin(), on_car.end(), "Scenes/Smoke & Drink/Lean Bar On Back Drink (Female, Male)") != on_car.end());
  CHECK(std::find(on_car.begin(), on_car.end(), "Scenes/Lean/Wall Back (Female, Male)") == on_car.end());
  // A car is leaned on with the back first; facing it, its top 1.35 m up is its roof, no railing: the arms would go into
  // its door.
  if (!on_car.empty()) CHECK(on_car[0] == "Scenes/Lean/Railing On Back (Female, Male)");
  CHECK(std::find(on_car.begin(), on_car.end(), "Scenes/Lean/Railing Front (Female, Male) #1") == on_car.end());
  // A low one (a sports car's roof at 1.15 m) is leaned over as a railing is, after the back's.
  car.top = 1.15f;
  const std::vector<std::string> on_low_car = ScenesFor(car, paths);
  if (on_low_car.size() >= 2) {
    CHECK(on_low_car[0] == "Scenes/Lean/Railing On Back (Female, Male)");
    const auto front = std::find(on_low_car.begin(), on_low_car.end(), "Scenes/Lean/Railing Front (Female, Male) #1");
    CHECK(front != on_low_car.end() && front != on_low_car.begin());
  }
  // A van is a wall to lean on.
  car.top = 2.2f;
  const std::vector<std::string> on_van = ScenesFor(car, paths);
  CHECK(std::find(on_van.begin(), on_van.end(), "Scenes/Lean/Wall Back (Female, Male)") != on_van.end());
  Surround ledge;
  ledge.kind = SurroundKind::Ledge;
  const std::vector<std::string> on_ledge = ScenesFor(ledge, paths);
  CHECK(on_ledge.size() == 2);
  if (on_ledge.size() == 2) {
    CHECK(on_ledge[0] == "Scenes/Sit/Ledge (Female, Male) #1");   // the pool's after it
  }
  Surround table;
  table.kind = SurroundKind::Table;
  const std::vector<std::string> on_table = ScenesFor(table, paths);
  CHECK(std::find(on_table.begin(), on_table.end(), "Scenes/Lean/Counter (Female, Male)") != on_table.end());
  CHECK(std::find(on_table.begin(), on_table.end(), "Scenes/Stand/Browse Table (Female, Male)") != on_table.end());
  CHECK(std::find(on_table.begin(), on_table.end(), "Scenes/Sit/Chair At Table (Female, Male) #1") == on_table.end());
  Surround curb;
  curb.kind = SurroundKind::Curb;
  const std::vector<std::string> on_curb = ScenesFor(curb, paths);
  CHECK(on_curb.size() == 2);
  // The side and the standoff come with the scene.
  const SceneUse lean = SceneUseOf("Scenes/Lean/Wall Back (Female, Male)");
  CHECK(lean.fits && lean.side == SceneSide::Back && lean.standoff > 0.2f && lean.standoff < 0.5f);
  CHECK(SceneUseOf("Scenes/Lean/Railing On Right (Female, Male) #1").side == SceneSide::Right);
  CHECK(SceneUseOf("Scenes/Lean/Railing Front (Female, Male) #1").side == SceneSide::Front);
  CHECK(!SceneUseOf("Scenes/Dance/Stand Dance Techno Med (Female, Male)").fits);
  CHECK(!SceneUseOf("not a scene").fits);
  CHECK(std::string(SideWords(SceneSide::Back)) == "back to it");
  CHECK(std::string(SurroundHeading(SurroundKind::Vehicle)) == "On the car");
  CHECK(KindsOf(car) == (SurroundBit(SurroundKind::Vehicle) | SurroundBit(SurroundKind::Wall)));   // the van
  CHECK(Fits(SceneUseOf("Scenes/Lean/Wall Back (Female, Male)"), KindsOf(car)));
}

// Words of the game's own names that are not what they look like (the review, 2026-12-17): a tablet is not a table,
// a scene sat on a chair, a stool or a bench is not played standing at a table or a bar, a workbench is no bench.
void SeatsAndWholeWords() {
  CHECK(!SceneUseOf("Scenes/Phone & Camera/Stand Tablet (Male)").fits);
  CHECK(!SceneUseOf("Scenes/Phone & Camera/Sit Chair Tablet (Female, Male)").fits);
  CHECK(!SceneUseOf("Scenes/Smoke & Drink/Sit Chair At Table Drink (Female, Male) #1").fits);
  CHECK(!SceneUseOf("Scenes/Smoke & Drink/Sit Bar Stool At Bar Interested Left Drink (Female, Male)").fits);
  CHECK(!SceneUseOf("Scenes/Phone & Camera/Sit Bench At Table Cellphone (Female, Male)").fits);
  CHECK(!SceneUseOf("Scenes/Phone & Camera/Sit Booth At Table Cellphone (Female, Male) #1").fits);
  CHECK(!SceneUseOf("Scenes/Jason/Item Sit Chair At Table Leanfwd Bhandsontable").fits);
  CHECK(!SceneUseOf("Scenes/Buddies/Buddy Sit Sofa Middle Drink Beer").fits);
  // What stays: standing at a table, sat on the ground against a wall, on a ledge, a car part at a workbench.
  const SceneUse at_table = SceneUseOf("Scenes/Stand/Table Baggingpills Reach Left (Male)");
  CHECK(at_table.fits && at_table.kinds == SurroundBit(SurroundKind::Table) && at_table.side == SceneSide::Front);
  const SceneUse on_wall = SceneUseOf("Scenes/Jason/Sit Ground Back on Wall");
  CHECK(on_wall.fits && on_wall.kinds == SurroundBit(SurroundKind::Wall) && on_wall.side == SceneSide::Back);
  CHECK(SceneUseOf("Scenes/Jason/Sit Ledge Top").fits);
  CHECK(SceneUseOf("Scenes/Work & Chores/Stand Workbench Clean Carpart (Male)").kinds == SurroundBit(SurroundKind::Vehicle));
  CHECK(SceneUseOf("Scenes/Lean/Bar Interested Left (Female, Male)").fits);
  CHECK(SceneUseOf("Scenes/Stand/Browse Table (Female, Male)").fits);
  // A table lists none of them.
  const std::vector<std::string> paths = {
      "Scenes/Phone & Camera/Stand Tablet (Male)",
      "Scenes/Smoke & Drink/Sit Chair At Table Drink (Female, Male) #1",
      "Scenes/Smoke & Drink/Sit Bar Stool At Bar Interested Left Drink (Female, Male)",
      "Scenes/Stand/Browse Table (Female, Male)",
  };
  Surround table;
  table.kind = SurroundKind::Table;
  const std::vector<std::string> on_table = ScenesFor(table, paths);
  CHECK(on_table.size() == 1 && on_table[0] == "Scenes/Stand/Browse Table (Female, Male)");
}

// A lamp post, a sign's pole or a tree's trunk is narrow: no railing and no wall, but a post to lean a shoulder on
// (railings\" that arent there"; a pole met by the waist-high
// lines, whose top no line down finds, was taken for a railing).
void APostIsNoRailing() {
  // A pole 0.15 m across, 0.8 m ahead, 3 m tall.
  const std::vector<Surround> pole = Scan({Box{{-0.075f, 0, -0.95f}, {0.075f, 3, -0.8f}}});
  CHECK(Find(pole, SurroundKind::Railing) == nullptr);
  CHECK(Find(pole, SurroundKind::Wall) == nullptr);
  const Surround* post = Find(pole, SurroundKind::Post);
  CHECK(post != nullptr);
  if (post) {
    CHECK(Apart(post->bearing, 0) < 0.01f);
    CHECK(std::string(SurroundName(post->kind)) == "Post");
  }
  // A pole only 1.1 m tall (a bollard, a parking meter): nothing to lean on at all.
  const std::vector<Surround> bollard = Scan({Box{{-0.1f, 0, -0.9f}, {0.1f, 1.1f, -0.7f}}});
  CHECK(bollard.empty());
  // A pillar half a metre across is still a post; a metre across is a wall.
  CHECK(Find(Scan({Box{{-0.25f, 0, -1.2f}, {0.25f, 3, -0.8f}}}), SurroundKind::Post) != nullptr);
  CHECK(Find(Scan({Box{{-0.5f, 0, -1.2f}, {0.5f, 3, -0.8f}}}), SurroundKind::Wall) != nullptr);
  // A real railing beside a pole: the railing stays one.
  const std::vector<Surround> both = Scan({Box{{-3, 0.95f, 0.6f}, {3, 1.05f, 0.65f}}, Box{{0.8f, 0, -0.1f}, {0.95f, 3, 0.05f}}});
  CHECK(Find(both, SurroundKind::Railing) != nullptr);
  CHECK(Find(both, SurroundKind::Post) != nullptr);
}

// More scenes for what is found:
// a post takes the post's and a wall's shoulder leans, a ledge at seat height a bench's scenes, a wall the work done on
// one, a counter or a bar its cleaning.
void MoreScenesThatFit() {
  const std::vector<std::string> paths = {
      "Scenes/Lean/Post On Left (Female, Male)",
      "Scenes/Lean/Post On Right (Female, Male)",
      "Scenes/Lean/Wall On Left (Female, Male) #1",
      "Scenes/Lean/Wall Back (Female, Male)",
      "Scenes/Lean/Railing Front (Female, Male) #1",
      "Scenes/Sit/Bench No Back (Female, Male) #1",
      "Scenes/Sit/Bench (Female, Male) #1",
      "Scenes/Sit/Bench At Table (Female, Male) #1",
      "Scenes/Sit/Bench Onbackrest (Female, Male)",
      "Scenes/Sit/Ledge (Female, Male) #1",
      "Scenes/Work & Chores/Stand Drill Wall (Male)",
      "Scenes/Work & Chores/Stand Hammer Wall (Male)",
      "Scenes/Work & Chores/Stand Clean Bar (Female, Male)",
      "Scenes/Work & Chores/Stand Clean Counter (Male)",
  };
  Surround post;
  post.kind = SurroundKind::Post;
  const std::vector<std::string> on_post = ScenesFor(post, paths);
  CHECK(on_post.size() == 4);
  if (on_post.size() == 4) {
    CHECK(on_post[0] == "Scenes/Lean/Post On Left (Female, Male)");
    CHECK(on_post[1] == "Scenes/Lean/Post On Right (Female, Male)");
  }
  CHECK(std::find(on_post.begin(), on_post.end(), "Scenes/Lean/Wall On Left (Female, Male) #1") != on_post.end());
  CHECK(std::find(on_post.begin(), on_post.end(), "Scenes/Lean/Railing Front (Female, Male) #1") == on_post.end());
  CHECK(std::string(SurroundHeading(SurroundKind::Post)) == "Against the post");
  Surround ledge;
  ledge.kind = SurroundKind::Ledge;
  const std::vector<std::string> on_ledge = ScenesFor(ledge, paths);
  CHECK(on_ledge.size() == 3);
  if (on_ledge.size() == 3) {
    CHECK(on_ledge[0] == "Scenes/Sit/Ledge (Female, Male) #1");
    CHECK(on_ledge[1] == "Scenes/Sit/Bench No Back (Female, Male) #1");
    CHECK(on_ledge[2] == "Scenes/Sit/Bench (Female, Male) #1");
  }
  Surround wall;
  wall.kind = SurroundKind::Wall;
  const std::vector<std::string> on_wall = ScenesFor(wall, paths);
  CHECK(std::find(on_wall.begin(), on_wall.end(), "Scenes/Work & Chores/Stand Drill Wall (Male)") != on_wall.end());
  CHECK(std::find(on_wall.begin(), on_wall.end(), "Scenes/Work & Chores/Stand Hammer Wall (Male)") != on_wall.end());
  CHECK(SceneUseOf("Scenes/Work & Chores/Stand Drill Wall (Male)").side == SceneSide::Front);
  Surround table;
  table.kind = SurroundKind::Table;
  const std::vector<std::string> on_table = ScenesFor(table, paths);
  CHECK(std::find(on_table.begin(), on_table.end(), "Scenes/Work & Chores/Stand Clean Bar (Female, Male)") != on_table.end());
  CHECK(std::find(on_table.begin(), on_table.end(), "Scenes/Work & Chores/Stand Clean Counter (Male)") != on_table.end());
}

}  // namespace

// The picker used to suggest scenes whose hands went through a car's door. Facing a car's side or beside it, the
// arms of a railing's or a bar's scene
// rest at 1 to 1.2 m, where a car has its door and its window; only a top at a railing's height takes them. A van is a
// wall to lean on but not to hold through or work on.
void NoArmsThroughACarsDoor() {
  const std::vector<std::string> paths = {
      "Scenes/Lean/Bar Front (Female, Male)",
      "Scenes/Lean/Bar On Left (Female, Male)",
      "Scenes/Lean/Bar On Right (Female, Male)",
      "Scenes/Lean/Bar On Back (Female, Male)",
      "Scenes/Lean/Railing Front (Female, Male) #1",
      "Scenes/Lean/Railing On Left (Female, Male) #1",
      "Scenes/Lean/Railing On Back (Female, Male)",
      "Scenes/Dance/Lean Bar Front Dance Rock Med (Female, Male)",
      "Scenes/Lean/Wall Back (Female, Male)",
      "Scenes/Lean/Chainlinkfence (Female, Male)",
      "Scenes/Work & Chores/Stand Clean Window (Male)",
      "Scenes/Work & Chores/Stand Drill Wall (Male)",
      "Scenes/Stand/Look Inwindow Creepy (Male)",
      "Scenes/Stand/Browse Window (Female, Male)",
      "Scenes/Lean/Wall Front Drunk (Female, Male)",
      "Scenes/Lean/Wall On Left (Female, Male) #1",
      "Scenes/Work & Chores/Stand Workbench Clean Carpart (Male)",
  };
  const auto has = [](const std::vector<std::string>& list, const char* path) {
    return std::find(list.begin(), list.end(), path) != list.end();
  };
  CHECK(SceneUseOf("Scenes/Lean/Bar Front (Female, Male)").rests);
  CHECK(SceneUseOf("Scenes/Lean/Railing On Left (Female, Male) #1").rests);
  CHECK(!SceneUseOf("Scenes/Lean/Railing On Back (Female, Male)").rests);
  Surround car;
  car.kind = SurroundKind::Vehicle;
  for (const float roof : {1.4f, 1.5f}) {   // a saloon's side
    car.top = roof;
    CHECK(!TopToRestOn(car));
    const std::vector<std::string> on_car = ScenesFor(car, paths);
    CHECK(on_car.size() == 2);   // its back leans
    CHECK(!has(on_car, "Scenes/Work & Chores/Stand Workbench Clean Carpart (Male)"));   // its hands into the door
    CHECK(has(on_car, "Scenes/Lean/Bar On Back (Female, Male)"));
    CHECK(has(on_car, "Scenes/Lean/Railing On Back (Female, Male)"));
  }
  car.top = 2.0f;   // a van: a wall too, with nothing to put the hands through
  const std::vector<std::string> on_van = ScenesFor(car, paths);
  CHECK(has(on_van, "Scenes/Lean/Wall Back (Female, Male)"));
  CHECK(!has(on_van, "Scenes/Lean/Chainlinkfence (Female, Male)"));
  CHECK(!has(on_van, "Scenes/Work & Chores/Stand Clean Window (Male)"));
  CHECK(!has(on_van, "Scenes/Work & Chores/Stand Drill Wall (Male)"));
  CHECK(!has(on_van, "Scenes/Stand/Look Inwindow Creepy (Male)"));   // its hands on the glass: into the door
  CHECK(!has(on_van, "Scenes/Stand/Browse Window (Female, Male)"));
  CHECK(!has(on_van, "Scenes/Lean/Wall Front Drunk (Female, Male)"));
  CHECK(has(on_van, "Scenes/Lean/Wall On Left (Female, Male) #1"));    // a shoulder on its side
  CHECK(!has(on_van, "Scenes/Work & Chores/Stand Workbench Clean Carpart (Male)"));
  car.top = 1.0f;   // at a bonnet: a car part's work over it
  CHECK(has(ScenesFor(car, paths), "Scenes/Work & Chores/Stand Workbench Clean Carpart (Male)"));
  Surround wall;
  wall.kind = SurroundKind::Wall;
  CHECK(has(ScenesFor(wall, paths), "Scenes/Lean/Wall Front Drunk (Female, Male)"));   // a wall keeps them
  CHECK(has(ScenesFor(wall, paths), "Scenes/Stand/Look Inwindow Creepy (Male)"));
  CHECK(!has(on_van, "Scenes/Lean/Bar Front (Female, Male)"));
  // A railing at a railing's height takes them all; one too low for the arms only the back's.
  Surround railing;
  railing.kind = SurroundKind::Railing;
  railing.top = 1.05f;
  CHECK(has(ScenesFor(railing, paths), "Scenes/Lean/Bar Front (Female, Male)"));
  CHECK(has(ScenesFor(railing, paths), "Scenes/Lean/Railing On Left (Female, Male) #1"));
  railing.top = 0.7f;
  CHECK(!has(ScenesFor(railing, paths), "Scenes/Lean/Railing Front (Female, Male) #1"));
  CHECK(has(ScenesFor(railing, paths), "Scenes/Lean/Railing On Back (Female, Male)"));
  // The picture's list of a kind alone, with or without a top to rest on.
  const uint8_t vehicle = SurroundBit(SurroundKind::Vehicle);
  CHECK(!has(ScenesForKinds(vehicle, paths, false), "Scenes/Lean/Bar Front (Female, Male)"));
  CHECK(has(ScenesForKinds(vehicle, paths, true), "Scenes/Lean/Bar Front (Female, Male)"));
}

int main() {
  OpenGround();
  NoArmsThroughACarsDoor();
  AWallAhead();
  ACarBeside();
  ARailingBehind();
  ATableAhead();
  ALedgeBehind();
  ACurbBeside();
  ALongSideClose();
  NoCurbWithoutATop();
  AFoldedFace();
  ALowCurb();
  SeveralNearestFirst();
  ScenesThatFit();
  SeatsAndWholeWords();
  APostIsNoRailing();
  MoreScenesThatFit();
  return test::Finish("surroundings_tests");
}
