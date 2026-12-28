// The game's studio lights (core/studio_light.h) against a game that is as strict as the real one: presets read before the
// lights are on, or past the last one, would end it, and so would a light it does not have. The film's lights come and go,
// change their kind, are more than the game keeps, and the game refuses or switches them off itself.

#include "core/studio_light.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

struct Strict : StudioGame {
  bool offers = true, comes = true, takes_player = true, faulted = false;
  int lingers = 0;         // ticks they stay on after they were switched off
  int going = -1;          // of those, left
  int frames = 4;          // until they are on
  int presets = 6;
  uint32_t names[6] = {kStageLightTitle, 1, 2, 3, kSoftboxTitle, 5};
  int asked = -1;          // ticks since they were asked for
  bool on = false, player = false;
  bool wrong = false;      // something was asked that ends the game
  bool makes = false;      // people and things it was asked for
  int most_held = 0, puts = 0, begins = 0, switched_on = 0, switched_off = 0;
  std::map<int, int> lights;   // number, preset
  std::set<int> hidden;

  void Tick() {
    if (going > 0 && --going == 0) on = false;
    if (asked >= 0 && comes && ++asked >= frames) on = true;
  }
  void Need(bool ok) {
    if (!ok) wrong = true;
  }
  bool Offers() override { return offers; }
  bool Faulted() override { return faulted; }
  bool Quiet() override { return !makes; }
  void SwitchOn() override {
    Need(!makes);
    asked = 0;
    going = -1;
    ++switched_on;
  }
  bool On() override { return on; }
  void SwitchOff() override {
    Need(lights.empty() && !player);
    ++switched_off;
    if (!on) return;   // still coming: the game does nothing, and they come all the same
    if (lingers > 0) going = lingers;
    else on = false;
    asked = -1;
  }
  bool ForThePlayer(bool is) override {
    if (is) Need(on);
    if (!takes_player) return false;
    player = is;
    return true;
  }
  int Presets() override {
    Need(on);
    return presets;
  }
  bool ReadPreset(int index, StudioPreset* out) override {
    Need(on && index >= 0 && index < presets);
    *out = {names[index], 100.0f * static_cast<float>(index + 1), index, index == 4};
    return true;
  }
  int Add() override {
    Need(on && player);
    if (static_cast<int>(lights.size()) >= kMostStudioLights) return -1;
    int number = 0;
    while (lights.count(number)) ++number;
    lights[number] = -1;
    most_held = std::max(most_held, static_cast<int>(lights.size()));
    return number;
  }
  bool Begin(int light, int preset) override {
    Need(on && lights.count(light) && preset >= 0 && preset < presets);
    lights[light] = preset;
    ++begins;
    return true;
  }
  void Put(int light, const StudioLight& as, const StudioPreset& preset) override {
    Need(on && lights.count(light) && lights[light] >= 0);
    if (as.preset == LightPreset::None) CHECK((preset.title == names[4]) == as.soft);
    hidden.erase(light);
    ++puts;
  }
  void Hide(int light) override {
    Need(on && lights.count(light));
    hidden.insert(light);
  }
  void Remove(int light) override {
    Need(on && lights.count(light));
    lights.erase(light);
    hidden.erase(light);
  }
};

StudioLight Light(int key, bool soft = false, bool on = true) {
  StudioLight light;
  light.key = key;
  light.soft = soft;
  light.on = on;
  return light;
}

// Ticks until the lights shine, or `most` of them.
std::vector<int> Run(StudioRig* rig, Strict* game, const std::vector<StudioLight>& lights, int most = 40, double seconds = 0.02) {
  std::vector<int> shine;
  for (int i = 0; i < most; ++i) {
    game->Tick();
    shine = rig->Step(game, lights, seconds);
    if (shine.size() == lights.size() && !lights.empty()) break;
  }
  return shine;
}

