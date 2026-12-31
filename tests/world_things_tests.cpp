// Things of the map that move in a film: what a recording keeps of them, where the film has them at a frame, what the game is told,
// and that each is given back as it was.

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <utility>

#include "check.h"
#include "core/film_io.h"
#include "core/recording.h"
#include "core/scenery_watch.h"
#include "core/take_gun.h"
#include "core/trim.h"
#include "core/world_things.h"

using namespace gta6d;

namespace {

constexpr int kFps = 60;
constexpr double kRadian = 3.14159265358979323846 / 180;
constexpr uint64_t kChairModel = 0xA1B2C3D4E5F60718ull, kBinModel = 0x1122334455667788ull;
constexpr uint64_t kChair = 0xFEDCBA9876543210ull, kBin = 0x0123456789ABCDEFull;
using What = ThingStep::What;

uint32_t Number(uint32_t place, uint32_t which = 1) { return which << 22 | 4u << 17 | place; }

ThingPose At(float x, float y = 0, float z = 0, double heading = 0, double rise = 0) {
  ThingPose pose;
  pose.at[0] = x;
  pose.at[1] = y;
  pose.at[2] = z;
  // Its rise about its own right first, then its heading.
  const double h = heading * kRadian / 2, r = rise * kRadian / 2;
  pose.turn[0] = static_cast<float>(std::cos(h) * std::sin(r));
  pose.turn[1] = static_cast<float>(std::sin(h) * std::sin(r));
  pose.turn[2] = static_cast<float>(std::sin(h) * std::cos(r));
  pose.turn[3] = static_cast<float>(std::cos(h) * std::cos(r));
  return pose;
}
bool Same(const ThingPose& a, const ThingPose& b, float metres = 0.0001f, float degrees = 0.1f) { return ThingsApart(a, b) <= metres && ThingsTurned(a, b) <= degrees; }

WorldThingLook Seen(uint64_t id, const ThingPose& pose, uint32_t place, uint64_t model = kChairModel) {
  WorldThingLook look;
  look.number = Number(place);
  look.id = id;
  look.model = model;
  look.pose = pose;
  look.of_the_map = true;
  return look;
}
ThingPasser Lead(float x) {
  ThingPasser lead;
  lead.at[0] = x;
  lead.lead = true;
  return lead;
}
// Where each of the made takes says that its thing was at first.
ThingPose HomeOf(uint64_t id) { return At(0, -50, static_cast<float>(id % 4096)); }
WorldThing Thing(uint64_t id, std::vector<WorldThingKey> keys, int by = 0, bool stood = false, uint64_t model = kChairModel) {
  WorldThing thing;
  thing.id = id;
  thing.model = model;
  thing.by = by;
  thing.stood = stood;
  thing.keys = std::move(keys);
  thing.home = HomeOf(id);
  return thing;
}
const ThingWanted* Of(const std::vector<ThingWanted>& wanted, uint64_t id) {
  const auto at = std::find_if(wanted.begin(), wanted.end(), [&](const ThingWanted& one) { return one.name.id == id; });
  return at == wanted.end() ? nullptr : &*at;
}
ThingPose Wanted(const Shot& shot, uint64_t id, double frame, int fps = kFps) {
  const std::vector<ThingWanted> wanted = ThingsWanted(shot, frame, fps);
  const ThingWanted* one = Of(wanted, id);
  return one ? one->pose : At(-999);
}
bool Led(const Shot& shot, uint64_t id, double frame, int fps = kFps) {
  const std::vector<ThingWanted> wanted = ThingsWanted(shot, frame, fps);
  const ThingWanted* one = Of(wanted, id);
  return one && one->led;
}

// --- a game with things in it ---

// What the game does with one it is told of. One that is put and let go in one moment stays stuck in the map, loose as its bits say,
// until it is let go once more some ticks later.
struct GameThing {
  WorldThingLook look;
  bool stuck = false;
  int put_at = -100;       // the tick
  int touched = 0, freezes = 0, unfreezes = 0, puts = 0, kept = 0;   // kept: put right by the scenery's keeper
  std::vector<What> told;
};
struct Game {
  std::map<uint32_t, GameThing> things;
  int tick = 0;

  GameThing& Add(const WorldThingLook& look) {
    things[look.number].look = look;
    return things[look.number];
  }
  std::vector<WorldThingLook> All() const {
    std::vector<WorldThingLook> all;
    for (const auto& [number, thing] : things) all.push_back(thing.look);
    return all;
  }
  std::vector<WorldThingLook> Read(const std::vector<uint32_t>& numbers) const {
    std::vector<WorldThingLook> read;
    for (const uint32_t number : numbers) {
      const auto at = things.find(number);
      if (at != things.end()) read.push_back(at->second.look);
    }
    return read;
  }
  void Do(const std::vector<ThingStep>& steps) {
    ++tick;
    for (const ThingStep& step : steps) {
      const auto at = things.find(step.number);
      CHECK(at != things.end());
      if (at == things.end()) continue;
      GameThing& thing = at->second;
      ++thing.touched;
      thing.told.push_back(step.what);
      if (step.what == What::NotSolid) thing.look.solid = false;
      if (step.what == What::Solid) thing.look.solid = true;
      if (step.what == What::Hide) thing.look.shown = false;
      if (step.what == What::Show) thing.look.shown = true;
      if (step.what == What::Freeze) {
        thing.look.fixed = true;
        ++thing.freezes;
      }
      if (step.what == What::Put) {
        float turn[3], axes[9];
        NativeTurnOf(step.pose.turn, turn);   // as the natives are told it
        const double x = turn[0], y = turn[1], z = turn[2];
        const double cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z), sz = std::sin(z);
        const double m[9] = {cz * cy - sz * sx * sy, sz * cy + cz * sx * sy, -cx * sy, -sz * cx, cz * cx, sx, cz * sy + sz * sx * cy, sz * sy - cz * sx * cy, cx * cy};
        for (int k = 0; k < 9; ++k) axes[k] = static_cast<float>(m[k]);
        thing.look.pose = PoseOfAxes(step.pose.at, axes);
        thing.put_at = tick;
        thing.stuck = thing.look.fixed;
        ++thing.puts;
      }
      if (step.what == What::Unfreeze) {
        thing.look.fixed = false;
        ++thing.unfreezes;
        if (tick - thing.put_at >= 3) thing.stuck = false;
      }
    }
  }
};

void ToGame(const float at[3], float game[3]) {
  game[0] = at[0];
  game[1] = -at[2];
  game[2] = at[1];
}

// Whether the list that is kept from tick to tick says what one made anew does.
bool SameWanted(const std::vector<ThingWanted>& a, const std::vector<ThingWanted>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const ThingWanted& x, const ThingWanted& y) {
    return x.name.id == y.name.id && x.name.model == y.name.model && Same(x.name.home, y.name.home, 0, 0) && Same(x.pose, y.pose, 0, 0) && x.led == y.led && x.moves == y.moves && x.gone == y.gone;
  });
}

// The plugin's side of it, as the head of core/world_things.h says.
struct Stage {
  Game game;
  ThingTable table;
  HeldWorldThings held;
  SceneryKeeper keeper;
  FilmThings film;
  ThingsTick at;
  int tick = 0;
  double last_frame = 0;
  bool persons = true;      // the camera was off since the keeper's last look
  bool keeps = true;        // the keeper puts right what is due
  size_t most_read = 0;
  const Shot* shown = nullptr;
  uint64_t revision = 0;
  Stage() {
    at.references = 5000;
    at.seconds = 100;
    at.home = [this](uint32_t number, ThingPose* home, bool* due) {
      SceneryThing was;
      if (!keeper.FilmTakes(number, &was, due)) return false;
      const float place[3] = {was.at[0], was.at[2], -was.at[1]};
      *home = PoseOfAxes(place, was.axes);
      return true;
    };
    at.had = [this](uint32_t number, const ThingPose& home) {
      SceneryThing thing;
      thing.number = number;
      ToGame(home.at, thing.at);
      AxesOfTurn(home.turn, thing.axes);
      keeper.FilmHad(thing);
    };
  }

  std::vector<SceneryThing> Scenery() const {
    std::vector<SceneryThing> things;
    for (const auto& [number, thing] : game.things) {
      SceneryThing one;
      one.number = number;
      one.broken = thing.look.broken;
      one.of_the_map = thing.look.of_the_map;
      ToGame(thing.look.pose.at, one.at);
      AxesOfTurn(thing.look.pose.turn, one.axes);
      things.push_back(one);
    }
    held.ShowAsBefore(&things, ToGame);
    return things;
  }
  // `camera`: the director's is on, and with it the keeper.
  std::vector<ThingStep> Tick(const std::vector<ThingWanted>& wanted, double frame, bool runs, bool film_on = true, bool camera = true) {
    at.frame = frame;
    at.runs = runs;
    at.seconds += 1 / 60.0;
    if (tick == 0) {   // before the person had any of them elsewhere
      std::vector<WorldThingLook> first = game.All();
      for (WorldThingLook& look : first) {
        for (const ThingWanted& one : wanted) {
          if (one.name.id == look.id) look.pose = one.name.home;
        }
      }
      table.Look(0, first);
    }
    if (tick == 0 || held.WantsLook(table, at.seconds)) table.Look(at.seconds, game.All());
    const std::vector<uint32_t> numbers = held.ToRead(wanted, table, at.camera);
    most_read = std::max(most_read, numbers.size());
    std::vector<ThingStep> steps = held.Step(wanted, game.Read(numbers), at);
    game.Do(steps);
    if (!camera) persons = true;
    if (camera && (tick % 15 == 0 || persons || frame < last_frame)) {
      table.Look(at.seconds, game.All());
      keeper.Look(Scenery(), frame, false, film_on && !persons, {}, frame > last_frame, persons);
      persons = false;
    }
    ++tick;
    last_frame = frame;
    if (keeps && camera) Keep(frame);
    return steps;
  }
  // What the scenery's keeper does with what is not yet to be as it is.
  void Keep(double frame) {
    for (const SceneryKeeper::Change& change : keeper.Due(frame, 1, 1)) {
      if (held.Has(change.number)) continue;
      const auto at_its = game.things.find(change.number);
      if (at_its == game.things.end()) continue;
      GameThing& thing = at_its->second;
      if (thing.look.fastened || thing.look.somebodys) {
        keeper.Leave(change.number);
        continue;
      }
      thing.look.broken = false;
      if (change.was_seen) {
        const float place[3] = {change.was.at[0], change.was.at[2], -change.was.at[1]};
        thing.look.pose = PoseOfAxes(place, change.was.axes);
      }
      ++thing.kept;
      keeper.PutRight(change.number);
    }
  }
  std::vector<ThingStep> Film(const Shot& shot, double frame, bool runs, int fps = kFps) {
    if (shown != &shot) ++revision;
    shown = &shot;
    const std::vector<ThingWanted>& wanted = film.At(shot, {1, revision, 0}, frame, fps);
    CHECK(SameWanted(wanted, ThingsWanted(shot, frame, fps)));
    return Tick(wanted, frame, runs);
  }
  void Closed(int ticks, bool camera = true) {
    for (int i = 0; i < ticks; ++i) Tick({}, 0, false, false, camera);
  }
  // Somebody records for as long as `goes` tells where that thing is, and the take is in the film from frame 0 on.
  void Record(uint32_t number, double seconds, const std::function<ThingPose(double)>& goes) {
    at.at_once = true;
    Closed(1, false);
    for (int i = 0; i < 60 && !held.idle(); ++i) Closed(1, false);
    at.at_once = false;
    CHECK(held.idle());
    keeper.Look(Scenery(), 0, false, false);
    keeper.TakeBegins(1);
    keeper.Look(Scenery(), 0, true, false);
    for (int i = 0; i < seconds * 60; ++i) {
      game.things.at(number).look.pose = goes(i / 60.0);
      if (i % 15 == 0) keeper.Look(Scenery(), i / 60.0, true, true);
    }
    game.things.at(number).look.pose = goes(seconds);
    keeper.Look(Scenery(), seconds, true, true);
    keeper.TakeAdded(0, kFps);
    at.seconds += seconds;
    persons = false;
  }
  GameThing& Of(uint32_t place, uint32_t which = 1) { return game.things.at(Number(place, which)); }
};

// --- turns ---

void Turns() {
  std::mt19937 random(7);
  std::uniform_real_distribution<double> any(-180, 180);
  for (int i = 0; i < 400; ++i) {
    const ThingPose pose = At(1, 2, 3, any(random), i % 5 == 0 ? 90 : i % 5 == 1 ? -90 : any(random));
    float axes[9];
    AxesOfTurn(pose.turn, axes);
    CHECK(Same(PoseOfAxes(pose.at, axes), pose, 0, 0.02f));
    for (float& part : axes) part *= 1.7f;
    CHECK(Same(PoseOfAxes(pose.at, axes), pose, 0, 0.02f));
    // Through the three angles of the game's natives, also with its front straight up.
    Game game;
    GameThing& chair = game.Add(Seen(1, At(0), 1));
    game.Do({{What::Put, Number(1), pose}});
    CHECK(Same(chair.look.pose, pose, 0, 0.1f));
  }
  CHECK(std::fabs(ThingsTurned(At(0), At(0, 0, 0, 5)) - 5) < 0.01f && std::fabs(ThingsTurned(At(0, 0, 0, 170), At(0, 0, 0, -170)) - 20) < 0.01f);
  CHECK(ThingsTurned(At(0, 0, 0, 30), At(0, 0, 0, 30)) == 0 && std::fabs(ThingsApart(At(1, 2, 3), At(1, 5, 7)) - 5) < 1e-5f);
  const float none[9] = {};
  CHECK(Same(PoseOfAxes(At(4).at, none), At(4)));
}

// --- recording ---

double Smooth(double share) {
  share = std::clamp(share, 0.0, 1.0);
  return share * share * (3 - 2 * share);
}
// A chair is kicked at second 3: it slides a metre and a half, turns and falls over, and lies still from second 5 on.
ThingPose Kicked(double t) {
  const double share = Smooth((t - 3) / 2);
  return At(static_cast<float>(10 + 1.5 * share), static_cast<float>(0.3 * std::sin(share * 3.14159265)), static_cast<float>(-4 + 0.4 * share), 40 + 130 * share, 90 * share);
}
std::vector<RecordedThing> RecordKicked(double tick, bool fixed = false, bool body = true) {
  WorldThingLog log;
  ThingTable table;
  double looked = -1;
  for (double t = 0; t < 9; t += tick) {
    WorldThingLook chair = Seen(kChair, Kicked(t), 3), bin = Seen(kBin, At(30), 4, kBinModel);
    chair.fixed = fixed;
    chair.body = body;
    if (t - looked >= 0.25) {
      table.Look(t, {chair, bin});
      log.LookOver(t, {chair, bin}, {Lead(9)});
      looked = t;
    }
    std::vector<WorldThingLook> read;
    for (const uint32_t number : log.ToRead()) read.push_back(number == chair.number ? chair : bin);
    log.Look(t, read, {Lead(9)});
  }
  CHECK(!log.left_out().any() && LeftOutText(log.left_out()).empty());
  return log.Kept(&table);
}

// 1. Kicked from second 3 to 5, the chair is where it was at every frame of the film, forwards, backwards and after a jump, and at 30,
// 60 and 120 pictures a second. It fails if only its ends are kept, or if it creeps through the time it lay there.
void WhereItWasAtEveryFrame() {
  for (const double tick : {1 / 120.0, 1 / 47.0, 1 / 30.0}) {
    const std::vector<RecordedThing> kept = RecordKicked(tick);
    CHECK(kept.size() == 1);
    if (kept.size() != 1) continue;
    CHECK(kept[0].id == kChair && kept[0].model == kChairModel && !kept[0].stood && !kept[0].ends && Same(kept[0].home, Kicked(0)));
    CHECK(kept[0].samples.size() < 90 && kept[0].samples.front().seconds > 2.5 && kept[0].samples.back().seconds > 4.8);
    for (const int fps : {24, 30, 60, 120}) {
      Shot shot;
      shot.length = 9 * fps;
      shot.things = ThingsOfTake(kept, fps, 0);
      CHECK(shot.things.size() == 1);
      if (shot.things.size() != 1) continue;
      const WorldThing& thing = shot.things[0];
      CHECK(!thing.stood && thing.keys.front().frame >= 2.5 * fps && thing.keys.back().frame <= 5.1 * fps);
      // The film's own error: half of 5 mm and 0.5 degrees twice, and what a chair does between two looks at it.
      const auto right = [&](const ThingPose& pose, double frame) { return Same(pose, Kicked(frame / fps), 0.007f, 0.8f); };
      for (int frame = 0; frame < 9 * fps; ++frame) CHECK(right(Wanted(shot, kChair, frame, fps), frame));
      CHECK(right(Wanted(shot, kChair, 3.7 * fps + 0.3, fps), 3.7 * fps + 0.3));
      CHECK(!Led(shot, kChair, thing.keys.front().frame - 0.5 * fps - 1, fps) && Led(shot, kChair, thing.keys.front().frame - 0.5 * fps, fps) && Led(shot, kChair, 8.9 * fps, fps));

      // In the game, where the person left it lying.
      Stage stage;
      stage.game.Add(Seen(kChair, Kicked(9), 3));
      stage.game.Add(Seen(kBin, At(30), 4, kBinModel));
      const auto shows = [&](double frame, bool runs) {
        stage.Film(shot, frame, runs, fps);
        const bool there = Same(stage.Of(3).look.pose, Kicked(frame / fps), 0.0095f, 0.95f);
        CHECK(there);
      };
      for (double frame = 0; frame < 9 * fps; frame += fps / 60.0) shows(frame, true);
      CHECK(stage.held.led() == 1);
      for (double frame = 9.0 * fps - 1; frame >= 0; frame -= 3) shows(frame, false);
      CHECK(stage.held.led() == 0);
      for (const double second : {4.0, 1.0, 4.4, 3.2, 8.0, 0.0, 3.9}) shows(second * fps, false);
      CHECK(stage.Of(4).touched == 0);
    }
  }
}

