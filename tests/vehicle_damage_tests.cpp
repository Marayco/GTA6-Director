#include "core/vehicle_damage.h"

#include <utility>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

using Do = DamageWatch::Do;

// The wheels asked about: a motorcycle's two, a car's four, a lorry's first six.
void TestWheels() {
  CHECK(TyresOf(2) == 0x11);
  CHECK(TyresOf(4) == 0x33);
  CHECK(TyresOf(3) == 0x33);
  CHECK(TyresOf(6) == kEveryTyre);
  CHECK(TyresOf(10) == kEveryTyre);
  CHECK(TyresOf(0) == kEveryTyre);
}

void TestSound() {
  CHECK(Sound(0x01, 0x02) == (TyresBurst{0x03, 0x02}));   // on its rim is flat too
  CHECK(Sound(0xFF, 0) == (TyresBurst{kEveryTyre, 0}));
}

// A log keeps the first look, even with all of them whole, and then what changed.
void TestLog() {
  TyreLog log;
  log.Add(10.0, {});
  log.Add(10.5, {});
  log.Add(11.0, {0x01, 0});
  log.Add(11.5, {0x01, 0});
  log.Add(11.5, {0x03, 0});
  log.Add(12.0, {0x03, 0x01});
  CHECK(log.samples().size() == 4);
  CHECK(log.samples()[1].seconds == 11.0);
}

// A drive's keys begin with it: what was before its start is how the tyres are at its start.
void TestKeys() {
  CHECK(KeysOfTyres({}, 0).empty());
  const std::vector<TyreSample> samples = {{10.0, {}}, {11.0, {0x01, 0}}, {13.0, {0x21, 0x01}}};
  const std::vector<TyreKey> all = KeysOfTyres(samples, 9.9);
  CHECK(all.size() == 3 && all[0].time == 0 && all[0].tyres == TyresBurst{});
  const std::vector<TyreKey> later = KeysOfTyres(samples, 12.0);
  CHECK(later.size() == 2);
  CHECK((later[0] == TyreKey{0, {0x01, 0}}) && (later[1] == TyreKey{1.0f, {0x21, 0x01}}));
  CHECK(KeysOfTyres({{5.0, {}}}, 5.0).size() == 1);   // whole all along is known too
}

// Flat from the moment on, not a moment earlier.
void TestAt() {
  const std::vector<TyreKey> keys = {{0, {}}, {2.0f, {0x10, 0}}, {5.0f, {0x10, 0x10}}};
  CHECK(TyresAt({}, 3) == TyresBurst{});
  CHECK(TyresAt(keys, -1) == TyresBurst{});
  CHECK(TyresAt(keys, 1.999f) == TyresBurst{});
  CHECK(TyresAt(keys, 2.0f) == (TyresBurst{0x10, 0}));
  CHECK(TyresAt(keys, 100) == (TyresBurst{0x10, 0x10}));
}

// Cut at a moment: what was flat by then is flat from its start, the rest comes that much sooner.
void TestCut() {
  const std::vector<TyreKey> keys = {{0, {}}, {2.0f, {0x01, 0}}, {5.0f, {0x03, 0}}};
  CHECK(CutTyres(keys, 0, 9.0f) == keys && CutTyres({}, 1.0f, 9.0f).empty());
  const std::vector<TyreKey> cut = CutTyres(keys, 3.0f, 9.0f);
  CHECK(cut.size() == 2 && (cut[0] == TyreKey{0, {0x01, 0}}) && (cut[1] == TyreKey{2.0f, {0x03, 0}}));
  const std::vector<TyreKey> on_it = CutTyres(keys, 2.0f, 9.0f);
  CHECK(on_it.size() == 2 && on_it[0].tyres.flat == 0x01);
  // What comes after its end is not in it, at the start and in the middle.
  CHECK(CutTyres(keys, 0, 2.0f).size() == 2 && CutTyres(keys, 0, 1.9f).size() == 1);
  CHECK(CutTyres(keys, 3.0f, 1.5f).size() == 1);
}

// Two drives of one vehicle: the second begins with what its own recording says.
void TestAdd() {
  std::vector<TyreKey> track;
  AddTyres({}, 1.0f, &track);
  CHECK(track.empty());
  AddTyres({{0, {}}, {2.0f, {0x01, 0}}, {9.0f, {0x03, 0}}}, 1.0f, &track);
  AddTyres({{0, {}}, {1.0f, {0x20, 0}}}, 6.0f, &track);
  CHECK(TyresAt(track, 2.9f) == TyresBurst{});
  CHECK(TyresAt(track, 3.0f) == (TyresBurst{0x01, 0}));
  CHECK(TyresAt(track, 6.0f) == TyresBurst{});
  CHECK(TyresAt(track, 7.5f) == (TyresBurst{0x20, 0}));
  CHECK(TyresAt(track, 20.0f) == (TyresBurst{0x20, 0}));
  for (size_t i = 1; i < track.size(); ++i) CHECK(track[i].time > track[i - 1].time);
}

