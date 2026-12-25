#include "core/light_track.h"

#include <algorithm>

namespace gta6d {

int LightAt(const Item& item, int frame) {
  if (item.kind != ItemKind::Light) return kLightAsTheLevelHasIt;
  const auto after = std::upper_bound(item.keys.begin(), item.keys.end(), frame);
  if (after == item.keys.begin()) return item.light_camera ? 0 : kLightAsTheLevelHasIt;
  const size_t index = static_cast<size_t>(after - item.keys.begin()) - 1;
  if (index >= item.switches.size()) return 1;
  return item.switches[index] != 0 ? 1 : 0;
}

namespace {

struct KindNames {
  LightKind kind;
  const char* name;
  const char* title;
};

constexpr KindNames kKinds[] = {
    {LightKind::Lamp, "lamp", "Lamp"},
    {LightKind::Spot, "spot", "Spot light"},
    {LightKind::Sphere, "sphere", "Sphere light"},
    {LightKind::Panel, "panel", "Panel light"},
    {LightKind::Tube, "tube", "Tube light"},
    {LightKind::Own, "own", "Light"},
};

const KindNames& NamesOf(LightKind kind) {
  for (const KindNames& names : kKinds) {
    if (names.kind == kind) return names;
  }
  return kKinds[0];
}

}  // namespace

const char* LightKindName(LightKind kind) { return NamesOf(kind).name; }

const char* LightKindTitle(LightKind kind) { return NamesOf(kind).title; }

bool LightKindFromName(std::string_view name, LightKind* kind) {
  for (const KindNames& names : kKinds) {
    if (name == names.name) {
      if (kind) *kind = names.kind;
      return true;
    }
  }
  return false;
}

}  // namespace gta6d
