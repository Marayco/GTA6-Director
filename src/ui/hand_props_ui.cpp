// The Actor page's hands: what the actor holds in its right and left hands (cash, a cigar...) and the cash lying
// around it (core/hand_props.h). Only for a game that makes props (Host::MakesProps).

#include <string>
#include <vector>

#include "core/hand_props.h"
#include "ui/director_ui.h"

namespace gta6d::ui {

void DirectorUi::DrawHands(int item_id, const std::string& name) {
  if (!host_->MakesProps()) return;
  const Item* actor = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id && one.kind == ItemKind::Actor) actor = &one;
  }
  if (!actor) return;
  const std::vector<HandProp>& list = HandProps();
  std::vector<DropdownOption> options{{0, "Nothing", ""}};
  for (size_t i = 0; i < list.size(); ++i) options.push_back({static_cast<int>(i) + 1, list[i].name, list[i].group});
  const auto index_of = [&](const std::string& key) {
    for (size_t i = 0; i < list.size(); ++i) {
      if (key == list[i].key) return static_cast<int>(i) + 1;
    }
    return 0;
  };
  for (const bool left : {false, true}) {
    const int current = index_of(left ? actor->hold_left : actor->hold_right);
    int chosen = current;
    const char* id = left ? "hand-left" : "hand-right";
    const char* label = left ? "Left hand" : "Right hand";
    if (DropdownField(id, label, options, current,
                      "What " + name + " holds in the " + (left ? "left" : "right") +
                          " hand for the whole film: cash, a cigar... It stays in the hand through every clip",
                      &chosen) &&
        chosen != current) {
      const std::string key = chosen > 0 ? list[static_cast<size_t>(chosen - 1)].key : std::string();
      if (HoldInHand(doc_, item_id, left, key)) {
        Notify(chosen > 0 ? name + " holds " + std::string(list[static_cast<size_t>(chosen - 1)].name) + " in the " +
                                (left ? "left" : "right") + " hand."
                          : name + "'s " + (left ? "left" : "right") + " hand is empty.");
      }
    }
  }
  // How much cash lies around the mark: a few steps rather than a number, as a director thinks of it.
  static const struct {
    int count;
    const char* label;
  } kSpreads[] = {{0, "None"}, {6, "A few bills"}, {14, "Some"}, {24, "Lots"}, {kMostFloorCash, "A carpet of cash"}};
  std::vector<DropdownOption> spreads;
  int current = 0;
  for (const auto& one : kSpreads) {
    spreads.push_back({one.count, one.label, one.count ? std::to_string(one.count) + " stacks" : ""});
    if (actor->floor_cash >= one.count) current = one.count;
  }
  int chosen = current;
  if (DropdownField("floor-cash", "Floor cash", spreads, current,
                    "Bills and stacks of cash lying on the ground around " + name + "'s mark", &chosen) &&
      chosen != current && CashOnTheFloor(doc_, item_id, chosen)) {
    Notify(chosen ? "Cash on the floor around " + name + "." : "No cash around " + name + ".");
  }
}

}  // namespace gta6d::ui