void TheyComeInOrder() {
  Strict game;
  StudioRig rig;
  CHECK(rig.Step(&game, {}, 0.02).empty() && game.switched_on == 0);   // nobody wants one: nothing is switched on
  CHECK(Run(&rig, &game, {Light(7), Light(9, true)}) == (std::vector<int>{7, 9}));
  CHECK(!game.wrong && rig.state() == StudioRig::State::On && game.lights.size() == 2 && rig.why().empty());
  CHECK(game.lights[0] == 0 && game.lights[1] == 4);
  // Again each tick on the same lights.
  const int begins = game.begins, puts = game.puts;
  for (int i = 0; i < 10; ++i) rig.Step(&game, {Light(7), Light(9, true)}, 0.02);
  CHECK(game.begins == begins && game.puts == puts + 20 && game.switched_on == 1);
  // Off for a while it is only hidden; as a softbox it begins afresh; taken from the film it goes.
  CHECK(rig.Step(&game, {Light(7, false, false), Light(9, true)}, 0.02).size() == 2 && game.hidden.count(0) == 1);
  rig.Step(&game, {Light(7, true), Light(9, true)}, 0.02);
  CHECK(game.hidden.empty() && game.lights[0] == 4 && game.begins == begins + 1);
  rig.Step(&game, {Light(9, true)}, 0.02);
  CHECK(game.lights.size() == 1 && game.lights.count(1) == 1);
  rig.Release(&game);
  CHECK(!game.wrong && game.lights.empty() && !game.player && !game.on && game.switched_off == 1);
  CHECK(rig.state() == StudioRig::State::Off);
  rig.Release(&game);
  CHECK(game.switched_off == 1);
}

void WithoutALightTheyGo() {
  Strict game;
  StudioRig rig;
  Run(&rig, &game, {Light(7)});
  rig.Step(&game, {}, 1.0);
  CHECK(game.lights.empty() && game.on);   // another may come at once
  rig.Step(&game, {}, 1.0);
  Run(&rig, &game, {Light(8)});
  CHECK(game.switched_on == 1);
  for (int i = 0; i < 5; ++i) rig.Step(&game, {}, 1.0);
  CHECK(!game.on && game.switched_off == 1 && !game.wrong);
  CHECK(Run(&rig, &game, {Light(8)}).size() == 1 && !game.wrong);
  // Let go of while they are still coming.
  Strict slow;
  slow.frames = 100;
  StudioRig early;
  for (int i = 0; i < 5; ++i) {
    slow.Tick();
    early.Step(&slow, {Light(1)}, 0.02);
  }
  CHECK(early.state() == StudioRig::State::Coming);
  early.Release(&slow);
  CHECK(slow.switched_off == 0 && early.owes() && !early.switched() && early.state() == StudioRig::State::Off);
  int ticks = 0;
  for (; early.owes() && ticks < 200; ++ticks) {
    slow.Tick();
    early.Settle(&slow);
  }
  CHECK(ticks > 90 && ticks < 100 && slow.switched_off == 1 && !slow.on && !slow.wrong);
  CHECK(!early.Settle(&slow) && slow.switched_off == 1);
}

// Let go of while they come, and wanted again before or just as they are on: they are the film's, not somebody else's, and
// go with it. Fails if the rig takes them for the photo mode's and leaves them on.
void OwedAndWantedAgain() {
  for (const int later : {1, 2, 3, 4, 5, 6}) {
    Strict game;
    game.frames = 6;
    StudioRig rig;
    game.Tick();
    rig.Step(&game, {Light(1)}, 0.02);
    rig.Release(&game);
    CHECK(rig.owes());
    for (int i = 0; i < later; ++i) game.Tick();
    CHECK(Run(&rig, &game, {Light(1)}).size() == 1);
    CHECK(!rig.owes() && rig.switched() && game.switched_on == 1 && !game.wrong);
    rig.Release(&game);
    CHECK(!game.on && !rig.owes() && game.switched_off == 1 && !game.wrong);
  }
  // Let go of twice before they are on (the tick between the end of the flight and the last of the ticks).
  Strict game;
  game.frames = 20;
  StudioRig rig;
  for (int i = 0; i < 2; ++i) {
    game.Tick();
    rig.Step(&game, {Light(1)}, 0.02);
    rig.Release(&game);
    CHECK(rig.owes() && game.switched_on == 1);
  }
  for (int i = 0; i < 30; ++i) {
    game.Tick();
    rig.Settle(&game);
  }
  CHECK(!game.on && !rig.owes() && game.switched_off == 1);
  // Lights the game itself switched off are not owed: the next that come on are the person's own.
  Strict own;
  StudioRig gone;
  Run(&gone, &own, {Light(1)});
  own.on = own.player = false;
  own.lights.clear();
  gone.Release(&own);
  own.on = true;
  CHECK(!gone.owes() && !gone.Settle(&own) && own.on);
  // Those a plugin before this one was still waiting for.
  Strict left;
  StudioRig next;
  next.Owe();
  CHECK(!next.Settle(&left) && next.owes());
  left.on = true;
  CHECK(next.Settle(&left) && !left.on && !next.owes());
}

