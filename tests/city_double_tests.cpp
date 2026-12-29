// One of the game's own who stands in one of the film's people (core/city_double.h).
#include "core/city_double.h"

#include "check.h"

using namespace gta6d;

namespace {

// One of the film's stands at the counter, another walks past it. A look every so many seconds.
void WhoWalksThroughHidesNobody() {
  for (const double every : {0.13, 1.0}) {
    std::vector<FilmsPlace> films;
    int stands = 0, walks = 0;
    for (int look = 0; look < 40; ++look) {
      const float along = 1.4f * static_cast<float>(look * every);
      std::vector<FilmsPlace> now = {{{10, 5, 20}, false, 1}, {{along, 5, 30}, false, 2}};
      TellWhoStands(films, every, &now);
      CHECK(now[0].stands == (look > 0) && !now[1].stands);
      const float at_the_counter[3] = {10.2f, 5, 20}, in_the_way[3] = {along + 0.1f, 5, 30};
      stands += StandsInTheFilms(at_the_counter, 0, false, now) ? 1 : 0;
      walks += StandsInTheFilms(in_the_way, 0, false, now) ? 1 : 0;
      CHECK(!ClearOfTheFilms(in_the_way, false, now));
      films = now;
    }
    CHECK(stands == 39 && walks == 0);
  }
  // Not looked at for a while, nobody knows; nor of somebody else at that place.
  const std::vector<FilmsPlace> before = {{{10, 5, 20}, false, 1}};
  std::vector<FilmsPlace> now = before;
  TellWhoStands(before, 10, &now);
  CHECK(!now[0].stands);
  TellWhoStands(before, 1, &now);
  CHECK(now[0].stands);
  now[0].who = 2;
  TellWhoStands(before, 1, &now);
  CHECK(!now[0].stands);
}

// A video goes through the film again without those cut out, for its layers. The game's own who stood in them are out of sight
// then when they were the first time, and there again when they were.
void TheSecondTimeIsAsTheFirst() {
  // One of the film's comes to the counter, stands there and leaves; another stands there all the time, hidden in the film; a
  // third is out of the scene there.
  constexpr double kEvery = 0.13;
  constexpr int kLooks = 120;
  const float double_at[3] = {10.4f, 5, 20};
  const auto look = [&](int now, bool layers) {
    const double seconds = now * kEvery;
    const float x = static_cast<float>(seconds < 5 ? 10 - 1.4 * (5 - seconds) : seconds < 10 ? 10 : 10 - 1.4 * (seconds - 10));
    std::vector<FilmsPlace> places;
    if (TakesAPlace(!layers, layers, false)) places.push_back({{x, 5, 20}, false, 1});
    if (TakesAPlace(false, false, false)) places.push_back({{10, 5, 20}, false, 2});
    if (TakesAPlace(true, false, true)) places.push_back({{10, 5, 20}, false, 3});
    return places;
  };
  int hides = 0, clear = 0;
  std::vector<FilmsPlace> before[2];
  for (int now = 0; now < kLooks; ++now) {
    bool stands[2] = {}, off[2] = {};
    for (const bool layers : {false, true}) {
      std::vector<FilmsPlace> places = look(now, layers);
      TellWhoStands(before[layers], kEvery, &places);
      stands[layers] = StandsInTheFilms(double_at, 0, false, places);
      off[layers] = ClearOfTheFilms(double_at, false, places);
      before[layers] = places;
    }
    CHECK(stands[0] == stands[1] && off[0] == off[1]);
    hides += stands[0] ? 1 : 0;
    clear += off[0] ? 1 : 0;
  }
  // It is hidden while that one stands there, and there again before and after: the two others are not in the way.
  CHECK(hides > 30 && clear > 60);
}

}  // namespace

int main() {
  WhoWalksThroughHidesNobody();
  TheSecondTimeIsAsTheFirst();
  const std::vector<FilmsPlace> films = {{{10, 5, 20}, false, 1, true}, {{40, 5, 20}, true, 2, true}};
  const float in_one[3] = {10.4f, 5, 20}, shifted[3] = {11.0f, 5.1f, 20}, off[3] = {12.0f, 5, 20}, above[3] = {10.4f, 8, 20};
  CHECK(StandsInTheFilms(in_one, 0, false, films));
  // In the next sweep it is not clear of it yet, nor when it shifted a little; two metres off it is.
  CHECK(!ClearOfTheFilms(in_one, false, films) && !ClearOfTheFilms(shifted, false, films) && ClearOfTheFilms(off, false, films));
  CHECK(!StandsInTheFilms(shifted, 0, false, films) && !StandsInTheFilms(off, 0, false, films));
  // The film's is out of the scene, or gone.
  CHECK(!StandsInTheFilms(in_one, 0, false, {}) && ClearOfTheFilms(in_one, false, {}));
  // On the floor above, or walking through.
  CHECK(!StandsInTheFilms(above, 0, false, films) && ClearOfTheFilms(above, false, films));
  CHECK(!StandsInTheFilms(in_one, 1.4f, false, films) && StandsInTheFilms(in_one, 0.1f, false, films));
  // A dog stands in a dog, and beside a person's feet if it likes.
  const float dog[3] = {40.2f, 5.2f, 20};
  CHECK(StandsInTheFilms(dog, 0, true, films) && !StandsInTheFilms(dog, 0, false, films) && !StandsInTheFilms(in_one, 0, true, films));

  // The street's own are hidden, a shop's keeper and whom a script has only not drawn, and a mission's cast is left alone.
  for (uint32_t kind = 0; kind <= 9; ++kind) {
    for (const bool scripts : {false, true}) {
      for (const bool mission : {false, true}) {
        const CityAct act = WhatBecomesOfADouble(kind, scripts, mission);
        CHECK(act != CityAct::kTakeOut);
        if (kind == 0 || (kind == 7 && mission)) CHECK(act == CityAct::kStays);
        else CHECK(act == (kind >= 3 && kind <= 6 && !scripts ? CityAct::kHide : CityAct::kNotDrawn));
      }
    }
  }
  return test::Finish("city_double_tests");
}
