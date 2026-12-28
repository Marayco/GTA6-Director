#include "plugin/parachute.h"

#include <cstdint>
#include <cstdio>
#include <map>

#include "core/model_key.h"
#include "core/scene_props.h"
#include "plugin/body_rig.h"
#include "plugin/bones.h"
#include "plugin/game.h"
#include "plugin/log.h"

namespace gta6d::parachute {
namespace {

using natives::Args;
using natives::Call;

// (ped) -> int. Read from its handler (game+0x4BCD4C0, 1.0.2.1): it asks the ped's running tasks for the parachute's (type
// 0x44) and that one's state, 0 before it opens, 1 opening, 2 gliding, 3 landing. With no such task it answers 0 for one
// who has a parachute with them, else -1.
constexpr uint64_t kGetPedParachuteState = 0x833686498630267Dull;
constexpr uint64_t kIsEntityInAir = 0xB68DFF497791C813ull;        // (ped): plugin/walker.cpp
constexpr uint64_t kIsPedFalling = 0x0E3B205C046D5EFDull;         // (ped): plugin/walker.cpp
constexpr uint64_t kIsEntityAttached = 0x40A63F48119529C5ull;     // plugin/props.cpp
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;   // (model, low*, high*): plugin/scene_props.cpp
constexpr char kBackBone[] = "skel_spine3";

bool InAir(const natives::Entity& ped) { return ped.valid() && Call(kIsEntityInAir, Args().E(ped)).Bool(); }

// A model's box, once the game has it; null until then.
const PropBox* Box(uint64_t model) {
  static std::map<uint64_t, PropBox> known;
  const auto found = known.find(model);
  if (found != known.end()) return &found->second;
  alignas(16) float low[8] = {}, high[8] = {};
  const natives::Result result = Call(kGetModelDimensions, Args().U(model).U(reinterpret_cast<uint64_t>(low)).U(reinterpret_cast<uint64_t>(high)));
  PropBox box;
  for (int i = 0; i < 3; ++i) {
    box.low[i] = low[i];
    box.high[i] = high[i];
  }
  if (!result.ok || !UsableBox(box)) return nullptr;
  log::Line("parachute: model 0x%016llX is from (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f)", static_cast<unsigned long long>(model), low[0], low[1],
            low[2], high[0], high[1], high[2]);
  return &(known[model] = box);
}

// How the back bone of this ped's model rests within the body; one that cannot be read is not turned.
struct Back {
  float turn[4] = {0, 0, 0, 1};
};
const Back& BackOf(const natives::Entity& ped) {
  static std::map<uint64_t, Back> known;
  static const Back plain;
  const uint64_t model = game::ModelOf(ped);
  const auto found = known.find(model);
  if (found != known.end()) return found->second;
  body_rig::Rig rig;
  std::string why;
  if (!body_rig::Read(ped, &rig, &why)) return plain;   // not all there yet: asked again
  Back back;
  if (!RestTurn(rig.rest.data(), rig.parents.data(), rig.bones(), bones::IndexOf(ped, kBackBone, &why), back.turn)) back = Back{};
  return known[model] = back;
}

props::Want WantOf(const char* key, uint64_t model, const char* bone, const ChuteFit& fit, bool seen) {
  props::Want want;
  want.key = key;
  want.model = model;
  want.bone = bone;
  want.seen = seen;
  want.awaited = true;
  for (int i = 0; i < 3; ++i) {
    want.offset[i] = fit.offset[i];
    want.rotation[i] = fit.rotation[i];
  }
  return want;
}

}  // namespace

int Number(const natives::Entity& ped) {
  if (!ped.valid()) return -2;
  const natives::Result result = Call(kGetPedParachuteState, Args().E(ped));
  return result.ok ? result.Int() : -2;
}

ChuteState Now(const natives::Entity& ped) {
  const int number = Number(ped);
  return number < 0 ? ChuteState::None : ChuteOfGame(number, number == 0 && InAir(ped));
}

void AddWants(const natives::Entity& ped, ChuteState now, std::vector<props::Want>* wants) {
  static const uint64_t bag = ModelKey(kChuteBagModel), canopy = ModelKey(kChuteCanopyModel);
  wants->push_back(WantOf("chute-bag", bag, kBackBone, BagFit(Box(bag), BackOf(ped).turn), now != ChuteState::None));
  wants->push_back(WantOf("chute-canopy", canopy, props::kThePedItself, CanopyFit(Box(canopy)),
                          now == ChuteState::Opening || now == ChuteState::Open || now == ChuteState::Landing));
}

std::string State(const natives::Entity& ped) {
  float turn[3] = {};
  const bool turned = game::Turn(ped, turn);
  char text[320];
  std::snprintf(text, sizeof text,
                "{\"ok\":true,\"number\":%d,\"state\":\"%s\",\"in_air\":%s,\"falling\":%s,\"limp\":%s,\"attached\":%s,\"turn\":[%.4f,%.4f,%.4f],"
                "\"turn_read\":%s}",
                Number(ped), ChuteName(Now(ped)), InAir(ped) ? "true" : "false", ped.valid() && Call(kIsPedFalling, Args().E(ped)).Bool() ? "true" : "false",
                game::Limp(ped) ? "true" : "false", ped.valid() && Call(kIsEntityAttached, Args().E(ped)).Bool() ? "true" : "false", turn[0], turn[1],
                turn[2], turned ? "true" : "false");
  return text;
}

}  // namespace gta6d::parachute