void TestOrders() {
  CHECK(!TyresTo({0x01, 0}, {0x01, 0}).any());
  TyreOrder order = TyresTo({0x01, 0}, {});
  CHECK(order.burst == 0x01 && order.gone == 0 && order.mend == 0);
  order = TyresTo({}, {0x03, 0x01});
  CHECK(order.mend == 0x03 && order.burst == 0);
  order = TyresTo({0x01, 0x01}, {0x01, 0});   // it goes on to the rim, no new tyre in between
  CHECK(order.burst == 0x01 && order.gone == 0x01 && order.mend == 0);
  order = TyresTo({0x01, 0}, {0x01, 0x01});   // back from the rim
  CHECK(order.mend == 0x01 && order.burst == 0x01 && order.gone == 0);
  order = TyresTo({0x10, 0}, {0x01, 0});      // another one
  CHECK(order.mend == 0x01 && order.burst == 0x10);
}

// Plays a film from `from` to `to` at 60 a second; whether anything was asked for on the way.
bool Plays(DamageWatch* watch, double from, double to) {
  bool asked = false;
  for (int i = 0; from + i / 60.0 < to; ++i) asked = watch->Tick(from + i / 60.0, true) != Do::Nothing || asked;
  return asked;
}

// Shot up at 5 s: kept while it plays on and where the film is put after that, gone once it is before it, and once only.
void TestMendsBeforeTheDamage() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Tick(0, true);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 5));
  watch.Looked({0.3f, 0.1f, true});
  CHECK(watch.came() > 4.9 && watch.came() < 5.0);
  CHECK(!Plays(&watch, 5, 10));
  CHECK(watch.Tick(7, false) == Do::Nothing);
  CHECK(watch.Tick(5.5, false) == Do::Nothing);
  CHECK(watch.Tick(4, false) == Do::Mend);
  watch.Told();
  watch.Mended();
  CHECK(watch.came() < 0);
  watch.Looked({});
  CHECK(watch.Tick(4, false) == Do::Nothing);
  CHECK(watch.Tick(2, false) == Do::Nothing);
  CHECK(!Plays(&watch, 2, 9));
  CHECK(watch.Tick(0, true) == Do::Wash);   // no damage this time, perhaps a hole or two
}

// A loop from the end to the start mends it, each time it was damaged.
void TestLoop() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  for (int round = 0; round < 3; ++round) {
    CHECK(!Plays(&watch, 0, 3));
    watch.Looked({0.2f, 0, false});
    CHECK(!Plays(&watch, 3, 6));
    CHECK(watch.Tick(0, true) == Do::Mend);
    watch.Told();
  watch.Mended();
    watch.Looked({});
  }
}

// With nothing measured its marks are washed off after the film ran, and not again at each step of a scrub.
void TestWash() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 2));
  CHECK(watch.Tick(1.5, false) == Do::Wash);
  CHECK(watch.Tick(1.0, false) == Do::Nothing);
  CHECK(watch.Tick(0.5, false) == Do::Nothing);
  CHECK(watch.Tick(3.0, false) == Do::Nothing);
  CHECK(watch.Tick(0.0, false) == Do::Nothing);
}

// One that came damaged by its own recording is made whole at once; one that came whole is left alone.
void TestAsFound() {
  DamageWatch watch;
  watch.Begin(true);
  CHECK(watch.Tick(0, false) == Do::Nothing);
  watch.Looked({0.4f, 0.2f, false});
  CHECK(watch.Tick(0, false) == Do::Mend);
  CHECK(watch.Tick(0, false) == Do::Mend);   // until it is
  watch.Told();
  watch.Mended();
  CHECK(watch.Tick(0, false) == Do::Nothing);
  // What it had before its recording was put back on: that is how it is whole.
  watch.Restored({0.15f, 0.1f, false});
  watch.Looked({0.15f, 0.1f, false});
  CHECK(!Plays(&watch, 0, 3));
  watch.Looked({0.15f, 0.1f, false});
  CHECK(watch.came() < 0);
  watch.Looked({0.5f, 0.1f, false});
  CHECK(watch.came() > 2.9);

  watch.Begin(true);
  watch.Looked({});
  CHECK(watch.Tick(0, false) == Do::Nothing);
}