// 2. Turned by 5 degrees where it stands it moved, by 2 it did not. 3 cm more or less make the same difference.
void OnTheSpot() {
  for (const auto& [metres, degrees, moves] : {std::tuple{0.0, 5.0, true}, {0.0, 2.0, false}, {0.04, 0.0, true}, {0.02, 0.0, false}}) {
    WorldThingLog log;
    for (int i = 0; i < 300; ++i) {
      const double share = Smooth((i - 60) / 40.0);
      const WorldThingLook chair = Seen(kChair, At(static_cast<float>(20 + metres * share), 0, 0, degrees * share), 3);
      if (i % 15 == 0) log.LookOver(i / 60.0, {chair}, {Lead(16)});
      log.Look(i / 60.0, {chair}, {});
    }
    const std::vector<RecordedThing> kept = log.Kept();
    CHECK(kept.size() == (moves ? 1u : 0u));
    if (kept.empty()) continue;
    const std::vector<WorldThing> things = ThingsOfTake(kept, kFps, 4);
    CHECK(things.size() == 1 && !things[0].stood && things[0].by == 4 && Same(things[0].keys.back().pose, At(static_cast<float>(20 + metres), 0, 0, degrees), 0.001f, 0.05f));
  }
  // One that only slides and one that only turns: what is left out of either is less than anybody sees.
  for (const bool turns : {false, true}) {
    const auto at = [&](double t) {
      const double share = Smooth((t - 1) / 3);
      return turns ? At(20, 0, 0, 300 * share) : At(static_cast<float>(20 + 4 * share), 0, static_cast<float>(std::sin(3 * share)));
    };
    WorldThingLog log;
    for (int i = 0; i < 400; ++i) log.Look(i / 60.0, {Seen(kChair, at(i / 60.0), 3)}, {});
    const std::vector<RecordedThing> kept = log.Kept();
    CHECK(kept.size() == 1 && kept[0].samples.size() > 10 && kept[0].samples.size() < 80);
    Shot shot;
    shot.things = ThingsOfTake(kept, kFps, 0);
    for (int frame = 0; frame < 400; ++frame) CHECK(Same(Wanted(shot, kChair, frame), at(frame / 60.0), 0.0055f, 0.55f));
  }
  // Pushed on by 2 cm again and again, it goes from where it was last known to be.
  WorldThingLog log;
  for (int i = 0; i < 1200; ++i) log.Look(i / 60.0, {Seen(kChair, At(0.02f * static_cast<float>(std::min(i / 200, 4))), 3)}, {});
  const std::vector<RecordedThing> kept = log.Kept();
  CHECK(kept.size() == 1 && std::fabs(kept[0].samples.back().pose.at[0] - 0.08f) < 0.021f);
}

// 3. One that is held in place, or has no body, moved all the same when it moved.
void WhateverHoldsIt() {
  for (const auto& [fixed, body] : {std::pair{true, true}, {false, false}, {true, false}}) {
    const std::vector<RecordedThing> kept = RecordKicked(1 / 60.0, fixed, body);
    CHECK(kept.size() == 1 && !kept[0].stood && Same(kept[0].samples.back().pose, Kicked(9), 0.001f));
  }
  // ... but where it stands is not kept, nor of one that is not shown.
  for (int kind = 0; kind < 4; ++kind) {
    WorldThingLook chair = Seen(kChair, At(1), 3);
    chair.fixed = kind == 1;
    chair.body = kind != 2;
    chair.shown = kind != 3;
    WorldThingLog log;
    log.LookOver(0, {chair}, {Lead(0)});
    log.Look(0, {chair}, {Lead(0)});
    CHECK(log.Kept().size() == (kind == 0 ? 1u : 0u));
  }
}

// 4. A chair that was pulled out before the recording has one key, of how it stood as the lead came near, and the film puts it there
// once: loose and solid, and not again for as long as it goes on.
void PulledOutBefore() {
  WorldThingLog log;
  const ThingPose out = At(5, 0, 0, 25);
  for (int i = 0; i < 600; ++i) {
    const ThingPasser lead = Lead(static_cast<float>(-20 + i * 0.05));
    ThingPasser other = Lead(50), car = Lead(80);
    other.lead = false;   // somebody of the street: what stands near them is not kept
    car.vehicle = true;
    car.speed = 20;
    const std::vector<WorldThingLook> all = {Seen(kChair, out, 3), Seen(kBin, At(51), 4, kBinModel), Seen(7, At(80), 5)};
    if (i % 15 == 0) log.LookOver(i / 60.0, all, {lead, other, car});
    log.Look(i / 60.0, all, {lead, other, car});
  }
  const std::vector<RecordedThing> kept = log.Kept();
  CHECK(kept.size() == 1 && kept[0].id == kChair && kept[0].stood && kept[0].samples.size() == 1);
  if (kept.size() != 1) return;
  CHECK(kept[0].samples[0].seconds > 6.5 / 60 / 0.05 * 3 - 1 && Same(kept[0].samples[0].pose, out));
  Shot shot;
  shot.length = 600;
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(shot.things.size() == 1 && shot.things[0].stood && shot.things[0].keys.size() == 1);
  CHECK(Same(Wanted(shot, kChair, 0), out) && Same(Wanted(shot, kChair, 9999), out) && !Led(shot, kChair, 0) && !Led(shot, kChair, 9999));

  Stage stage;
  GameThing& chair = stage.game.Add(Seen(kChair, At(4.6f), 3));
  for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
  CHECK(chair.puts == 1 && chair.freezes == 0 && Same(chair.look.pose, out) && chair.look.solid && !chair.look.fixed && !chair.stuck);
  CHECK(chair.told == (std::vector<What>{What::Put, What::Stop}));
  // An actor runs into it as the film plays: it stays where it falls, until the film is put elsewhere.
  chair.look.pose = At(5.8f);
  for (int frame = 200; frame < 400; ++frame) stage.Film(shot, frame, true);
  CHECK(chair.puts == 1);
  stage.Film(shot, 30, true);
  CHECK(chair.puts == 2 && Same(chair.look.pose, out));
  // While the film stands it is tried four times, and no more: the person may want it elsewhere.
  for (int i = 0; i < 50; ++i) {
    chair.look.pose = At(5.8f);
    stage.Film(shot, 90, false);
  }
  CHECK(chair.puts == 6);
  chair.look.pose = At(5.8f);
  stage.Film(shot, 91, false);
  CHECK(chair.puts == 7 && Same(chair.look.pose, out));
  // A little off is no reason.
  chair.look.pose = At(5.04f, 0, 0, 23);
  stage.Film(shot, 20, false);
  CHECK(chair.puts == 7);
  stage.Closed(1);
  CHECK(Same(chair.look.pose, At(4.6f)) && stage.held.idle() && chair.freezes + chair.unfreezes == 0);
}

// 5. Doors, posts, broken things and their parts, fastened ones, those of a script and our own are never touched, and none of the first
// four comes into a recording.
void NeverTouched() {
  bool WorldThingLook::*const kinds[] = {&WorldThingLook::broken, &WorldThingLook::part, &WorldThingLook::fastened, &WorldThingLook::jointed, &WorldThingLook::ours, &WorldThingLook::somebodys};
  Shot shot;
  shot.things = {Thing(kChair, {{60, At(0)}, {120, At(1)}}), Thing(kBin, {{0, At(7)}}, 0, true)};
  for (const auto kind : kinds) {
    Stage stage;
    WorldThingLook chair = Seen(kChair, At(0.5f), 3), bin = Seen(kBin, At(6), 4);
    chair.*kind = bin.*kind = true;
    CHECK(!MayBeLed(chair));
    stage.game.Add(chair);
    stage.game.Add(bin);
    stage.keeps = false;   // else those that are broken would be made whole first
    for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
    stage.Closed(30);
    CHECK(stage.Of(3).touched == 0 && stage.Of(4).touched == 0);

    WorldThingLog log;
    for (int i = 0; i < 400; ++i) {
      WorldThingLook swings = Seen(kChair, At(static_cast<float>(Smooth((i - 60) / 60.0))), 3);
      swings.*kind = true;
      if (i % 15 == 0) log.LookOver(i / 60.0, {swings}, {Lead(0)});
      log.Look(i / 60.0, {swings}, {Lead(0)});
    }
    CHECK(log.Kept().size() == (kind == &WorldThingLook::somebodys ? 1u : 0u));   // what a scene of the game's moves did move
  }
  CHECK(MayBeLed(Seen(kChair, At(0), 3)) && !MayBeLed(Seen(0, At(0), 3)));
  WorldThingLook not_the_maps = Seen(kChair, At(0), 3);
  not_the_maps.of_the_map = false;
  CHECK(!MayBeLed(not_the_maps));
  // One the plugin says no to is asked for now and then only.
  Stage stage;
  stage.game.Add(Seen(kChair, At(0.5f), 3));
  int asked = 0;
  stage.at.may = [&](uint32_t number) {
    CHECK(number == Number(3));
    ++asked;
    return false;
  };
  for (int i = 0; i < 600; ++i) stage.Film(shot, 90, false);
  CHECK(stage.Of(3).touched == 0 && asked >= 1 && asked <= 3);
}

// One that breaks during the take: the film has it until then, and holds it no more. What it did as it was hit by what broke it is left
// to the film. The same with one that somebody picks up.
void BreaksInTheTake() {
  for (bool WorldThingLook::*const kind : {&WorldThingLook::broken, &WorldThingLook::fastened}) {
    WorldThingLog log;
    const auto at = [](double t) { return At(static_cast<float>(Smooth(t - 1) + 5 * Smooth(t - 5))); };
    for (int i = 0; i < 600; ++i) {
      const double t = i / 60.0;
      WorldThingLook chair = Seen(kChair, at(t), 3);
      chair.*kind = t > 5.3;
      if (i % 15 == 0) log.LookOver(t, {chair}, {Lead(0)});
      log.Look(t, {chair}, {Lead(0)});
    }
    const std::vector<RecordedThing> kept = log.Kept();
    CHECK(kept.size() == 1 && kept[0].ends && !kept[0].stood && Same(kept[0].samples.back().pose, At(1), 0.001f));
    Shot shot;
    shot.length = 600;
    shot.things = ThingsOfTake(kept, kFps, 0);
    CHECK(shot.things.size() == 1 && shot.things[0].ends);
    CHECK(Led(shot, kChair, 90) && !Led(shot, kChair, 300) && !Led(shot, kChair, 0));
    // In the film it is let go after its last key, breaks there by what the film does, and goes back unmoved.
    Stage stage;
    GameThing& chair = stage.game.Add(Seen(kChair, At(0), 3));
    for (int frame = 0; frame < 300; ++frame) stage.Film(shot, frame, true);
    CHECK(chair.look.solid && !chair.look.fixed && !chair.stuck && Same(chair.look.pose, At(1), 0.005f));
    chair.look.*kind = true;
    chair.look.pose = At(3);
    const int touched = chair.touched;
    for (int frame = 300; frame < 500; ++frame) stage.Film(shot, frame, true);
    stage.Closed(30);
    CHECK(chair.touched == touched && stage.held.idle());
  }
  // Broken while it is held: it is let go where it is.
  Shot shot;
  shot.things = {Thing(kChair, {{0, At(0)}, {100, At(1)}})};
  Stage stage;
  GameThing& chair = stage.game.Add(Seen(kChair, At(0), 3));
  for (int frame = 0; frame < 50; ++frame) stage.Film(shot, frame, true);
  CHECK(stage.held.led() == 1);
  chair.look.broken = true;
  const int puts = chair.puts;
  for (int frame = 50; frame < 80; ++frame) stage.Film(shot, frame, true);
  CHECK(stage.held.led() == 0 && chair.puts == puts && chair.look.solid && !chair.look.fixed);
  stage.Closed(30);
  CHECK(stage.held.idle() && chair.puts == puts);
  // Made whole elsewhere while the film goes on, it is put where it stands there once more.
  shot.things = {Thing(kChair, {{0, At(1)}}, 0, true)};
  Stage whole;
  whole.keeps = false;
  GameThing& other = whole.game.Add(Seen(kChair, At(0), 3));
  for (int frame = 0; frame < 60; ++frame) {
    if (frame == 20) other.look.broken = true;
    if (frame == 40) {
      CHECK(other.puts == 1);
      other.look.broken = false;
      other.look.pose = At(0.4f);
    }
    whole.Film(shot, frame, true);
  }
  CHECK(other.puts == 2 && Same(other.look.pose, At(1)));
}

// 6. Two chairs of one kind a quarter of a metre apart never change places, both that have one number are put where the film has it, and
// one whose place in the store another has by now is let alone and found again under its new number.
void WhichIsWhich() {
  Shot shot;
  shot.things = {Thing(1, {{0, At(0)}, {100, At(2)}}), Thing(2, {{0, At(0.25f)}, {100, At(0.25f, 0, 3)}})};
  Stage stage;
  stage.game.Add(Seen(2, At(0.25f), 8));
  stage.game.Add(Seen(1, At(0), 9));
  for (int frame = 0; frame <= 100; ++frame) {
    stage.Film(shot, frame, true);
    CHECK(Same(stage.Of(9).look.pose, At(0.02f * static_cast<float>(frame)), 0.003f) && Same(stage.Of(8).look.pose, At(0.25f, 0, 0.03f * static_cast<float>(frame)), 0.003f));
  }
  // Another has the place of the first: what the film had there is not told to it.
  stage.game.things.erase(Number(9));
  stage.game.Add(Seen(77, At(40), 9, kBinModel));
  for (int i = 0; i < 40; ++i) stage.Film(shot, 100, false);
  CHECK(stage.Of(9).touched == 0 && stage.held.led() == 1);
  // For that one all there are are looked over, four times a second and no more.
  CHECK(stage.held.WantsLook(stage.table, stage.table.looked() + 0.26) && !stage.held.WantsLook(stage.table, stage.table.looked() + 0.2));
  // It is there again, somewhere else in the store and at its first place.
  WorldThingLook back = Seen(1, At(0), 20);
  back.number = Number(20, 5);
  stage.game.Add(back);
  int ticks = 0;
  while (stage.held.led() < 2 && ++ticks < 100) stage.Film(shot, 100, false);
  CHECK(ticks <= 20 && Same(stage.Of(20, 5).look.pose, At(2)) && stage.Of(9).touched == 0 && !stage.held.WantsLook(stage.table, 1e9));
  stage.Closed(20);
  CHECK(stage.held.idle() && Same(stage.Of(20, 5).look.pose, At(0)) && Same(stage.Of(8).look.pose, At(0.25f)) && !stage.Of(20, 5).look.fixed);

  // One number twice: a thing that is there two times over.
  Stage twice;
  twice.game.Add(Seen(1, At(0), 8));
  twice.game.Add(Seen(1, At(0), 9));
  shot.things.pop_back();
  for (int frame = 0; frame <= 50; ++frame) twice.Film(shot, frame, true);
  CHECK(Same(twice.Of(8).look.pose, At(1), 0.003f) && Same(twice.Of(9).look.pose, At(1), 0.003f));
  twice.Closed(20);
  CHECK(Same(twice.Of(8).look.pose, At(0)) && Same(twice.Of(9).look.pose, At(0)) && twice.held.idle());

  // Gone while the film had it, and there again after the film is closed: where the game kept it as the film left it, it goes back; at
  // its own place it is let alone.
  for (const auto& [kept, camera] : {std::pair{true, true}, {false, true}, {true, false}, {false, false}}) {
    Stage gone;
    gone.game.Add(Seen(1, At(0), 8));
    for (int frame = 0; frame <= 50; ++frame) gone.Film(shot, frame, true);
    gone.game.things.clear();
    for (int i = 0; i < 30; ++i) gone.Film(shot, 50, false);
    gone.Closed(30);
    CHECK(gone.held.idle());
    WorldThingLook there = Seen(1, At(kept ? 1.0f : 0.0f), 11);
    gone.game.Add(there);
    gone.Closed(130, camera);
    CHECK(Same(gone.Of(11).look.pose, At(0)) && gone.Of(11).puts == (kept ? 1 : 0) && gone.held.idle());
  }
}

