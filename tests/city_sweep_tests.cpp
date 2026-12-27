#include "core/city_sweep.h"

#include <cmath>
#include <map>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// A street of people as the game's lists have them: each has the sixteen nearest, hidden or not.
struct Street {
  struct One {
    float x = 0, z = 0;
    bool hidden = false;
  };
  std::vector<One> people;

  explicit Street(int count) {
    uint32_t seed = 7;
    const auto next = [&] { return static_cast<float>((seed = seed * 1664525u + 1013904223u) >> 16) / 65536.0f; };
    for (int i = 0; i < count; ++i) people.push_back({next() * 200 - 100, next() * 60 - 30, false});
  }
  float Away(size_t who, float x, float z) const { return std::hypot(people[who].x - x, people[who].z - z); }
  std::vector<size_t> Nearest(float x, float z) const {
    std::vector<size_t> all;
    for (size_t i = 0; i < people.size(); ++i) all.push_back(i);
    std::sort(all.begin(), all.end(), [&](size_t a, size_t b) { return Away(a, x, z) < Away(b, x, z); });
    all.resize(std::min<size_t>(all.size(), 16));
    return all;
  }
  int Seen() const {
    int seen = 0;
    for (const One& one : people) seen += one.hidden ? 0 : 1;
    return seen;
  }
};

constexpr CityKey kPlayer{1, 0};
CityKey KeyOf(size_t who) { return {who + 100, 0}; }

// One whole sweep through the lists; with `hides` everybody found is hidden. How many were found.
size_t Sweep(Street* street, bool hides) {
  CityRound round;
  round.Source(kPlayer, false);
  for (size_t i = 0; i < street->people.size(); ++i) {
    if (street->people[i].hidden) round.Source(KeyOf(i), false);
  }
  CityKey source;
  while (round.NextSource(&source)) {
    const bool player = source == kPlayer;
    const size_t at = player ? 0 : static_cast<size_t>(source.first - 100);
    for (const size_t who : street->Nearest(player ? 0 : street->people[at].x, player ? 0 : street->people[at].z)) {
      if (round.Met(KeyOf(who))) continue;
      round.Add(KeyOf(who), false, street->Away(who, 0, 0));
      round.Source(KeyOf(who), !street->people[who].hidden);
    }
  }
  round.Collected();
  CityRound::Found one;
  float last = 0;
  size_t found = 0;
  while (round.Next(&one)) {
    CHECK(one.away >= last);   // the nearest to the camera first
    last = one.away;
    ++found;
    if (hides) street->people[static_cast<size_t>(one.who.first - 100)].hidden = true;
  }
  return found;
}

void TheWholeStreetIsReachedThroughTheHidden() {
  for (const int count : {10, 80, 120, 200, 400}) {
    Street street(count);
    int sweeps = 0;
    for (int left = -1; sweeps < 40 && left != street.Seen(); ++sweeps) {
      left = street.Seen();
      Sweep(&street, true);
    }
    CHECK(street.Seen() == 0);
    CHECK(sweeps < 12);
  }
}

// Those who are only looked at use up the places, as ever: the search stays short.
void TheSearchStaysShort() {
  Street street(400);
  CHECK(Sweep(&street, false) < 400);
}

void EachIsAskedAndLookedAtOnce() {
  CityRound round;
  round.Source(kPlayer, false);
  round.Source(kPlayer, true);
  CityKey who;
  CHECK(round.NextSource(&who) && who == kPlayer);
  CHECK(!round.NextSource(&who));
  CHECK(!round.Met(KeyOf(1)));
  CHECK(round.Met(KeyOf(1)));
  int asked = 0;
  for (size_t i = 0; i < 200; ++i) round.Source(KeyOf(i), true);
  while (round.NextSource(&who)) ++asked;
  CHECK(asked == CityRound::kHops);
  for (size_t i = 300; i < 500; ++i) round.Source(KeyOf(i), false);
  while (round.NextSource(&who)) ++asked;
  CHECK(asked == CityRound::kHops + 200);
}

void AStepTakesALittle() {
  CityBudget budget;
  CHECK(budget.More(10));   // the first look is always made
  budget.Spend(0);
  CHECK(budget.More(0));
  CHECK(!budget.More(CityBudget::kSeconds));
  budget.Spend(CityBudget::kNatives);
  CHECK(!budget.More(0));

  CityBudget first(true);
  first.Spend(CityBudget::kNatives);
  CHECK(first.More(CityBudget::kSeconds));
  CHECK(!first.More(CityBudget::kFirstSeconds));

  // A long sweep ends all the same, one look a step at the worst.
  CityRound round;
  for (size_t i = 0; i < 300; ++i) round.Add(KeyOf(i), i % 3 == 0, static_cast<float>(300 - i));
  round.Collected();
  int looks = 0, steps = 0;
  for (bool over = false; !over && steps < 1000; ++steps) {
    CityBudget step;
    CityRound::Found one;
    while (step.More(1)) {
      if (!round.Next(&one)) {
        over = true;
        break;
      }
      ++looks;
      step.Spend(20);
    }
  }
  CHECK(looks == 300);
  CHECK(steps == 301);
}

}  // namespace

int main() {
  TheWholeStreetIsReachedThroughTheHidden();
  TheSearchStaysShort();
  EachIsAskedAndLookedAtOnce();
  AStepTakesALittle();
  return test::Finish("city_sweep_tests");
}
