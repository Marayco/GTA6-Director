#include "core/vehicle_damage.h"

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
  watch.Mended();
  CHECK(watch.Tick(0, false) == Do::Nothing);
  // What it had before its recording was put back on: that is how it is whole.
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
  watch.Mended();
  watch.Looked({0.2f, 0.1f, true});   // still being repaired
  watch.Looked({});
  CHECK(watch.came() < 0);
  watch.Looked({0, 0, true});
  CHECK(watch.came() >= 0);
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
  return test::Finish("vehicle_damage");
}