// Damage of the very first frame goes when the film comes back to it; a repair that is not over yet is no new damage.
void TestEdges() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  watch.Tick(0, true);
  watch.Looked({0.2f, 0, false});
  CHECK(!Plays(&watch, 0, 1));
  CHECK(watch.Tick(0, true) == Do::Mend);
  watch.Told();
  watch.Looked({0.2f, 0.1f, true});   // still being repaired
  CHECK(watch.came() < 0);
  watch.Mended();
  watch.Looked({});
  CHECK(watch.came() < 0);
  watch.Looked({0, 0, true});
  CHECK(watch.came() >= 0);
}

const DamageLook kHit = {0.3f, 0.2f, true};

// Hit again in each pass before the repair at its start is over: it is mended at the start of each all the same. Also where
// the film does not begin at 0.
void TestHitUnderTheRepair() {
  for (const double start : {0.0, 3.0}) {
    DamageWatch watch;
    watch.Begin(false);
    watch.Tick(start, false);
    watch.Looked({});
    CHECK(!Plays(&watch, start, start + 2));
    watch.Looked(kHit);
    for (int round = 0; round < 4; ++round) {
      CHECK(!Plays(&watch, start + 2, start + 4));
      CHECK(watch.Tick(start, true) == Do::Mend);
      watch.Told();
      CHECK(!Plays(&watch, start, start + 1.5));
  watch.Mended();
      watch.Looked(kHit);
      CHECK(watch.came() > start && watch.came() < start + 0.02);
    }
  }
}

// The film goes back while a repair is still waited for: told again when it ran in between, left at that when it stood.
void TestBackUnderTheRepair() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 2));
  watch.Looked(kHit);
  CHECK(watch.Tick(1, false) == Do::Mend);
  CHECK(watch.Tick(1, false) == Do::Mend);   // until it is told
  watch.Told();
  CHECK(watch.Tick(0.5, false) == Do::Nothing);
  CHECK(!Plays(&watch, 0.5, 1));
  CHECK(watch.Tick(0, false) == Do::Mend);
  watch.Told();
  CHECK(watch.Tick(0, false) == Do::Nothing);
}

// A mend put off is over when the film has come to the damage again.
void TestPutOff() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 2));
  watch.Looked(kHit);
  CHECK(watch.Tick(0, true) == Do::Mend && watch.Tick(1, true) == Do::Mend);
  CHECK(watch.Tick(2.5, true) == Do::Nothing);
  CHECK(watch.Tick(1.0, false) == Do::Mend);
}

// Damage of the last frames before a loop belongs to the end of the film, not to its start.
void TestJustBeforeTheJump() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  CHECK(!watch.LooksFirst(0));
  CHECK(!Plays(&watch, 0, 6));
  CHECK(!watch.LooksFirst(6.1) && watch.LooksFirst(0));
  watch.Looked(kHit);
  CHECK(watch.came() > 5.9 && !watch.LooksFirst(0));
  CHECK(watch.Tick(0, true) == Do::Mend);
}

// Only one just made that the film has not run with says what whole looks like.
void TestWhatIsWhole() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({0.05f, 0, true});   // a look of its own
  CHECK(!Plays(&watch, 0, 2));
  watch.Looked({0.05f, 0, true});
  CHECK(watch.came() < 0);
  watch.Looked(kHit);
  CHECK(watch.Tick(0, true) == Do::Mend);
  watch.Told();
  watch.Mended();
  watch.Looked({0.05f, 0, true});
  CHECK(watch.came() < 0);
  // Made while the film plays, and hit before the first look.
  watch.Begin(false);
  CHECK(!Plays(&watch, 0, 1));
  watch.Looked(kHit);
  CHECK(watch.came() >= 0 && watch.Tick(0, true) == Do::Mend);
  // Hit before the first look after its recording's damage was put back on.
  watch.Told();
  watch.Mended();
  watch.Restored({0.1f, 0.1f, false});
  CHECK(!Plays(&watch, 0, 1));
  watch.Looked(kHit);
  CHECK(watch.came() >= 0 && watch.Tick(0, true) == Do::Mend);
}

// What a recording began with is put on once. The next film's, or that of the take before the one undone, takes its place.
void TestAnotherRecordingsDamage() {
  DamageFrom from;
  CHECK(!from.on() && !from.Has(7) && !from.AnotherIsOn(7));   // just made: nothing to take off
  from.PutOn(7);
  CHECK(from.on() && from.Has(7) && !from.AnotherIsOn(7));
  CHECK(!from.Has(9) && from.AnotherIsOn(9));
  CHECK(from.AnotherIsOn(0));   // that one began with a whole one
  from.Off();
  CHECK(!from.on() && !from.AnotherIsOn(0));
  from.PutOn(0);
  CHECK(from.Has(0) && !from.AnotherIsOn(0) && from.AnotherIsOn(7));
}

