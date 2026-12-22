// Who only stands, by the film's time (core/standing.h): the same second of a film shows the same moment of the same clip,
// however the frames came.
//
// The limits: a sixtieth of a second of the clip while the film plays, at any frame rate and after a hitch of any length, and
// a thousandth in a video's pictures.

#include "core/standing.h"

#include <cmath>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/game_performances.h"

using namespace gta6d;

namespace {

constexpr double kMostPlayed = 1.0 / 60;
constexpr double kMostPictured = 0.001;

void TestEachHasItsWay() {
  std::set<std::string> dicts;
  for (const bool male : {true, false}) {
    for (int actor = 0; actor < 3; ++actor) {
      const StandingWay* way = StandingWayFor(male, "", actor);
      CHECK(way && way->clips.size() == 5);
      if (!way) return;
      for (const StandingClip& clip : way->clips) {
        // A man's clips on a man, and none so short that the way would jump from one to the next.
        CHECK((std::string(clip.dict).find("@female_") == std::string::npos) == male);
        CHECK(clip.seconds() > 3 && clip.seconds() < 12);
        dicts.insert(clip.dict);
      }
      CHECK(way == StandingWayFor(male, "", actor + 3));   // the same actor's always the same
    }
    for (const char* kind : {"pistol", "revolver", "smg", "rifle", "sniper", "shotgun"}) {
      const StandingWay* way = StandingWayFor(male, kind, 7);
      CHECK(way && way->clips.size() == 1 && std::string(way->clips[0].dict).find("@armed@") != std::string::npos);
    }
    for (const char* kind : {"melee", "thrown", "heavy", "other"}) CHECK(StandingWayFor(male, kind, 7) == nullptr);
  }
  CHECK(dicts.size() == 18);
}

void TestItGoesThroughTheWay() {
  const StandingWay& way = *StandingWayFor(true, "", 4);
  const double round = way.seconds();
  double before = -1;
  size_t part = 99, changes = 0;
  for (int i = 0; i <= 6000; ++i) {
    const double at = i * round / 6000;
    const StandingMoment moment = StandingAt(way, 4, at);
    CHECK(moment.clip == &way.clips[moment.part] && moment.phase >= 0 && moment.phase < 1);
    // On by as much of the clip as the film went on, and from its end into the next one's beginning.
    if (moment.part == part) CHECK(std::fabs((moment.phase - before) * moment.clip->seconds() - round / 6000) < 1e-3);
    else ++changes;
    part = moment.part;
    before = moment.phase;
  }
  CHECK(changes == 6);   // the first moment, and five goings-over
  const StandingMoment now = StandingAt(way, 4, 12.5), later = StandingAt(way, 4, 12.5 + 3 * round);
  CHECK(now.part == later.part && std::fabs(now.phase - later.phase) < 1e-6);
  CHECK(StandingAt(way, 4, -1).clip == StandingAt(way, 4, 0).clip);
  CHECK(StandingAt(StandingWay{}, 4, 1).clip == nullptr);
}

void TestACrowdIsNotInStep() {
  // Of twelve people in a film no two who stand the same way are within half a second of each other.
  for (int a = 1; a <= 12; ++a) {
    for (int b = a + 3; b <= 12; b += 3) {
      const StandingWay& way = *StandingWayFor(false, "", a);
      const auto into = [&](int actor) {
        const StandingMoment moment = StandingAt(way, actor, 0);
        double at = moment.phase * moment.clip->seconds();
        for (size_t i = 0; i < moment.part; ++i) at += way.clips[i].seconds();
        return at;
      };
      const double apart = std::fabs(into(a) - into(b));
      CHECK(std::min(apart, way.seconds() - apart) > 0.5);
    }
  }
}

void TestBackOntoTheMark() {
  CHECK(StandingLeft(0) == 1 && StandingLeft(kStandingBlend) == 0 && StandingLeft(1e6) == 0 && StandingLeft(-0.1) == 0);
  // No faster than twice the way in the time it takes, and never back.
  for (double at = 0; at < kStandingBlend; at += 0.01) {
    const float on = StandingLeft(at) - StandingLeft(at + 0.01);
    CHECK(on >= 0 && on < 2 * 0.01 / kStandingBlend);
  }
}

// A film played in frames of these seconds, as the director's tick does it: the clip told where it is not at the film's
// moment, played on by the game with the world's time, which counts a fifteenth of a second of a frame at most. How far off
// it is at the most, in seconds of the clip, as each picture is made.
double Played(const std::vector<double>& frames, double film_per_world, float tolerance, int actor, int* tells) {
  const StandingWay& way = *StandingWayFor(true, "", actor);
  PerformanceTell told;
  double world_ms = 0, film = 0, most = 0;
  *tells = 0;
  for (const double frame : frames) {
    const double step = std::min(frame, 1.0 / 15);
    world_ms += step * 1000;
    film += step * film_per_world;
    const StandingMoment moment = StandingAt(way, actor, film);
    const float seconds = static_cast<float>(moment.clip->seconds());
    PerformanceTell want;
    want.path = moment.clip->dict;
    want.clip_start = -3;
    want.phase = moment.phase;
    want.rate = static_cast<float>(film_per_world);
    want.world_ms = world_ms;
    if (TellAgain(told, want, seconds, true, tolerance)) {
      told = want;
      ++*tells;
    }
    double off = std::fabs(TellPhaseAt(told, world_ms, seconds, true) - moment.phase);
    most = std::max(most, std::min(off, 1.0 - off) * seconds);
  }
  return most;
}

void TestAnyFrameRate() {
  std::vector<std::vector<double>> kinds;
  for (const double fps : {60.0, 30.0, 20.0, 10.0}) kinds.push_back(std::vector<double>(static_cast<size_t>(120 * fps), 1 / fps));
  for (const double hitch : {0.1, 0.5, 2.0}) {
    std::vector<double> one(3600, 1.0 / 30);
    for (const size_t at : {100, 777, 2000}) one[at] = hitch;
    kinds.push_back(one);
  }
  std::vector<double> rough;
  for (int i = 0; i < 3000; ++i) rough.push_back(0.017 + 0.103 * std::fabs(std::sin(i * 12.9898)));
  kinds.push_back(rough);
  for (const auto& frames : kinds) {
    for (const double speed : {1.0, 0.25, 2.0}) {
      int tells = 0;
      CHECK(Played(frames, speed, kPerformanceTolerance, 5, &tells) <= kMostPlayed);
      // Told at its start and where it goes over into the next clip, not over and over.
      double film = 0;
      for (const double frame : frames) film += std::min(frame, 1.0 / 15) * speed;
      const StandingWay& way = *StandingWayFor(true, "", 5);
      CHECK(tells <= 2 + 4 * (1 + static_cast<int>(film / way.seconds())));
      CHECK(Played(frames, speed, kPictureTolerance, 5, &tells) <= kMostPictured);
    }
  }
}

}  // namespace

int main() {
  TestEachHasItsWay();
  TestItGoesThroughTheWay();
  TestACrowdIsNotInStep();
  TestBackOntoTheMark();
  TestAnyFrameRate();
  return test::Finish("standing_tests");
}
