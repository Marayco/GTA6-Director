// The lines about the things near the leads (plugin/thing_notes.cpp) as a recording has them, on a made-up game: a crate that is taken
// up, carried, put on a pickup and driven off, one the game makes anew in the hand and out of it or hides instead, stores that cannot be
// read for a while, and how little is asked of the game.

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "plugin/thing_notes.cpp"

using namespace gta6d;

namespace {

struct Made {
  uint64_t model = 0;
  bool of_the_map = false, shown = true;
  float at[3] = {};
  uint32_t on = 0;       // the number of what it hangs on
  int bone = 20;         // ... and where: kRightBone
  uint32_t script = 0;   // the thread that has it
  bool referred = false;
  bool ours = false;
};
struct World {
  double now = 1000;
  uint64_t looked = 0;
  double next_look = 0;
  std::vector<pools::Kept> look;
  std::map<uint32_t, Made> things;
  std::map<uint32_t, std::pair<uint64_t, std::vector<float>>> cars;   // the model, and where
  float car_turn[3] = {};
  bool cars_known = true;   // they have a reference: the recorder has asked for it
  bool reads = true;
  bool says = true;      // whose a thing is
  uint32_t used = 1000;
  int around = 0, asked = 0, referred = 0, places = 0;   // calls
  uint32_t walks = 0;    // through the store, the recorder's too
  int recorder = 0;      // it has one in so many ticks, 0: none
  int tick = 0;
  std::vector<std::string> lines;
  std::vector<body_capture::Seen> people;
};
World w;

constexpr uint32_t kPlayerNumber = 0x00460001, kLeadNumber = 0x00460002, kPasser = 0x00460003, kPickup = 0x00440005;
constexpr uint64_t kCrateModel = 0xC4A7E;
constexpr int kRightBone = 20, kBackBone = 5;

natives::Entity EntityOf(uint32_t number) { return {number, 1}; }
uint32_t NumberOf(const natives::Entity& entity) { return entity.b == 1 ? static_cast<uint32_t>(entity.a) : 0; }

}  // namespace

