// A film vehicle's Customise: the game's own mod
// shop for it, on the Vehicle page. The slots its model has are grouped as a mod shop groups them (Paint and wraps,
// Wheels and tyres, Body, ...); each is a box that says what the film puts in it and opens the game's list for it: a
// grid of the game's paints in the order of the colour wheel with Match a colour for a slot of paints, a list with a
// search for the others. A choice goes on the vehicle at once and is one undo step; the list stays open, so the
// person can click through as in the game's shop. The look is the film's (Item::parts), fitted whenever the vehicle
// is made again.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/vehicle_parts.h"
#include "core/car_paint.h"
#include "core/vehicle_shop.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr const char* kShopPopup = "##shop-list";

std::string SlotKey(uint32_t slot) {
  char text[12];
  std::snprintf(text, sizeof(text), "%08X", slot);
  return text;
}

ImU32 SwatchOf(const ShopPart& part) { return IM_COL32(part.r, part.g, part.b, 255); }

}  // namespace

void DirectorUi::DrawCustomiseSection(const Item& item, const FilmVehicleNow& now) {
  Section("Customise", false);
  const VehicleShopPtr shop = host_->ShopOf(item.id);
  const ImVec2 note_at = ImGui::GetCursorScreenPos();
  std::string note;
  if (now.wrecked) {
    note = "A wreck cannot be customised.";
  } else if (!shop || !shop->ready) {
    note = shop && !shop->note.empty() ? shop->note + "." : "Reading what the game offers it.";
  } else if (item.parts.empty()) {
    // A look with one part in it would take every other part off: the game's own look is learnt first.
    note = "Its look is read from the game first.";
  } else if (shop->slots.empty()) {
    note = "The game offers nothing for this vehicle.";
  }
  if (!note.empty()) {
    Note(fonts_.caption, note_at.x, note_at.y, row_width_, note.c_str());
    ImGui::Dummy(ImVec2(row_width_, px(8)));
    return;
  }

  for (int g = 0; g < kLookGroups; ++g) {
    const LookGroup group = static_cast<LookGroup>(g);
    std::vector<const ShopSlot*> slots;
    for (const ShopSlot& slot : shop->slots) {
      const LookSlot* one = FindLookSlot(slot.slot);
      if (one && one->group == group && !slot.parts.empty()) slots.push_back(&slot);
    }
    if (slots.empty()) continue;
    const bool open = (shop_groups_open_ >> g) & 1u;
    ImGui::PushID(g);
    Rect title;
    const std::string aside = std::to_string(slots.size()) + (slots.size() == 1 ? " slot" : " slots");
    if (FoldSection(LookGroupName(group), open, aside, &title)) shop_groups_open_ ^= 1u << g;
    boxes_["shop-group:" + std::to_string(g)] = title;
    if (open) {
      for (const ShopSlot* slot : slots) DrawShopSlot(item, *slot);
    }
    ImGui::PopID();
  }
  ImGui::Dummy(ImVec2(row_width_, px(4)));
}