// A chair that stands elsewhere in the film than in the game is far away for a while and made anew: it is put right again as the film
// goes on, and goes back to where the person had it.
void StandsAgain() {
  Shot shot;
  shot.things = {Thing(1, {{0, At(1)}}, 0, true)};
  Stage stage;
  stage.game.Add(Seen(1, At(0.4f), 8));
  for (int frame = 0; frame < 30; ++frame) stage.Film(shot, frame, true);
  CHECK(Same(stage.Of(8).look.pose, At(1)));
  stage.game.things.clear();
  for (int frame = 30; frame < 90; ++frame) stage.Film(shot, frame, true);
  stage.game.Add(Seen(1, At(0), 12));
  for (int frame = 90; frame < 130; ++frame) stage.Film(shot, frame, true);
  CHECK(Same(stage.Of(12).look.pose, At(1)) && stage.Of(12).puts == 1);
  stage.Closed(20);
  CHECK(Same(stage.Of(12).look.pose, At(0.4f)) && stage.held.idle());
}

// Which a name means, both ways: by the map's number with the first place as the check, and by the model and the first place alone.
void Names() {
  ThingTable table;
  const std::vector<ThingName> names = {{1, kChairModel, At(0)}, {2, kChairModel, At(0.25f)}, {3, kBinModel, At(0)}};
  CHECK(!table.Has(Number(8), 1) && table.Find(names)[0].empty());
  table.Look(0, {Seen(1, At(0), 8), Seen(2, At(0.25f), 9), Seen(3, At(0.02f, 0, 0, 2), 10, kBinModel)});
  // They are found where they are by now, for each is known by where it was at first.
  table.Look(1, {Seen(1, At(5), 8), Seen(2, At(0), 9), Seen(3, At(9), 10, kBinModel)});
  for (const ThingsNamedBy by : {ThingsNamedBy::Number, ThingsNamedBy::Place}) {
    const auto found = table.Find(names, by);
    for (size_t i = 0; i < 3; ++i) CHECK(found[i].size() == 1 && found[i][0].id == i + 1 && found[i][0].number == Number(static_cast<uint32_t>(8 + i)));
  }
  CHECK(table.Has(Number(8), 1) && !table.Has(Number(8), 2) && !table.Has(Number(8, 2), 1) && Same(*table.HomeOf(2), At(0.25f)) && !table.HomeOf(99));
  // Of another model it is another.
  CHECK(table.Find({{1, kBinModel, At(0.5f)}})[0].empty());

  // Another day the numbers are others: by the place it is found, by the number nothing is, for one at its place has another.
  ThingTable other;
  other.Look(0, {Seen(101, At(0), 8), Seen(1, At(0.25f), 9), Seen(103, At(0), 10, kBinModel)});
  const auto by_number = other.Find(names, ThingsNamedBy::Number), by_place = other.Find(names, ThingsNamedBy::Place);
  CHECK(by_number[0].empty() && by_number[1].empty() && by_number[2].empty());
  CHECK(by_place[0].size() == 1 && by_place[0][0].id == 101 && by_place[1].size() == 1 && by_place[1][0].id == 1 && by_place[2].size() == 1);
  // First seen where somebody had pushed it to, the number tells it all the same; the place does not.
  ThingTable pushed;
  pushed.Look(0, {Seen(1, At(1), 8), Seen(2, At(0.25f), 9)});
  CHECK(pushed.Find(names, ThingsNamedBy::Number)[0].size() == 1 && pushed.Find(names, ThingsNamedBy::Place)[0].empty());
  // Two that were at one place are not told apart by it.
  ThingTable stack;
  stack.Look(0, {Seen(1, At(0), 8), Seen(2, At(0.01f), 9)});
  CHECK(stack.Find(names, ThingsNamedBy::Place)[0].empty() && stack.Find(names, ThingsNamedBy::Number)[0].size() == 1);
  // Two recordings of different days have one thing at that place.
  Shot shot;
  shot.things = {Thing(1, {{0, At(0)}, {100, At(2)}}), Thing(101, {{200, At(0)}, {300, At(4)}}), Thing(2, {{0, At(0.25f)}}, 0, true)};
  shot.things[0].home = shot.things[1].home = At(0);
  shot.things[2].home = At(0.25f);
  CHECK(ThingsWanted(shot, 250, kFps, ThingsNamedBy::Number).size() == 3 && ThingsWanted(shot, 250, kFps, ThingsNamedBy::Place).size() == 2);
  bool there = false;
  for (const ThingWanted& one : ThingsWanted(shot, 250, kFps, ThingsNamedBy::Place)) there = there || (one.name.id == 101 && Same(one.pose, At(2), 0.001f));
  CHECK(there);
}

// 7. The keeper never sees that the film moves a chair: from the first touch until it is given back for good it is shown where it was,
// and it is nothing to be put right. After that it is watched as before.
void TheKeeperStaysOut() {
  Shot shot;
  shot.things = {Thing(kChair, {{60, At(0, 0, 0, 30)}, {120, At(2, 1, 3, 90, 80)}})};
  Stage stage;
  stage.game.Add(Seen(kChair, At(0.6f, 0, 1, 10), 3));
  stage.game.Add(Seen(kBin, At(6), 4, kBinModel));
  const auto quiet = [&] { return stage.keeper.All().empty() && stage.keeper.Due(0).empty(); };
  for (int round = 0; round < 3; ++round) {
    for (int frame = 0; frame < 300; ++frame) {
      stage.Film(shot, frame, true);
      CHECK(quiet() && stage.held.Has(Number(3)) && !stage.held.Has(Number(4)));
    }
    for (int frame = 300; frame >= 0; frame -= 7) stage.Film(shot, frame, false);
    CHECK(quiet());
  }
  // Let go, it is not the keeper's before the second step is done.
  std::vector<ThingStep> steps = stage.Tick({}, 0, false, true);
  CHECK(!steps.empty() && Same(stage.Of(3).look.pose, At(0.6f, 0, 1, 10)));
  // (as the film left it at frame 0 it stood loose already: hold it once more)
  for (int frame = 100; frame < 110; ++frame) stage.Film(shot, frame, true);
  stage.Tick({}, 0, false, true);
  CHECK(stage.held.Has(Number(3)) && stage.Of(3).stuck);
  int ticks = 0;
  while (stage.held.Has(Number(3)) && ++ticks < 50) stage.Tick({}, 0, false, true);
  CHECK(ticks >= 3 && ticks <= 11 && !stage.Of(3).stuck && stage.held.idle());
  for (int i = 0; i < 40; ++i) stage.Tick({}, i, true, true);
  CHECK(quiet());
  // Kicked by the film's people from here on, it is put right as ever.
  stage.Of(3).look.pose = At(1.6f, 0, 1, 10);
  for (int i = 40; i < 80; ++i) stage.Tick({}, i, true, true);
  const std::vector<SceneryKeeper::Change> due = stage.keeper.Due(0);
  CHECK(due.size() == 1 && due[0].number == Number(3) && due[0].moved && std::fabs(due[0].was.at[0] - 0.6f) < 1e-4f && std::fabs(due[0].was.at[1] + 1) < 1e-4f);

  // What the keeper says as the film takes one: where it was at home, and whether it was to go back there. What broke stays the keeper's.
  SceneryKeeper keeper;
  const auto look = [&](float chair, bool broken, double now, bool follows) {
    std::vector<SceneryThing> things(2);
    things[0].number = Number(3);
    things[0].at[0] = chair;
    things[1].number = Number(4);
    things[1].at[0] = chair;
    things[1].broken = broken;
    for (SceneryThing& thing : things) {
      thing.of_the_map = true;
      thing.axes[0] = thing.axes[4] = thing.axes[8] = 1;
    }
    keeper.Look(things, now, true, follows);
  };
  look(0, false, 0, false);
  look(0, false, 1, true);
  SceneryThing was;
  bool put_back = true;
  CHECK(keeper.FilmTakes(Number(3), &was, &put_back) && !put_back && was.at[0] == 0);
  look(2, true, 2, true);
  CHECK(keeper.All().size() == 2);
  CHECK(keeper.FilmTakes(Number(3), &was, &put_back) && put_back && was.at[0] == 0 && was.number == Number(3));
  CHECK(!keeper.FilmTakes(Number(4), &was, &put_back) && !keeper.FilmTakes(Number(5), &was, &put_back));
  keeper.TakeAdded(0, kFps);
  CHECK(keeper.All().size() == 1 && keeper.All()[0].number == Number(4) && keeper.Due(0).size() == 1);
  // Told where one is at home that the film had before, it does not call it moved for being there, but as ever once it is elsewhere.
  look(5, true, 3, false);
  look(5, true, 4, true);
  CHECK(keeper.All().size() == 2);
  was.at[0] = 5;
  keeper.FilmHad(was);
  look(5, true, 5, true);
  CHECK(keeper.All().size() == 1);
  look(7, true, 6, true);
  CHECK(keeper.All().size() == 2 && keeper.All()[1].number == Number(3) && keeper.All()[1].was.at[0] == 5);
}

// A take that kicks a chair away: with the take thrown away or undone the chair is where it was before it, and so it is with the film
// closed and as the next take begins. What the person themselves moved while the film was not shown stays where they put it.
void ATakeThrownAway() {
  const ThingPose mine = At(0.3f, 0, 0.1f, 20);
  const auto kick = [&](double t) { return At(static_cast<float>(0.3 + 2 * Smooth(t - 1)), 0, 0.1f, 20 + 60 * Smooth(t - 1)); };
  Shot none, taken;
  taken.length = 300;
  {
    WorldThingLog log;
    for (int i = 0; i < 300; ++i) log.Look(i / 60.0, {Seen(kChair, kick(i / 60.0), 3)}, {});
    taken.things = ThingsOfTake(log.Kept(), kFps, 0);
    CHECK(taken.things.size() == 1);
    for (WorldThing& thing : taken.things) thing.home = At(0);
  }
  enum class After { Discard, DiscardAtOnce, Undo, Close, NoRoom };
  for (const After after : {After::Discard, After::DiscardAtOnce, After::Undo, After::Close, After::NoRoom}) {
    for (const bool to_the_end : {false, true}) {
      Stage stage;
      GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
      stage.table.Look(0, {Seen(kChair, At(0), 3)});   // the map's own place for it, from before the person had it
      const auto right = [&] { return Same(chair.look.pose, mine, 0.001f) && chair.look.solid && !chair.look.fixed && !chair.stuck && stage.held.idle(); };
      for (int i = 0; i < 30; ++i) stage.Film(none, 0, false);
      for (int round = 0; round < 3; ++round) {
        CHECK(right());
        stage.Record(Number(3), 4, kick);
        CHECK(Same(chair.look.pose, kick(4)));
        stage.at.references = after == After::NoRoom ? 600 : 5000;
        if (after != After::DiscardAtOnce) {
          for (int i = 0; i < 20; ++i) stage.Film(taken, 0, false);
          CHECK(Same(chair.look.pose, mine, 0.002f));
          if (to_the_end) {
            for (int frame = 0; frame < 300; ++frame) stage.Film(taken, frame, true);
            CHECK(after == After::NoRoom || (Same(chair.look.pose, kick(4), 0.003f) && stage.held.led() == 1));
          }
        }
        if (after == After::Close) {
          stage.Closed(30, false);
        } else {
          if (after != After::Undo) stage.keeper.TakeTakenBack();
          for (int i = 0; i < 30; ++i) stage.Film(none, 0, false);
        }
        CHECK(right() && stage.keeper.Due(0).empty());
        CHECK(after == After::NoRoom || after == After::DiscardAtOnce ? chair.touched == 0 : chair.kept == 0);
      }
    }
  }
  // There is room for it only once the keeper has put it back.
  for (const bool camera : {true, false}) {
    Stage stage;
    GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
    for (int i = 0; i < 30; ++i) stage.Film(none, 0, false);
    stage.Record(Number(3), 4, kick);
    stage.at.references = 600;
    for (int i = 0; i < 30; ++i) stage.Film(taken, 0, false);
    CHECK(chair.kept == 1 && chair.touched == 0);
    stage.at.references = 5000;
    for (int frame = 0; frame < 300; ++frame) stage.Film(taken, frame, true);
    CHECK(Same(chair.look.pose, kick(4), 0.003f));
    stage.Closed(30, camera);
    CHECK(Same(chair.look.pose, mine, 0.001f) && stage.held.idle() && chair.kept == 1);
  }
  // The person kicks it about by themselves, and then has the film shown: that is where it goes back to, also when it was moved before.
  Stage stage;
  GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
  for (const float x : {4.0f, -3.0f}) {
    for (int frame = 0; frame < 100; ++frame) stage.Film(taken, frame, true);
    stage.Closed(30, false);
    chair.look.pose = At(x);
    for (int frame = 0; frame < 200; ++frame) stage.Film(taken, frame, true);
    CHECK(Same(chair.look.pose, kick(200 / 60.0), 0.01f));
    stage.Closed(30);
    CHECK(Same(chair.look.pose, At(x)) && stage.held.idle() && chair.kept == 0);
  }
  // Pushed by the film before it had to touch it: where it was before the push. The keeper has seen the push, or not yet.
  Shot stands;
  stands.things = {Thing(kChair, {{0, At(0)}}, 0, true)};
  for (const int seen : {1, 40}) {
    Stage pushed;
    GameThing& other = pushed.game.Add(Seen(kChair, At(0.02f), 3));
    for (int frame = 0; frame <= 45; ++frame) pushed.Film(stands, frame, true);
    CHECK(other.touched == 0);
    other.look.pose = At(0.8f);
    for (int i = 0; i < seen; ++i) pushed.Film(stands, 46 + i, true);
    pushed.keeps = false;
    pushed.Film(stands, 0, false);
    CHECK(other.puts == 1 && Same(other.look.pose, At(0)));
    pushed.Closed(20);
    CHECK(Same(other.look.pose, At(0.02f)));
  }
}

// What the film does breaks a bin that it had moved before: in the next play it is whole, and all goes as in the first.
void BreaksInEveryPlay() {
  Shot shot;
  shot.length = 400;
  shot.things = {Thing(kBin, {{60, At(0)}, {120, At(1)}}, 0, false, kBinModel)};
  shot.things[0].ends = true;
  for (const bool held : {false, true}) {   // after the film let it go, and while it has it yet
    Stage stage;
    GameThing& bin = stage.game.Add(Seen(kBin, At(0.4f), 4, kBinModel));
    for (int play = 0; play < 4; ++play) {
      for (int frame = 0; frame < 400; ++frame) {
        stage.Film(shot, frame, true);
        if (frame == (held ? 100 : 200)) {
          CHECK(Same(bin.look.pose, At(held ? 40 / 60.0f : 1.0f), 0.003f) && stage.held.Has(Number(4)) && bin.look.solid == !held);
          bin.look.broken = true;
          bin.look.pose = At(5, 0, 2);
        }
        const int breaks = held ? 100 : 200;
        const bool broken = frame > breaks;
        if (frame > 2 && frame != breaks) CHECK(bin.look.broken == broken && (frame > 60 || Same(bin.look.pose, At(0), 0.001f)));
        if (broken) CHECK(!stage.held.Has(Number(4)) && stage.held.Holds(Number(4)) && Same(bin.look.pose, At(5, 0, 2)) && bin.look.solid && !bin.look.fixed);
      }
      CHECK(bin.kept == play);   // once for each time that it is needed whole
    }
    stage.Film(shot, 0, false);
    stage.Film(shot, 0, false);
    CHECK(!bin.look.broken && Same(bin.look.pose, At(0)));
    stage.Closed(30);
    CHECK(Same(bin.look.pose, At(0.4f)) && stage.held.idle() && !stage.held.Holds(Number(4)) && !bin.stuck);
  }
}

