#include "core/fall_rest.h"
#include "core/lies_still.h"

#include "check.h"

using namespace gta6d;

namespace {

struct Body { float hips[3], head[3]; };
Body Stands() { return {{0, 0.95f, 0}, {0, 1.65f, 0}}; }
Body Lies(float height) { return {{0.4f, height, 0}, {1.0f, height + 0.05f, 0}}; }
Body Between(const Body& a, const Body& b, float part) {
  Body out;
  for (int i = 0; i < 3; ++i) {
    out.hips[i] = a.hips[i] + (b.hips[i] - a.hips[i]) * part;
    out.head[i] = a.head[i] + (b.head[i] - a.head[i]) * part;
  }
  return out;
}

// Stands for `waits` seconds, falls for one onto `ends`, and lies. When it is at rest; -1 for never within ten seconds.
double RestsAt(FallRest* rest, double waits, const Body& ends) {
  for (int i = 0; i < 300; ++i) {
    const double now = i / 30.0;
    const float part = static_cast<float>(now < waits ? 0.0 : now > waits + 1 ? 1.0 : now - waits);
    const Body body = Between(Stands(), ends, part);
    if (rest->Add(now, body.hips, body.head)) return now;
  }
  return -1;
}

// The game has them fall late. Fails if one who still stands counts as lying.
void OneWhoStillStandsDoesNotLie() {
  FallRest late;
  const double at = RestsAt(&late, 2.0, Lies(0.15f));
  CHECK(at > 3.4 && at < 3.7);
  CHECK(late.began() > 1.9 && late.began() < 2.2);   // the two seconds they stood are no part of the fall
}

void OneWhoFallsAtOnceLiesAsSoonAsBefore() {
  FallRest rest;
  const double at = RestsAt(&rest, 0.0, Lies(0.15f));
  CHECK(at > 1.4 && at < 1.7);
  CHECK(rest.began() < 0.1);
}

// Onto a car's roof the hips hardly come down: the head does.
void OneWhoFallsOntoSomethingHighLies() {
  FallRest rest;
  CHECK(RestsAt(&rest, 0.5, Lies(1.2f)) > 0);
}

void OneWhoLayAlreadyNeedsNoFall() {
  FallRest rest;
  double at = -1;
  const Body body = Lies(0.15f);
  for (int i = 0; i < 90 && at < 0; ++i) {
    if (rest.Add(i / 30.0, body.hips, body.head)) at = i / 30.0;
  }
  CHECK(at >= FallRest::kAtLeast && at < 1.1);
  CHECK(rest.began() == 0);
}

void OneWhoNeverFallsNeverLies() {
  FallRest rest;
  CHECK(RestsAt(&rest, 100, Lies(0.15f)) < 0);
}

// How somebody dead lies is said once they are still, and once only; the ease of a pose is no moving, a fall is.
void WhoLiesStillIsSaidOnce() {
  LiesStill lies;
  int said = 0;
  double at = -1;
  for (int i = 0; i < 600; ++i) {
    const double now = 100 + i / 60.0;
    const float down = static_cast<float>(std::min(1.0, i / 90.0));   // falls for a second and a half
    const float hips[3] = {4, 1.0f - 0.8f * down + 0.004f * static_cast<float>(i % 2), -7};
    if (!lies.Add(now, hips)) continue;
    ++said;
    at = now - 100;
  }
  CHECK(said == 1 && lies.said() && at > 1.4 + LiesStill::kFor && at < 1.7 + LiesStill::kFor);
  // Who is brought to and fro never lies still.
  LiesStill sways;
  for (int i = 0; i < 600; ++i) {
    const float hips[3] = {4 + 0.05f * static_cast<float>(i / 30 % 2), 0.2f, -7};
    CHECK(!sways.Add(i / 60.0, hips));
  }
}

}  // namespace

int main() {
  OneWhoStillStandsDoesNotLie();
  OneWhoFallsAtOnceLiesAsSoonAsBefore();
  OneWhoFallsOntoSomethingHighLies();
  OneWhoLayAlreadyNeedsNoFall();
  OneWhoNeverFallsNeverLies();
  WhoLiesStillIsSaidOnce();
  return test::Finish("fall_rest_tests");
}