void DirectorUi::DrawShopSlot(const Item& item, const ShopSlot& slot) {
  const LookSlot* one = FindLookSlot(slot.slot);
  const char* name = one ? one->name : "Slot";
  const uint32_t has = PartIn(item.parts, slot.slot);
  const ShopPart* part = nullptr;
  for (const ShopPart& offered : slot.parts) {
    if (offered.item == has) part = &offered;
  }
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::PushID(static_cast<int>(slot.slot));
  RowLabel(name);
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  NoteBox("shop-slot:" + SlotKey(slot.slot));
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool open = shop_slot_ == slot.slot && ImGui::IsPopupOpen(kShopPopup);
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  float text_x = box_min.x + px(8);
  if (part && part->colour) {
    // The paint itself, a small chip before its name.
    const float s = px(14);
    const ImVec2 chip(box_min.x + px(8), box_min.y + std::round((px(28) - s) * 0.5f));
    list->AddRectFilled(chip, ImVec2(chip.x + s, chip.y + s), SwatchOf(*part), px(3));
    list->AddRect(chip, ImVec2(chip.x + s, chip.y + s), Hex(0x000000, 120), px(3));
    text_x += s + px(7);
  }
  DrawTextFit(list, fonts_.body, ImVec2(text_x, box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              box_max.x - text_x - px(22), has ? color::kText : color::kTextDim, PartLabelIn(&slot, has));
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) {
    Tooltip(std::string(name) + ": " + std::to_string(slot.parts.size()) + " offered by the game for this vehicle", {});
  }
  if (clicked) {
    shop_slot_ = slot.slot;
    shop_search_.clear();
    ImGui::OpenPopup(kShopPopup);
  }
  if (shop_slot_ == slot.slot) DrawShopList(item, slot, box_min, box_max);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

void DirectorUi::DrawShopList(const Item& item, const ShopSlot& slot, ImVec2 box_min, ImVec2 box_max) {
  const bool colours = ColourSlot(slot);
  const float width = std::max(box_max.x - box_min.x, px(colours ? 340.0f : 300.0f));
  // Under the box, its right edge at the box's: the page is at the window's right edge.
  ImGui::SetNextWindowPos(ImVec2(box_max.x, box_max.y + px(4)), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(width, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(8), px(8)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  if (!ImGui::BeginPopup(kShopPopup)) {
    ImGui::PopStyleVar(2);
    return;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  const float inner = width - px(16);
  const uint32_t has = PartIn(item.parts, slot.slot);
  const LookSlot* one = FindLookSlot(slot.slot);
  const char* name = one ? one->name : "Slot";

  // The search: for a long list, by name or by colour ("red", "matte", "chrome").
  {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float height = px(28);
    const ImVec2 max(min.x + inner, min.y + height);
    const bool active = ImGui::GetActiveID() == ImGui::GetID("##shop-search");
    Recessed(list, min, max, px(6), active || ImGui::IsMouseHoveringRect(min, max) ? color::kInsetHover : color::kInset);
    if (active) FocusRim(list, min, max, px(6));
    DrawIcon(list, Icon::Search, ImVec2(min.x + px(15), min.y + height * 0.5f), px(13), color::kTextDim);
    if (shop_search_.empty() && !active) {
      const std::string hint = std::string("Search ") + std::to_string(slot.parts.size()) + (colours ? " paints: red, pearl\xE2\x80\xA6" : " parts");
      list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(min.x + px(28), min.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                    color::kTextFaint, hint.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(min.x + px(20), min.y));
    PushWellStyle(px(8), height);
    ImGui::SetNextItemWidth(inner - px(20));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    InputString("##shop-search", &shop_search_);
    PopWellStyle();
    NoteBox("shop-search");
    ImGui::SetCursorScreenPos(ImVec2(min.x, max.y + px(8)));
  }

  std::vector<size_t> shown;
  for (size_t i = 0; i < slot.parts.size(); ++i) {
    if (PartMatches(slot.parts[i], slot.slot, i, shop_search_)) shown.push_back(i);
  }

  if (colours) {
    // Match a colour: the game's paint nearest the colour picked, put on at once; a drag in the picker is one step.
    const ImVec2 row = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(4));
    if (ImGui::ColorEdit3("##shop-match", shop_match_, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel |
                                                             ImGuiColorEditFlags_PickerHueWheel)) {
      const auto byte = [](float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
      if (const ShopPart* nearest = NearestColour(slot.parts, byte(shop_match_[0]), byte(shop_match_[1]), byte(shop_match_[2]))) {
        ChooseShopPart(item, slot, nearest->item, "shop-match");
      }
    }
    ImGui::PopStyleVar();
    NoteBox("shop-match");
    if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(ImGui::GetItemRectMax().x + px(8), row.y + std::round((ImGui::GetItemRectSize().y - fonts_.caption->FontSize) * 0.5f)),
                  color::kTextDim, "Match a colour: the game's nearest paint");
    ImGui::SetCursorScreenPos(ImVec2(row.x, ImGui::GetItemRectMax().y + px(8)));

    // The grid: the game's paints in the colour wheel's order, the one on the vehicle ringed.
    const float cell = px(20), gap = px(4);
    const int columns = std::max(1, static_cast<int>((inner + gap) / (cell + gap)));
    const int rows = (static_cast<int>(shown.size()) + columns - 1) / columns;
    const float grid_h = std::min(px(300), rows * (cell + gap) + gap);
    ImGui::BeginChild("##shop-grid", ImVec2(inner, std::max(grid_h, cell + gap)), false);
    ImDrawList* grid = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    for (size_t n = 0; n < shown.size(); ++n) {
      const size_t i = shown[n];
      const ShopPart& part = slot.parts[i];
      const int c = static_cast<int>(n) % columns, r = static_cast<int>(n) / columns;
      const ImVec2 min(origin.x + c * (cell + gap), origin.y + r * (cell + gap));
      ImGui::SetCursorScreenPos(min);
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::InvisibleButton("##paint", ImVec2(cell, cell))) ChooseShopPart(item, slot, part.item, nullptr);
      const bool hovered = ImGui::IsItemHovered();
      NoteBox("shop-part:" + std::to_string(i));
      ImGui::PopID();
      const ImVec2 max(min.x + cell, min.y + cell);
      grid->AddRectFilled(min, max, SwatchOf(part), px(4));
      if (part.item == has) {
        grid->AddRect(ImVec2(min.x - px(2), min.y - px(2)), ImVec2(max.x + px(2), max.y + px(2)), color::Accent(), px(5), 0, px(2));
      } else if (hovered) {
        grid->AddRect(min, max, color::kText, px(4), 0, px(1.5f));
      } else {
        grid->AddRect(min, max, Hex(0x000000, 110), px(4));
      }
      if (hovered) Tooltip(PartLabel(part, slot.slot, i), {});
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + rows * (cell + gap)));
    ImGui::Dummy(ImVec2(inner, 0));
    ImGui::EndChild();
  } else {
    // The list: None first (the slot left empty), then the game's parts for it.
    const float row_h = fonts_.body->FontSize + px(10);
    const float list_h = std::min(px(320), (static_cast<float>(shown.size()) + 1) * row_h + px(4));
    ImGui::BeginChild("##shop-rows", ImVec2(inner, list_h), false);
    ImGui::PushFont(fonts_.body);
    const auto row = [&](const std::string& label, uint32_t part, const std::string& box) {
      const bool on = part == has;
      if (ImGui::Selectable(label.c_str(), on, ImGuiSelectableFlags_DontClosePopups, ImVec2(0, row_h - px(4))) && !on) {
        ChooseShopPart(item, slot, part, nullptr);
      }
      NoteBox(box);
    };
    if (shop_search_.empty()) row("None", 0, "shop-part:none");
    for (const size_t i : shown) {
      ImGui::PushID(static_cast<int>(i));
      row(PartLabel(slot.parts[i], slot.slot, i), slot.parts[i].item, "shop-part:" + std::to_string(i));
      ImGui::PopID();
    }
    if (shown.empty()) ImGui::TextDisabled("Nothing offered is called that");
    ImGui::PopFont();
    ImGui::EndChild();
  }
  DrawTextFit(list, fonts_.caption, ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y + px(2)), inner,
              color::kTextFaint, std::string(name) + (colours ? ": the game's paints for it" : ": the game's parts for it"));
  ImGui::Dummy(ImVec2(inner, fonts_.caption->FontSize + px(4)));
  ImGui::EndPopup();
  ImGui::PopStyleVar(2);
}

void DirectorUi::ChooseShopPart(const Item& item, const ShopSlot& slot, uint32_t part, const char* gesture) {
  if (PartIn(item.parts, slot.slot) == part) return;
  const LookSlot* one = FindLookSlot(slot.slot);
  const std::string label = std::string("Customise ") + (one ? one->name : "vehicle");
  if (Item* edit = doc_->EditItem(item.id, label, gesture ? std::string_view(gesture) : std::string_view())) {
    edit->parts = WithChosenPart(edit->parts, slot.slot, part);
  }
}

}  // namespace gta6d::ui