// One that the game takes away while the film holds it comes back as the film left it, frozen and not solid: it is let go then, whether
// the film is still shown or not. The same after a tick in which nothing could be read.
void GoneWhileHeld() {
  Shot shot;
  shot.things = {Thing(kChair, {{0, At(0)}, {60, At(2)}})};
  const ThingPose mine = At(0.5f, 0, 0, 40);
  const auto loose = [](const GameThing& thing) { return thing.look.solid && !thing.look.fixed && !thing.stuck; };
  enum class Back { AsLeft, AtHome, HalfWay };
  for (const Back back : {Back::AsLeft, Back::AtHome, Back::HalfWay}) {
    for (const int shown : {0, 1, 2}) {   // as it comes back: the film is closed, with the camera off, or it goes on
      Stage stage;
      stage.game.Add(Seen(kChair, mine, 3));
      for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
      WorldThingLook look = stage.Of(3).look;
      CHECK(look.fixed && !look.solid);
      stage.game.things.clear();
      for (int i = 0; i < 40; ++i) stage.Film(shot, 100, false);
      CHECK(stage.held.idle() && stage.held.WantsLook(stage.table, stage.at.seconds + 1));
      if (shown < 2) stage.Closed(40, shown == 0);
      look.number = Number(11);
      if (back == Back::AtHome) look.pose = At(0);
      if (back == Back::HalfWay) look.solid = true;
      GameThing& chair = stage.game.Add(look);
      chair.stuck = true;
      if (shown < 2) {
        stage.Closed(200, shown == 0);
      } else {
        for (int i = 0; i < 40; ++i) stage.Film(shot, 100 + i, true);
        CHECK(Same(chair.look.pose, At(2), 0.003f) && chair.look.fixed && !chair.look.solid && stage.held.led() == 1);
        for (int i = 0; i < 20; ++i) stage.Closed(1);
      }
      CHECK(Same(chair.look.pose, back == Back::AtHome && shown < 2 ? At(0) : mine) && loose(chair) && stage.held.idle() && stage.held.Leave().empty());
      const int touched = chair.touched;
      stage.Closed(300);
      CHECK(chair.touched == touched && !stage.held.WantsLook(stage.table, 1e9));
    }
  }
  // Gone between the two steps of giving back.
  {
    Stage stage;
    stage.game.Add(Seen(kChair, mine, 3));
    for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
    stage.Closed(1);
    WorldThingLook look = stage.Of(3).look;
    CHECK(Same(look.pose, mine) && stage.Of(3).stuck);
    stage.game.things.clear();
    stage.Closed(40);
    GameThing& chair = stage.game.Add(look);
    chair.stuck = true;
    stage.Closed(200);
    CHECK(loose(chair) && chair.puts == 0 && chair.unfreezes == 1 && stage.held.idle() && stage.held.Leave().empty());
  }
  // One tick without them: said so nothing happens, and not said the thing is lost for a moment only.
  for (const bool said : {true, false}) {
    Stage stage;
    GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
    for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
    ThingsTick tick = stage.at;
    tick.unread = said;
    const std::vector<uint32_t> numbers = stage.held.ToRead({}, stage.table, tick.camera);
    CHECK(numbers == std::vector<uint32_t>{Number(3)} && stage.held.Step({}, {}, tick).empty() && stage.held.idle() == !said);
    stage.Closed(said ? 20 : 200);
    CHECK(Same(chair.look.pose, mine) && loose(chair) && stage.held.idle() && stage.held.Leave().empty());
  }
  // From one tick on nothing can be read any more.
  for (const bool given_back : {false, true}) {
    Stage stage;
    shot.things = {Thing(kChair, {{0, At(0)}, {60, At(2)}}), Thing(5, {{0, At(20)}, {60, At(21)}}), Thing(kBin, {{0, At(9)}}, 0, true, kBinModel), Thing(6, {{0, At(30)}}, 0, true)};
    stage.game.Add(Seen(kChair, mine, 3));
    WorldThingLook fixed = Seen(5, At(20.5f), 5);
    fixed.fixed = true;
    stage.game.Add(fixed);
    stage.game.Add(Seen(kBin, At(8), 4, kBinModel));
    stage.game.Add(Seen(6, At(30), 6));
    for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
    CHECK(stage.held.led() == 2);
    if (given_back) stage.Closed(2);
    ThingsTick tick = stage.at;
    int ticks = 0;
    while (!stage.held.idle() && ++ticks < 60) stage.game.Do(stage.held.GiveBackUnseen(tick));
    CHECK(ticks >= 3 && ticks <= 12 && Same(stage.Of(3).look.pose, mine) && loose(stage.Of(3)) && stage.Of(3).puts <= 100 && stage.held.Leave().empty());
    CHECK(Same(stage.Of(5).look.pose, At(20.5f)) && stage.Of(5).look.fixed && stage.Of(5).look.solid && Same(stage.Of(4).look.pose, At(8)) && stage.Of(6).touched == 0);
    CHECK(stage.held.GiveBackUnseen(tick).empty());
  }
  // It is gone as the plugin leaves, or as the next one comes: that one lets it go once it is there again.
  shot.things = {Thing(kChair, {{0, At(0)}, {60, At(2)}}), Thing(kBin, {{0, At(9)}}, 0, true, kBinModel)};
  Stage stage;
  stage.game.Add(Seen(kChair, mine, 3));
  stage.game.Add(Seen(kBin, At(8), 4, kBinModel));
  for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
  Game gone = stage.game;
  stage.game.things.clear();
  for (int i = 0; i < 40; ++i) stage.Film(shot, 100, false);
  LeftGame left;
  left.things = stage.held.Leave();
  CHECK(left.things.size() == 2 && left.things[0].number == Number(3) && left.things[0].how == LeftThing::kHeld && left.things[1].how == 0);
  Stage next;
  next.game.Add(Seen(77, At(3), 3, kBinModel));   // another has the number of the chair by now
  next.held.TakeOver(ReadLeftGame(LeftGameText(left)).things);
  next.Closed(60, false);
  CHECK(next.held.idle() && next.held.Leave().size() == 2);
  for (const uint32_t place : {3u, 4u}) {
    WorldThingLook look = gone.things.at(Number(place)).look;
    look.number = Number(place + 20);
    next.game.Add(look).stuck = place == 3;
  }
  next.Closed(200, false);
  CHECK(Same(next.Of(23).look.pose, mine, 0.001f) && loose(next.Of(23)) && Same(next.Of(24).look.pose, At(8), 0.001f) && next.Of(24).unfreezes == 0);
  CHECK(next.held.idle() && next.held.Leave().empty() && next.Of(3).touched == 0);
  // Or its film is open there at once: it is the film's, with what the plugin before knew of it.
  Stage open;
  open.game = gone;
  for (auto& [number, thing] : open.game.things) thing.look.somebodys = true;   // the reference of the plugin before
  open.at.may = [](uint32_t) { return false; };
  open.held.TakeOver(ReadLeftGame(LeftGameText(left)).things);
  for (int frame = 0; frame < 100; ++frame) {
    open.Film(shot, frame, true);
    if (frame == 30) CHECK(Same(open.Of(3).look.pose, At(1), 0.003f));
  }
  CHECK(Same(open.Of(3).look.pose, At(2), 0.003f) && open.held.led() == 1 && Same(open.Of(4).look.pose, At(9)));
  open.Closed(20);
  CHECK(Same(open.Of(3).look.pose, mine, 0.001f) && loose(open.Of(3)) && Same(open.Of(4).look.pose, At(8), 0.001f));
}

// How one is that the film holds counts as it was at the first touch: until then the game may let go of it, or give it its body. One it
// lets go of later still is frozen at once, for it would fall.
void HeldByTheGameAtFirst() {
  Shot shot;
  shot.things = {Thing(kChair, {{300, At(0)}, {400, At(2)}})};
  for (const int until : {100, 350}) {
    Stage stage;
    WorldThingLook look = Seen(kChair, At(0), 3);
    look.fixed = true;
    look.solid = false;
    GameThing& chair = stage.game.Add(look);
    for (int frame = 0; frame < 450; ++frame) {
      if (frame == until) {
        chair.look.fixed = false;
        chair.look.solid = until < 270;
      }
      stage.Film(shot, frame, true);
      if (frame >= 270) CHECK(chair.look.fixed && !chair.look.solid);
    }
    CHECK(chair.freezes == 1);
    stage.Closed(20);
    CHECK(Same(chair.look.pose, At(0)) && !chair.look.fixed && chair.look.solid == (until < 270) && !chair.stuck && stage.held.idle());
  }
}

// A film of many recordings has thousands of things. Those that move and those around the camera have their turn at once, the others
// now and then, and in the end each is where the film has it.
void FilmOfManyTakes() {
  Shot shot;
  Stage stage;
  constexpr uint32_t kMany = 3000;
  const auto home = [](uint32_t i) { return At(static_cast<float>(i % 60) * 5, 0, static_cast<float>(i / 60) * 5); };
  for (uint32_t i = 0; i < kMany; ++i) {
    const ThingPose from = home(i);
    if (i % 2 == 0) {
      shot.things.push_back(Thing(1000 + i, {{0, At(from.at[0] + 1, 0, from.at[2])}}, 0, true));
    } else {   // a few at a time, all over the place
      const int first = 100 + static_cast<int>(i % 50) * 20;
      shot.things.push_back(Thing(1000 + i, {{first, from}, {first + 30, At(from.at[0], 1, from.at[2])}}));
    }
    WorldThingLook look = Seen(1000 + i, from, i + 1, i % 3 ? kChairModel : kBinModel);
    shot.things.back().model = look.model;
    stage.game.Add(look);
  }
  stage.at.references = 100000;
  stage.keeps = false;
  const auto off = [&](double frame, float reach) {
    const std::vector<ThingWanted> wanted = ThingsWanted(shot, frame, kFps);
    size_t count = 0;
    for (const ThingWanted& one : wanted) {
      if (std::hypot(one.pose.at[0] - stage.at.camera[0], one.pose.at[1] - stage.at.camera[1], one.pose.at[2] - stage.at.camera[2]) > reach) continue;
      count += !Same(stage.Of(static_cast<uint32_t>(one.name.id - 1000) + 1).look.pose, one.pose, one.led ? 0.0025f : 0.05f);
    }
    return count;
  };
  stage.at.camera[0] = 150;
  stage.at.camera[2] = 100;
  int ticks = 0;
  while (off(90, 1e9f) > 0 && ++ticks < 1000) stage.Film(shot, 90, false);
  CHECK(ticks < 250 && stage.most_read <= HeldWorldThings::kMovingInATick + HeldWorldThings::kCloseInATick + HeldWorldThings::kFarInATick);
  // As it goes on every one that moves is at its place at every frame, wherever it is.
  size_t late = 0;
  for (int frame = 90; frame < 1200; ++frame) {
    stage.Film(shot, frame, true);
    if (frame % 7 == 0) late += off(frame, 1e9f);
  }
  CHECK(late == 0);
  // Put to another frame, those around the camera are there within a moment.
  ticks = 0;
  while (off(500, HeldWorldThings::kClose) > 0 && ++ticks < 1000) stage.Film(shot, 500, false);
  CHECK(ticks <= 20);
  while (off(500, 1e9f) > 0 && ++ticks < 1000) stage.Film(shot, 500, false);
  CHECK(ticks <= 120);
  // Another state of the film without half of them: those go back, and the others stay as they are.
  Shot less = shot;
  less.things.erase(less.things.begin() + kMany / 2, less.things.end());
  const auto told = [&] {
    int touched = 0;
    for (uint32_t i = 0; i < kMany / 2; ++i) touched += stage.Of(i + 1).touched;
    return touched;
  };
  const int before = told();
  for (int i = 0; i < 20; ++i) stage.Film(less, 500, false);
  CHECK(told() == before);
  size_t wrong = 0;
  for (uint32_t i = kMany / 2; i < kMany; ++i) wrong += !Same(stage.Of(i + 1).look.pose, home(i)) || stage.Of(i + 1).stuck || stage.Of(i + 1).look.fixed || stage.held.Holds(Number(i + 1));
  CHECK(wrong == 0);
  const Shot again = shot;
  ticks = 0;
  while (off(500, 1e9f) > 0 && ++ticks < 1000) stage.Film(again, 500, false);
  CHECK(ticks < 250);
  // One far from the camera goes and is there again as the film held it: it stays there, and is not let go first.
  const uint32_t far_off = kMany - 49;   // held since frame 90
  const WorldThingLook look = stage.Of(far_off + 1).look;
  CHECK(look.fixed && !look.solid && stage.held.Holds(look.number));
  stage.game.things.erase(look.number);
  for (int i = 0; i < 60; ++i) stage.Film(again, 500, false);
  CHECK(!stage.held.Holds(look.number));
  GameThing& back = stage.game.Add(look);
  for (int i = 0; i < 200; ++i) stage.Film(again, 500, false);
  CHECK(back.puts == 0 && back.unfreezes == 0 && back.look.fixed && stage.held.Holds(look.number));
  stage.Closed(20);
  for (uint32_t i = 0; i < kMany; ++i) wrong += !Same(stage.Of(i + 1).look.pose, home(i)) || stage.Of(i + 1).stuck || stage.Of(i + 1).look.fixed;
  CHECK(wrong == 0 && stage.held.idle());
}

// The list that is kept from tick to tick is at every frame the one made anew, whichever way the film goes and whatever is changed.
void KeptFromTickToTick() {
  std::mt19937 random(11);
  const auto any = [&](int from, int to) { return std::uniform_int_distribution<int>(from, to)(random); };
  for (int round = 0; round < 40; ++round) {
    Shot shot;
    for (int i = 0; i < 30; ++i) {
      std::vector<WorldThingKey> keys;
      int frame = any(0, 150);
      const int count = any(0, 3) == 0 ? 1 : any(2, 5);
      for (int k = 0; k < count; ++k, frame += any(1, 60)) keys.push_back({frame, At(static_cast<float>(any(0, 2)))});
      shot.things.push_back(Thing(static_cast<uint64_t>(any(1, 12)), keys, 0, count == 1));
      shot.things.back().ends = any(0, 3) == 0;
      shot.things.back().home = At(static_cast<float>(shot.things.back().id));
    }
    for (const ThingsNamedBy by : {ThingsNamedBy::Number, ThingsNamedBy::Place}) {
      FilmThings film;
      uint64_t revision = 1;
      double frame = 0;
      size_t stand = 0;
      for (int i = 0; i < 400; ++i) {
        const int what = any(0, 20);
        if (what < 2) {
          frame = any(0, 300) + 0.5 * what;
        } else if (what == 2) {
          shot.things.erase(shot.things.begin() + any(0, static_cast<int>(shot.things.size()) - 1));
          ++revision;
        } else if (what == 3) {
          shot.things.front().keys.back().pose = At(9);
          ++revision;
        } else if (what < 18) {
          frame += any(0, 3) == 0 ? 0.37 : 1;
        }
        const std::vector<ThingWanted>& kept = film.At(shot, {1, revision, 0}, frame, kFps, by);
        CHECK(SameWanted(kept, ThingsWanted(shot, frame, kFps, by)));
        for (const ThingWanted& one : kept) stand += !one.moves;
        if (shot.things.size() < 5) break;
      }
      CHECK(stand > 0);
    }
  }
  // Of one that moves it says so: from the moment on from which it is held for that until a moment after its last key, but not while it
  // lies still.
  Shot shot;
  shot.things = {Thing(1, {{100, At(0)}, {110, At(1)}, {200, At(1)}, {210, At(2)}})};
  for (int frame = 0; frame < 300; ++frame) CHECK(ThingsWanted(shot, frame, kFps)[0].moves == ((frame >= 70 && frame < 125) || (frame >= 200 && frame < 225)));
}

