// The Actor page's hands: what the actor holds in its right and left hands (cash, a cigar...) and the cash lying
// around it (core/hand_props.h). Only for a game that makes props (Host::MakesProps).

#include <string>
#include <vector>

#include "core/hand_props.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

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
  std::string taken_note;
  for (const bool left : {false, true}) {
    const int current = index_of(left ? actor->hold_left : actor->hold_right);
    int chosen = current;
    const char* id = left ? "hand-left" : "hand-right";
    const char* label = left ? "Left hand" : "Right hand";
    // A hand on the weapon holds nothing else: the row is greyed and says why (core/hand_props.h WeaponInHand).
    const std::string weapon = WeaponInHand(*actor, left);
    const std::string hand = left ? "left" : "right";
    const std::string tip = weapon.empty() ? "What " + name + " holds in the " + hand +
                                                 " hand for the whole film: cash, a cigar... It stays in the hand through every clip"
                                           : "The " + weapon + " has " + name + "'s " + hand + " hand";
    if (!weapon.empty() && taken_note.empty()) {
      const bool both = !WeaponInHand(*actor, !left).empty();
      taken_note = "The " + weapon + " has " + name + (both ? "'s hands" : "'s right hand") +
                   ". Take the weapon away to put something in " + (both ? "them" : "it") + ".";
    }
    // Taken, the row reads what has the hand; a prop the film keeps for it comes back with the weapon gone.
    const std::vector<DropdownOption> on_the_weapon{{0, "On the " + weapon, ""}};
    ImGui::BeginDisabled(!weapon.empty());
    const bool picked = weapon.empty() ? DropdownField(id, label, options, current, tip, &chosen)
                                       : DropdownField(id, label, on_the_weapon, 0, tip, &chosen);
    ImGui::EndDisabled();
    if (!weapon.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) Tooltip(tip, {});
    if (weapon.empty() && picked && chosen != current) {
      const std::string key = chosen > 0 ? list[static_cast<size_t>(chosen - 1)].key : std::string();
      if (HoldInHand(doc_, item_id, left, key)) {
        Notify(chosen > 0 ? name + " holds " + std::string(list[static_cast<size_t>(chosen - 1)].name) + " in the " +
                                (left ? "left" : "right") + " hand."
                          : name + "'s " + (left ? "left" : "right") + " hand is empty.");
      }
    }
  }
  if (!taken_note.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, taken_note.c_str());
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
    ImGui::Dummy(ImVec2(row_width_, 0));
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
