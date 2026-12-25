#include "core/layer_people.h"

#include <algorithm>

#include "core/recorded_scene.h"
#include "core/ride.h"

namespace gta6d {

std::set<int> CutOutAt(const Shot& shot, const std::vector<int>& who, double frame, int fps, const GaitTable& gaits) {
  std::set<int> out;
  const auto seen = [&](const Item& item) { return item.marked && !item.hidden && InScene(shot, item, frame, fps, gaits); };
  for (const Item& item : shot.items) {
    if ((item.kind != ItemKind::Actor && item.kind != ItemKind::Vehicle) || !seen(item)) continue;
    if (who.empty() || std::find(who.begin(), who.end(), item.id) != who.end()) out.insert(item.id);
  }
  const std::set<int> chosen = out;
  for (const Item& item : shot.items) {
    Riding riding;
    if (item.kind != ItemKind::Actor || !seen(item)) continue;
    if (chosen.count(item.perch) || (RidesAt(shot, item, static_cast<int>(frame), &riding) && chosen.count(riding.vehicle))) out.insert(item.id);
  }
  return out;
}

}  // namespace gta6d