// The game as the lines see it.
namespace gta6d::log {
void Line(const char* format, ...) {
  char text[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof text, format, args);
  va_end(args);
  w.lines.push_back(text);
}
}  // namespace gta6d::log
namespace gta6d::game {
natives::Vec3 ToGame(const float at[3]) { return {at[0], -at[2], at[1]}; }
void FromGame(const natives::Vec3& at, float out[3]) { out[0] = at.x, out[1] = at.z, out[2] = -at.y; }
Entity Player() { return EntityOf(kPlayerNumber); }
bool Turn(const Entity& entity, float turn[3]) {
  if (!entity.valid()) return false;
  std::copy_n(w.car_turn, 3, turn);
  return true;
}
}  // namespace gta6d::game
namespace gta6d::props {
bool Owns(const natives::Entity& object) {
  const auto it = w.things.find(NumberOf(object));
  return it != w.things.end() && it->second.ours;
}
}  // namespace gta6d::props
namespace gta6d::scene_props {
int ItemOf(const natives::Entity&) { return 0; }
}  // namespace gta6d::scene_props
namespace gta6d::spawn {
std::vector<natives::Entity> Unclaimed() { return {}; }
}  // namespace gta6d::spawn
namespace gta6d::script_gate {
int32_t OwnerOf(const natives::Entity& entity) {
  const auto it = w.things.find(NumberOf(entity));
  return it == w.things.end() ? 0 : static_cast<int32_t>(it->second.script);
}
bool Nobodys(const natives::Entity& entity) { return w.says && entity.valid() && OwnerOf(entity) == 0; }
uint32_t HashOf(int32_t thread) { return 0xABC00000u + static_cast<uint32_t>(thread); }
}  // namespace gta6d::script_gate
namespace gta6d::body_rig {
bool Read(const natives::Entity& ped, Rig* rig, std::string*) {
  rig->ped = ped;
  rig->hands.assign(40, 0);
  rig->palms[0] = kRightBone;
  rig->palms[1] = 30;
  return true;
}
bool Still(const Rig&) { return true; }
uint32_t IdOf(const Rig&, int bone) { return 0xB0000000u + static_cast<uint32_t>(bone); }
}  // namespace gta6d::body_rig
namespace gta6d::scenery {
const std::vector<pools::Kept>& LastLook() { return w.look; }
uint64_t LookedAt() { return w.looked; }
}  // namespace gta6d::scenery
namespace gta6d::pools {
bool Known(const natives::Entity&) { return true; }
bool Around(Kind, const float place[3], float within, std::vector<Near>* out, size_t*, size_t) {
  ++w.around;
  ++w.walks;
  out->clear();
  if (!w.reads) return false;
  for (const auto& [number, it] : w.things) {
    const float away = std::hypot(it.at[0] - place[0], it.at[1] - place[1], it.at[2] - place[2]);
    if (away > within) continue;
    Near& one = out->emplace_back();
    one.number = number;
    one.model = it.model;
    one.away = away;
    one.shown = it.shown;
    one.population = 7;
    if (it.referred) one.entity = EntityOf(number);
    one.fastened = it.on != 0;
    one.on_number = it.on;
    one.on_model = it.on != 0 ? 0xFE : 0;
    one.on = it.on != 0 ? EntityOf(it.on) : natives::Entity{};
    one.bone = it.on == 0 ? -1 : it.bone;
    one.offset[1] = 0.25f;
    one.turn[3] = 1;
  }
  std::sort(out->begin(), out->end(), [](const Near& a, const Near& b) { return a.away < b.away; });
  return true;
}
bool Ask(uint32_t number, More* out, Kind kind) {
  ++w.asked;
  *out = {};
  if (kind == Kind::Vehicles) {
    if (w.cars_known) out->known = EntityOf(number);
    return w.reads && w.cars.count(number) != 0;
  }
  const auto it = w.things.find(number);
  if (!w.reads || it == w.things.end()) return false;
  out->model = it->second.model;
  out->fastened = it->second.on != 0;
  out->on_number = it->second.on;
  out->state = it->second.of_the_map ? 0x100 : 0;
  out->flags = it->second.shown ? 1 : 0;
  out->bone = it->second.on == 0 ? -1 : it->second.bone;
  const natives::Vec3 at = game::ToGame(it->second.at);
  out->at[0] = at.x, out->at[1] = at.y, out->at[2] = at.z;
  if (it->second.referred) out->known = EntityOf(number);
  return true;
}
natives::Entity ReferenceTo(uint32_t number, Kind kind) {
  if (kind == Kind::Vehicles) {
    if (!w.cars_known) ++w.referred, ++w.used;
    w.cars_known = true;
    return EntityOf(number);
  }
  const auto it = w.things.find(number);
  if (it == w.things.end()) return {};
  if (!it->second.referred) ++w.referred, ++w.used;
  it->second.referred = true;
  return EntityOf(number);
}
References Count() { return {w.used, 1850, w.used}; }
uint32_t Walks() { return w.walks; }
bool Places(Kind, std::vector<Place>* out, bool) {
  ++w.places;
  out->clear();
  for (const auto& [number, it] : w.cars) {
    Place& one = out->emplace_back();
    one.number = number;
    one.model = it.first;
    std::copy_n(it.second.begin(), 3, one.at);
  }
  return true;
}
}  // namespace gta6d::pools

namespace {

constexpr double kStart = 1000;

void Somebody(uint32_t number, float x, bool own, bool other) {
  body_capture::Seen one;
  one.ped = EntityOf(number);
  one.own = own;
  one.with = own || other;
  one.close = other;
  one.place[0] = x;
  one.place[1] = 1;
  w.people.push_back(one);
}
Made& Put(uint32_t number, float x, float y = 0.2f, uint64_t model = kCrateModel) {
  Made& one = w.things[number];
  one.model = model;
  one.at[0] = x;
  one.at[1] = y;
  return one;
}
void Begin() {
  w = World{};
  Somebody(kPlayerNumber, 0, true, false);
  thing_notes::Reset();
}
// One tick as record.cpp has them: scenery's look first, four a second.
void Tick() {
  w.now += 1.0 / 60;
  if (w.recorder != 0 && w.tick++ % w.recorder == 0) ++w.walks;
  if (w.now >= w.next_look && w.reads) {
    ++w.walks;
    w.next_look = w.now + 0.25;
    w.looked += 250;
    w.look.clear();
    for (const auto& [number, it] : w.things) {
      pools::Kept& one = w.look.emplace_back();
      one.number = number;
      one.flags = it.shown ? 1 : 0;
      one.state = it.of_the_map ? 0x100 : 0;
      const natives::Vec3 at = game::ToGame(it.at);
      one.at[0] = at.x, one.at[1] = at.y, one.at[2] = at.z;
    }
  }
  thing_notes::Tick(w.now, w.now - kStart, w.people);
}
void Run(double seconds, const std::function<void()>& each = {}) {
  for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) {
    if (each) each();
    Tick();
  }
}
// The lines that have this in them.
std::vector<std::string> With(const std::string& text) {
  std::vector<std::string> out;
  std::copy_if(w.lines.begin(), w.lines.end(), std::back_inserter(out), [&](const std::string& line) { return line.find(text) != std::string::npos; });
  return out;
}
bool Has(const std::vector<std::string>& lines, const std::string& text) {
  return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
}
void Show(const char* what) {
  if (test::g_failures == 0) return;
  std::printf("%s:\n", what);
  for (const std::string& line : w.lines) std::printf("  %s\n", line.c_str());
}