void NoMoreThanTheGameKeeps() {
  Strict game;
  StudioRig rig;
  std::vector<StudioLight> seven;
  for (int i = 1; i <= 7; ++i) seven.push_back(Light(i));
  CHECK(Run(&rig, &game, seven) == (std::vector<int>{1, 2, 3, 4, 5}));
  CHECK(game.most_held == 5 && !game.wrong);
  seven.erase(seven.begin());
  CHECK(rig.Step(&game, seven, 0.02) == (std::vector<int>{2, 3, 4, 5, 6}) && !game.wrong);
  // Someone else holds some of them.
  Strict shared;
  shared.lights = {{0, 0}, {1, 0}, {2, 0}};
  shared.on = true;
  StudioRig rest;
  CHECK(Run(&rest, &shared, seven) == (std::vector<int>{2, 3}) && !shared.wrong);
  CHECK(shared.switched_on == 0);
  rest.Release(&shared);
  CHECK(shared.lights.size() == 3 && shared.on && shared.switched_off == 0 && !shared.wrong);

  Shot shot;
  for (int i = 1; i <= 8; ++i) {
    Item light;
    light.id = i;
    light.kind = ItemKind::Light;
    light.light = LightKind::Own;
    light.light_shape = i == 2 ? LightShape::Point : i % 2 ? LightShape::Spot : LightShape::Soft;
    light.hidden = i == 3;
    shot.items.push_back(light);
  }
  CHECK(StudioLightsOf(shot) == (std::vector<int>{1, 4, 5, 6, 7}));
  CHECK(!OverTheStudio(shot, 1) && !OverTheStudio(shot, 2) && !OverTheStudio(shot, 3) && !OverTheStudio(shot, 7) && OverTheStudio(shot, 8));
  CHECK(!OverTheStudio(shot, 99));
}

void AGameWithoutThem() {
  Strict none;
  none.offers = false;
  StudioRig rig;
  CHECK(Run(&rig, &none, {Light(1)}).empty() && rig.state() == StudioRig::State::Refused && !rig.why().empty());
  CHECK(none.switched_on == 0 && !none.wrong);

  // They never come: given up, put back, and not asked for again until everything is let go of.
  Strict never;
  never.comes = false;
  StudioRig waits;
  Run(&waits, &never, {Light(1)}, 1000);
  CHECK(waits.state() == StudioRig::State::Refused && never.switched_on == 1 && never.switched_off == 0 && waits.owes() && !never.wrong);
  waits.Release(&never);
  CHECK(waits.owes());
  never.comes = true;
  CHECK(Run(&waits, &never, {Light(1)}).size() == 1);
  waits.Release(&never);
  CHECK(!never.on && never.switched_off == 1 && !waits.owes() && !never.wrong);

  Strict nobody;
  nobody.takes_player = false;
  StudioRig alone;
  Run(&alone, &nobody, {Light(1)}, 100);
  CHECK(alone.state() == StudioRig::State::Refused && !nobody.on && !nobody.wrong);
}