// 8. Every thing goes back once, with its place, its turn, solid and loose as it was, in two steps; one that was held in place or not
// solid by itself stays so and is not told anything of it. It waits for somebody who stands there, and ten seconds at the most.
void GivenBack() {
  Shot shot;
  shot.things = {Thing(kChair, {{60, At(0)}, {120, At(2, 0, 0, 70, 90)}})};
  const ThingPose mine = At(0.3f, 0.1f, 0.2f, -100, 90);   // on its back
  for (const bool fixed : {false, true}) {
    for (const bool solid : {true, false}) {
      Stage stage;
      WorldThingLook look = Seen(kChair, mine, 3);
      look.fixed = fixed;
      look.solid = solid;
      GameThing& chair = stage.game.Add(look);
      for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
      CHECK(chair.look.fixed && !chair.look.solid && chair.freezes == (fixed ? 0 : 1) && Same(chair.look.pose, At(2, 0, 0, 70, 90), 0.001f));
      chair.told.clear();
      const int puts = chair.puts;
      stage.Closed(60);
      CHECK(Same(chair.look.pose, mine) && chair.look.fixed == fixed && chair.look.solid == solid && stage.held.idle() && chair.puts == puts + 1);
      CHECK(fixed || !chair.stuck);
      std::vector<What> told = {What::Put};
      if (solid) told.push_back(What::Solid);
      if (!fixed) told.push_back(What::Unfreeze);
      told.push_back(What::Stop);
      if (!fixed) told.push_back(What::Unfreeze);
      CHECK(chair.told == told);
      stage.Closed(300);
      CHECK(chair.told == told);
    }
  }
  // Scrubbed back to before its move it is let go where it stood then, loose by the second step too.
  {
    Stage stage;
    GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
    for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
    for (int i = 0; i < 20; ++i) stage.Film(shot, 5, false);
    CHECK(stage.held.led() == 0 && Same(chair.look.pose, At(0)) && chair.look.solid && !chair.look.fixed && !chair.stuck);
    for (int frame = 5; frame < 100; ++frame) stage.Film(shot, frame, true);
    CHECK(stage.held.led() == 1 && chair.look.fixed && !chair.look.solid);
    // The game makes it loose by itself: it is held again.
    chair.look.fixed = false;
    for (int frame = 100; frame < 200; ++frame) stage.Film(shot, frame, true);
    CHECK(chair.look.fixed);
  }
  // While the game's world stands the second step waits, for it would do nothing.
  {
    Stage stage;
    GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
    for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
    stage.at.world_runs = false;
    stage.Closed(100);
    CHECK(!stage.held.idle() && chair.stuck && Same(chair.look.pose, mine));
    stage.at.world_runs = true;
    stage.Closed(6);
    CHECK(stage.held.idle() && !chair.stuck);
  }
  for (const double leaves : {0.0, 3.05, 1e9}) {
    for (const float reach : {0.0f, 4.0f}) {   // on foot, and in a vehicle whose middle is farther away
      Stage stage;
      GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
      for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
      ThingsTick::Person person;
      person.at[0] = mine.at[0] + reach + 0.8f;
      person.reach = reach;
      stage.at.people = {person};
      const double from = stage.at.seconds;
      while (!Same(chair.look.pose, mine) && stage.at.seconds - from < 20) {
        if (stage.at.seconds - from >= leaves) stage.at.people[0].at[0] = 100;
        stage.Closed(1);
      }
      const double took = stage.at.seconds - from;
      if (leaves < 5) CHECK(took >= leaves && took < leaves + 0.25);
      else CHECK(took > 9.9 && took < 10.3);
      stage.Closed(10);
      CHECK(stage.held.idle() && !chair.stuck);
    }
  }
  // The plugin leaves: at once, whoever stands there, and also while the game's world stands.
  Stage stage;
  GameThing& chair = stage.game.Add(Seen(kChair, mine, 3));
  for (int frame = 0; frame < 200; ++frame) stage.Film(shot, frame, true);
  stage.at.people = {ThingsTick::Person{}};
  stage.at.at_once = true;
  stage.at.world_runs = false;
  stage.Closed(1);
  CHECK(Same(chair.look.pose, mine) && !stage.held.idle());
  int ticks = 1;
  while (!stage.held.idle() && ++ticks < 60) stage.Closed(1);
  CHECK(ticks <= 6 && !chair.stuck && chair.look.solid);
}

// The bits of one do not say that it is loose: it is told so again until they do, for ten ticks. Asked for by the film meanwhile, it is
// the film's again, and goes back in the end to where the person had it.
void TheSecondStep() {
  Shot shot;
  shot.things = {Thing(kChair, {{0, At(0)}, {60, At(2)}})};
  Stage stage;
  GameThing& chair = stage.game.Add(Seen(kChair, At(0.5f), 3));
  for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
  stage.Closed(1);
  for (int i = 0; i < 30; ++i) {
    chair.look.fixed = true;
    stage.Closed(1);
  }
  CHECK(chair.unfreezes == 1 + 8 && stage.held.idle());

  Stage again;
  GameThing& other = again.game.Add(Seen(kChair, At(0.5f), 3));
  for (int frame = 0; frame < 100; ++frame) again.Film(shot, frame, true);
  again.Closed(2);
  CHECK(Same(other.look.pose, At(0.5f)) && !again.held.idle());
  for (int frame = 0; frame < 100; ++frame) again.Film(shot, frame, true);
  CHECK(other.look.fixed && Same(other.look.pose, At(2), 0.001f) && again.held.led() == 1);
  again.Closed(20);
  CHECK(Same(other.look.pose, At(0.5f)) && !other.look.fixed && !other.stuck && again.held.idle());
}

// 9. What could not be given back goes to the next plugin, which gives it back; one that is another by then is passed over.
void LeftBehind() {
  Shot shot;
  shot.things = {Thing(kChair, {{0, At(0)}, {60, At(2)}}), Thing(kBin, {{0, At(9)}}, 0, true, kBinModel), Thing(5, {{0, At(20)}, {60, At(21)}})};
  const ThingPose mine = At(-1234.5678f, 12.3456f, 4321.125f, 77, 90);
  Stage stage;
  stage.game.Add(Seen(kChair, mine, 3));
  stage.game.Add(Seen(kBin, At(8), 4, kBinModel));
  WorldThingLook fixed = Seen(5, At(20.5f), 5);
  fixed.fixed = true;
  fixed.solid = false;
  stage.game.Add(fixed);
  stage.game.Add(Seen(6, At(30), 6));
  for (int frame = 0; frame < 100; ++frame) stage.Film(shot, frame, true);
  LeftGame left;
  left.things = stage.held.Leave();
  CHECK(left.things.size() == 3);
  if (left.things.size() != 3) return;
  CHECK(left.things[0].how == LeftThing::kHeld && left.things[1].how == 0 && left.things[2].how == (LeftThing::kHeld | LeftThing::kFixed | LeftThing::kNotSolid));
  left.doors = {{7, 0.5f, 0, 0}};
  const std::string text = LeftGameText(left);
  char first[80];
  std::snprintf(first, sizeof(first), "thing 0x%X 0xFEDCBA9876543210 0xA1B2C3D4E5F60718 -1234.5", Number(3));
  CHECK(text.find(first) == 0);
  const std::string good = "thing 0x1 0x2 0x3 1 2 3 0 0 0 1 0\n";
  CHECK(ReadLeftGame(good).things.size() == 1 && ReadLeftGame(good + good).things.size() == 1);
  CHECK(ReadLeftGame(good + "thing 0x1 0x4 0x3 1 2 3 0 0 0 1 0\n").things.size() == 2);   // of two with one number the first is gone
  for (const char* bad : {"0x0 0x2 0x3 1 2 3 0 0 0 1 0", "0x1 0x0 0x3 1 2 3 0 0 0 1 0", "0x1 0x2 0x0 1 2 3 0 0 0 1 0", "0x1 0x2 0x3 1 2 3 0 0 0 1", "0x1 0x2 0x3 1 2 nan 0 0 0 1 0",
                          "0x1 0x2 0x3 1 2 3 0 0 0 0 0", "0x1 0x2 0x3 1 2 3 0 0 0 1 16", "0x1 0x2 0x3 1 2 3x 0 0 0 1 0", "0x100000000 0x2 0x3 1 2 3 0 0 0 1 0",
                          "0x1 0x2 0x3 1 1e9 3 0 0 0 1 0"}) {
    CHECK(ReadLeftGame("thing " + std::string(bad) + "\n").things.empty());
  }
  const LeftGame read = ReadLeftGame(text);
  CHECK(read.things.size() == 3 && read.doors.size() == 1 && read.cameras.empty() && LeftGameText(read) == text);

  // The next plugin, in the same game. A script has the chair as far as it knows: that is what the one before took it with.
  Stage next;
  next.game = stage.game;
  next.game.things.at(Number(3)).look.somebodys = true;
  next.game.things.at(Number(4)).look.id = 99;   // another by now, and the bin is far away
  next.game.things.at(Number(4)).touched = 0;
  next.held.TakeOver(read.things);
  CHECK(!next.held.idle());
  next.Closed(30);
  const GameThing &chair = next.Of(3), &bin = next.Of(4), &third = next.Of(5);
  CHECK(next.held.idle() && Same(chair.look.pose, mine, 0.001f) && chair.look.solid && !chair.look.fixed && !chair.stuck);
  CHECK(bin.touched == 0 && Same(third.look.pose, At(20.5f), 0.001f) && third.look.fixed && !third.look.solid);
  // The bin may be there again yet: it is kept for that, also for the plugin after this one.
  CHECK(stage.held.Leave().size() == 3 && next.held.Leave().size() == 1 && next.held.Leave()[0].id == kBin);
  next.game.Add(Seen(kBin, At(9), 14, kBinModel));
  next.Closed(150);
  CHECK(Same(next.Of(14).look.pose, At(8), 0.001f) && next.held.idle() && next.held.Leave().empty());
  // Of two that had one number none is lost.
  LeftGame two = read;
  two.things[1].number = two.things[0].number;
  Stage both;
  both.held.TakeOver(two.things);
  CHECK(both.held.Leave().size() == 3);
}

// --- in the film ---

// 10. The film is the same once it is opened, with its things and without; a damaged one is passed over and the others stay.
void InTheText() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann"), car = doc.AddItem(ItemKind::Vehicle, "Car");
  WorldThing chair = Thing(kChair, {{0, At(1234.5f, 20.125f, -3000.25f, 33, 5)}, {60, At(1235, 20, -3000, 120, 90)}, {90, At(1236, 20, -3000)}}, ann);
  chair.home = At(1234, 20, -3001, -45);
  chair.ride = car;
  chair.ends = true;
  if (Shot* shot = doc.EditShot("Things")) shot->things = {chair, Thing(kBin, {{30, At(1)}}, 0, true, kBinModel), Thing(9, {{0, At(1)}}, 777), Thing(10, {{0, At(1)}}, ann)};
  if (Shot* shot = doc.EditShot("Things")) shot->things.back().ride = 777;
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text);
  const std::vector<WorldThing>& things = read.shots[0].things;
  CHECK(things.size() == 2);
  if (things.size() == 2) {
    CHECK(things[0].id == kChair && things[0].model == kChairModel && things[0].by == ann && things[0].ride == car && things[0].ends && !things[0].stood);
    CHECK(Same(things[0].home, chair.home, 0.001f, 0.02f) && things[0].keys.size() == 3);
    for (size_t i = 0; i < things[0].keys.size(); ++i) CHECK(things[0].keys[i].frame == chair.keys[i].frame && Same(things[0].keys[i].pose, chair.keys[i].pose, 0.001f, 0.02f));
    CHECK(things[1].id == kBin && things[1].model == kBinModel && things[1].stood && !things[1].ends && things[1].by == 0 && things[1].keys.size() == 1);
  }
  CHECK(FilmToText(GameFilm()).find("world_things") == std::string::npos && FilmToText(read).find("\"world_things\"") != std::string::npos);

  const std::string whole = R"({"id": "0123456789abcdef", "model": "1122334455667788", "at": [1, 2, 3, 0, 0, 0, 1], "keys": [0, 1, 2, 3, 0, 0, 0, 1, 10, 1, 2, 4, 0, 0, 0, 1]})";
  const auto with = [&](std::string entry) {
    std::string made = FilmToText(GameFilm());
    const size_t at = made.find("\"items\"");
    CHECK(at != std::string::npos);
    made.insert(at, "\"world_things\": [" + entry + ", " + whole + "], ");
    Film out;
    CHECK(FilmFromText(made, &out, &error));
    return out.shots[0].things.size();
  };
  const auto other = [&](const std::string& was, const std::string& is) {
    std::string entry = whole;
    const size_t at = entry.find(was);
    CHECK(at != std::string::npos);
    return with(entry.replace(at, was.size(), is));
  };
  CHECK(with(whole) == 2 && with("7") == 1 && with("{}") == 1);
  CHECK(other("0123456789abcdef", "0123") == 1 && other("\"0123456789abcdef\"", "81985529216486895") == 1 && other("1122334455667788", "0000000000000000") == 1);
  CHECK(other("[1, 2, 3, 0, 0, 0, 1]", "[1, 2, 3, 0, 0, 0]") == 1 && other("[1, 2, 3, 0, 0, 0, 1]", "[1, 2, 3, 0, 0, 0, 0.5]") == 1 && other("[1, 2, 3, 0, 0, 0, 1]", "[1, 2, 1e30, 0, 0, 0, 1]") == 1);
  CHECK(other("10, 1, 2, 4", "0, 1, 2, 4") == 1 && other("10, 1, 2, 4", "10.5, 1, 2, 4") == 1 && other("10, 1, 2, 4", "-1, 1, 2, 4") == 1 && other("10, 1, 2, 4", "10, 1, \"x\", 4") == 1);
  CHECK(other(", 10, 1, 2, 4, 0, 0, 0, 1]", ", 10, 1, 2, 4]") == 1 && other(", 10, 1, 2, 4, 0, 0, 0, 1]", "]") == 2 && other("\"model\"", "\"by\": 777, \"model\"") == 1);

  // As many keys as a recording may have, far from the middle of the map: not much more than a megabyte.
  Document full(GameFilm());
  std::vector<WorldThing> many;
  for (int i = 0; i < 200; ++i) {
    WorldThing& one = many.emplace_back(Thing(kChair + static_cast<uint64_t>(i), {}));
    for (int k = 0; k < 100; ++k) one.keys.push_back({10000 + k * 7, At(-3456.789f + 0.013f * static_cast<float>(k), 23.456f, 4567.891f - 0.017f * static_cast<float>(k), k * 3.7, k * 1.9)});
  }
  const size_t bytes = FilmBytes(full.film()), bare = FilmToText(full.film()).size();
  if (Shot* shot = full.EditShot("Things")) shot->things = many;
  const size_t more = FilmToText(full.film()).size() - bare;
  std::printf("20,000 keys: %.2f MB of text\n", static_cast<double>(more) / 1e6);
  CHECK(more < 1500000);
  // An undo step knows what it weighs.
  CHECK(FilmBytes(full.film()) >= bytes + 200 * sizeof(WorldThing) + 20000 * sizeof(WorldThingKey));
}

Recording OnFoot(double seconds) {
  Recording recording;
  recording.seconds = seconds;
  for (int i = 0; i <= static_cast<int>(seconds * 30); ++i) {
    BodySample sample;
    sample.seconds = i / 30.0;
    sample.place = {static_cast<float>(i) * 0.05f, 0, 0};
    recording.body.push_back(sample);
  }
  return recording;
}
RecordedThing Pushed(uint64_t id, double from, double to) {
  RecordedThing thing;
  thing.id = id;
  thing.model = kChairModel;
  thing.home = HomeOf(id);
  thing.samples = {{from, At(0)}, {to, At(1)}, {to + 1, At(1)}};
  return thing;
}

// A recording brings its things, in the same step; made again it has those of the new one alone, and with the actor who plays the
// person they go.
void ComesWithTheRecording() {
  Document doc(GameFilm());
  Recording first = OnFoot(8), again = OnFoot(8);
  first.things = {Pushed(kChair, 1, 2), Pushed(kBin, 3, 4)};
  again.things = {Pushed(kBin, 5, 6)};
  const std::string before = FilmToText(doc.film());
  const int actor = AddRecordedWalk(&doc, 0, "cs_lucia", "Lucia", "", first, MeasuredGaits()).item;
  CHECK(actor > 0 && doc.shot().things.size() == 2 && doc.shot().things[0].by == actor);
  CHECK(Same(Wanted(doc.shot(), kChair, 60), At(0)) && Same(Wanted(doc.shot(), kChair, 120), At(1)));
  CHECK(doc.Undo() && FilmToText(doc.film()) == before);
  CHECK(doc.Redo() && doc.shot().things.size() == 2);
  const int same = AddRecordedWalk(&doc, actor, "cs_lucia", "Lucia", "", again, MeasuredGaits()).item;
  CHECK(same == actor && doc.shot().things.size() == 1 && Same(Wanted(doc.shot(), kBin, 300), At(0)) && Same(Wanted(doc.shot(), kBin, 360), At(1)));
  CHECK(doc.RemoveItem(actor, "Remove") && ThingsWanted(doc.shot(), 360, kFps).empty());
}

Walk TakeOf(int start, float seconds, const char* name) {
  Walk take;
  take.start = start;
  take.name = name;
  for (int i = 0; i <= 10; ++i) {
    BodyKey key;
    key.seconds = seconds * static_cast<float>(i) / 10.0f;
    key.place = {static_cast<float>(i), 0, static_cast<float>(start)};
    take.take.push_back(key);
  }
  return take;
}