// The recording's own came with its damage, whichever that is: the first to take it along says.
void TestItCameWithItsDamage() {
  DamageFrom from;
  from.Came();
  CHECK(from.on() && from.Has(7));
  CHECK(!from.AnotherIsOn(7) && from.AnotherIsOn(9) && !from.Has(9));
  from.Came();   // the person drove it once more
  CHECK(!from.AnotherIsOn(9) && from.AnotherIsOn(7));
}

// A tyre put flat while the film stands is no damage of the film's; what comes on top of it is.
void TestOwnBurst() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({});
  watch.TyreBurst({}, {0.1f, 0, false});
  watch.Looked({0.1f, 0, false});
  CHECK(!Plays(&watch, 0, 2));
  watch.Looked({0.1f, 0, false});
  CHECK(watch.came() < 0);
  watch.Looked({0.2f, 0, false});
  CHECK(watch.came() > 1.9);
}

// The editor closed and open again, or the person out of it again: what the film did to it is still there, and goes when the
// film is put before it, not at once.
void TestStaysWhileTheFilmIsAway() {
  for (const bool recorded : {false, true}) {
    DamageWatch watch;
    watch.Begin(false);
    watch.Tick(0, false);
    watch.Looked({});
    CHECK(!Plays(&watch, 0, 5));
    watch.Looked(kHit);
    CHECK(!Plays(&watch, 5, 8));
    CHECK(watch.Tick(8, false) == Do::Nothing);
    watch.Back(kHit, recorded);
    CHECK(watch.Tick(8, false) == Do::Nothing);
    watch.Looked(kHit);
    CHECK(watch.Tick(8, false) == Do::Nothing && watch.Tick(6, false) == Do::Nothing);
    CHECK(watch.Tick(4, false) == Do::Mend);
  }
}

// Run into something by hand while the film was away: a car without a recording keeps that wherever the film goes, one with
// a recording until the film goes back.
void TestDentedByHand() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({});
  watch.Back(kHit, false);
  CHECK(watch.Tick(0, false) == Do::Nothing);
  watch.Looked(kHit);
  CHECK(!Plays(&watch, 0, 3));
  watch.Looked(kHit);
  CHECK(watch.came() < 0 && watch.Tick(0, false) == Do::Wash);
  CHECK(!Plays(&watch, 0, 3));
  watch.Looked({0.6f, 0.4f, true});
  CHECK(watch.came() > 2.9 && watch.Tick(0, false) == Do::Mend);

  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({});
  CHECK(watch.Tick(5, false) == Do::Nothing);
  watch.Back(kHit, true);
  CHECK(watch.Tick(5, false) == Do::Nothing);
  watch.Looked(kHit);
  CHECK(watch.Tick(5, false) == Do::Nothing && watch.Tick(6, false) == Do::Nothing);
  CHECK(watch.Tick(2, false) == Do::Mend);
}

// Lent to the person for a drive of their own: made whole of what it got there, and only of that.
void TestDentedWhileLent() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({});
  watch.Back({}, false, true);
  CHECK(watch.Tick(0, false) == Do::Nothing);
  watch.Back(kHit, false, true);
  CHECK(watch.Tick(0, false) == Do::Mend);
  watch.Told();
  watch.Mended();
  watch.Looked({});
  CHECK(watch.Tick(0, false) == Do::Nothing);

  watch.Begin(false);
  watch.Tick(0, false);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 3));
  watch.Looked(kHit);
  watch.Back(kHit, false, true);   // the film's own damage, and none since
  CHECK(watch.Tick(5, false) == Do::Nothing && watch.Tick(1, false) == Do::Mend);

  watch.Begin(false);
  watch.Tick(0, false);
  watch.Back(kHit, false, true);   // before it was ever looked at
  watch.Looked(kHit);
  CHECK(watch.Tick(0, false) == Do::Mend);
}

// A repair that was cut short is told again.
void TestAwayUnderTheRepair() {
  DamageWatch watch;
  watch.Begin(false);
  watch.Looked({});
  CHECK(!Plays(&watch, 0, 2));
  watch.Looked(kHit);
  CHECK(watch.Tick(1, false) == Do::Mend);
  watch.Told();
  watch.Back(kHit, false);
  CHECK(watch.Tick(1, false) == Do::Mend);
  watch.Told();
  watch.Mended();
  watch.Looked({});
  CHECK(watch.Tick(1, false) == Do::Nothing && watch.came() < 0);
}

