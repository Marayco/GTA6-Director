// A thrown weapon followed in a recording and thrown again by the film (core/throw_watch.h).

#include <cmath>

#include "check.h"
#include "core/throw_watch.h"

using namespace gta6d;

namespace {

constexpr double kTick = 1.0 / 60;
constexpr int kFire = 3;

// Thrown at 10 s it flies 12 m a second along x for `flies` seconds, coming into the air after `comes`; then an explosion is
// there for `burns` seconds. `ticks` looks.
ThrowWatch Followed(double comes, double flies, double burns, int ticks) {
  ThrowWatch watch(10);
  for (int i = 0; i < ticks; ++i) {
    const double t = i * kTick;
    const bool there = t >= comes && t < comes + flies;
    const float at[3] = {static_cast<float>((t - comes) * 12), 1, 2};
    const bool blast = t >= comes + flies && t < comes + flies + burns;
    watch.Look(10 + t, there ? at : nullptr, blast ? kFire : kNoBlast);
  }
  return watch;
}

// Fails if the place, the moment or the kind of the explosion is another than it was.
void WhereItWentOffIsKept() {
  const ThrowWatch watch = Followed(0.1, 1.5, 0.3, 200);
  CHECK(watch.over() && watch.seen() && watch.landed().known());
  CHECK(std::fabs(watch.landed().after - 1.6f) < 0.03f && std::fabs(watch.landed().at[0] - 18) < 0.3f && watch.landed().at[2] == 2);
  CHECK(watch.landed().blast == kFire);
  // Gone without one that was seen: the place is known, the explosion is not.
  const ThrowWatch unseen = Followed(0.1, 1.5, 0, 200);
  CHECK(unseen.over() && unseen.landed().known() && unseen.landed().blast == kNoBlast);
  CHECK(std::fabs(unseen.landed().after - 1.6f) < 0.03f);
}

void OneNeverSeenHasNoPlace() {
  CHECK(!Followed(100, 1, 0, 60).over());
  const ThrowWatch watch = Followed(100, 1, 0, 300);
  CHECK(watch.over() && !watch.seen() && !watch.landed().known());
  // Nor has one the recording ended with in the air.
  CHECK(!Followed(0, 5, 0, 60).landed().known());
}

// It flies past somebody else's explosion, and goes off lying there, where the game keeps it for a while.
void OnlyItsOwnExplosionCounts() {
  ThrowWatch watch(0);
  double t = 0;
  float at[3] = {};
  for (int i = 0; i < 30; ++i, t += kTick) {
    at[0] = static_cast<float>(i) * 0.3f;
    watch.Look(t, at, i > 10 && i < 20 ? kFire + 1 : kNoBlast);
  }
  CHECK(!watch.over());
  for (int i = 0; i < 60; ++i, t += kTick) watch.Look(t, at, kNoBlast);
  CHECK(!watch.over());
  watch.Look(t, at, kFire);
  CHECK(watch.over() && watch.landed().blast == kFire && std::fabs(watch.landed().after - 1.5f) < 0.03f && watch.landed().at[0] == at[0]);
  // A bomb nobody sets off is let go of in the end.
  ThrowWatch bomb(0);
  for (int i = 0; i < 40; ++i) bomb.Look(i, at, kNoBlast);
  CHECK(bomb.over() && !bomb.landed().known());
}

// A look may miss it for a tick.
void AMissedLookIsNotTheEnd() {
  ThrowWatch watch(0);
  const float at[3] = {1, 2, 3}, on[3] = {2, 2, 3};
  watch.Look(0.1, at, kNoBlast);
  watch.Look(0.12, nullptr, kNoBlast);
  watch.Look(0.14, on, kNoBlast);
  watch.Look(0.8, nullptr, kNoBlast);
  CHECK(!watch.over());
  watch.Look(0.82, nullptr, kFire);
  CHECK(watch.over() && watch.landed().at[0] == 2 && std::fabs(watch.landed().after - 0.8f) < 0.001f);
}

Landed Recorded(float after, int blast) {
  Landed landed;
  landed.at[0] = 5;
  landed.after = after;
  landed.blast = blast;
  return landed;
}

// How many explosions are set, and when the first was, for one that is in the air from `comes` until `goes` and has an
// explosion of its own then, or not.
struct Set {
  int times = 0;
  double at = -1;
  bool by_itself = false;
};
Set Played(const Landed& landed, double comes, double goes, bool blast) {
  ThrowPlayed played(landed);
  Set set;
  for (int i = 1; i < 2400; ++i) {
    const double t = i * kTick;
    if (!played.Look(t, t >= comes && t < goes, blast && t >= goes && t < goes + 0.5)) continue;
    if (set.times++ == 0) set.at = t;
  }
  set.by_itself = played.went_off();
  CHECK(played.over());
  return set;
}

// Fails if there are two explosions, or none.
void ThereIsOneExplosion() {
  for (const double goes : {0.5, 1.99, 2.0, 2.5, 3.4}) {
    const Set own = Played(Recorded(2, kFire), 0.1, goes, true);
    CHECK(own.times == 0 && own.by_itself);
  }
  const Set none = Played(Recorded(2, kFire), 100, 101, false);   // the game threw nothing
  CHECK(none.times == 1 && std::fabs(none.at - 2) < 0.02 && !none.by_itself);
  const Set gone = Played(Recorded(2, kFire), 0.1, 1, false);     // it went without one
  CHECK(gone.times == 1 && std::fabs(gone.at - 2) < 0.02);
  const Set lies = Played(Recorded(2, kFire), 0.1, 100, false);   // and one that sticks and waits
  CHECK(lies.times == 1 && std::fabs(lies.at - 2 - kBlastMayBeLate) < 0.02);
}

// Of a film from before it was kept, and where the recorder did not see which it was, none is set.
void NothingIsSetThatIsNotKnown() {
  CHECK(Played(Landed{}, 0.1, 2, false).times == 0 && Played(Landed{}, 100, 101, false).times == 0);
  CHECK(Played(Recorded(2, kNoBlast), 100, 101, false).times == 0);
  CHECK(Played(Landed{}, 0.1, 2, true).by_itself);
}

// Another's explosion beside it while nothing of its own was in the air does not take its place.
void AnothersExplosionIsNotIts() {
  ThrowPlayed played(Recorded(1, kFire));
  CHECK(!played.Look(0.5, false, true) && !played.over());
  CHECK(played.Look(1.0, false, true) && played.over() && !played.went_off());
  CHECK(!played.Look(1.1, false, false));
}

void ItIsThrownWhereItLanded() {
  const float far_aim[3] = {60, 0, 0}, near_aim[3] = {7, 0, 0};
  float to[3];
  CHECK(ThrownTo(Recorded(2, kFire), far_aim, to) && to[0] == 5);
  CHECK(!ThrownTo(Recorded(2, kFire), near_aim, to) && to[0] == 7);
  CHECK(!ThrownTo(Landed{}, far_aim, to) && to[0] == 60);
}

}  // namespace

int main() {
  WhereItWentOffIsKept();
  OneNeverSeenHasNoPlace();
  OnlyItsOwnExplosionCounts();
  AMissedLookIsNotTheEnd();
  ThereIsOneExplosion();
  NothingIsSetThatIsNotKnown();
  AnothersExplosionIsNotIts();
  ItIsThrownWhereItLanded();
  return test::Finish("throw_watch_tests");
}