constexpr uint32_t kA = 0x00480010, kB = 0x00880011, kC = 0x00480012, kOther = 0x00480013;

void TestACrateThatKeepsItsNumber() {
  Begin();
  Put(kA, 1).script = 9;
  Put(kOther, 2);   // another of its model beside it
  w.cars[kPickup] = {0xCA5, {4, 1, 0}};
  Run(2);
  CHECK(With("seen first").size() == 2);
  CHECK(Has(With("seen first #00480010"), "1.3 m from the person, state 0x000, population 7, owner script 0xABC00009, on nothing"));
  // Taken up within a tick, wherever in the quarter of a second that is.
  Run(0.1);
  w.things[kA].on = kPlayerNumber;
  Tick();
  CHECK(With("taken up").size() == 2);
  CHECK(Has(With("taken up #00480010"), "on person 0x00000000000000FE (the person), bone 20, id 0xB0000014"));
  CHECK(With("#00480010 taken up in the right hand of the person: the same one, never away").size() == 1);
  Run(3, [] { w.people[0].place[0] += 0.01f, w.things[kA].at[0] += 0.01f; });
  // Put on the pickup: half a metre to the right and 1.2 m behind its middle.
  w.things[kA].on = 0;
  Put(kA, 4.5f, 1.4f).at[2] = 1.2f;
  Tick();
  CHECK(With("let go #00480010").size() == 1);
  CHECK(Has(With("let go #00480010"), "loose, (0.50, -1.20, 0.40) from the middle of vehicle #00440005 0x0000000000000CA5"));
  Run(2.9);
  CHECK(With("let go after").empty());
  Run(0.2);
  CHECK(With("#00480010 let go after 3.02 s in the right hand of the person: the same one, never away").size() == 1);
  CHECK(Has(With("lies #00480010"), "loose, (0.50, -1.20, 0.40) from the middle of vehicle #00440005"));
  // It drives off with it, turns, and stops: the crate is where it was on it.
  Run(4, [] {
    w.cars[kPickup].second[0] += 0.05f;
    w.things[kA].at[0] += 0.05f;
    w.people[0].place[0] += 0.05f;
  });
  CHECK(With("goes #00480010").size() == 1);
  w.car_turn[2] = 1.5707963f;
  Put(kA, w.cars[kPickup].second[0] + 1.2f, 1.4f).at[2] = -0.5f;
  Run(2);
  CHECK(With("lies #00480010").size() == 2 && With("lies #00480010").back().find("loose, (0.50, -1.20, 0.40)") != std::string::npos);
  thing_notes::Ended();
  CHECK(Has(w.lines, "things: 2 loose ones were near a lead, 1 taken up, 1 let go: 1 kept their number, 0 came back as another, 0 were not seen again, "
                     "0 not watched for 3 s; 0 fastened to a vehicle, 1 loose at one; 0 of the map moved; 0 lines left out; a look took "));
  CHECK(Has(w.lines, "ms at most, all of them ") && Has(w.lines, " ms in 14 s, 2 references made"));
  CHECK(w.referred == 2);
  Show("a crate that keeps its number");
}

void TestACrateTheGameMakesAnew() {
  Begin();
  Put(kA, 1);
  Put(kOther, 1.3f);
  Run(2.1);
  // The one that lay there goes, and three ticks later there is another in the hand.
  w.things.erase(kA);
  Run(3.0 / 60);
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  Tick();
  CHECK(With("taken up #00880011").size() == 1);
  const auto up = With("#00480010 taken up in the right hand of the person: it is gone, and #00880011 of its model is there 50 ms later, 1.17 m off");
  CHECK(up.size() == 1 && Has(up, "(population 7, owner nobody; 2 of its model within 1.5 m)"));
  Run(2);
  // The hand lets go: another one lies there at once.
  w.things.erase(kB);
  Put(kC, 0.6f);
  Tick();
  CHECK(With("let go #00880011").size() == 1);
  const auto down = With("#00880011 let go after 2.02 s in the right hand of the person: it is gone, and #00480012 of its model is there 0 ms later, 1.02 m off");
  CHECK(down.size() == 1 && Has(down, "2 of its model within 1.5 m), on nothing"));
  thing_notes::Ended();
  CHECK(Has(w.lines, "1 taken up, 1 let go: 0 kept their number, 1 came back as another, 0 were not seen again,"));
  Show("a crate made anew");
}