// A car in the game, which does what it is told to its tyres `late` ticks after; -1: never. What is done to one that cannot
// burst, or is shielded, is lost.
struct FakeCar {
  int late = 0;
  int wheels = 0x33;
  int faults_at = -1;   // the call that faults
  bool can = true, shielded = true;
  TyresBurst tyres;
  std::vector<std::pair<int, int>> told;   // the tick it is done at, the wheel (negative: to the rim)
  int now = 0, calls = 0, bangs = 0, opened = 0;

  void Call() {
    if (calls++ == faults_at) throw 1;
  }
  uint8_t Wheels() { return static_cast<uint8_t>(wheels); }
  bool CanBurst() { return can; }
  void LetBurst(bool let) { Call(); can = let; }
  void Open() { ++opened; Call(); shielded = false; Call(); can = true; }
  void Shut() { Call(); can = false; Call(); shielded = true; }
  bool Read(uint8_t on, const TyresBurst&, TyresBurst* out) {
    Call();
    *out = Sound(tyres.flat & on, tyres.gone & on);
    return true;
  }
  void Burst(int wheel, bool rim) {
    Call();
    if (late == 0) Do(wheel, rim);
    else if (late > 0) told.push_back({now + late, rim ? -1 - wheel : wheel});
  }
  void Mend(int wheel) { Call(); tyres = Sound(tyres.flat & ~(1 << wheel), tyres.gone & ~(1 << wheel)); }
  void Do(int wheel, bool rim) {
    if (!can || shielded) return;
    if (!((tyres.flat >> wheel) & 1)) ++bangs;
    tyres = Sound(tyres.flat | (1 << wheel), tyres.gone | (rim ? 1 << wheel : 0));
  }
  void Passes() {   // a frame of the game
    ++now;
    for (size_t i = 0; i < told.size();) {
      if (told[i].first > now) { ++i; continue; }
      const int wheel = told[i].second;
      Do(wheel < 0 ? -1 - wheel : wheel, wheel < 0);
      told.erase(told.begin() + static_cast<ptrdiff_t>(i));
    }
  }
};
using Did = TyreKeeper::Did;

// So many ticks; how often `what` was the answer.
int Ticks(TyreKeeper* keeper, FakeCar* car, const TyresBurst& asked, bool plays, int count, Did what = Did::Told) {
  int times = 0;
  for (int i = 0; i < count; ++i) {
    car->Passes();
    if (keeper->Tick(asked, plays, true, *car) == what) ++times;
  }
  return times;
}
bool Shut(const TyreKeeper& keeper, const FakeCar& car) { return !keeper.open() && !car.can && car.shielded; }

// A burst comes on whether the game does it within the call or some frames later, and it can burst no longer than that.
void TestBurstsLate() {
  for (const int late : {0, 1, 2, 5, 9, 14}) {
    TyreKeeper keeper;
    FakeCar car;
    car.late = late;
    Ticks(&keeper, &car, {}, true, 20);
    CHECK(keeper.held() && Shut(keeper, car) && !keeper.due());
    CHECK(keeper.Tick({0x11, 0x10}, true, true, car) == Did::Told);
    CHECK(keeper.due());
    CHECK(Ticks(&keeper, &car, {0x11, 0x10}, true, late + 1, Did::Seen) == 1);
    CHECK(car.tyres == (TyresBurst{0x11, 0x10}));
    CHECK(Shut(keeper, car));
    Ticks(&keeper, &car, {0x11, 0x10}, true, 60);
    CHECK(car.bangs == 2 && !keeper.due() && Shut(keeper, car));
  }
}

// One the game never does is told three times, then left; another go when the film sets off, or is back before it.
void TestNeverBursts() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = -1;
  CHECK(Ticks(&keeper, &car, {0x01, 0}, false, 200) == TyreKeeper::kTries);
  CHECK(car.opened == TyreKeeper::kTries && Shut(keeper, car) && !keeper.due());
  car.late = 0;
  CHECK(Ticks(&keeper, &car, {0x01, 0}, false, 50) == 0);
  CHECK(Ticks(&keeper, &car, {0x01, 0}, true, 5) == 1);
  CHECK(car.tyres.flat == 0x01);
}

