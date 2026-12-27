// An actor's weapon (core/weapon_names.h): the Actor page's Weapon row, a box that says what
// the film gives him and opens a short list: his kit's own, empty hands, and the game's weapons by
// kind, each kind a menu of its own.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/take_gun.h"
#include "core/weapon_names.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

void DirectorUi::DrawWeapon(int item_id, const std::string& name) {
  const Item* item = nullptr;
  for (const Item& one : doc_->shot().items) {
    if (one.id == item_id) item = &one;
  }
  if (!item) return;
  const std::string choice = item->weapon;
  const bool kits = host_->HasKitWeapons();
  const bool unarmed = choice == kUnarmed || (!kits && choice.empty());
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Weapon");
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImGui::PushID("weapon");
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  NoteBox("weapon");
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool open = ImGui::IsPopupOpen("##weapon-list");
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  DrawTextFit(list, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              box_max.x - box_min.x - px(30), choice.empty() ? color::kTextDim : color::kText,
              unarmed ? WeaponChoiceLabel(kUnarmed) : WeaponChoiceLabel(choice));
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) {
    Tooltip(kits ? "What " + name + " holds: one of the game's weapons, " + name + "'s kit's own, or nothing"
                 : "What " + name + " holds: one of the game's weapons, or nothing",
            {});
  }
  if (clicked) {
    weapons_ = host_->Weapons();
    ImGui::OpenPopup("##weapon-list");
  }
  // Under the box, its right edge at the box's: the page is at the window's right edge, and a kind
  // that names what is chosen ("Assault rifles  (Wortham W-14)") is wider than the box (seen cut off
  // in the game, 2026-12-15).
  ImGui::SetNextWindowPos(ImVec2(box_max.x, box_max.y + px(4)), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), px(420)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  if (ImGui::BeginPopup("##weapon-list")) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    bool chose = false;
    std::string chosen;
    if (kits) {
      if (MenuRow("Kit's own", nullptr, choice.empty())) {
        chose = true;
      }
      NoteBox("weapon:kit");
    }
    if (MenuRow("Unarmed", nullptr, unarmed)) {
      // Where nobody has a kit's own, empty hands are what an actor has before anything is chosen.
      // It may still hold what a take left in them.
      chose = !unarmed || !choice.empty() || !item->gun.held.empty();
      chosen = kUnarmed;
    }
    NoteBox("weapon:none");
    ImGui::Separator();
    if (weapons_.empty()) MenuRow("The game has no weapons loaded here", nullptr, false, false);
    for (const WeaponGroup group : kWeaponGroupOrder) {
      const int g = static_cast<int>(group);
      const std::vector<std::string> of = WeaponsOf(weapons_, group, false);
      if (of.empty()) continue;
      const bool has = std::any_of(of.begin(), of.end(), [&](const std::string& path) { return SameWeapon(path, choice); });
      const std::string title = std::string(WeaponGroupTitle(group)) + (has ? "  (" + WeaponLabel(choice) + ")" : "");
      ImGui::PushID(g);
      if (BeginMenuRow(title.c_str())) {
        for (size_t i = 0; i < of.size(); ++i) {
          ImGui::PushID(static_cast<int>(i));
          if (MenuRow(WeaponLabel(of[i]).c_str(), nullptr, SameWeapon(of[i], choice))) {
            chose = true;
            chosen = of[i];
          }
          NoteBox("weapon-item:" + std::to_string(g) + ":" + std::to_string(i));
          ImGui::PopID();
        }
        ImGui::EndMenu();
      }
      NoteBox("weapon-group:" + std::to_string(g));
      ImGui::PopID();
    }
    ImGui::PopFont();
    ImGui::PopStyleVar();
    // The one it has already is given again where its gun says something else outside the takes.
    if (chose && WouldGive(*item, chosen, std::max(1, doc_->film().fps))) {
      const std::string label = chosen.empty() ? "Actor's own weapon" : chosen == kUnarmed ? "Disarm actor" : "Give actor a weapon";
      if (Item* edit = doc_->EditItem(item_id, label)) GiveWeapon(edit, chosen, std::max(1, doc_->film().fps));
      Notify(chosen.empty()          ? name + " gets the kit's own weapon back."
             : chosen == kUnarmed ? name + " puts everything away."
                                  : name + " gets the " + WeaponLabel(chosen) + ".");
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar(2);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui