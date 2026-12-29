#include "plugin/falls.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "core/fall_motion.h"
#include "plugin/game.h"
#include "plugin/game_clock.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"

namespace gta6d::falls {
namespace {

struct Falling {
  natives::Entity ped;
  FallMotion motion;
  bool said = false;
};

std::vector<Falling> g_falling;   // the script thread's alone

// In every frame, whether the director has a tick in it or not.
void Step(float) {
  if (g_falling.empty()) return;
  const WorldRan ran = game_clock::FrameRan();   // the last frame alone: how they move now is that one's doing
  const double now = game_clock::Total().world;
  g_falling.erase(std::remove_if(g_falling.begin(), g_falling.end(),
                                 [&](Falling& one) {
                                   float velocity[3] = {};
                                   if (one.motion.Over(now) || !game::Exists(one.ped) || !game::Velocity(one.ped, velocity)) return true;
                                   if (!one.motion.Tick(ran, velocity)) return false;
                                   if (!ran.rests) game::SetVelocity(one.ped, one.motion.velocity());
                                   if (!std::exchange(one.said, true)) {
                                     log::Pass("guns: somebody who falls was pushed to %.1f, %.1f, %.1f m/s in a frame of a standing "
                                               "world, and %s",
                                               velocity[0], velocity[1], velocity[2], ran.rests ? "is left so" : "goes on as before");
                                   }
                                   return false;
                                 }),
                  g_falling.end());
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "those who fall"); }

void Begin(const natives::Entity& ped) {
  float velocity[3] = {};
  if (!game::Exists(ped) || !game::Velocity(ped, velocity)) return;
  g_falling.erase(std::remove_if(g_falling.begin(), g_falling.end(), [&](const Falling& one) { return one.ped == ped; }), g_falling.end());
  Falling one;
  one.ped = ped;
  one.motion.Begin(game_clock::Total().world, velocity);
  g_falling.push_back(one);
}

}  // namespace gta6d::falls
