#include "core/city_rule.h"

#include <initializer_list>

#include "check.h"

using namespace gta6d;

namespace {

void OnlyAFilmThatShowsAStreetHidesTheCity() {
  CHECK(HowHeld({}) == CityHeld::kNo);   // a new film
  CHECK(!*HeldBy({}));
  CityWish wish;
  wish.street = true;
  CHECK(HowHeld(wish) == CityHeld::kHidden && *HeldBy(wish));
  wish.film = 1;   // switched on for this film
  CHECK(HowHeld(wish) == CityHeld::kNo);
  wish.film = 0;
  CHECK(HowHeld(wish) == CityHeld::kHidden);
  wish.street = false;   // a film's own choice, without a street
  CHECK(HowHeld(wish) == CityHeld::kHidden);
}

void ThePersonsChoice() {
  CityWish wish;
  wish.setting = true;
  CHECK(HowHeld(wish) == CityHeld::kOut);
  wish.film = 1;
  CHECK(HowHeld(wish) == CityHeld::kNo);
  wish.here = 0;
  CHECK(HowHeld(wish) == CityHeld::kOut);
  wish = {};
  wish.street = true;
  wish.here = 1;
  CHECK(HowHeld(wish) == CityHeld::kNo);
}

void NothingIsTakenOutUnlessItIsCertain() {
  for (uint32_t kind = 0; kind <= 9; ++kind) {
    CHECK(WhatBecomes(CityHeld::kNo, kind, false, true) == CityAct::kStays);
    for (const bool scripts : {false, true}) {
      for (const bool free : {false, true}) {
        CHECK(WhatBecomes(CityHeld::kHidden, kind, scripts, free) != CityAct::kTakeOut);
        const bool goes = WhatBecomes(CityHeld::kOut, kind, scripts, free) == CityAct::kTakeOut;
        CHECK(goes == (free && !scripts && kind >= 3 && kind <= 6));
      }
    }
  }
}

void WhatAScriptHasIsOnlyNotDrawn() {
  for (const CityHeld held : {CityHeld::kHidden, CityHeld::kOut}) {
    CHECK(WhatBecomes(held, 7, false, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(held, 8, false, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(held, 6, true, true) == CityAct::kNotDrawn);
    CHECK(WhatBecomes(held, 0, false, true) == CityAct::kStays);   // the game did not say
    CHECK(WhatBecomes(held, 6, false, false) == CityAct::kHide);
  }
}

// Whatever seat they are on.
void WhoRidesInAHiddenVehicleIsHiddenWithIt() {
  CHECK(WhatBecomesOfARider(CityAct::kHide, 4, false) == CityAct::kHide);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 4, true) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 7, false) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kNotDrawn, 4, false) == CityAct::kNotDrawn);
  CHECK(WhatBecomesOfARider(CityAct::kStays, 4, false) == CityAct::kStays);
  CHECK(WhatBecomesOfARider(CityAct::kHide, 0, false) == CityAct::kStays);
}

}  // namespace

int main() {
  OnlyAFilmThatShowsAStreetHidesTheCity();
  ThePersonsChoice();
  NothingIsTakenOutUnlessItIsCertain();
  WhatAScriptHasIsOnlyNotDrawn();
  WhoRidesInAHiddenVehicleIsHiddenWithIt();
  return test::Finish("city_rule_tests");
}