// How near is near: 5 m from somebody on foot, 12 m from a vehicle that moves, and nothing from one that stands. A thing is kept for how
// it stands within the 5 m of a lead alone.
void HowNear() {
  struct Case {
    bool vehicle;
    float speed, away;
    bool watched;
  };
  for (const Case& one : {Case{false, 0, 4.9f, true}, {false, 0, 5.1f, false}, {true, 10, 11.9f, true}, {true, 10, 12.1f, false}, {true, 0, 1, false}, {true, 0.4f, 1, false}}) {
    for (int way = 0; way < 3; ++way) {
      ThingPasser who = Lead(100);
      who.lead = false;
      who.vehicle = one.vehicle;
      who.speed = one.speed;
      ThingPose at = At(100);
      at.at[way] += one.away;
      WorldThingLog log;
      log.LookOver(0, {Seen(kChair, at, 3)}, {who});
      CHECK(log.ToRead().size() == (one.watched ? 1u : 0u));
      log.Look(0, {Seen(kChair, at, 3)}, {who});
      CHECK(log.Kept().empty());
      who.lead = true;
      log.Look(0.1, {Seen(kChair, at, 3)}, {who});
      CHECK(log.Kept().size() == (!one.vehicle && one.away < 5 ? 1u : 0u));
    }
  }
}

// Where a thing was before the recording is its first place, not where the recording found it: that is what names it.
void MovedBeforeTheRecording() {
  ThingTable table;
  table.Look(0, {Seen(kChair, At(0, 0, 0, 10), 3), Seen(kBin, At(5), 4, kBinModel)});
  WorldThingLog log;
  for (int i = 0; i < 200; ++i) {
    const std::vector<WorldThingLook> things = {Seen(kChair, At(static_cast<float>(1 + Smooth(i / 60.0 - 1))), 3), Seen(kBin, At(6), 4, kBinModel)};
    table.Look(i / 60.0, things);
    log.Look(i / 60.0, things, {Lead(5)});
  }
  const std::vector<RecordedThing> kept = log.Kept(&table), alone = log.Kept();
  CHECK(kept.size() == 2 && alone.size() == 2);
  if (kept.size() != 2 || alone.size() != 2) return;
  CHECK(kept[0].id == kChair && Same(kept[0].home, At(0, 0, 0, 10)) && Same(alone[0].home, At(1)));
  CHECK(kept[1].id == kBin && kept[1].stood && Same(kept[1].home, At(5)) && Same(alone[1].home, At(6)));
  CHECK(Same(ThingsOfTake(kept, kFps, 0)[0].home, At(0, 0, 0, 10)));
}

// The person's recording of 8 seconds: in a car from second 2 to 5, on foot before and after.
Recording InACar() {
  Recording recording;
  recording.seconds = 8;
  recording.car_from = 2;
  for (int i = 0; i <= 240; ++i) {
    BodySample sample;
    sample.seconds = i / 30.0;
    sample.place = {static_cast<float>(i) * 0.05f, 0, 0};
    (i >= 60 && i <= 150 ? recording.car : recording.body).push_back(sample);
  }
  return recording;
}
Recorded AddDrive(Document* doc, const Recording& recording, int car, int actor, const char* kit = "cs_lucia") {
  RecordedDriver driver;
  driver.item = actor;
  driver.kit = driver.name = kit;
  return AddRecordedDrive(doc, car, "Vehicles/Sports/banshee/Banshee", "Banshee", "", recording, MeasuredGaits(), &driver);
}
// The vehicles that the shot has this one with, in the order of the time.
std::vector<int> RidesOfThing(const Shot& shot, uint64_t id) {
  std::vector<std::pair<int, int>> parts;
  for (const WorldThing& thing : shot.things) {
    if (thing.id == id) parts.emplace_back(thing.keys.front().frame, thing.ride);
  }
  std::sort(parts.begin(), parts.end());
  std::vector<int> rides;
  for (const auto& [frame, ride] : parts) rides.push_back(ride);
  return rides;
}

// A recorded drive brings what was hit in it, for the car, and what was kicked before and after, for whoever drove. A new recording on
// foot of that one takes the place of the second alone, for the car drives on; one of the car takes the place of the first.
void ComesWithTheDrive() {
  using Rides = std::vector<int>;
  Document doc(GameFilm());
  const int fps = doc.film().fps;
  const std::string before = FilmToText(doc.film());
  Recording first = InACar();
  RecordedThing stood = Pushed(7, 3.5, 4);
  stood.stood = true;
  stood.samples.resize(1);
  first.things = {Pushed(1, 0.5, 1), Pushed(2, 3, 4), Pushed(3, 6, 7), Pushed(4, 1.5, 2.5), stood};
  const Recorded made = AddDrive(&doc, first, 0, 0);
  const int car = made.item, lucia = made.driver;
  CHECK(car > 0 && lucia > 0 && doc.shot().things.size() == 6);
  CHECK(RidesOfThing(doc.shot(), 1) == Rides{0} && RidesOfThing(doc.shot(), 2) == Rides{car} && RidesOfThing(doc.shot(), 3) == Rides{0});
  CHECK(RidesOfThing(doc.shot(), 4) == (Rides{0, car}) && RidesOfThing(doc.shot(), 7) == Rides{car});
  for (const WorldThing& thing : doc.shot().things) CHECK(thing.by == lucia);
  const auto pushed = [&](uint64_t id, double from, double to) { return Same(Wanted(doc.shot(), id, from * fps, fps), At(0)) && Same(Wanted(doc.shot(), id, to * fps, fps), At(1)); };
  CHECK(pushed(1, 0.5, 1) && pushed(2, 3, 4) && pushed(3, 6, 7) && pushed(4, 1.5, 2.5));
  CHECK(doc.Undo() && FilmToText(doc.film()) == before && doc.Redo() && doc.shot().things.size() == 6);

  // On foot again, by the same actor.
  Recording walk = OnFoot(8);
  walk.things = {Pushed(8, 1, 2)};
  CHECK(AddRecordedWalk(&doc, lucia, "cs_lucia", "", "", walk, MeasuredGaits()).item == lucia);
  CHECK(doc.shot().things.size() == 4 && pushed(2, 3, 4) && pushed(8, 1, 2) && RidesOfThing(doc.shot(), 4) == Rides{car} && RidesOfThing(doc.shot(), 1).empty());
  // Somebody else in another car: what this one hit stays, too.
  Recording second = InACar();
  second.things = {Pushed(9, 3, 4)};
  const Recorded other = AddDrive(&doc, second, 0, 0, "cs_jason");
  CHECK(other.item > 0 && other.item != car && other.driver != lucia && pushed(2, 3, 4) && pushed(9, 3, 4) && RidesOfThing(doc.shot(), 9) == Rides{other.item});
  // Whoever drove may leave the film: the car drives on, and hits it. Not without the car.
  const std::string whole = FilmToText(doc.film());
  CHECK(doc.RemoveItem(lucia, "Remove") && pushed(2, 3, 4) && ThingsWanted(doc.shot(), 0, fps).size() == 4);
  Film read;
  std::string error;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &error) && read.shots[0].things.size() == 4);
  CHECK(doc.RemoveItem(car, "Remove") && Same(Wanted(doc.shot(), 2, 4.0 * fps, fps), At(-999)) && pushed(9, 3, 4));
  CHECK(doc.Undo() && doc.Undo() && FilmToText(doc.film()) == whole);
  // The first car is recorded anew.
  Recording again = InACar();
  again.things = {Pushed(10, 3, 4)};
  const Recorded anew = AddDrive(&doc, again, car, lucia);
  CHECK(anew.item == car && RidesOfThing(doc.shot(), 2).empty() && RidesOfThing(doc.shot(), 4).empty() && RidesOfThing(doc.shot(), 7).empty());
  CHECK(pushed(10, 3, 4) && pushed(9, 3, 4) && doc.shot().things.size() == 2);
}

// What was hit in a vehicle is the drive's, and goes along with that and away with it; what was kicked before and after it is the walk's.
void OfARide() {
  Ride ride;
  ride.vehicle = 7;
  ride.from = 200;
  ride.until = 400;
  const std::vector<WorldThing> whole = {Thing(1, {{100, At(0)}, {150, At(1)}}, 2), Thing(2, {{250, At(0)}, {300, At(1)}}, 2), Thing(3, {{180, At(0)}, {220, At(1)}}, 2),
                                         Thing(4, {{210, At(5)}}, 2, true), Thing(5, {{390, At(0)}, {410, At(1)}}, 2)};
  std::vector<WorldThing> things = whole;
  things[4].ends = true;
  things = ThingsByRide(things, {ride});
  const auto rides = [&](uint64_t id) {
    std::vector<int> out;
    for (const WorldThing& thing : things) {
      if (thing.id == id) out.push_back(thing.ride);
    }
    return out;
  };
  CHECK(rides(1) == std::vector<int>{0} && rides(2) == std::vector<int>{7} && rides(3) == (std::vector<int>{0, 7}) && rides(4) == std::vector<int>{7} && rides(5) == (std::vector<int>{7, 0}));
  Shot shot;
  shot.length = 1000;
  Item ann, car;
  ann.id = 2;
  ann.kind = ItemKind::Actor;
  car.id = 7;
  car.kind = ItemKind::Vehicle;
  shot.items = {ann, car};
  Shot parts = shot;
  shot.things = whole;
  parts.things = things;
  for (int frame = 0; frame < 500; ++frame) {
    for (uint64_t id = 1; id <= 5; ++id) CHECK(Same(Wanted(shot, id, frame), Wanted(parts, id, frame), 0.003f));
  }
  CHECK(!things[things.size() - 2].ends && things.back().ends && things.back().ride == 0);
  // The drive goes on by a second, and then away.
  Drive drive;
  drive.start = 200;
  drive.take.resize(2);
  Drive later = drive;
  later.start = 260;
  Shot moved = parts;
  CarryRideThings(&moved.things, 7, {drive}, {later});
  CHECK(Same(Wanted(moved, 2, 310), At(0)) && Same(Wanted(moved, 2, 360), At(1)) && Same(Wanted(moved, 1, 150), At(1)));
  CarryRideThings(&moved.things, 7, {later}, {});
  CHECK(moved.things.size() == 3 && Same(Wanted(moved, 2, 360), At(-999)));
  // The tools for walks, by the actor who drove, leave it where it is.
  const auto same_ride = [&](const std::vector<WorldThing>& now) {
    size_t of_rides = 0;
    for (const WorldThing& one : now) {
      if (one.ride == 0) continue;
      ++of_rides;
      const auto was = std::find_if(things.begin(), things.end(), [&](const WorldThing& thing) { return thing.id == one.id && thing.ride == one.ride; });
      if (was == things.end() || was->keys.size() != one.keys.size() || was->keys.front().frame != one.keys.front().frame || was->keys.back().frame != one.keys.back().frame) return false;
    }
    return of_rides == 4;
  };
  std::vector<WorldThing> carried = things, shifted = things, placed = things;
  Item walks = ann;
  walks.marked = true;
  walks.walks = {TakeOf(100, 1, "Take 1"), TakeOf(400, 2, "Take 2")};
  std::vector<Walk> now = walks.walks;
  now[1].start = 500;
  CarryThings(&carried, 2, walks.walks, now, kFps);
  CHECK(same_ride(carried));
  CarryThings(&carried, 2, now, {}, kFps);
  CHECK(same_ride(carried) && carried.size() < things.size());
  ShiftThings(&shifted, 2, 30);
  CHECK(same_ride(shifted) && shifted.front().keys.front().frame == 130);
  PlaceThings(&placed, walks, TakeOf(150, 5, "Take 3"), {}, kFps, MeasuredGaits());
  CHECK(same_ride(placed));
  // It does not need whoever drove.
  Shot alone = parts;
  alone.items.erase(alone.items.begin());
  CHECK(Same(Wanted(alone, 2, 300), At(1)) && Same(Wanted(alone, 1, 300), At(-999)));
  Shot without = parts;
  without.items.pop_back();
  CHECK(Same(Wanted(without, 2, 300), At(-999)) && Same(Wanted(without, 1, 300), At(1)));
}

// 11. The things of a take go along with it in time, and away with it; those of another actor's stay. A take that is put over an older
// one has its things in place of those.
void GoesWithItsTake() {
  Item ann;
  ann.id = 2;
  ann.kind = ItemKind::Actor;
  ann.marked = true;
  ann.walks = {TakeOf(100, 2, "Take 1"), TakeOf(400, 2, "Take 2")};
  Shot shot;
  shot.length = 1000;
  shot.items = {ann};
  shot.things = {Thing(1, {{120, At(0)}, {150, At(1)}}, 2), Thing(2, {{420, At(0)}, {450, At(1)}}, 2), Thing(3, {{0, At(9)}}, 0, true)};
  Shot moved = shot;
  std::vector<Walk> now = ann.walks;
  now[0].start = 200;
  CarryThings(&moved.things, 2, ann.walks, now, kFps);
  CHECK(moved.things.size() == 3 && Same(Wanted(moved, 1, 220), At(0)) && Same(Wanted(moved, 1, 235), At(0.5f)) && Same(Wanted(moved, 1, 250), At(1)) && Same(Wanted(moved, 2, 450), At(1)));
  Shot gone = shot;
  CarryThings(&gone.things, 2, ann.walks, {ann.walks[1]}, kFps);
  CHECK(gone.things.size() == 2 && Same(Wanted(gone, 1, 150), At(-999)) && Same(Wanted(gone, 2, 450), At(1)) && Same(Wanted(gone, 3, 0), At(9)));
  // One that broke after its last key does so yet with that key there, and not without it.
  for (const size_t left : {size_t{0}, size_t{1}}) {
    std::vector<WorldThing> both = {Thing(1, {{120, At(0)}, {150, At(1)}, {420, At(1)}, {450, At(2)}}, 2)};
    both[0].ends = true;
    CarryThings(&both, 2, ann.walks, {ann.walks[left]}, kFps);
    CHECK(both.size() == 1 && both[0].keys.size() == 2 && both[0].ends == (left == 1));
  }
  Shot shifted = shot;
  ShiftThings(&shifted.things, 2, -130);
  CHECK(shifted.things[0].keys.size() == 2 && shifted.things[0].keys[0].frame == 0 && shifted.things[0].keys[1].frame == 20 && shifted.things[2].keys[0].frame == 0);

  Shot placed = shot;
  const Walk take = TakeOf(390, 3, "Take 3");
  PlaceThings(&placed.things, ann, take, {Thing(1, {{0, At(1)}, {60, At(0)}})}, kFps, MeasuredGaits());
  PlaceTake(&placed.items[0], take, {}, kFps, MeasuredGaits());
  const std::vector<Walk>& walks = placed.items[0].walks;
  CHECK(walks.size() == 3 && walks[1].start == 390 && walks[2].start > 400);
  if (walks.size() != 3) return;
  const int later = walks[2].start;
  CHECK(Same(Wanted(placed, 1, 150), At(1)) && Same(Wanted(placed, 1, 420), At(0.5f)) && Same(Wanted(placed, 1, 450), At(0)));
  CHECK(Same(Wanted(placed, 2, later + 20), At(0)) && Same(Wanted(placed, 2, later + 50), At(1)));

  // In the document as a part of one step, taken back with it.
  Document doc(GameFilm());
  const int bob = doc.AddItem(ItemKind::Actor, "Bob");
  if (Item* item = doc.EditItem(bob, "Walks")) item->walks = ann.walks;
  if (Shot* edit = doc.EditShot("Things")) edit->things = {Thing(1, {{120, At(0)}, {150, At(1)}}, bob)};
  const std::string before = FilmToText(doc.film());
  CarryThings(&doc, bob, ann.walks, now, "Move", "bar");
  if (Item* item = doc.EditItem(bob, "Move", "bar")) item->walks = now;
  doc.EndGesture();
  CHECK(Same(Wanted(doc.shot(), 1, 250), At(1)) && Same(Wanted(doc.shot(), 1, 220), At(0)) && doc.Undo() && FilmToText(doc.film()) == before);
  ShiftThings(&doc, bob, 30, "Shift", "shift");
  doc.EndGesture();
  CHECK(Same(Wanted(doc.shot(), 1, 180), At(1)) && Same(Wanted(doc.shot(), 1, 150), At(0)) && doc.Undo() && FilmToText(doc.film()) == before);
}

// Two takes with one thing: the one under way has it, then the one that was last, and before both the first of them. One that it only
// stood in does not count beside them. It is held from half a second before the first move of any.
void TwoTakes() {
  Shot shot;
  shot.things = {Thing(1, {{100, At(0)}, {200, At(1)}}), Thing(1, {{120, At(5)}, {130, At(6)}}), Thing(1, {{160, At(-1)}}, 0, true)};
  CHECK(Same(Wanted(shot, 1, 0), At(0)) && Same(Wanted(shot, 1, 110), At(0.1f), 0.001f) && Same(Wanted(shot, 1, 125), At(5.5f), 0.001f));
  CHECK(Same(Wanted(shot, 1, 160), At(0.6f), 0.001f) && Same(Wanted(shot, 1, 900), At(1)) && ThingsWanted(shot, 0, kFps).size() == 1);
  CHECK(!Led(shot, 1, 69) && Led(shot, 1, 70) && Led(shot, 1, 900));
  shot.things.erase(shot.things.begin(), shot.things.begin() + 2);
  CHECK(Same(Wanted(shot, 1, 0), At(-1)) && !Led(shot, 1, 900));
}

