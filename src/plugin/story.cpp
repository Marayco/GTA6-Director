#include "plugin/story.h"

#include <map>

#include "core/model_key.h"
#include "plugin/cast_list.h"
#include "plugin/game.h"
#include "plugin/mission.h"
#include "plugin/script_gate.h"

namespace gta6d::story {

int OfModel(uint64_t model) {
  static const std::map<uint64_t, int> known = [] {
    std::map<uint64_t, int> out;
    for (const cast_list::Kind& kind : cast_list::All()) {
      if (const int level = StoryOfModel(kind.model); level > kOfTheStreet) out.emplace(ModelKey(kind.model), level);
    }
    return out;
  }();
  if (IsLeadModel(model)) return kOfTheStory;
  const auto found = known.find(model);
  return found == known.end() ? kOfTheStreet : found->second;
}

Read Of(const natives::Entity& ped, uint64_t model) {
  Read read;
  read.population = game::PopulationOf(ped);
  if (const int32_t thread = script_gate::OwnerOf(ped); thread != 0) read.script = script_gate::HashOf(thread);
  read.level = StoryOf(OfModel(model), {read.population, read.script, mission::Get().thread != 0});
  return read;
}

int LevelOf(const natives::Entity& ped, uint64_t model) {
  if constexpr (kScriptsOwnCount) return Of(ped, model).level;
  else return OfModel(model);
}

}  // namespace gta6d::story