// In a world that stands it is waited for longer: it may only come with its next step.
void TestStandingWorld() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = 1;
  CHECK(keeper.Tick({0x01, 0}, true, false, car) == Did::Told);
  int told = 0;
  for (int i = 0; i < TyreKeeper::kSeenTicks * TyreKeeper::kStanding - 1; ++i) told += keeper.Tick({0x01, 0}, true, false, car) == Did::Told;
  CHECK(told == 0 && keeper.open());
  car.Passes();
  CHECK(keeper.Tick({0x01, 0}, true, true, car) == Did::Seen && car.bangs == 1);
  // Not without end.
  car.tyres = {};
  car.late = -1;
  keeper.Repaired(car);
  for (int i = 0; i < 200; ++i) keeper.Tick({0x01, 0}, false, false, car);
  CHECK(Shut(keeper, car) && !keeper.due());
}

// The film goes back while a burst is still to come: it never comes.
void TestBackBeforeItCame() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = 4;
  CHECK(Ticks(&keeper, &car, {0x01, 0}, true, 1) == 1);
  Ticks(&keeper, &car, {}, true, 30);
  CHECK(car.bangs == 0 && car.tyres == TyresBurst{} && Shut(keeper, car));
}

// Another tyre that was hit while they could burst is mended.
void TestAnotherHit() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = 3;
  Ticks(&keeper, &car, {0x01, 0}, true, 1);
  car.Do(4, false);
  Ticks(&keeper, &car, {0x01, 0}, true, 10);
  CHECK(car.tyres == (TyresBurst{0x01, 0}) && Shut(keeper, car));
}

// Let go of while one is still to come, it is as it was before.
void TestReleased() {
  for (const bool could : {true, false}) {
    TyreKeeper keeper;
    FakeCar car;
    car.late = 4;
    car.can = could;
    Ticks(&keeper, &car, {0x01, 0}, true, 2);
    CHECK(keeper.open() && car.can && !car.shielded);
    keeper.Release(car);
    CHECK(car.can == could && car.shielded && !keeper.held() && !keeper.open());
    const int calls = car.calls;
    keeper.Release(car);   // nothing to give back
    CHECK(car.calls == calls);
  }
}

// A fault at any of the calls: once it ticks again, and once it is let go of, nothing stays open.
void TestFaults() {
  for (int at = 0; at < 8; ++at) {
    for (const bool go : {false, true}) {
      TyreKeeper keeper;
      FakeCar car;
      car.late = 1;
      car.faults_at = at;
      int faults = 0;
      for (int i = 0; i < 40; ++i) {
        car.Passes();
        try {
          keeper.Tick(i < 5 ? TyresBurst{} : TyresBurst{0x01, 0}, true, true, car);
        } catch (int) {
          ++faults;
          if (go) break;
        }
      }
      CHECK(faults == 1);
      if (!go) CHECK(Shut(keeper, car) && car.tyres.flat == 0x01);
      keeper.Release(car);
      CHECK(car.can && car.shielded);
    }
  }
}

// Flat from the first frame on: the film stands, it waits for the playhead to rest, but not after a repair.
void TestFlatFromTheStart() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = 1;
  CHECK(keeper.due());
  CHECK(Ticks(&keeper, &car, {0x01, 0}, false, TyreKeeper::kRestTicks - 1) == 0 && keeper.due());
  CHECK(Ticks(&keeper, &car, {0x01, 0}, false, 3) == 1);
  CHECK(!keeper.due() && car.tyres.flat == 0x01 && keeper.AnyFlat(0x01) && !keeper.AnyFlat(0x02));
  keeper.Repaired(car);
  car.tyres = {};
  CHECK(Ticks(&keeper, &car, {0x01, 0}, false, 1) == 1);
  Ticks(&keeper, &car, {0x01, 0}, false, 5);
  CHECK(!keeper.due() && car.bangs == 2);
  // Loops with nothing else to repair leave it as it is.
  Ticks(&keeper, &car, {0x01, 0}, true, 300);
  CHECK(car.bangs == 2);
}

// From the rim to flat only: mended, then burst.
void TestOffTheRim() {
  TyreKeeper keeper;
  FakeCar car;
  car.late = 1;
  Ticks(&keeper, &car, {0x01, 0x01}, true, 10);
  CHECK(car.tyres == (TyresBurst{0x01, 0x01}));
  car.tyres = {};
  keeper.LookAgain(car);
  Ticks(&keeper, &car, {0x01, 0x01}, true, 10);
  Ticks(&keeper, &car, {0x01, 0}, true, 10);
  CHECK(car.tyres.flat == 0x01 && Shut(keeper, car));
}

