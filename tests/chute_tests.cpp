#include <cmath>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_channels.h"
#include "core/chute.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/scene_props.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

namespace {

using S = ChuteState;

// A jump out of something high: half a second in the air before the fall counts as one, free fall until 3 s, open from
// 3.5 s, on the ground at 9 s and up again at 10 s, of 12 s, thirty samples a second from the clock's 40 s.
std::vector<BodySample> AJump() {
  std::vector<BodySample> samples;
  for (int k = 0; k <= 30 * 12; ++k) {
    const double t = k / 30.0;
    BodySample sample;
    sample.seconds = 40.0 + t;
    sample.place = {static_cast<float>(t) * 3.0f, 200.0f - static_cast<float>(t) * 8.0f, 5.0f};
    const bool at_moment = t > 0.5 - 1e-6;
    sample.chute = !at_moment ? S::None : t < 3.0 - 1e-6 ? S::Worn : t < 3.5 - 1e-6 ? S::Opening : t < 9.0 - 1e-6 ? S::Open : t < 10.0 - 1e-6 ? S::Landing : S::None;
    if (sample.chute == S::Open) sample.roll = 0.3f * static_cast<float>(std::sin(t));
    samples.push_back(sample);
  }
  return samples;
}

bool Is(const std::vector<ChuteKey>& keys, const std::vector<ChuteKey>& wanted) {
  if (keys.size() != wanted.size()) return false;
  for (size_t i = 0; i < keys.size(); ++i) {
    if (keys[i].is != wanted[i].is || std::fabs(keys[i].at - wanted[i].at) > 1e-3f) return false;
  }
  return true;
}

const std::vector<ChuteKey> kJump = {{0.5f, S::Worn}, {3.0f, S::Opening}, {3.5f, S::Open}, {9.0f, S::Landing}, {10.0f, S::None}};

// The game's number, and one on the back of somebody who stands.
void TestTheGamesNumber() {
  CHECK(ChuteOfGame(-1, true) == S::None && ChuteOfGame(0, true) == S::Worn && ChuteOfGame(0, false) == S::None);
  CHECK(ChuteOfGame(1, true) == S::Opening && ChuteOfGame(2, false) == S::Open && ChuteOfGame(3, false) == S::Landing && ChuteOfGame(4, true) == S::None);
  for (const S one : {S::None, S::Worn, S::Opening, S::Open, S::Landing}) {
    S back = S::None;
    CHECK(ChuteFromName(ChuteName(one), &back) && back == one);
  }
  S none = S::Open;
  CHECK(!ChuteFromName("folded", &none) && none == S::Open);
}

// The changes of a jump, one the game broke off for a moment too; none of a hop with a bag on.
void TestTheChangesOfAJump() {
  std::vector<BodySample> samples = AJump();
  CHECK(Is(ChuteOfBody(samples), kJump));
  samples[60].chute = samples[61].chute = S::None;
  samples[200].chute = S::None;
  CHECK(Is(ChuteOfBody(samples), kJump));
  std::vector<BodySample> hop = AJump();
  for (size_t i = 0; i < hop.size(); ++i) hop[i].chute = i >= 30 && i < 50 ? S::Worn : S::None;
  CHECK(ChuteOfBody(hop).empty());
  for (size_t i = 0; i < hop.size(); ++i) hop[i].chute = i >= 30 && i < 75 ? S::Worn : S::None;
  CHECK(Is(ChuteOfBody(hop), {{1.0f, S::Worn}, {2.5f, S::None}}));
  // One that is open at both ends of the recording.
  for (BodySample& sample : hop) sample.chute = S::Open;
  CHECK(Is(ChuteOfBody(hop), {{0.0f, S::Open}}));
  // One whose recording begins right during the landing flare still counts as opened.
  std::vector<BodySample> landing = AJump();
  for (size_t i = 0; i < landing.size(); ++i) landing[i].chute = i < 15 ? S::Landing : S::None;
  CHECK(Is(ChuteOfBody(landing), {{0.0f, S::Landing}, {0.5f, S::None}}));
  CHECK(ChuteOfBody({}).empty() && ChuteOfBody({hop.front()}).empty());
}

// It follows from the moment alone, and its things are made a little before.
void TestAMomentOfIt() {
  CHECK(ChuteAt(kJump, -1) == S::None && ChuteAt(kJump, 0.4) == S::None && ChuteAt(kJump, 0.5) == S::Worn && ChuteAt(kJump, 8.9) == S::Open);
  CHECK(ChuteAt(kJump, 9.5) == S::Landing && ChuteAt(kJump, 10.0) == S::None && ChuteAt({}, 3) == S::None);
  CHECK(!ChuteSoon(kJump, -2.6, 3.0) && ChuteSoon(kJump, -2.4, 3.0) && ChuteSoon(kJump, 5, 3.0) && !ChuteSoon(kJump, 10.1, 3.0) && !ChuteSoon({}, 0, 3.0));
}

void TestACutTakeKeepsIt() {
  CHECK(Is(CutChute(kJump, 0, 12), kJump));
  CHECK(Is(CutChute(kJump, 4, 9.5), {{0.0f, S::Open}, {5.0f, S::Landing}}));
  CHECK(Is(CutChute(kJump, 3.5, 5), {{0.0f, S::Open}}));
  CHECK(CutChute(kJump, 10, 12).empty() && CutChute({}, 0, 5).empty());
}

// A recording on foot keeps it with its walk, the lean while it is open with the take's keys, and so does a saved film;
// what is none in a file is left out, and a take without one writes nothing of it.
void TestARecordedWalkKeepsIt() {
  Document doc(GameFilm());
  Recording jumped;
  jumped.seconds = 12;
  jumped.body = AJump();
  const Recorded made = AddRecordedWalk(&doc, 0, "player_story000_00", "You", "Lucia", jumped, MeasuredGaits());
  Film film = doc.film();
  Item* you = nullptr;
  for (Item& item : film.shots[0].items) {
    if (item.id == made.item) you = &item;
  }
  CHECK(you && you->walks.size() == 1);
  if (!you || you->walks.size() != 1) return;
  CHECK(Is(you->walks[0].chute, kJump));
  float pitch = 1, roll = 1;
  TakeTilt(you->walks[0].take, 2.0, &pitch, &roll);
  CHECK(pitch == 0 && roll == 0);
  TakeTilt(you->walks[0].take, 5.0, &pitch, &roll);
  CHECK(pitch == 0 && std::fabs(roll - 0.3f * std::sin(5.0f)) < 0.01f);
  const auto read_again = [&](const std::string& text) {
    Film read;
    std::string error;
    CHECK(FilmFromText(text, &read, &error));
    for (const Item& item : read.shots[0].items) {
      if (item.id == made.item && item.walks.size() == 1) return item.walks[0];
    }
    return Walk{};
  };
  const Walk again = read_again(FilmToText(film));
  CHECK(Is(again.chute, kJump));
  TakeTilt(again.take, 5.0, &pitch, &roll);
  CHECK(std::fabs(roll - 0.3f * std::sin(5.0f)) < 0.01f);
  you->walks[0].chute = {{-1.0f, S::Worn}, {2.0f, S::Open}, {1.0f, S::Worn}, {99.0f, S::None}};
  CHECK(Is(read_again(FilmToText(film)).chute, {{2.0f, S::Open}}));
  you->walks[0].chute.clear();
  CHECK(FilmToText(film).find("chute") == std::string::npos);
  CHECK(read_again(FilmToText(film)).chute.empty());
}

// A take recorded for an actor of the film on foot, as the editor puts it on the actor's track.
void TestATakeOfAnActorKeepsIt() {
  Item actor;
  actor.kind = ItemKind::Actor;
  PlaceTake(&actor, TakeOf(AJump()), Gunplay{}, 30, MeasuredGaits());
  CHECK(actor.walks.size() == 1);
  if (actor.walks.size() != 1) return;
  const Walk& walk = actor.walks[0];
  CHECK(walk.take.size() >= 2 && Is(walk.chute, kJump));
  // From where the person came to the actor's place on: its seconds from there.
  const std::vector<BodySample> jump = AJump();
  CHECK(Is(TakeOf({jump.begin() + 60, jump.end()}).chute, {{0.0f, S::Worn}, {1.0f, S::Opening}, {1.5f, S::Open}, {7.0f, S::Landing}, {8.0f, S::None}}));
}

// One still in use as its take ends is gone after it, through the film's rest, and there again before.
void TestItEndsWithItsTake() {
  std::vector<BodySample> samples = AJump();
  samples.resize(30 * 6 + 1);   // stopped in the glide, 6 s in
  std::vector<Walk> walks = {TakeOf(samples)};
  walks[0].start = 100;
  CHECK(Is(walks[0].chute, {{0.5f, S::Worn}, {3.0f, S::Opening}, {3.5f, S::Open}}));
  const auto at = [&](double frame) { return ChuteOfWalks(walks, WalkBlocks(walks, WalkPoint{}, 0, 30, MeasuredGaits()), frame, 30, 3.0); };
  CHECK(at(0).now == S::None && !at(0).soon && at(30).soon && at(30).now == S::None);
  CHECK(at(116).now == S::Worn && at(195).now == S::Opening && at(279).now == S::Open && at(280).now == S::Open && at(280).soon);
  CHECK(at(281).now == S::None && !at(281).soon && at(5000).now == S::None && !at(5000).soon);
  CHECK(at(250).now == S::Open);
  // Another take after it has its own.
  walks.push_back(TakeOf(AJump()));
  walks[1].start = 400;
  CHECK(at(300).now == S::None && at(330).soon && at(330).now == S::None && at(420).now == S::Worn && at(700).now == S::None && !at(701).soon);
  CHECK(ChuteOfWalks({}, {}, 5, 30, 3.0).now == S::None);
}

// Turns a vector as the game does with a rotation about z, then x, then y of the turned thing.
void Turned(const float r[3], const float v[3], float out[3]) {
  const float ca = std::cos(r[0]), sa = std::sin(r[0]), cb = std::cos(r[1]), sb = std::sin(r[1]), cc = std::cos(r[2]), sc = std::sin(r[2]);
  const float y[3] = {v[0] * cb + v[2] * sb, v[1], v[2] * cb - v[0] * sb};
  const float x[3] = {y[0], y[1] * ca - y[2] * sa, y[1] * sa + y[2] * ca};
  out[0] = x[0] * cc - x[1] * sc;
  out[1] = x[0] * sc + x[1] * cc;
  out[2] = x[2];
}
void ByBone(const float q[4], const float v[3], float out[3]) {
  const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
  out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
  out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
  out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}

// The bag is upright behind the back whatever way the back bone's own axes point.
void TestTheBagIsUprightBehindTheBack() {
  PropBox box;
  const float low[3] = {-0.2f, 0.0f, -0.5f}, high[3] = {0.2f, 0.3f, 0.1f};
  for (int i = 0; i < 3; ++i) {
    box.low[i] = low[i];
    box.high[i] = high[i];
  }
  const float bones[5][4] = {{0, 0, 0, 1}, {0.5f, 0.5f, 0.5f, 0.5f}, {0, 0.70710678f, 0, 0.70710678f}, {0.70710678f, 0, 0, 0.70710678f}, {0.18257419f, 0.36514837f, 0.54772256f, 0.73029674f}};
  for (const auto& bone : bones) {
    const ChuteFit fit = BagFit(&box, bone);
    for (int axis = 0; axis < 3; ++axis) {
      float v[3] = {}, in_bone[3], in_body[3];
      v[axis] = 1;
      Turned(fit.rotation, v, in_bone);
      ByBone(bone, in_bone, in_body);
      for (int i = 0; i < 3; ++i) CHECK(std::fabs(in_body[i] - v[i]) < 1e-3f);
    }
    float origin[3];
    ByBone(bone, fit.offset, origin);
    CHECK(std::fabs(origin[0]) < 1e-4f && std::fabs(origin[1] + 0.17f + 0.15f) < 1e-4f && std::fabs(origin[2] - 0.2f) < 1e-4f);
  }
  const float none[4] = {0, 0, 0, 0};
  const ChuteFit plain = BagFit(nullptr, none);
  CHECK(plain.rotation[0] == 0 && plain.rotation[1] == 0 && plain.rotation[2] == 0 && std::fabs(plain.offset[1] + 0.17f) < 1e-5f);
}

// The canopy is over the shoulders: one with its lines from there on, one without them higher, a long one turned.
void TestTheCanopyIsOverTheBody() {
  const auto fit = [](float x0, float x1, float y0, float y1, float z0, float z1) {
    PropBox box;
    box.low[0] = x0, box.high[0] = x1, box.low[1] = y0, box.high[1] = y1, box.low[2] = z0, box.high[2] = z1;
    return CanopyFit(&box);
  };
  const ChuteFit lines = fit(-4, 4, -1.5f, 2, 0, 6);
  CHECK(std::fabs(lines.offset[2] - 0.45f) < 1e-4f && lines.offset[0] == 0 && lines.offset[1] == 0 && lines.rotation[2] == 0);
  CHECK(std::fabs(fit(-4, 4, -1, 1, -3, 3).offset[2] - 3.45f) < 1e-4f);
  CHECK(std::fabs(fit(-4, 4, -1, 1, -0.5f, 0.5f).offset[2] - 5.95f) < 1e-4f);
  const ChuteFit turned = fit(-1, 1, 0, 8, 0, 6);
  CHECK(std::fabs(turned.rotation[2] - 1.5708f) < 1e-3f);
  float middle[3] = {0, 4, 0}, at[3];
  Turned(turned.rotation, middle, at);
  CHECK(std::fabs(at[0] + turned.offset[0]) < 1e-3f && std::fabs(at[1] + turned.offset[1]) < 1e-3f);
  CHECK(std::fabs(CanopyFit(nullptr).offset[2] - 0.45f) < 1e-5f);
}

// How a bone at rest is turned within the body: each on the one before it.
void TestABonesTurnAtRest() {
  RestBone rest[3] = {};
  const float half = 0.70710678f;
  rest[0].turn[3] = 1;
  rest[1].turn[2] = rest[1].turn[3] = half;
  rest[2].turn[2] = rest[2].turn[3] = half;
  const int16_t parents[3] = {-1, 0, 1};
  float turn[4] = {};
  CHECK(RestTurn(rest, parents, 3, 2, turn));
  CHECK(std::fabs(std::fabs(turn[2]) - 1) < 1e-5f && std::fabs(turn[3]) < 1e-5f);
  CHECK(!RestTurn(rest, parents, 3, -1, turn) && !RestTurn(rest, parents, 3, 3, turn));
}

}  // namespace

int main() {
  TestTheGamesNumber();
  TestTheChangesOfAJump();
  TestAMomentOfIt();
  TestACutTakeKeepsIt();
  TestARecordedWalkKeepsIt();
  TestATakeOfAnActorKeepsIt();
  TestItEndsWithItsTake();
  TestTheBagIsUprightBehindTheBack();
  TestTheCanopyIsOverTheBody();
  TestABonesTurnAtRest();
  return test::Finish("chute_tests");
}