uint32_t Crate(int i) { return 0x00480000u + static_cast<uint32_t>(0x30 + i) + (static_cast<uint32_t>(i) << 22); }

// Up and down and up again, and each time another one is there: each time it is told which one went, however soon it was.
void TestTheSameCrateAgainAndAgain() {
  for (const double between : {0.4, 1.0, 4.0}) {
    Begin();
    Put(kOther, 1.3f);
    Put(Crate(0), 1);
    Run(2);
    int is = 0;
    for (int round = 0; round < 3; ++round) {
      // Into the hand, two ticks after the one that lay there went.
      w.things.erase(Crate(is));
      Run(2.0 / 60);
      Put(Crate(is + 1), 0.4f, 1.2f).on = kPlayerNumber;
      Run(between);
      char text[200];
      std::snprintf(text, sizeof text, "#%08X taken up in the right hand of the person: it is gone, and #%08X of its model is there 33 ms later", Crate(is), Crate(is + 1));
      CHECK(With(text).size() == 1);
      // ... and down.
      w.things.erase(Crate(is + 1));
      Put(Crate(is + 2), 0.9f);
      Run(between);
      std::snprintf(text, sizeof text, "in the right hand of the person: it is gone, and #%08X of its model is there 0 ms later", Crate(is + 2));
      CHECK(With(text).size() == 1);
      is += 2;
    }
    CHECK(With("taken up in the").size() == 3 && With("let go after").size() == 3);
    thing_notes::Ended();
    CHECK(Has(w.lines, "3 taken up, 3 let go: 0 kept their number, 3 came back as another, 0 were not seen again, 0 not watched for 3 s;"));
    Show("the same crate again and again");
  }
}

// Put down it stays the same one, and only the hand gets another: what the put down became is not that.
void TestTheSameOnTheGroundAndAnotherInTheHand() {
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things[kA].on = 0;
  Run(1);
  w.things.erase(kA);
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  Run(3);
  CHECK(With("#00480010 let go after 2.00 s in the right hand of the person: the same one for the 1.00 s it was watched").size() == 1);
  CHECK(With("#00480010 taken up in the right hand of the person: it is gone, and #00880011 of its model is there 0 ms later").size() == 1);
  thing_notes::Ended();
  CHECK(Has(w.lines, "1 taken up, 1 let go: 0 kept their number, 0 came back as another, 0 were not seen again, 1 not watched for 3 s;"));
  Show("the same on the ground and another in the hand");
}

// The hand's one is made before it is wanted, and hidden until then, or is somewhere else.
void TestOneThatWasMadeBefore() {
  for (const bool hidden : {true, false}) {
    Begin();
    Put(kA, 1);
    Run(2);
    Made& hand = Put(kB, hidden ? 0.4f : 500.0f, 1.2f);
    hand.shown = !hidden;
    if (hidden) hand.on = kPlayerNumber;
    Run(1);
    w.things.erase(kA);
    hand.shown = true;
    Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
    Tick();
    CHECK(With("#00480010 taken up in the right hand of the person: it is gone, and #00880011 of its model is there 0 ms later").size() == 1);
    CHECK(With("the same one").empty());
    // Down again: the one that is to lie there was made before as well.
    Run(1);
    Made& down = Put(kC, hidden ? 0.8f : 500.0f);
    down.shown = !hidden;
    Run(1);
    w.things.erase(kB);
    down.shown = true;
    Put(kC, 0.8f);
    Tick();
    CHECK(With("#00880011 let go after 2.02 s in the right hand of the person: it is gone, and #00480012 of its model is there 0 ms later").size() == 1);
    Show("one that was made before");
  }
  // None lay there: that it is new is not claimed of one that was in the store.
  Begin();
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  w.things[kB].shown = false;
  Run(2);
  w.things[kB].shown = true;
  Run(3.5);
  CHECK(With("#00880011 taken up in the right hand of the person: it was in the game before, hidden or elsewhere, and none of its model went").size() == 1);
  // One that is shown at hand for a moment before it hangs there.
  Begin();
  Put(kA, 1);
  Run(2);
  Put(kB, 0.4f, 1.2f);
  Run(0.3);
  w.things.erase(kA);
  w.things[kB].on = kPlayerNumber;
  Tick();
  CHECK(With("#00480010 taken up in the right hand of the person: it is gone, and #00880011 of its model is there 0 ms later").size() == 1);
  Show("one that nobody saw before");
}