// What broke is told from what was rolled down, or is not there, by what was up when the game last said that nothing is broken.
void TestWhatBroke() {
  WindowLog log;
  log.Add(10.0, true, 0x0F);
  CHECK(log.ToAsk(true) == kEveryWindow && log.broken() == 0 && log.samples().empty());
  log.Add(11.0, true, 0x0D);   // one is rolled down
  CHECK(log.samples().empty());
  log.Add(12.0, false, 0x0C);
  CHECK(log.broken() == 0x01 && log.ToAsk(false) == 0x0C);
  log.Add(12.5, false, 0x0C);
  log.Add(13.0, false, 0x04);
  CHECK(log.broken() == 0x09 && log.samples().size() == 2 && log.samples()[0].seconds == 12.0 && log.samples()[1].seconds == 13.0);
  log.Add(20.0, true, 0x0F);   // made whole in the game
  CHECK(log.broken() == 0 && log.samples().size() == 3);
  log.Add(21.0, false, 0x0E);
  CHECK(log.broken() == 0x01);

  // Broken when it is first seen: which of them is not known, and what breaks later is.
  WindowLog late;
  late.Add(5.0, false, 0x0E);
  CHECK(late.samples().empty());
  late.Add(6.0, false, 0x0C);
  CHECK(late.broken() == 0x02 && late.samples().size() == 1);

  // Watched before: the first look finds it broken, and knows which.
  WindowLog watched;
  watched.Stood(0x0D);
  CHECK(watched.ToAsk(false) == 0x0D);
  watched.Add(7.0, false, 0x0C);
  CHECK(watched.broken() == 0x01);
}

void TestWindowKeys() {
  const std::vector<WindowKey> keys = KeysOfWindows({{12.0, 0x01}, {13.0, 0x09}}, 10.0);
  CHECK(keys == (std::vector<WindowKey>{{2, 0x01}, {3, 0x09}}));
  CHECK(WindowsAt(keys, 0) == 0 && WindowsAt(keys, 1.99f) == 0 && WindowsAt(keys, 2) == 0x01 && WindowsAt(keys, 30) == 0x09);
  CHECK(WindowsAt({}, 5) == 0);
  // Seen to break at that moment alone; not when the film begins with it broken.
  CHECK(WindowsJustBroken(keys, 2.1f) == 0x01 && WindowsJustBroken(keys, 3.1f) == 0x08 && WindowsJustBroken(keys, 4) == 0);
  CHECK(WindowsJustBroken({{0, 0x01}}, 0) == 0 && WindowsJustBroken({{0, 0x01}}, 0.1f) == 0 && WindowsJustBroken({{0.2f, 0x01}}, 0.3f) == 0x01);
  // Broken before the drive begins: from its start.
  CHECK(KeysOfWindows({{12.0, 0x01}, {13.0, 0x09}, {15.0, 0x0B}}, 14.0) == (std::vector<WindowKey>{{0, 0x09}, {1, 0x0B}}));
  CHECK(KeysOfWindows({}, 1.0).empty());

  CHECK(CutWindows(keys, 0, 10) == keys);
  CHECK(CutWindows(keys, 2.5f, 1) == (std::vector<WindowKey>{{0, 0x01}, {0.5f, 0x09}}));
  CHECK(CutWindows(keys, 0, 2.5f) == (std::vector<WindowKey>{{2, 0x01}}));
  CHECK(CutWindows(keys, 0, 1).empty() && CutWindows(keys, 5, 0) == (std::vector<WindowKey>{{0, 0x09}}));

  std::vector<WindowKey> track;
  AddWindows(keys, 1, &track);
  CHECK(track == (std::vector<WindowKey>{{3, 0x01}, {4, 0x09}}));
  // The next drive begins before the last of them: that never comes. What is broken stays so.
  AddWindows({{1, 0x02}}, 3.5f, &track);
  CHECK(track == (std::vector<WindowKey>{{3, 0x01}, {4.5f, 0x03}}));
  AddWindows({}, 4, &track);
  CHECK(track == (std::vector<WindowKey>{{3, 0x01}}));
}

// A car's windows in the game: one it is told to break goes `late` frames after; -1: never. `deaf`: it takes none out.
struct FakeWindows {
  uint16_t up = 0x3F;
  int late = 0;
  bool deaf = false;
  int smashed = 0, taken = 0;
  std::vector<std::pair<int, int>> told;
  int now = 0;
  bool Up(int window) { return (up >> window) & 1; }
  void Smash(int window) {
    ++smashed;
    if (late >= 0) told.push_back({now + late, window});
    Passes(0);
  }
  void TakeOut(int window) {
    ++taken;
    if (late >= 0 && !deaf) told.push_back({now + late, window});
    Passes(0);
  }
  void Passes(int frames = 1) {
    now += frames;
    for (const auto& [at, window] : told) {
      if (at <= now) up = static_cast<uint16_t>(up & ~(1 << window));
    }
  }
};
void Ticks(WindowKeeper* keeper, FakeWindows* car, uint16_t wanted, uint16_t now, int count) {
  for (int i = 0; i < count; ++i) {
    car->Passes();
    keeper->Tick(wanted, now, true, *car);
  }
}

