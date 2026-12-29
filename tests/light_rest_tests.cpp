// When the light of a video's first picture after a cut is right (core/light_rest.h).

#include <cmath>
#include <functional>
#include <vector>

#include "check.h"
#include "core/light_rest.h"

using namespace gta6d;

namespace {

using Now = LightRest::Now;
constexpr size_t kParts = size_t{LightRest::kAcross} * LightRest::kDown;

// A picture that is grey all over, but for one part of it.
std::vector<float> Picture(float grey, float one) {
  std::vector<float> parts(kParts, grey);
  parts[333] = one;
  return parts;
}

struct Seen {
  double seconds = 0;      // until the picture was taken, from the first look on
  int looks = 0, told = 0; // looks taken, and how often the light was told again
  Now how = Now::Moves;
  float mean = 0;
  bool odd = false;
};
// Looks at the picture there is so many seconds after the first look (and after the light was told again last) until it is taken.
Seen Watch(const std::function<std::vector<float>(double, double)>& picture, double age = 0) {
  LightRest rest(age);
  Seen seen;
  double told = -1;
  for (int look = 0; look < 100; ++look) {
    const double at = look * LightRest::kApart;
    ++seen.looks;
    seen.how = rest.Look(100 + at, picture(at, told < 0 ? -1 : at - told));
    seen.seconds = at;
    seen.mean = rest.mean();
    seen.odd = rest.odd();
    if (seen.how == Now::TellAgain) {
      ++seen.told;
      told = at;
    } else if (seen.how != Now::Moves) {
      return seen;
    }
  }
  return seen;
}
float At(const std::vector<float>& values, double seconds) {
  const size_t i = static_cast<size_t>(std::lround(seconds / LightRest::kApart));
  return values[std::min(i, values.size() - 1)];
}

// A yard in the sun, told of the cut: right with the next pictures.
void WhatStandsIsTakenAtTheSecondLook() {
  const Seen seen = Watch([](double, double) { return Picture(88, 88); });
  CHECK(seen.how == Now::Rests && seen.looks == 2 && seen.told == 0);
  // It is never quite still: noise, leaves, rain.
  const Seen restless = Watch([](double at, double) { return Picture(88 + 0.1f * std::sin(static_cast<float>(at) * 50), 40 + static_cast<float>(at) * 0.5f); });
  CHECK(restless.how == Now::Rests && restless.looks == 2);
}

// Somebody who came out of the sun into a dark room, one part of 576: as it was measured, four looks a second.
void OneWhoGlowsIsWaitedFor() {
  const std::vector<float> glow = {236, 214, 176, 143, 91, 67, 42, 34, 28, 27, 27};
  const Seen seen = Watch([&](double at, double) { return Picture(60, At(glow, at)); });
  CHECK(seen.how == Now::Rests && At(glow, seen.seconds) <= 28 && seen.told == 0);
  CHECK(seen.seconds >= 2.0 && seen.seconds <= 2.5);
}

// Cut off at white nothing is seen of how it falls.
void WhiteIsNoRest() {
  const std::vector<float> falls = {255, 255, 255, 255, 230, 180, 120, 90, 80, 80, 80};
  const Seen seen = Watch([&](double at, double) { return Picture(60, At(falls, at)); });
  CHECK(seen.how == Now::Rests && At(falls, seen.seconds) == 80);
  // A white sky stays white: a second after its light was begun that is all there is to it, and at once where that is long ago.
  const auto sky = [](double, double) {
    std::vector<float> parts = Picture(120, 120);
    std::fill(parts.begin(), parts.begin() + 200, 255.0f);
    return parts;
  };
  CHECK(Watch(sky).how == Now::Rests && Watch(sky).seconds == LightRest::kWhiteFor && Watch(sky).told == 0);
  CHECK(Watch(sky, 5).how == Now::Rests && Watch(sky, 5).looks == 2);
}

// A lamp that flickers for ever.
void ItIsNotWaitedForWithoutEnd() {
  const Seen seen = Watch([](double at, double) { return Picture(60, std::lround(at / LightRest::kApart) % 2 ? 90.0f : 60.0f); });
  CHECK(seen.how == Now::Late && seen.seconds == LightRest::kMost && !seen.odd);
}

// A dark hall out of the sun, as it was measured: each part comes down by less than is seen, and all of them together.
void AWholePictureThatGoesOneWayMoves() {
  const auto hall = [](double at, double) {
    const float grey = 22.5f + 40.5f * static_cast<float>(std::exp(-at / 0.85));
    return Picture(grey, grey);
  };
  const Seen seen = Watch(hall);
  CHECK(seen.told == 0 && seen.mean < 25 && seen.seconds > 1.5 && seen.seconds <= LightRest::kMost);
}

// A cut the exposure was not told of: white, or black, for as long as the world stands. Told again it is right.
void ALightThatDoesNotComeIsToldAgain() {
  const auto white = [](double, double since) { return since < 0.1 ? Picture(252, 252) : Picture(86, 86); };
  const Seen right = Watch(white);
  CHECK(right.how == Now::Rests && right.told == 1 && right.mean < 87 && !right.odd && right.seconds <= 2.0);
  const auto black = [](double, double since) { return since < 0.1 ? Picture(3, 3) : Picture(40, 40); };
  const Seen lit = Watch(black);
  CHECK(lit.how == Now::Rests && lit.told == 1 && lit.mean > 39 && lit.seconds <= 1.0);
}

// One that stands at white and falls by a hair is not at rest, and it is told again once, not twice.
void ItIsToldAgainOnce() {
  const Seen seen = Watch([](double at, double) {
    const float grey = 252 - 0.6f * static_cast<float>(at / LightRest::kApart);
    return Picture(grey, grey);
  });
  CHECK(seen.told == 1 && seen.how == Now::Late && seen.odd);
  CHECK(seen.seconds > LightRest::kMost && seen.seconds <= LightRest::kWhiteFor + LightRest::kMost + 2 * LightRest::kApart);
  // A night that is dark is dark after that too, and is taken for what it is.
  const Seen night = Watch([](double, double) { return Picture(5, 6); });
  CHECK(night.told == 1 && night.how == Now::Rests && night.odd && night.seconds <= 1.0);
}

void ThePartsOfAPicture() {
  for (const uint32_t width : {640u, 1680u, 3840u}) {
    const uint32_t height = width * 9 / 16;
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3, 50);
    // One person, a hundredth of the picture's height: in the part 5 across and 7 down.
    const uint32_t x0 = width * 5 / 32 + 2, y0 = height * 7 / 18 + 2;
    for (uint32_t y = y0; y < y0 + height / 40; ++y) {
      for (uint32_t x = x0; x < x0 + width / 80; ++x) {
        for (int c = 0; c < 3; ++c) rgb[(static_cast<size_t>(y) * width + x) * 3 + static_cast<size_t>(c)] = 250;
      }
    }
    std::vector<float> parts;
    LightRest::Parts(rgb.data(), width, height, &parts);
    CHECK(parts.size() == kParts);
    for (size_t i = 0; i < parts.size(); ++i) CHECK(i == 7 * 32 + 5 ? parts[i] > 70 : std::fabs(parts[i] - 50) < 0.01f);
  }
  std::vector<float> none;
  LightRest::Parts(nullptr, 0, 0, &none);
  CHECK(none.size() == kParts);
}

}  // namespace

int main() {
  WhatStandsIsTakenAtTheSecondLook();
  OneWhoGlowsIsWaitedFor();
  WhiteIsNoRest();
  ItIsNotWaitedForWithoutEnd();
  AWholePictureThatGoesOneWayMoves();
  ALightThatDoesNotComeIsToldAgain();
  ItIsToldAgainOnce();
  ThePartsOfAPicture();
  return test::Finish("light_rest_tests");
}