// The game keeps both, and shows the one or the other.
void TestTwoThatAreShownInTurn() {
  Begin();
  Put(kA, 1);
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  w.things[kB].shown = false;
  Run(2);
  for (int round = 0; round < 2; ++round) {
    w.things[kA].shown = false;
    w.things[kB].shown = true;
    Run(1);
    CHECK(With("#00480010 taken up in the right hand of the person: it is hidden, and #00880011 of its model is there 0 ms later").size() == static_cast<size_t>(round + 1));
    w.things[kA].shown = true;
    w.things[kA].at[0] = 0.8f;
    w.things[kB].shown = false;
    Run(1);
    CHECK(With("#00880011 let go after 1.00 s in the right hand of the person: it is hidden, and #00480010 of its model is there 0 ms later").size() == static_cast<size_t>(round + 1));
  }
  CHECK(With("the same one").empty() && With("none of its model").empty());
  Show("two that are shown in turn");
}

// From one lead's hand into the other's, and the game makes it anew for that: both lines say so.
void TestFromOneLeadToTheOther() {
  Begin();
  Somebody(kLeadNumber, 1, false, true);
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things.erase(kA);
  Put(kB, 0.6f, 1.2f).on = kLeadNumber;
  Run(0.5);
  CHECK(With("#00480010 taken up in the right hand of the other lead: it is gone, and #00880011 of its model is there 0 ms later").size() == 1);
  CHECK(With("#00480010 let go after 2.00 s in the right hand of the person: it is gone, and #00880011 of its model is there 0 ms later").size() == 1);
  Show("from one lead to the other");
}

// One is put away for good, and then another is taken off the ground, which stays there for a moment: that is where the hand's came from.
void TestOneAwayAndAnotherUp() {
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Put(kOther, 1);
  Run(2);
  w.things.erase(kA);
  Run(0.7);
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  Run(0.4);
  CHECK(With("let go after").empty());
  w.things.erase(kOther);
  Run(3);
  CHECK(With("#00480013 taken up in the right hand of the person: it is gone, and #00880011 of its model is there -").size() == 1);
  Run(1);
  CHECK(Has(With("#00480010 let go after"), "it is gone and none of its model came within 1.5 m in 3 s"));
  Show("one away and another up");
}

void TestABagOffTheBack() {
  Begin();
  Put(kA, 0, 1.3f, 0xBA6).on = kPlayerNumber;
  w.things[kA].bone = kBackBone;
  Run(10);
  w.things[kA].bone = kRightBone;
  Tick();
  CHECK(With("taken up #00480010").size() == 1);
  CHECK(With("#00480010 taken up in the right hand of the person: the same one, never away").size() == 1);
  Run(2);
  w.things[kA].on = 0;
  w.things[kA].at[1] = 0.2f;
  Run(3.1);
  CHECK(With("#00480010 let go after 2.02 s in the right hand of the person: the same one, never away").size() == 1);
  Show("a bag off the back");
}

// Taken off a pile whose model has had all its lines, and put onto a pickup: how it hangs or lies there is told all the same.
void TestOffAPileOntoAPickup() {
  for (const bool fastened : {true, false}) {
    Begin();
    for (int i = 0; i < 8; ++i) Put(Crate(20 + i), 0.6f + 0.1f * static_cast<float>(i));
    w.cars[kPickup] = {0xCA5, {4, 1, 0}};
    Run(2);
    CHECK(With("seen first").size() == 6);
    w.things.erase(Crate(20));
    Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
    Run(3, [] { w.people[0].place[0] += 0.01f, w.things[kB].at[0] += 0.01f; });
    w.things.erase(kB);
    Put(kC, 3.2f, 1.4f);
    if (fastened) w.things[kC].on = kPickup, w.things[kC].bone = 3;
    Tick();
    const auto down = With("it is gone, and #00480012 of its model is there 0 ms later");
    CHECK(down.size() == 1);
    CHECK(Has(down, fastened ? "within 1.5 m), on vehicle #00440005 0x00000000000000FE, bone 3, off it (0.000, 0.250, 0.000), turned (0.000, 0.000, 0.000, 1.000)"
                             : "within 1.5 m), loose, (-0.80, 0.00, 0.40) from the middle of vehicle #00440005 0x0000000000000CA5"));
    Run(2);
    CHECK(With("lies #00480012").size() == 1);
    if (!fastened) {
      // It drives off and stops: whether the crate lies on it as before.
      Run(4, [] {
        w.cars[kPickup].second[0] += 0.05f;
        w.things[kC].at[0] += 0.05f;
        w.people[0].place[0] += 0.05f;
      });
      Run(2);
      CHECK(With("lies #00480012").size() == 2 && Has({With("lies #00480012").back()}, "loose, (-0.80, 0.00, 0.40) from the middle of vehicle"));
    }
    CHECK(With("seen first").size() == 6);
    thing_notes::Ended();
    CHECK(Has(w.lines, fastened ? "1 fastened to a vehicle, 0 loose at one" : "0 fastened to a vehicle, 1 loose at one"));
    Show("off a pile onto a pickup");
  }
}