void TestWindowsBreakOnce() {
  for (const int late : {0, 1, 4}) {
    WindowKeeper keeper;
    FakeWindows car;
    car.late = late;
    Ticks(&keeper, &car, 0, 0, 20);
    CHECK(car.smashed + car.taken == 0 && !keeper.any() && !keeper.Due(0));
    CHECK(keeper.Due(0x01));
    Ticks(&keeper, &car, 0x01, 0x01, 30);   // as it plays: once, seen
    CHECK(car.smashed == 1 && car.taken == 0 && car.up == 0x3E && keeper.any() && !keeper.Due(0x01));
    Ticks(&keeper, &car, 0x05, 0, 30);   // the film put later: without
    CHECK(car.smashed == 1 && car.taken == 1 && car.up == 0x3A);
    // Back before the second: to be made whole, and the first is broken again after it.
    CHECK(!keeper.ToMend(0x05) && keeper.ToMend(0x01) && keeper.ToMend(0));
    keeper.Mended();
    car.up = 0x3F;
    car.told.clear();
    CHECK(!keeper.any() && !keeper.ToMend(0) && keeper.Due(0x01));
    Ticks(&keeper, &car, 0x01, 0, 30);
    CHECK(car.smashed == 1 && car.taken == 2 && car.up == 0x3E);
  }
}

void TestWindowsThatDoNotBreak() {
  // Taken out it does nothing: broken instead.
  WindowKeeper keeper;
  FakeWindows car;
  car.deaf = true;
  Ticks(&keeper, &car, 0x02, 0, 60);
  CHECK(car.taken == 1 && car.smashed == 1 && car.up == 0x3D && !keeper.Due(0x02));
  // Never at all: told so many times and left whole, and nothing is to be mended for it.
  WindowKeeper other;
  FakeWindows never;
  never.late = -1;
  Ticks(&other, &never, 0x02, 0x02, 200);
  CHECK(never.taken + never.smashed == WindowKeeper::kTries && !other.Due(0x02) && !other.any() && !other.ToMend(0));
  // None there, rolled down, or a crash of the film's was first: nothing is told, and it is not this one's to mend.
  WindowKeeper none;
  FakeWindows open;
  open.up = 0x3D;
  Ticks(&none, &open, 0x42, 0x42, 10);
  CHECK(open.taken + open.smashed == 0 && !none.any() && !none.ToMend(0) && !none.Due(0x42));
  // Up again and to break later in the film: it is asked for anew.
  Ticks(&none, &open, 0, 0, 2);
  open.up = 0x3F;
  Ticks(&none, &open, 0x02, 0x02, 10);
  CHECK(open.smashed == 1 && open.up == 0x3D);
  // While the world stands it has longer.
  WindowKeeper stands;
  FakeWindows slow;
  slow.late = -1;
  for (int i = 0; i < WindowKeeper::kSeenTicks * WindowKeeper::kStanding; ++i) stands.Tick(0x01, 0, false, slow);
  CHECK(slow.taken + slow.smashed == 1);
}

}  // namespace

int main() {
  TestWheels();
  TestSound();
  TestLog();
  TestKeys();
  TestAt();
  TestCut();
  TestAdd();
  TestOrders();
  TestMendsBeforeTheDamage();
  TestLoop();
  TestWash();
  TestAsFound();
  TestEdges();
  TestHitUnderTheRepair();
  TestBackUnderTheRepair();
  TestPutOff();
  TestJustBeforeTheJump();
  TestWhatIsWhole();
  TestAnotherRecordingsDamage();
  TestItCameWithItsDamage();
  TestOwnBurst();
  TestStaysWhileTheFilmIsAway();
  TestDentedByHand();
  TestDentedWhileLent();
  TestAwayUnderTheRepair();
  TestBurstsLate();
  TestNeverBursts();
  TestStandingWorld();
  TestBackBeforeItCame();
  TestAnotherHit();
  TestReleased();
  TestFaults();
  TestFlatFromTheStart();
  TestOffTheRim();
  TestWhatBroke();
  TestWindowKeys();
  TestWindowsBreakOnce();
  TestWindowsThatDoNotBreak();
  return test::Finish("vehicle_damage");
}