// A film that is cut has each thing as it was at every frame that is left, held where it was held.
void Trimmed() {
  Shot whole;
  whole.length = 1000;
  whole.things = {Thing(1, {{100, At(0)}, {200, At(1)}, {300, At(0.5f)}}), Thing(1, {{600, At(0)}, {700, At(1)}}), Thing(1, {{650, At(-1)}}, 0, true),
                  Thing(2, {{400, At(1)}}, 0, true), Thing(5, {{900, At(0.25f)}, {950, At(1)}}), Thing(5, {{980, At(0)}, {990, At(1)}})};
  whole.things[5].ends = true;
  for (const auto& [first, last] : {std::pair{0, 999}, {150, 649}, {350, 500}, {350, 899}, {250, 640}, {0, 80}, {720, 890}, {960, 985}, {960, 999}, {985, 995}, {995, 999}}) {
    Shot cut = whole;
    TrimThings(&cut, first, last + 1);
    CHECK(ThingsWanted(cut, 0, kFps).size() == 3);
    for (int frame = first; frame <= last; ++frame) {
      for (const uint64_t id : {uint64_t{1}, uint64_t{2}, uint64_t{5}}) {
        const bool same = Same(Wanted(whole, id, frame), Wanted(cut, id, frame - first), 0.001f) && Led(whole, id, frame) == Led(cut, id, frame - first);
        if (!same) CHECK(same);
      }
    }
    for (const WorldThing& thing : cut.things) CHECK(!thing.keys.empty() && thing.keys.front().frame >= 0);
  }
  for (const int last : {985, 989, 990, 999}) {   // it broke after frame 990
    Shot cut = whole;
    TrimThings(&cut, 960, last + 1);
    const auto broke = std::find_if(cut.things.begin(), cut.things.end(), [](const WorldThing& thing) { return thing.id == 5 && thing.keys.front().frame == 20; });
    CHECK(broke != cut.things.end() && broke->ends == (last >= 990));
  }
  Shot shot = whole;
  CHECK(TrimShot(&shot, 150, 649, kFps, MeasuredGaits()) && Same(Wanted(shot, 1, 25), At(0.75f), 0.001f));
  // Saved and opened, the one that is yet to come as the film ends is yet to come.
  Shot early = whole;
  TrimThings(&early, 0, 81);
  CHECK(!Led(early, 1, 60) && !Led(early, 5, 80));
}

// --- limits ---

// 12. 129 things near, 201 that move, 201 that stand, one that moves without end and a recording full of them: what is over a limit is
// left out, and one line says so.
void Limits() {
  WorldThingLog log;
  std::vector<WorldThingLook> near_by;
  for (uint32_t i = 0; i < 129; ++i) near_by.push_back(Seen(1000 + i, At(0.03f * static_cast<float>(i), 0, 1), i + 1));
  std::swap(near_by[128], near_by[5]);   // the farthest is not the last of the list
  log.LookOver(0, near_by, {Lead(0)});
  const std::vector<uint32_t> read = log.ToRead();
  CHECK(read.size() == 128 && std::find(read.begin(), read.end(), Number(129)) == read.end() && log.left_out().watched == 1);

  log.Clear();
  std::vector<ThingPasser> cars(1);
  cars[0].vehicle = true;
  cars[0].speed = 10;
  std::vector<WorldThingLook> all;
  for (uint32_t i = 0; i < 201; ++i) all.push_back(Seen(1000 + i, At(static_cast<float>(i)), i + 1));
  for (int t = 0; t < 20; ++t) {
    for (uint32_t i = 0; i < 201; ++i) all[i].pose = At(static_cast<float>(i) + 0.5f * static_cast<float>(Smooth((t * 0.25 - 1 - i * 0.001) / 2)));
    log.LookOver(t * 0.25, all, cars);
  }
  CHECK(log.Kept().size() == 200 && log.left_out().moving == 1);

  log.Clear();
  for (WorldThingLook& look : all) look.pose = At(0, 0, 1);
  log.Look(0, all, {Lead(0)});
  log.Look(1, all, {Lead(0)});
  CHECK(log.Kept().size() == 200 && log.left_out().standing == 1 && log.Kept()[0].stood);
  // One of them moves: that is another limit, and there is room among the standing again.
  all[3].pose = At(1, 0, 1);
  for (int t = 2; t < 5; ++t) log.Look(t, {all[3]}, {});
  CHECK(log.Kept().size() == 200 && !log.Kept()[0].stood && log.Kept()[1].stood);

  // One that is shaken at every look has a key for each, until it has 1,200, and then stands.
  const auto shaken = [](int i) { return At(static_cast<float>(i % 2) * 0.05f + static_cast<float>(i / 100) * 0.2f); };
  log.Clear();
  for (int i = 0; i < 2000; ++i) log.Look(i / 60.0, {Seen(1, i < 10 ? At(0) : shaken(i), 1)}, {});
  std::vector<RecordedThing> kept = log.Kept();
  CHECK(kept.size() == 1 && kept[0].samples.size() <= 1200 && kept[0].samples.size() > 1190 && log.left_out().keys == 1 && !kept[0].ends);
  const std::vector<WorldThing> things = ThingsOfTake(kept, kFps, 0);
  CHECK(things.size() == 1 && things[0].keys.size() <= 1300 && things[0].keys.size() > 1000);

  log.Clear();
  const uint32_t many = 25;
  for (int i = 0; i < 1000; ++i) {
    std::vector<WorldThingLook> shakes;
    for (uint32_t k = 0; k < many; ++k) shakes.push_back(Seen(1 + k, i < 10 ? At(0) : shaken(i), k + 1));
    log.Look(i / 60.0, shakes, {});
  }
  kept = log.Kept();
  size_t keys = 0;
  for (const RecordedThing& thing : kept) keys += thing.samples.size();
  CHECK(kept.size() == many && keys <= 20000 && keys > 19900 && log.left_out().keys == many);

  WorldThingLog::LeftOut out;
  CHECK(LeftOutText(out).empty());
  out.watched = 1;
  out.moving = 2;
  out.standing = 3;
  out.keys = 4;
  const std::string line = LeftOutText(out);
  CHECK(!line.empty() && line.find('\n') == std::string::npos);
  for (const char* part : {"1 more", "2 that moved", "3 that stood", "4 stand still"}) CHECK(line.find(part) != std::string::npos);
}

// At most 16 are touched for the first time in a tick and 64 are put, the nearest to the camera first; none while the game has few
// references left. In the end each is where the film has it.
void AsManyAsATickHasRoomFor() {
  Shot shot;
  Stage stage;
  for (uint32_t i = 0; i < 200; ++i) {
    const float x = static_cast<float>(i);
    shot.things.push_back(Thing(1000 + i, {{0, At(x)}, {600, At(x, 0, 60)}}));
    stage.game.Add(Seen(1000 + i, At(x), i + 1));
  }
  stage.at.camera[0] = 150;
  stage.at.references = 600;
  for (int i = 0; i < 10; ++i) CHECK(stage.Film(shot, 100, false).empty());
  stage.at.references = 610;   // ten more
  int most_put = 0, most_touched = 0;
  std::set<uint32_t> touched;
  const auto goes = [&](double frame, bool runs) {
    const std::vector<ThingStep> steps = stage.Film(shot, frame, runs);
    int put = 0;
    const size_t had = touched.size();
    for (const ThingStep& step : steps) {
      put += step.what == What::Put;
      touched.insert(step.number);
    }
    most_put = std::max(most_put, put);
    most_touched = std::max(most_touched, static_cast<int>(touched.size() - had));
  };
  goes(100, false);
  CHECK(touched.size() == 10);
  for (const uint32_t number : touched) CHECK(number >= Number(145) && number <= Number(157));   // the camera's
  stage.at.references = 5000;
  for (int i = 0; i < 20; ++i) goes(100, false);
  CHECK(most_touched == 16 && touched.size() == 200 && stage.held.led() == 200);
  for (int frame = 100; frame < 300; ++frame) goes(frame, true);
  CHECK(most_put == 64);
  for (int i = 0; i < 5; ++i) goes(300, false);
  for (uint32_t i = 0; i < 200; ++i) CHECK(Same(stage.Of(i + 1).look.pose, At(static_cast<float>(i), 0, 30), 0.0021f));
  stage.Closed(20);
  for (uint32_t i = 0; i < 200; ++i) CHECK(Same(stage.Of(i + 1).look.pose, At(static_cast<float>(i))) && !stage.Of(i + 1).stuck);
  CHECK(stage.held.idle());
}

// Whatever things do in a recording, and however it is looked at: at every frame the film has each where it was, but for what is too
// little to count.
void AnyMoves() {
  std::mt19937 random(2026);
  const auto share = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
  for (int round = 0; round < 60; ++round) {
    struct Move {
      double from, to;
      float x, z;
      double heading, rise;
    };
    std::vector<Move> moves;
    double t = share(0.2, 2);
    while (t < 17) {
      const double takes = share(0.4, 2);   // shorter ones are not seen well enough thirty times a second
      moves.push_back({t, t + takes, static_cast<float>(share(-1, 1)), static_cast<float>(share(-1, 1)), share(-90, 90), share(-40, 40)});
      t += takes + share(0, 4);
    }
    const auto at = [&](double seconds) {
      float x = 3, z = 0;
      double heading = 10, rise = 0;
      for (const Move& move : moves) {
        const double part = Smooth((seconds - move.from) / (move.to - move.from));
        x += static_cast<float>(move.x * part);
        z += static_cast<float>(move.z * part);
        heading += move.heading * part;
        rise += move.rise * part;
      }
      return At(x, 0, z, heading, rise);
    };
    WorldThingLog log;
    double looked = -1, now = 0;
    const double slow = round % 3 == 0 ? 1 / 30.0 : 1 / 75.0;
    while (now < 20) {
      const WorldThingLook chair = Seen(kChair, at(now), 3);
      const ThingPasser lead = Lead(chair.pose.at[0]);   // who kicks it along
      if (now - looked >= 0.25) {
        log.LookOver(now, {chair}, {lead});
        looked = now;
      }
      if (!log.ToRead().empty()) log.Look(now, {chair}, {lead});
      now += share(0.6, 1.4) * slow;
    }
    Shot shot;
    shot.things = ThingsOfTake(log.Kept(), kFps, 0);
    CHECK(shot.things.size() == 1);
    int off = 0;
    for (int frame = 0; frame < 19 * kFps; ++frame) off += !Same(Wanted(shot, kChair, frame), at(frame / 60.0), 0.03f, 3.0f);
    CHECK(off == 0);
  }
}

// Seen only at the looks over all, four times a second, one that nobody was near moves as well as that tells. Not seen for longer, it
// moved at the end of that time.
void MovedUnseen() {
  WorldThingLog log;
  for (int i = 0; i < 40; ++i) log.LookOver(i * 0.25, {Seen(kChair, Kicked(i * 0.25), 3)}, {});
  CHECK(log.ToRead().empty());
  Shot shot;
  shot.things = ThingsOfTake(log.Kept(), kFps, 0);
  CHECK(shot.things.size() == 1);
  for (int frame = 0; frame < 9 * kFps; ++frame) CHECK(Same(Wanted(shot, kChair, frame), Kicked(frame / 60.0), 0.03f, 6));

  log.Clear();
  log.Look(0, {Seen(kChair, At(0), 3)}, {});
  log.Look(1, {Seen(kChair, At(0), 3)}, {});
  log.Look(20, {Seen(kChair, At(1), 3)}, {});
  log.Look(20, {Seen(kChair, At(9), 3)}, {});   // the same moment again
  log.Look(25, {Seen(kChair, At(1), 3)}, {});
  shot.things = ThingsOfTake(log.Kept(), kFps, 0);
  CHECK(Same(Wanted(shot, kChair, 15 * kFps), At(0)) && Same(Wanted(shot, kChair, 19.7 * kFps), At(0)) && Same(Wanted(shot, kChair, 20 * kFps), At(1)));
  // One that rattles where it stands is not kept, and what it does after minutes of that is.
  log.Clear();
  const auto rattles = [](int i) { return At((i % 2 ? 0.01f : -0.01f) + static_cast<float>(Smooth((i - 3600) / 60.0))); };
  for (int i = 0; i < 4000; ++i) {
    log.Look(i / 60.0, {Seen(kChair, rattles(i), 3)}, {});
    if (i == 3500) CHECK(log.Kept().empty());
  }
  shot.things = ThingsOfTake(log.Kept(), kFps, 0);
  CHECK(shot.things.size() == 1 && shot.things[0].keys.size() < 600);
  for (int frame = 0; frame < 4000; ++frame) CHECK(Same(Wanted(shot, kChair, frame), rattles(frame), 0.025f));
  // Without a number or a place it is nothing.
  log.Clear();
  WorldThingLook nowhere = Seen(kChair, At(NAN), 3);
  log.LookOver(0, {Seen(0, At(0), 4), nowhere}, {Lead(0)});
  log.Look(0, {Seen(0, At(0), 4), nowhere}, {Lead(0)});
  CHECK(log.Kept().empty() && log.ToRead().empty());

  // Gone and there again under another number it is the same one; of two that have one id the first is followed.
  log.Clear();
  WorldThingLook again = Seen(kChair, At(1), 9);
  for (int i = 0; i < 60; ++i) log.Look(i / 60.0, {Seen(kChair, At(i < 30 ? 0.0f : 1.0f), 3)}, {});
  for (int i = 180; i < 400; ++i) {
    again.pose = At(static_cast<float>(1 + Smooth((i - 240) / 60.0)));
    log.Look(i / 60.0, {again}, {});
  }
  std::vector<RecordedThing> kept = log.Kept();
  CHECK(kept.size() == 1 && Same(kept[0].samples.back().pose, At(2), 0.001f));
  for (const int from : {0, 90}) {   // it was there all along, or comes as the first moves
    log.Clear();
    for (int i = 0; i < 300; ++i) {
      log.Look(i / 60.0, {Seen(kChair, At(static_cast<float>(Smooth((i - 60) / 60.0))), 3)}, {});
      if (i >= from) log.Look(i / 60.0 + 0.005, {Seen(kChair, At(static_cast<float>(50 + Smooth((i - 100) / 60.0))), 9)}, {});
    }
    kept = log.Kept();
    CHECK(kept.size() == 1 && Same(kept[0].samples.back().pose, At(1), 0.001f) && Same(kept[0].samples.front().pose, At(0), 0.001f));
    for (const RecordedThing::Sample& sample : kept[0].samples) CHECK(sample.pose.at[0] < 2);
  }
}

// --- hidden, taken away, fastened ---

bool Gone(const Shot& shot, uint64_t id, double frame) {
  const std::vector<ThingWanted> wanted = ThingsWanted(shot, frame, kFps);
  const ThingWanted* one = Of(wanted, id);
  return one && one->gone;
}
// A recording of `seconds`, a tick 60 a second: what there is in it at each, and who is about.
std::vector<RecordedThing> Records(double seconds, const std::function<std::vector<WorldThingLook>(double)>& things,
                                   const std::function<std::vector<ThingPasser>(double)>& who = [](double) { return std::vector<ThingPasser>{Lead(0)}; },
                                   WorldThingLog* into = nullptr) {
  WorldThingLog own;
  WorldThingLog& log = into ? *into : own;
  for (int i = 0; i < seconds * 60; ++i) {
    const double t = i / 60.0;
    std::vector<WorldThingLook> all = things(t);
    if (i % 15 == 0) {   // the game's store tells no more of all of them
      std::vector<WorldThingLook> bare = all;
      for (WorldThingLook& one : bare) one.part = one.fastened = one.jointed = one.ours = one.somebodys = false;
      log.LookOver(t, bare, who(t));
    }
    const std::vector<uint32_t> numbers = log.ToRead();
    const auto unread = [&](const WorldThingLook& one) { return !std::binary_search(numbers.begin(), numbers.end(), one.number); };
    all.erase(std::remove_if(all.begin(), all.end(), unread), all.end());
    log.Look(t, all, who(t));
  }
  return log.Kept();
}
const RecordedThing* Of(const std::vector<RecordedThing>& kept, uint64_t id) {
  const auto at = std::find_if(kept.begin(), kept.end(), [&](const RecordedThing& one) { return one.id == id; });
  return at == kept.end() ? nullptr : &*at;
}