// A vehicle is looked up, and a reference of it made, only for a line.
void TestNothingIsMadeForWhatHasNoLine() {
  Begin();
  w.cars_known = false;
  w.cars[kPickup] = {0xCA5, {4, 1, 0}};
  for (int i = 0; i < 8; ++i) Put(Crate(20 + i), 0.6f + 0.1f * static_cast<float>(i));
  Run(2);
  const int referred = w.referred;
  for (int i = 0; i < 8; ++i) {
    w.things[Crate(20 + i)].at[0] = 3;
    Run(2);
  }
  CHECK(With("goes").empty() && With("lies").empty());
  CHECK(w.referred == referred && !w.cars_known);
  thing_notes::Ended();
  CHECK(Has(w.lines, "8 loose at one"));   // that is counted
  Show("nothing is made for what has no line");
}

void TestOneInTheHandBeforeTheOldOneGoes() {
  Begin();
  Put(kA, 1);
  Run(2);
  Put(kB, 0.4f, 1.2f).on = kPlayerNumber;
  Run(0.5);
  CHECK(With("taken up #00880011").size() == 1 && With("taken up in the").empty());
  w.things.erase(kA);
  Tick();
  const auto up = With("#00480010 taken up in the right hand of the person: it is gone, and #00880011 of its model is there -");
  CHECK(up.size() == 1);
  // One out of a pocket: none lay there.
  Put(kC, 0.4f, 1.2f, 0xF0E).on = kPlayerNumber;
  Run(3.5);
  CHECK(With("#00480012 taken up in the right hand of the person: it is new and none of its model went within 1.5 m in 3 s").size() == 1);
  // ... and back into it: gone for good.
  w.things.erase(kC);
  Run(3.5);
  CHECK(Has(With("#00480012 let go after"), "it is gone and none of its model came within 1.5 m in 3 s"));
  Show("both there for a moment");
}

void TestWhatCannotBeReadIsNotGone() {
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Put(kOther, 1);
  Run(2);
  CHECK(Has(With("seen first #00480010"), "on person"));
  CHECK(With("taken up").empty());   // it was in the hand as the recording began
  w.reads = false;
  Run(5);
  w.reads = true;
  Run(1);
  CHECK(With("let go").empty() && With("gone #").empty());
  // Let go of as the recording ends, one that stays and one that goes: how long that was watched, and nothing of the 3 s.
  w.things[kA].on = 0;
  Run(0.5);
  Put(kB, 0.4f, 1.2f, 0xF0E).on = kPlayerNumber;
  Run(0.5);
  w.things.erase(kB);
  Run(0.5);
  Put(kC, 0.4f, 1.2f, 0xF1E).on = kPlayerNumber;
  Run(0.5);
  thing_notes::Ended();
  CHECK(With("#00480010 let go after").size() == 1 && With("in the right hand of the person: the same one for the 1.98 s it was watched").size() == 1);
  CHECK(With("#00880011 let go after").size() == 1 && Has(With("#00880011 let go after"), "it is gone and none of its model came within 1.5 m in the 0.98 s it was watched"));
  CHECK(Has(With("#00480012 taken up in the"), "it is new and none of its model went within 1.5 m in the 0."));
  CHECK(Has(w.lines, "2 let go: 0 kept their number, 0 came back as another, 0 were not seen again, 2 not watched for 3 s;"));
  Show("stores that cannot be read");
}