void OtherPresets() {
  // Other names: the places they had.
  Strict renamed;
  renamed.names[0] = 77;
  renamed.names[4] = 78;
  StudioRig rig;
  CHECK(Run(&rig, &renamed, {Light(1), Light(2, true)}).size() == 2 && !renamed.wrong);
  // In another order: by their names.
  Strict moved;
  std::swap(moved.names[0], moved.names[3]);
  StudioRig by_name;
  Run(&by_name, &moved, {Light(1)});
  CHECK(moved.lights[0] == 3 && !moved.wrong);
  // Too few, or none: never read past the last.
  for (const int count : {0, 1, 4}) {
    Strict few;
    few.presets = count;
    StudioRig other;
    CHECK(Run(&other, &few, {Light(1)}, 60).empty() && other.state() == StudioRig::State::Refused);
    CHECK(!few.wrong && !few.on && few.lights.empty());
  }
}

StudioLight Preset(int key, LightPreset preset) {
  StudioLight light;
  light.key = key;
  light.preset = preset;
  light.soft = preset == LightPreset::Reflector || preset == LightPreset::Softbox;
  return light;
}

void TheSixPresets() {
  // By their names where the game has them, by their places where it does not.
  for (const bool named : {true, false}) {
    Strict game;
    if (named) {
      const uint32_t names[] = {kBulbTitle, kStageLightTitle, kReflectorTitle, kFlashTitle, kSoftboxTitle, kRingLightTitle};
      std::copy(std::begin(names), std::end(names), game.names);
    }
    StudioRig rig;
    const std::vector<StudioLight> lights = {Preset(1, LightPreset::Reflector), Preset(2, LightPreset::Flash), Preset(3, LightPreset::Ring),
                                             Preset(4, LightPreset::Bulb), Preset(5, LightPreset::Stage)};
    CHECK(Run(&rig, &game, lights).size() == 5 && !game.wrong);
    const int want[2][5] = {{1, 2, 3, 5, 0}, {2, 3, 5, 0, 1}};
    for (int i = 0; i < 5; ++i) CHECK(game.lights[i] == want[named][i]);
    // Another preset is begun afresh, and so are its own shadows once they are wanted again.
    const int begins = game.begins;
    std::vector<StudioLight> one = {Preset(1, LightPreset::Softbox)};
    rig.Step(&game, one, 0.02);
    CHECK(game.lights.size() == 1 && game.lights[0] == 4 && game.begins == begins + 1);
    one[0].shadows = false;
    rig.Step(&game, one, 0.02);
    CHECK(game.begins == begins + 1);
    one[0].shadows = true;
    rig.Step(&game, one, 0.02);
    rig.Step(&game, one, 0.02);
    CHECK(game.begins == begins + 2 && !game.wrong);
  }
  // A game with the two it was first known by alone: the others are left to shine as plain lights, and take no place.
  Strict five;
  five.presets = 5;
  StudioRig rig;
  std::vector<int> shine;
  for (int i = 0; i < 40; ++i) {
    five.Tick();
    shine = rig.Step(&five, {Preset(1, LightPreset::Bulb), Preset(2, LightPreset::Softbox)}, 0.02);
  }
  CHECK(shine == std::vector<int>{2} && five.lights.size() == 1 && !rig.Has(LightPreset::Bulb) && !five.wrong);
}

void ASheetTurnsAboutItsAim() {
  Item light;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.light_shape = LightShape::Soft;
  LightAim aim;   // along -z
  light.light_roll = 90;
  const StudioLight as = StudioLightOf(light, aim, 0);
  CHECK(std::abs(as.across[0]) < 1e-5f && std::abs(as.across[1]) > 0.999f && std::abs(as.across[2]) < 1e-5f);
  light.light_preset = LightPreset::Bulb;
  light.light_shape = LightShape::Point;
  CHECK(StudioLightOf(light, aim, 0).outer == 0 && StudioLightOf(light, aim, 0).Kind() == LightPreset::Bulb);
}

