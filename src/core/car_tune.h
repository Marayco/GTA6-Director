#pragma once

#include <algorithm>
#include <cstdint>

namespace gta6d {

inline constexpr uint32_t kFlamesSlot = 0x2A1B3FE0;   // the game's own part "Exhaust Flames" (data/vehicle_parts.txt)

// What a flame is tinted with: stock, amber, blue, violet, green, then those only a part has: red, pink, hot pink, lime, cyan, yellow.
inline constexpr float kFlameColours[][3] = {{1, 1, 1},       {1, .22f, .015f}, {.05f, .32f, 1},  {.62f, .05f, 1},  {.05f, 1, .22f}, {1, .04f, .02f},
                                             {1, .3f, .6f},   {1, .05f, .4f},   {.5f, 1, .05f},   {.05f, .85f, 1},  {1, .75f, .05f}};
inline constexpr int kFlameColourCount = static_cast<int>(sizeof(kFlameColours) / sizeof(kFlameColours[0]));

struct CarTune {
  int grip = 100;
  int flames = 0;  // off, shift, backfire
  int size = 100;
  int interval = 320;
  int colour = 0;  // stock, amber, blue, violet, green

  // The smoke of the tires in the film's burnouts and slides, 0 for none. The game makes none of its own for a car that is put where the
  // film has it (seen 2026-12-31), so a film has some without being told to.
  static constexpr int kStockSmoke = 40;
  int smoke_boost = kStockSmoke;

  static constexpr int kMaxSmokeTail = 120;
  int smoke_tail = 25;  // tenths of a second, in film time
  int smoke_light = 0;  // local illumination, 0 for natural light

  // A car with the game's part for it spits its flames in the film without being told to, in the part's colour. What is set for the
  // car goes before. `part`: what it has in kFlamesSlot, 0 for none.
  CarTune WithFlamesOf(uint32_t part) const {
    CarTune out = *this;
    if (flames || !part) return out;
    out.flames = 2;
    switch (part) {
      case 0x5760579B: out.colour = 2; break;                    // blue
      case 0x4B04CC43: case 0xB7A8AECB: out.colour = 3; break;   // purple, violet
      case 0x1F7C6F61: out.colour = 4; break;                    // green
      case 0x8C94AD51: out.colour = 5; break;                    // red
      case 0x1B921E98: out.colour = 6; break;                    // pink
      case 0x7DA6AC13: out.colour = 7; break;                    // hot pink
      case 0x9C6DDE50: out.colour = 8; break;                    // lime green
      case 0xAC33F140: out.colour = 9; break;                    // cyan
      case 0xF8CCC62D: out.colour = 10; break;                   // yellow
      default: out.colour = 0; break;                            // Exhaust Flames 1 and 2, white, any other
    }
    return out;
  }

  float SmokeTail(double age) const {
    const double life = std::clamp(smoke_tail, 0, kMaxSmokeTail) * .1;
    if (!(age >= 0 && age < life)) return 0;
    const float t = static_cast<float>(age / life);
    return 1.f - t*t*(3.f - 2.f*t);
  }

  // `speed`: a fast car goes a little sideways in every bend, and does not smoke for that.
  float SmokeStrength(bool burnout, float lateral_speed, float speed = 0) const {
    const float slip = burnout ? 1.f : std::clamp((lateral_speed - std::max(2.f, .15f * speed)) / 4.f, 0.f, 1.f);
    return std::clamp(smoke_boost, 0, 100) * .01f * slip;
  }

  // This build has no tire coefficient setter. Change wheel loading
  // using a bounded local vertical impulse, only while grounded.
  float LoadImpulse(float speed, float seconds) const {
    const float ramp = std::clamp(speed / 14.f, 0.f, 1.f);
    return (100 - std::clamp(grip, 45, 150)) * .0981f * ramp * ramp * std::clamp(seconds, 0.f, .08f);
  }
};

}  // namespace gta6d