// They cannot be read for a moment just as it is let go of and goes: when it went is not known better than that, and that it is gone is
// said only when they can be read again.
void TestWhatGoesWhileNothingCanBeRead() {
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things[kA].on = 0;
  Run(0.5);
  w.reads = false;
  Run(4);
  CHECK(With("let go after").empty());
  w.reads = true;
  Tick();
  CHECK(Has(With("let go after"), "the same one, never away"));
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things[kA].on = 0;
  Run(0.5);
  w.reads = false;
  w.things.erase(kA);
  Run(1);
  Put(kC, 0.6f);
  w.reads = true;
  Run(0.2);
  CHECK(Has(With("let go after"), "it is gone, and #00480012 of its model is there 0 ms later"));
  Show("gone while nothing can be read");
}

void TestTheOtherLeadAndSomebodyFarOff() {
  Begin();
  Somebody(kLeadNumber, 30, false, true);
  Somebody(kPasser, 60, false, false);
  Put(kA, 31);
  Put(kB, 60.4f, 1.2f, 0xCA9).on = kPasser;   // a cane
  Run(3);
  CHECK(Has(With("seen first #00480010"), "1.3 m from the other lead"));
  CHECK(Has(With("seen first #00880011"), "(somebody)"));
  w.things[kB].on = 0;
  Tick();
  CHECK(With("let go #00880011").size() == 1);
  w.things[kA].on = kLeadNumber;
  Tick();
  CHECK(With("#00480010 taken up in the right hand of the other lead: the same one, never away").size() == 1);
  Show("the other lead");
}

void TestWhatNoLineIsAbout() {
  Begin();
  Put(kA, 1).ours = true;
  w.things[kA].referred = true;
  Put(kB, 9);                       // too far from the leads
  Put(kC, 1.5f).shown = false;
  Put(0x00480020, 2).of_the_map = true;
  Put(0x00480021, 2.5f).of_the_map = true;
  Run(2);
  CHECK(w.lines.empty());
  w.things[0x00480021].at[0] += 0.3f;
  Run(2);
  CHECK(w.lines.size() == 1 && Has(w.lines, "goes #00480021"));
  CHECK(Has(w.lines, "state 0x100"));
  thing_notes::Ended();
  CHECK(Has(w.lines, "things: 0 loose ones were near a lead") && Has(w.lines, "1 of the map moved"));
  Show("what no line is about");
}

void TestAnotherTryFromACheckpoint() {
  Begin();
  Put(kA, 1);
  Put(kB, 2);
  Run(3);
  w.people[0].place[0] = 600;
  w.things.erase(kA);
  Put(kC, 601);
  Tick();
  Run(0.5);
  w.things.erase(kB);
  Run(1);
  CHECK(With("the leads were set back").size() == 1);
  CHECK(Has(w.lines, "things: 3.02 s: the leads were set back 600 m; 2 things gone within 1 s, 1 new"));
  CHECK(Has(With("gone #00480010"), "1.3 m from the person"));   // ... from where they were
  Show("another try");
  // The game makes the person anew for it, and there is nobody for two seconds.
  Begin();
  w.people[0].model = 0xA;
  Run(1);
  const body_capture::Seen person = w.people[0];
  w.people.clear();
  Run(2);
  w.people = {person};
  w.people[0].ped = EntityOf(kPasser);
  w.people[0].place[0] = 300;
  Run(2);
  CHECK(With("the leads were set back 300 m").size() == 1);
  // The person goes on as the other lead, and is driven a hundred metres while nobody is seen: nobody was set back.
  Begin();
  w.people[0].model = 0xA;
  Somebody(kLeadNumber, 40, false, true);
  w.people[1].model = 0xB;
  Run(1);
  std::swap(w.people[0].own, w.people[1].own);
  std::swap(w.people[0].close, w.people[1].close);
  Run(1);
  const std::vector<body_capture::Seen> both = w.people;
  w.people.clear();
  Run(2);
  w.people = both;
  w.people[0].place[0] += 100;
  Run(2);
  CHECK(With("the leads were set back").empty());
  Show("another try with a person made anew");
}

void TestHowOftenTheStoreIsReadBesideTheRecorder() {
  // A passer lets go of something 60 m off, every second: 20 times that has its lines, and then nobody looks for it any more.
  Begin();
  Somebody(kPasser, 60, false, false);
  w.recorder = 2;
  int most = 0, last = 0;
  for (int second = 0; second < 40; ++second) {
    Put(Crate(second), 60.4f, 1.2f, 0xCA9).on = kPasser;
    const int before = w.around;
    Run(0.5);
    w.things.clear();
    Run(0.5);
    last = w.around - before;
    most = std::max(most, last);
  }
  CHECK(With("let go #").size() + With("taken up #").size() == 20);
  CHECK(most <= 10 + 30 + 1);   // the looks, and every tick the recorder leaves
  CHECK(last <= 6);
  // What was let go of stays there: its number says so, and the store is walked through in every fourth tick.
  Begin();
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things[kA].on = 0;
  Run(0.5);
  w.around = 0;
  Run(1);
  CHECK(w.around >= 4 + 10 && w.around <= 5 + 16);
  // It went for good, and the recorder looks in every tick: one in a tenth of a second.
  Begin();
  w.recorder = 1;
  Put(kA, 0.4f, 1.2f).on = kPlayerNumber;
  Run(2);
  w.things.erase(kA);
  Run(0.5);
  w.around = 0;
  Run(1);
  CHECK(w.around >= 4 + 7 && w.around <= 5 + 10);
  Run(2);
  CHECK(Has(With("let go after"), "it is gone and none of its model came within 1.5 m in 3 s"));
  Show("how often the store is read");
}

