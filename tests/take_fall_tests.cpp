#include <algorithm>
#include <cmath>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/take_fall.h"
#include "core/trim.h"
#include "core/walk_plan.h"

using namespace gta6d;

// Who fell in a take and who only sat down or went down a step: core/take_fall.h.

namespace {

bool Near(double a, double b, double within) { return std::fabs(a - b) <= within; }

// A take along +x at a metre a second while its feet are at the height they start at, then as slow as given; `heights`:
// seconds and the feet's height, straight from one to the next.
struct Height {
  double at;
  double feet;
};
Walk TakeOver(const std::vector<Height>& heights, double creeps = 0) {
  Walk walk;
  walk.name = "Recording 1";
  double x = 0;
  size_t k = 0;
  const double lasts = heights.back().at;
  for (int i = 0; i / 20.0 <= lasts + 1e-9; ++i) {
    const double t = i / 20.0;
    while (k + 2 < heights.size() && heights[k + 1].at <= t) ++k;
    const Height& a = heights[k];
    const Height& b = heights[k + 1];
    BodyKey key;
    key.seconds = static_cast<float>(t);
    key.place[1] = static_cast<float>(a.feet + (b.feet - a.feet) * std::clamp((t - a.at) / (b.at - a.at), 0.0, 1.0));
    x += (key.place[1] > heights.front().feet - 0.2 ? 1.0 : creeps) / 20.0;
    key.place[0] = static_cast<float>(x);
    walk.take.push_back(key);
  }
  return walk;
}

void TestAFallIsTold() {
  // Walks, falls within a second, crawls a little up and down, and is still there at the end.
  const std::vector<TakeFall> falls = FallsOf(TakeOver({{0, 2}, {5, 2}, {5.9, 1.18}, {8, 1.22}, {12, 1.15}}, 0.3));
  CHECK(falls.size() == 1);
  if (falls.size() != 1) return;
  CHECK(Near(falls[0].from, 5.4, 0.15) && Near(falls[0].lands, 5.8, 0.21) && falls[0].until > 1000);
  CHECK(Near(falls[0].under, 0.8, 0.1));
  CHECK(FallAt(falls, 5.2) == nullptr && FallAt(falls, 5.6) && FallAt(falls, 12) && FallAt(falls, 500));
  // The take is over as they come to lie.
  CHECK(FallsOf(TakeOver({{0, 1.83}, {4, 1.83}, {4.9, 1.0}, {5, 1.01}})).size() == 1);
}

void TestWhoGetsUpStandsAgain() {
  const std::vector<TakeFall> falls = FallsOf(TakeOver({{0, 0}, {3, 0}, {3.8, -0.8}, {7, -0.8}, {8.5, 0}, {12, 0}, {12.7, -0.85}, {15, -0.85}}));
  CHECK(falls.size() == 2);
  if (falls.size() != 2) return;
  CHECK(Near(falls[0].until, 7.9, 0.2) && Near(falls[1].lands, 12.6, 0.21) && falls[1].until > 1000);
  CHECK(FallAt(falls, 10) == nullptr);
}

void TestWhoDidNotFallIsLeftAlone() {
  CHECK(FallsOf(TakeOver({{0, 0}, {10, 0}})).empty());
  CHECK(FallsOf(TakeOver({{0, 0}, {5, 0}, {6, -0.5}, {12, -0.5}})).empty());             // onto a bench
  CHECK(FallsOf(TakeOver({{0, 0}, {5, 0}, {7.3, -0.8}, {12, -0.8}})).empty());           // down on the ground, as one sits down
  CHECK(FallsOf(TakeOver({{0, -0.8}, {12, -0.8}})).empty());                             // sat or lay there all along: nobody knows
  CHECK(FallsOf(TakeOver({{0, 5}, {3, 5}, {4, 1}, {9, 1}})).empty());                    // off a roof
  CHECK(FallsOf(TakeOver({{0, 3}, {2, 3}, {12, -3}, {15, -3}}, 1)).empty());             // down the stairs
  CHECK(FallsOf(TakeOver({{0, 0}, {3, 0}, {3.4, -0.8}, {3.8, 0}, {9, 0}})).empty());     // up again at once
  CHECK(FallsOf(TakeOver({{0, 2.6}, {1, 2.6}, {1.6, 1.7}, {12, 1.6}}, 3.4)).empty());       // down a step and on at a run
  CHECK(FallsOf(Walk{}).empty());
}

// One who crawls is put anew twice a second, in the same places whichever way the playhead comes.
void TestWhoCrawlsGoesInSteps() {
  TakeFall fall;
  fall.lands = 5.8;
  CHECK(LiesWhere(fall, 5.5) == 5.8 && LiesWhere(fall, 6.2) == 5.8 && Near(LiesWhere(fall, 6.9), 6.8, 1e-9));
}

// What is left of a take that is cut has the same fall at the same moments.
void TestACutKeepsTheFall() {
  Shot whole;
  whole.length = 900;
  Item actor;
  actor.id = 2;
  actor.kind = ItemKind::Actor;
  actor.name = "Actor";
  actor.marked = true;
  actor.walks.push_back(TakeOver({{0, 2}, {5, 2}, {5.8, 1.2}, {9, 1.2}, {10, 2}, {14, 2}}, 0.2));
  whole.items.push_back(actor);
  const std::vector<TakeFall> falls = FallsOf(actor.walks[0]);
  CHECK(falls.size() == 1);
  for (const int first : {60, 290, 306, 315, 330, 345, 360, 480, 530, 580, 610, 700}) {
    Shot cut = whole;
    CHECK(TrimShot(&cut, first, 899, 60, MeasuredGaits()));
    // As it is read again from a file.
    Film film(GameFilm()), read;
    film.shots.assign(1, cut);
    std::string error;
    CHECK(FilmFromText(FilmToText(film), &read, &error));
    const std::vector<TakeFall> left = FallsOf(read.shots[0].items[0].walks[0]);
    int off = 0;
    for (int frame = 0; first + frame < 840; frame += 3) {
      const double at = (first + frame) / 60.0;
      if (falls.empty() || Near(at, falls[0].from, 0.11) || Near(at, falls[0].until, 0.11)) continue;
      if ((FallAt(falls, at) != nullptr) != (FallAt(left, frame / 60.0) != nullptr)) ++off;
    }
    CHECK(off == 0);
    if (off > 0) std::printf("  cut from %d: %d frames\n", first, off);
    if (!left.empty() && !falls.empty()) CHECK(Near(left[0].under, falls[0].under, 0.05));
  }
  Film film(GameFilm());
  film.shots.assign(1, whole);
  CHECK(FilmToText(film).find("under\":") == std::string::npos);
}

// Hurt and still down where their take ends, they lie on after it, in a film cut there too; up again, or somebody who
// passed by, not.
void TestWhoIsHurtLiesOnInACutFilm() {
  for (const bool up : {false, true}) {
    for (const bool passing : {false, true}) {
      Shot whole;
      whole.length = 900;
      Item actor;
      actor.id = 2;
      actor.kind = ItemKind::Actor;
      actor.name = "Actor";
      actor.marked = true;
      actor.passing = passing;
      actor.position[1] = 10;
      actor.walks.push_back(up ? TakeOver({{0, 10}, {2, 10}, {2.8, 9.2}, {4, 9.2}, {5, 10}, {6, 10}}) : TakeOver({{0, 10}, {4, 10}, {4.8, 9.2}, {6, 9.2}}));
      actor.walks[0].body.file = "Recording 1.g6b";
      whole.items.push_back(actor);
      for (const int first : {340, 360, 380, 700}) {
        Shot cut = whole;
        CHECK(TrimShot(&cut, first, 899, 60, MeasuredGaits()));
        if (passing) {
          CHECK(cut.items.empty() == (first >= 360));
          continue;
        }
        CHECK(cut.items.size() == 1);
        const Item& they = cut.items[0];
        CHECK(Near(they.position[1], up ? 10 : 9.2, 0.01));
        const bool lies = !they.walks.empty() && FallAt(FallsOf(they.walks[0]), TakeSeconds(they.walks[0].take));
        CHECK(lies == !up);
        CHECK(they.walks.empty() || Near(UnderAt(they.walks[0], TakeSeconds(they.walks[0].take)), up ? 0 : 0.8, 0.05));
        // Their movement is kept, for them to lie as they lay (core/body_play.h BodySpan::lies).
        CHECK(first < 360 || they.walks.empty() || (they.walks[0].body.has() && Near(they.walks[0].body.meets, 6, 0.01)));
      }
    }
  }
}

}  // namespace

int main() {
  TestAFallIsTold();
  TestWhoGetsUpStandsAgain();
  TestWhoDidNotFallIsLeftAlone();
  TestWhoCrawlsGoesInSteps();
  TestACutKeepsTheFall();
  TestWhoIsHurtLiesOnInACutFilm();
  return test::Finish("take_fall_tests");
}
