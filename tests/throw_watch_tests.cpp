// A thrown weapon followed in a recording and thrown again by the film (core/throw_watch.h).

#include <cmath>

#include "check.h"
#include "core/throw_watch.h"

using namespace gta6d;

namespace {

constexpr double kTick = 1.0 / 60;
constexpr int kFire = 3;

ThrowWatch::Blast Fire(double seconds, float x) {
  ThrowWatch::Blast blast;
  blast.seconds = seconds;
  blast.at[0] = x;
  blast.kind = kFire;
  return blast;
}

// Thrown at 10 s it flies 12 m a second along x for `flies` seconds, coming into the air after `comes`; then an explosion is
// there for `burns` seconds. `ticks` looks.
ThrowWatch Followed(double comes, double flies, double burns, int ticks) {
  ThrowWatch watch(10);
  for (int i = 0; i < ticks; ++i) {
    const double t = i * kTick;
    const bool there = t >= comes && t < comes + flies;
    const float at[3] = {static_cast<float>((t - comes) * 12), 1, 2};
    const bool blast = t >= comes + flies && t < comes + flies + burns;
    const ThrowWatch::Blast fire = Fire(10 + t, 18.2f);
    watch.Look(10 + t, there ? at : nullptr, blast ? &fire : nullptr);
  }
  return watch;
}

// Fails if the place, the moment or the kind of the explosion is another than it was.
void WhereItWentOffIsKept() {
  const ThrowWatch watch = Followed(0.1, 1.5, 0.3, 200);
  CHECK(watch.over() && watch.seen() && watch.landed().known());
  CHECK(std::fabs(watch.landed().after - 1.6f) < 0.03f && watch.landed().at[0] == 18.2f && watch.landed().at[2] == 0);
  CHECK(watch.landed().blast == kFire);
  // Gone without one that was seen: the place is known, the explosion is not.
  const ThrowWatch unseen = Followed(0.1, 1.5, 0, 400);
  CHECK(std::fabs(unseen.landed().at[0] - 18) < 0.3f && unseen.landed().at[2] == 2);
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

// The game loses sight of one long before its fuse has burnt down (seen on 2026-12-28: after 1.4 to 2.2 s of about 4).
void OneLostEarlyIsLookedForOn() {
  ThrowWatch watch(0);
  const float at[3] = {9, 0, 0};
  double t = 0;
  for (; t < 1.4; t += kTick) watch.Look(t, at, nullptr);
  for (; t < 3.9; t += kTick) watch.Look(t, nullptr, nullptr);
  CHECK(!watch.over() && watch.gone() && watch.last() && watch.last()[0] == 9);
  const ThrowWatch::Blast fire = Fire(3.88, 11);
  watch.Look(t, nullptr, &fire);
  CHECK(watch.over() && watch.landed().blast == kFire && std::fabs(watch.landed().after - 3.88f) < 0.001f && watch.landed().at[0] == 11);
}

// It flies, and then it lies there, where the game keeps it for a while after it went off.
void OneThatLiesIsKnown() {
  ThrowWatch watch(0);
  double t = 0;
  float at[3] = {};
  for (int i = 0; i < 30; ++i, t += kTick) {
    at[0] = static_cast<float>(i) * 0.3f;
    watch.Look(t, at, nullptr);
    CHECK(!watch.lies() && !watch.gone());
  }
  for (int i = 0; i < 60; ++i, t += kTick) watch.Look(t, at, nullptr);
  CHECK(!watch.over() && watch.lies());
  const ThrowWatch::Blast fire = Fire(t, at[0]);
  watch.Look(t, nullptr, &fire);
  CHECK(watch.over() && watch.landed().blast == kFire && std::fabs(watch.landed().after - 1.5f) < 0.03f && watch.landed().at[0] == at[0]);
  // A bomb nobody sets off is let go of in the end.
  ThrowWatch bomb(0);
  for (int i = 0; i < 40; ++i) bomb.Look(i, at, nullptr);
  CHECK(bomb.over() && !bomb.landed().known());
}

// A look may miss it for a tick.
void AMissedLookIsNotTheEnd() {
  ThrowWatch watch(0);
  const float at[3] = {1, 2, 3}, on[3] = {2, 2, 3};
  watch.Look(0.1, at, nullptr);
  watch.Look(0.12, nullptr, nullptr);
  CHECK(watch.gone());
  watch.Look(0.14, on, nullptr);
  CHECK(!watch.gone());
  watch.Look(0.8, nullptr, nullptr);
  CHECK(!watch.over());
  const ThrowWatch::Blast fire = Fire(0.8, 2);
  watch.Look(0.82, nullptr, &fire);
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
// explosion of its own then, or `later` after, or not.
struct Set {
  int times = 0;
  double at = -1;
  bool by_itself = false;
};
Set Played(const Landed& landed, double comes, double goes, bool blast, double later = 0) {
  ThrowPlayed played(landed);
  Set set;
  for (int i = 1; i < 2400; ++i) {
    const double t = i * kTick;
    if (!played.Look(t, t >= comes && t < goes, blast && t >= goes + later && t < goes + later + 0.5)) continue;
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
    const Set comes_after = Played(Recorded(2, kFire), 0.1, goes, true, 3 * kTick);   // the game's list has it a moment after it is gone
    CHECK(comes_after.times == 0 && comes_after.by_itself);
  }
  const Set none = Played(Recorded(2, kFire), 100, 101, false);   // the game threw nothing
  CHECK(none.times == 1 && std::fabs(none.at - 2) < 0.02 && !none.by_itself);
  const Set gone = Played(Recorded(2, kFire), 0.1, 1, false);     // it went without one
  CHECK(gone.times == 1 && std::fabs(gone.at - 2 - kLostMayBeLate) < 0.02);
  const Set lies = Played(Recorded(2, kFire), 0.1, 100, false);   // and one that sticks and waits
  CHECK(lies.times == 1 && std::fabs(lies.at - 2 - kBlastMayBeLate) < 0.02);
}

// The game loses sight of one a while before its fuse has burnt down: its own explosion is waited for, before the recorded moment and
// a little after it.
void OneLostFromSightGoesOffOnce() {
  for (const double own : {2.4, 2.47, 2.55, 2.9}) {
    const Set lost = Played(Recorded(3.88f, kFire), 0.1, 1.4, true, own);
    CHECK(lost.times == 0 && lost.by_itself);
  }
  const Set never = Played(Recorded(3.88f, kFire), 0.1, 1.4, false);
  CHECK(never.times == 1 && std::fabs(never.at - 3.88 - kLostMayBeLate) < 0.02);
  // One that was there up to its moment is not waited for longer than it takes the game to say so.
  const Set there = Played(Recorded(2, kFire), 0.1, 1.95, false);
  CHECK(there.times == 1 && there.at < 2.13);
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
  OneLostEarlyIsLookedForOn();
  OneThatLiesIsKnown();
  AMissedLookIsNotTheEnd();
  ThereIsOneExplosion();
  OneLostFromSightGoesOffOnce();
  NothingIsSetThatIsNotKnown();
  AnothersExplosionIsNotIts();
  ItIsThrownWhereItLanded();
  return test::Finish("throw_watch_tests");
}