void TestHowMuchIsSaidAndAsked() {
  // A street full of things that go and come, and hands that take and drop all the time.
  Begin();
  for (int i = 0; i < 6; ++i) Somebody(0x00460010u + static_cast<uint32_t>(i), 2.0f, false, false);
  w.used = 1200;
  uint32_t number = 0x100;
  int most_around = 0, last_around = 0;
  for (int second = 0; second < 120; ++second) {
    for (int i = 0; i < 8; ++i) {
      ++number;
      Put(0x00480000u + number % 64 + (number / 64 << 22), 0.5f + 0.3f * static_cast<float>(i), 0.5f, 0x5000 + number).on = i < 6 ? 0x00460010u + static_cast<uint32_t>(i) : 0;
    }
    const int before = w.around;
    Run(0.75);
    w.things.clear();
    Run(0.25);
    last_around = w.around - before;
    most_around = std::max(most_around, last_around);
  }
  CHECK(w.lines.size() <= 200 && w.lines.size() > 100);
  CHECK(w.referred <= 50);   // 1,250 of 1,850: 600 have to be left
  CHECK(w.used <= 1250);
  const size_t lines = w.lines.size();
  thing_notes::Ended();
  CHECK(w.lines.size() >= lines + 1 && With("let go after").size() <= 100);
  // In a second: one for each of the looks, at most one a tick to follow what was let go of and what is in the leads' hands, and one for
  // all that went at once.
  CHECK(most_around <= 5 + 60 + 2);
  CHECK(last_around <= 8);   // no lines left for the street's hands: nothing is looked for
  TestHowOftenTheStoreIsReadBesideTheRecorder();
  // With so many in use none is made: it is not asked whose a thing is, and what is known of a vehicle is told all the same.
  for (const bool known : {true, false}) {
    Begin();
    w.used = 1500;
    w.cars_known = known;
    w.cars[kPickup] = {0xCA5, {1, 1, 0}};
    Put(kA, 1).on = kPlayerNumber;
    Run(1);
    w.things[kA].on = 0;
    Tick();
    CHECK(w.used == 1500 && Has(With("let go #00480010"), "owner not asked"));
    CHECK(Has(With("let go #00480010"), known ? "loose, (0.00, 0.00, -0.80) from the middle of vehicle" : "on nothing"));
  }
  // Where the game does not say whose a thing is, nobody is claimed to have it.
  Begin();
  w.says = false;
  Put(kA, 1);
  Run(0.5);
  CHECK(Has(w.lines, "owner not asked"));
  // And of a quiet place nearly nothing is asked.
  Begin();
  Put(kA, 1);
  Run(5);
  w.around = w.asked = w.places = 0;
  Run(1);
  CHECK(w.around <= 5 && w.asked == 60 && w.places == 0);
}

}  // namespace

int main() {
  TestACrateThatKeepsItsNumber();
  TestACrateTheGameMakesAnew();
  TestTheSameCrateAgainAndAgain();
  TestTheSameOnTheGroundAndAnotherInTheHand();
  TestOneThatWasMadeBefore();
  TestTwoThatAreShownInTurn();
  TestFromOneLeadToTheOther();
  TestOneAwayAndAnotherUp();
  TestABagOffTheBack();
  TestOffAPileOntoAPickup();
  TestNothingIsMadeForWhatHasNoLine();
  TestOneInTheHandBeforeTheOldOneGoes();
  TestWhatCannotBeReadIsNotGone();
  TestWhatGoesWhileNothingCanBeRead();
  TestTheOtherLeadAndSomebodyFarOff();
  TestWhatNoLineIsAbout();
  TestAnotherTryFromACheckpoint();
  TestHowMuchIsSaidAndAsked();
  return test::Finish("things_near_leads_tests");
}