void TheFilmsLightAsTheGameHasIt() {
  Item light;
  light.id = 5;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  light.light_shape = LightShape::Soft;
  light.light_colour = 0xFF8000;
  light.light_bright_keys = {LookKey{0, 0.0f, KeyEase::Linear}, LookKey{10, 1.0f, KeyEase::Linear}};
  light.light_reach = 80;
  light.light_cone = 60;
  light.light_edge = 0.25f;
  light.light_width = 3;
  light.light_shadows = false;
  LightAim aim;
  aim.position[1] = 2;
  aim.yaw = 0.7f;
  aim.pitch = -0.4f;
  const StudioLight as = StudioLightOf(light, aim, 5);
  const auto near = [](float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; };
  CHECK(as.key == 5 && as.soft && as.position[1] == 2 && as.width == 3 && as.height == 1 && !as.shadows);
  CHECK(near(as.bright, 0.5f) && as.reach == kStudioReachMost && near(as.outer, 1.0472f) && near(as.inner, 0.7854f));
  CHECK(as.colour[0] == 1 && near(as.colour[1], 0.50196f) && as.colour[2] == 0);
  const auto dot = [](const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  CHECK(near(dot(as.forward, as.forward), 1) && near(dot(as.across, as.across), 1) && near(dot(as.forward, as.across), 0));
}

void TheGameSwitchesThemOff() {
  Strict game;
  StudioRig rig;
  Run(&rig, &game, {Light(1)});
  const auto gone = [&]() {
    game.on = game.player = false;
    game.asked = -1;
    game.lights.clear();
  };
  gone();
  CHECK(rig.Step(&game, {Light(1)}, 0.02).empty());
  CHECK(Run(&rig, &game, {Light(1)}).size() == 1 && game.switched_on == 2 && !game.wrong);
  gone();
  Run(&rig, &game, {Light(1)});
  gone();
  CHECK(Run(&rig, &game, {Light(1)}, 60).empty() && rig.state() == StudioRig::State::Refused && !game.wrong);
  rig.Release(&game);
  CHECK(Run(&rig, &game, {Light(1)}).size() == 1 && !game.wrong);

  // Now and then over a long time is not again and again.
  Strict rarely;
  StudioRig stays;
  for (int i = 0; i < 6; ++i) {
    CHECK(Run(&stays, &rarely, {Light(1)}).size() == 1);
    for (int second = 0; second < 100; ++second) stays.Step(&rarely, {Light(1)}, 1.0);
    rarely.on = rarely.player = false;
    rarely.asked = -1;
    rarely.lights.clear();
    stays.Step(&rarely, {Light(1)}, 0.02);
  }
  CHECK(stays.state() != StudioRig::State::Refused && !rarely.wrong);
}

// From the first tick a light is wanted until it shines the caller is told that it comes, with no tick between.
void ComingUntilTheyShine() {
  Strict game;
  StudioRig rig;
  for (int i = 0; i < 20; ++i) {
    game.Tick();
    const bool shines = !rig.Step(&game, {Light(1)}, 0.02).empty();
    CHECK(shines != rig.coming());
  }
  CHECK(!rig.coming());
  Strict none;
  none.offers = false;
  StudioRig refused;
  refused.Step(&none, {Light(1)}, 0.02);
  CHECK(!refused.coming());
}

// The game stood paused for minutes right after they were asked for: the ticks after it still count.
void APauseIsNotAWait() {
  Strict game;
  StudioRig rig;
  game.Tick();
  rig.Step(&game, {Light(1)}, 0.02);
  game.Tick();
  rig.Step(&game, {Light(1)}, 300.0);
  CHECK(rig.state() == StudioRig::State::Coming);
  CHECK(Run(&rig, &game, {Light(1)}).size() == 1 && !game.wrong);
}

// Asked for again while the game is still switching them off: on for a moment, but not to stay.
void WantedAgainWhileTheyGo() {
  for (int lingers = 1; lingers <= 8; ++lingers) {
    Strict game;
    game.lingers = lingers;
    StudioRig rig;
    Run(&rig, &game, {Light(1)});
    rig.Release(&game);
    int shines = 0;
    for (int i = 0; i < 600; ++i) {
      if (game.on && game.going == 1) {
        game.lights.clear();
        game.player = false;
      }
      game.Tick();
      shines = rig.Step(&game, {Light(1)}, 0.02).empty() ? 0 : shines + 1;
    }
    CHECK(shines > 300 && !game.wrong && rig.state() == StudioRig::State::On);
    rig.Release(&game);
    CHECK(game.switched_off == 2);
  }
}

// A call that ended in a fault: everything is put back once, and none is made again.
void AfterAFaultTheyAreLeftAlone() {
  for (const int ticks : {1, 3, 30}) {
    Strict game;
    StudioRig rig;
    for (int i = 0; i < ticks; ++i) {
      game.Tick();
      rig.Step(&game, {Light(1)}, 0.02);
    }
    game.faulted = true;
    CHECK(rig.Step(&game, {Light(1)}, 0.02).empty() && rig.state() == StudioRig::State::Refused && !rig.why().empty());
    CHECK(game.switched_off == 1 && game.lights.empty() && !game.player && !game.wrong);
    const int puts = game.puts;
    CHECK(Run(&rig, &game, {Light(1)}, 1000).empty() && game.puts == puts && game.switched_on == 1);
    // Nor when the camera comes on again.
    rig.Release(&game);
    CHECK(Run(&rig, &game, {Light(1)}, 1000).empty() && game.switched_on == 1 && rig.state() == StudioRig::State::Refused);
  }
}

// The player is another character: tied to that one, without switching the whole off.
void AnotherCharacter() {
  Strict game;
  StudioRig rig;
  rig.TieAgain(&game);
  CHECK(!game.wrong && rig.state() == StudioRig::State::Off);
  Run(&rig, &game, {Light(1), Light(2, true)});
  rig.TieAgain(&game);
  CHECK(game.lights.empty() && !game.player && game.on && rig.coming());
  CHECK(Run(&rig, &game, {Light(1), Light(2, true)}, 6).size() == 2);
  CHECK(game.player && game.switched_on == 1 && game.switched_off == 0 && !game.wrong);
  rig.Release(&game);
  CHECK(game.switched_off == 1 && !game.wrong);
}

// The game stopped for good when they came on while it made the film's people: they wait, and are still coming meanwhile.
void NotWhileTheGameMakesSomething() {
  Strict game;
  game.makes = true;
  StudioRig rig;
  int held = 0;
  for (int i = 0; i < 100; ++i) rig.Step(&game, {Light(1)}, 0.1);
  CHECK(rig.coming());
  // After fifteen seconds they shine as the film's other lights do meanwhile.
  for (int i = 0; i < 100; ++i) rig.Step(&game, {Light(1)}, 0.1);
  CHECK(!rig.coming() && rig.why().empty());
  rig.Release(&game);
  for (int i = 0; i < 600; ++i) {   // a minute
    game.Tick();
    CHECK(rig.Step(&game, {Light(1)}, 0.1).empty());
    held += rig.HoldsTheRest() ? 1 : 0;
  }
  CHECK(game.switched_on == 0 && rig.why().empty());
  CHECK(held > 230 && held < 250);   // twelve seconds of thirty the rest waits for them
  game.makes = false;
  CHECK(Run(&rig, &game, {Light(1)}).size() == 1);
  CHECK(!rig.HoldsTheRest() && game.switched_on == 1 && !game.wrong);
  // Once they are on, what the game makes is no matter.
  game.makes = true;
  CHECK(rig.Step(&game, {Light(1)}, 0.1).size() == 1 && !rig.HoldsTheRest() && game.on);
  // Nobody wants one any more: nothing is held up for it.
  Strict other;
  other.makes = true;
  StudioRig gone;
  for (int i = 0; i < 40; ++i) gone.Step(&other, {Light(1)}, 0.1);
  CHECK(gone.HoldsTheRest());
  gone.Step(&other, {}, 0.1);
  CHECK(!gone.HoldsTheRest() && other.switched_on == 0);
}

}  // namespace

int main() {
  TheyComeInOrder();
  WithoutALightTheyGo();
  OwedAndWantedAgain();
  NoMoreThanTheGameKeeps();
  AGameWithoutThem();
  OtherPresets();
  TheSixPresets();
  ASheetTurnsAboutItsAim();
  TheGameSwitchesThemOff();
  ComingUntilTheyShine();
  APauseIsNotAWait();
  WantedAgainWhileTheyGo();
  AfterAFaultTheyAreLeftAlone();
  AnotherCharacter();
  NotWhileTheGameMakesSomething();
  TheFilmsLightAsTheGameHasIt();
  return test::Finish("studio_light_tests");
}