// A chair of the map stands at a table; a scene hides it for its own, and shows it again when it is over. In the film it is not to be
// seen and nothing runs into it for just that long, wherever the film is put, and with the film closed it is there as before.
void HiddenByAScene() {
  const auto room = [](double t) {
    WorldThingLook chair = Seen(kChair, At(1), 3);
    chair.shown = !(t >= 5 && t < 25);
    return std::vector<WorldThingLook>{chair, Seen(kBin, At(2), 4, kBinModel)};
  };
  const std::vector<RecordedThing> kept = Records(30, room);
  const RecordedThing* chair = Of(kept, kChair);
  CHECK(kept.size() == 2 && chair && !chair->stood && !chair->ends && Same(chair->home, At(1)));
  if (!chair) return;
  Shot shot;
  shot.length = 30 * kFps;
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(shot.things.size() == 2);
  for (int frame = 0; frame < 30 * kFps; ++frame) {
    CHECK(Gone(shot, kChair, frame) == (frame >= 300 && frame < 1500));
    CHECK(!Gone(shot, kBin, frame) && Same(Wanted(shot, kChair, frame), At(1), 0.001f));
  }
  CHECK(Led(shot, kChair, 300) && !Led(shot, kChair, 200));

  Stage stage;
  GameThing& it = stage.game.Add(Seen(kChair, At(1.2f), 3));   // where the person's game has it
  stage.game.Add(Seen(kBin, At(2), 4, kBinModel));
  const auto shows = [&](double frame, bool runs) {
    stage.Film(shot, frame, runs);
    const bool gone = frame >= 300 && frame < 1500;
    CHECK(it.look.shown == !gone && (!gone || !it.look.solid));
  };
  for (int frame = 0; frame < 30 * kFps; ++frame) shows(frame, true);
  for (const double frame : {400.0, 100.0, 1400.0, 1700.0, 299.0, 301.0, 0.0, 900.0}) {
    for (int i = 0; i < 3; ++i) shows(frame, false);
  }
  CHECK(std::count(it.told.begin(), it.told.end(), What::Hide) <= 8);   // once each time it goes
  it.look.shown = true;   // the game shows it by itself: it is told again
  for (int i = 0; i < 40; ++i) stage.Film(shot, 900, false);
  CHECK(!it.look.shown);
  stage.Closed(30);
  CHECK(it.look.shown && it.look.solid && !it.look.fixed && !it.stuck && Same(it.look.pose, At(1.2f)) && stage.held.idle());

  // The plugin goes while it is hidden, and the next one, which has only the file, shows it again. Or nothing can be read any more.
  for (const bool unseen : {false, true}) {
    Stage last;
    last.game.Add(Seen(kChair, At(1.2f), 3));
    for (int i = 0; i < 5; ++i) last.Film(shot, 900, false);
    CHECK(!last.Of(3).look.shown);
    Stage next;
    next.game = last.game;
    if (unseen) {
      for (int i = 0; i < 12; ++i) last.game.Do(last.held.GiveBackUnseen(last.at));
      CHECK(last.Of(3).look.shown && last.Of(3).look.solid && !last.Of(3).look.fixed);
    }
    LeftGame left;
    left.things = next.held.Leave();
    CHECK(left.things.empty());
    if (unseen) continue;
    left.things = last.held.Leave();
    next.held.TakeOver(ReadLeftGame(LeftGameText(left)).things);
    next.Closed(30);
    CHECK(next.Of(3).look.shown && next.Of(3).look.solid && !next.Of(3).look.fixed && next.held.idle());
  }
  // The person's game has it hidden by itself: it is not touched for that, nor shown after.
  Stage hidden;
  WorldThingLook unseen = Seen(kChair, At(1), 3);
  unseen.shown = false;
  hidden.game.Add(unseen);
  for (int i = 0; i < 30; ++i) hidden.Film(shot, 900, false);
  CHECK(hidden.Of(3).touched == 0 && !hidden.Of(3).look.shown);
  // It goes while the film hides it, and is there again as the game made it anew, or as the film had it: either way it is seen after.
  for (const bool as_held : {false, true}) {
    Stage away;
    away.game.Add(Seen(kChair, At(1), 3));
    for (int i = 0; i < 10; ++i) away.Film(shot, 900, false);
    WorldThingLook back = away.Of(3).look;
    CHECK(!back.shown);
    away.game.things.clear();
    for (int i = 0; i < 40; ++i) away.Film(shot, 900, false);
    away.Closed(5);
    if (!as_held) back = Seen(kChair, At(1), 3);
    back.number = Number(8);
    away.game.Add(back);
    away.Closed(300);
    CHECK(away.Of(8).look.shown && away.Of(8).look.solid && !away.Of(8).look.fixed);
  }
}

// What a script takes away for good is gone from then on; what goes with the whole room around it only is where nobody looks, and
// so is what goes when nobody is near. One that is hidden for a moment, or that nobody comes near, is not gone.
void TakenAway() {
  std::vector<WorldThingLook> others;
  for (uint32_t i = 0; i < 6; ++i) others.push_back(Seen(100 + i, At(-1 - 0.4f * static_cast<float>(i)), 10 + i, kBinModel));
  const auto room = [&](double t, bool money, bool rest) {
    std::vector<WorldThingLook> all;
    if (money) all.push_back(Seen(kChair, At(1), 3));
    else if (t < 20) all.push_back(Seen(55, At(1), 3, kBinModel));   // at once another has its place in the store
    if (rest) all.insert(all.end(), others.begin(), others.end());
    return all;
  };
  std::vector<RecordedThing> kept = Records(30, [&](double t) { return room(t, t < 10, true); });
  const RecordedThing* money = Of(kept, kChair);
  CHECK(money && !money->stood && !money->ends && money->samples.back().gone && std::fabs(money->samples.back().seconds - 10) < 0.05);
  for (const RecordedThing& one : kept) CHECK(one.id < 100 || one.id == kChair || one.samples.size() == 1);
  Shot shot;
  shot.length = 30 * kFps;
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(!Gone(shot, kChair, 595) && Gone(shot, kChair, 603) && Gone(shot, kChair, 1799));
  // It comes back, under another number.
  kept = Records(30, [&](double t) {
    std::vector<WorldThingLook> all = room(t, t < 10, true);
    if (t >= 20) all.push_back(Seen(kChair, At(1), 40));
    return all;
  });
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(Gone(shot, kChair, 603) && Gone(shot, kChair, 1195) && !Gone(shot, kChair, 1220));

  const auto none = [&](const std::vector<RecordedThing>& those) {
    for (const RecordedThing& one : those) {
      for (const RecordedThing::Sample& sample : one.samples) CHECK(!sample.gone || one.id == 55);
    }
  };
  none(Records(30, [&](double t) { return room(t, t < 10, t < 10); }));   // the whole room
  const auto leaves = [](double t) { return std::vector<ThingPasser>{Lead(t < 9 ? 0.0f : 60.0f)}; };
  none(Records(30, [&](double t) { return room(t, t < 10, true); }, leaves));
  none(Records(30, [&](double t) { return room(t, t < 10 || t > 10.2, true); }));   // not there at one look alone
  const auto blinks = [&](double t) {
    std::vector<WorldThingLook> all = room(0, true, true);
    all[0].shown = !(t > 10 && t < 10.1);
    return all;
  };
  none(Records(30, blinks));
  const auto far_off = [&](double t) {
    std::vector<WorldThingLook> all = room(0, true, true);
    all[0].pose = At(30);
    all[0].shown = t < 10;
    return all;
  };
  none(Records(30, far_off));
}

// Hidden before anybody was near: a chair the scene had put away before the recording began is hidden from the film's start on.
void HiddenAllAlong() {
  const auto room = [](double t) {
    WorldThingLook chair = Seen(kChair, At(20), 3);
    chair.shown = t > 40;
    return std::vector<WorldThingLook>{chair, Seen(kBin, At(21), 4, kBinModel)};
  };
  const auto comes = [](double t) { return std::vector<ThingPasser>{Lead(t < 10 ? 0.0f : 20.0f)}; };
  std::vector<RecordedThing> kept = Records(30, room, comes);
  const RecordedThing* chair = Of(kept, kChair);
  CHECK(chair && chair->stood && chair->samples.size() == 1 && chair->samples[0].gone);
  Shot shot;
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(Gone(shot, kChair, 0) && Gone(shot, kChair, 5000) && !Gone(shot, kBin, 0) && Led(shot, kChair, 0));
  kept = Records(50, room, comes);   // and it is there again
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(shot.things.size() == 2 && Gone(shot, kChair, 0) && Gone(shot, kChair, 2395) && !Gone(shot, kChair, 2410));
  const auto a_stranger = [](double t) {
    ThingPasser one = Lead(t < 10 ? 0.0f : 20.0f);
    one.lead = false;
    return std::vector<ThingPasser>{one};
  };
  CHECK(Records(30, room, a_stranger).empty());
}

// Hidden things in the text, in a take that is moved, cut, and split by a ride.
void HiddenInTheFilm() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  WorldThing chair = Thing(kChair, {{60, At(1)}, {100, At(1), true}, {200, At(2)}}, ann);
  if (Shot* shot = doc.EditShot("Things")) shot->things = {chair, Thing(kBin, {{30, At(1), true}}, 0, true, kBinModel), Thing(9, {{30, At(1)}}, 0, true)};
  const std::string text = FilmToText(doc.film());
  Film read;
  std::string error;
  CHECK(FilmFromText(text, &read, &error) && FilmToText(read) == text && read.shots[0].things.size() == 3);
  const std::vector<WorldThing>& things = read.shots[0].things;
  if (things.size() != 3) return;
  CHECK(!things[0].keys[0].gone && things[0].keys[1].gone && !things[0].keys[2].gone && things[1].keys[0].gone && !things[2].keys[0].gone);
  size_t told = 0;
  for (size_t at = text.find("\"gone\""); at != std::string::npos; at = text.find("\"gone\"", at + 1)) ++told;
  CHECK(told == 2);   // not where nothing is: a film without them is written as before
  // A damaged list says nothing, and the thing stays.
  std::string bad = text;
  const size_t at = bad.find("\"gone\": [");
  CHECK(at != std::string::npos);
  if (at != std::string::npos) {
    bad.replace(bad.find('[', at), bad.find(']', at) - bad.find('[', at) + 1, "[-1, 7, 0.5, \"x\"]");
    CHECK(FilmFromText(bad, &read, &error) && read.shots[0].things.size() == 3 && !read.shots[0].things[0].keys[1].gone);
  }

  for (const int first : {80, 120, 250}) {
    Film film = doc.film();
    Shot& shot = film.shots[0];
    TrimThings(&shot, first, 1000);
    for (int frame = 0; frame < 300; ++frame) {
      CHECK(Gone(shot, kChair, frame) == (frame + first >= 100 && frame + first < 200) && Gone(shot, kBin, frame));
    }
  }
  Film film = doc.film();
  TrimThings(&film.shots[0], 0, 150);
  CHECK(Gone(film.shots[0], kChair, 149) && !Gone(film.shots[0], kChair, 99));
  std::vector<WorldThing> moved = doc.shot().things;
  ShiftThings(&moved, ann, 50);
  CHECK(moved[0].keys[1].frame == 150 && moved[0].keys[1].gone && !moved[0].keys[2].gone);
  Ride ride;
  ride.from = 120;
  ride.until = 160;
  ride.vehicle = 5;
  Shot apart;
  apart.things = ThingsByRide({chair}, {ride});
  for (WorldThing& one : apart.things) one.ride = one.by = 0;
  for (int frame = 0; frame < 300; ++frame) CHECK(Gone(apart, kChair, frame) == (frame >= 100 && frame < 200));
}

// The guard's chair: a scene fastens it for two seconds and leaves it pulled out. It stands at its old place until then, and at the
// new one from there on. Laid down where it was it did not move, and one that is fastened yet at the end is let go of.
void PulledOutByAScene() {
  const auto pulled = [](float to, double until) {
    return [to, until](double t) {
      WorldThingLook chair = Seen(kChair, At(t < 5 ? 1.0f : t < 7 ? static_cast<float>(1 + (to - 1) * (t - 5) / 2) : to), 3);
      chair.fastened = t >= 5 && t < until;
      return std::vector<WorldThingLook>{chair};
    };
  };
  std::vector<RecordedThing> kept = Records(12, pulled(1.8f, 7.5));
  CHECK(kept.size() == 1 && !kept[0].stood && !kept[0].ends && Same(kept[0].samples.back().pose, At(1.8f), 0.001f));
  Shot shot;
  shot.things = ThingsOfTake(kept, kFps, 0);
  CHECK(shot.things.size() == 1 && Same(Wanted(shot, kChair, 440), At(1), 0.001f) && Same(Wanted(shot, kChair, 455), At(1.8f), 0.001f));
  CHECK(shot.things[0].keys.size() == 2);
  kept = Records(12, pulled(1, 7.5));
  CHECK(kept.size() == 1 && kept[0].stood && !kept[0].ends);
  kept = Records(12, pulled(1.8f, 100));
  CHECK(kept.size() == 1 && kept[0].stood && Same(kept[0].samples.back().pose, At(1)));
  // Moved before, and carried off after that: the film holds it no more from there on, as ever.
  const auto carried = [](double t) {
    WorldThingLook chair = Seen(kChair, At(t < 2 ? 1.0f : 2.0f), 3);
    chair.fastened = t > 5;
    return std::vector<WorldThingLook>{chair};
  };
  kept = Records(12, carried);
  CHECK(kept.size() == 1 && kept[0].ends && Same(kept[0].samples.back().pose, At(2)));
}

// What happens near an explosion of the last seconds counts though nobody is there: a chandelier nine metres up that the scene takes
// away as it goes off. Those have a small room of their own, and take none of the others'.
void NearAnExplosion() {
  const auto hall = [](double t) {
    std::vector<WorldThingLook> all;
    if (t < 5.2) all.push_back(Seen(kChair, At(0, 9), 3));
    for (uint32_t i = 0; i < 5; ++i) all.push_back(Seen(100 + i, At(static_cast<float>(i), 8), 10 + i, kBinModel));
    return all;
  };
  const auto who = [](bool blast) {
    return [blast](double t) {
      std::vector<ThingPasser> all = {Lead(0)};
      if (blast && t >= 5 && t < 5 + kBlastIsNearFor) {
        ThingPasser& one = all.emplace_back();
        one.at[1] = 13;
        one.blast = true;
      }
      return all;
    };
  };
  CHECK(Records(12, hall, who(false)).empty());
  const std::vector<RecordedThing> kept = Records(12, hall, who(true));
  CHECK(kept.size() == 1 && kept[0].id == kChair && kept[0].samples.back().gone);

  std::vector<WorldThingLook> many;
  for (uint32_t i = 0; i < 300; ++i) many.push_back(Seen(1000 + i, i < 150 ? At(0.01f * static_cast<float>(i)) : At(0.01f * static_cast<float>(i), 20), i + 1));
  std::vector<ThingPasser> all = {Lead(0)};
  ThingPasser& blast = all.emplace_back();
  blast.at[1] = 25;
  blast.blast = true;
  WorldThingLog log;
  log.LookOver(0, many, all);
  const std::vector<uint32_t> read = log.ToRead();
  CHECK(read.size() == 128 + 16 && log.left_out().watched == 22);
  CHECK(std::count_if(read.begin(), read.end(), [](uint32_t number) { return (number & 0x1FFFF) > 150; }) == 16);
  // Of those that move there is room for as many more.
  log.Clear();
  for (int t = 0; t < 20; ++t) {
    for (uint32_t i = 0; i < 300; ++i) many[i].pose = At(100 + 3.0f * static_cast<float>(i) + (t > 5 && i < 210 ? 0.1f * static_cast<float>(t) : 0));
    for (uint32_t i = 210; i < 300; ++i) many[i].pose = At(0.05f * static_cast<float>(i), 20 - (t > 7 ? 0.1f * static_cast<float>(t) : 0));
    log.LookOver(t * 0.25, many, all);
  }
  CHECK(log.Kept().size() == 216);
}

}  // namespace

int main() {
  Turns();
  HiddenByAScene();
  TakenAway();
  HiddenAllAlong();
  HiddenInTheFilm();
  PulledOutByAScene();
  NearAnExplosion();
  WhereItWasAtEveryFrame();
  OnTheSpot();
  WhateverHoldsIt();
  PulledOutBefore();
  NeverTouched();
  BreaksInTheTake();
  WhichIsWhich();
  StandsAgain();
  Names();
  TheKeeperStaysOut();
  ATakeThrownAway();
  BreaksInEveryPlay();
  GoneWhileHeld();
  HeldByTheGameAtFirst();
  FilmOfManyTakes();
  KeptFromTickToTick();
  GivenBack();
  TheSecondStep();
  LeftBehind();
  InTheText();
  ComesWithTheRecording();
  HowNear();
  MovedBeforeTheRecording();
  ComesWithTheDrive();
  OfARide();
  GoesWithItsTake();
  TwoTakes();
  Trimmed();
  Limits();
  AsManyAsATickHasRoomFor();
  AnyMoves();
  MovedUnseen();
  return test::Finish("world_things_tests");
}
