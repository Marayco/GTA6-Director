// The top of a light's page: the rows of the Lighting menu in the game's own photo mode, by its names and in its order
// (core/light_preset.h), and the list a new light is chosen from. What the editor has beyond that menu is below them
// (light_shape_ui.cpp).

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/light_preset.h"
#include "core/own_light.h"
#include "core/studio_light.h"
#include "ui/director_ui.h"
#include "ui/light_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

ImU32 Tint(uint32_t rgb) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255); }

bool KeyedAt(const Item& item, LightValue which, int frame) {
  const std::vector<LookKey>& keys = LightKeysOf(item, which);
  return std::any_of(keys.begin(), keys.end(), [frame](const LookKey& key) { return key.frame == frame; });
}

const char* const kUndoNames[] = {"light intensity", "light range", "light colour"};

}  // namespace

void DrawLightIcon(ImDrawList* list, LightPreset preset, LightShape shape, ImVec2 centre, float size, ImU32 colour) {
  if (preset == LightPreset::None) {
    preset = shape == LightShape::Spot ? LightPreset::Stage : shape == LightShape::Soft ? LightPreset::Softbox : LightPreset::Bulb;
  }
  const float u = size / 16.0f, stroke = std::max(1.0f, 1.5f * u);
  const auto p = [&](float x, float y) { return ImVec2(centre.x + (x - 8) * u, centre.y + (y - 8) * u); };
  switch (preset) {
    case LightPreset::Stage: {   // a lamp from the side, its flaps open
      list->AddRectFilled(p(1.8f, 4.9f), p(8.2f, 11.1f), colour, u);
      const ImVec2 up[3] = {p(9.6f, 5.2f), p(13.6f, 2.2f), p(13.9f, 2.7f)}, down[3] = {p(9.6f, 10.8f), p(13.6f, 13.8f), p(13.9f, 13.3f)};
      list->AddLine(up[0], up[1], colour, stroke * 1.15f);
      list->AddLine(down[0], down[1], colour, stroke * 1.15f);
      list->AddLine(p(11.2f, 8), p(14.4f, 8), colour, stroke);
      break;
    }
    case LightPreset::Reflector: {   // light that comes to a sheet and goes back
      list->AddRectFilled(p(2.0f, 2.0f), p(4.0f, 14.0f), colour, u * 0.8f);
      const ImVec2 way[3] = {p(13.2f, 3.2f), p(6.4f, 8), p(12.4f, 12.2f)};
      list->AddPolyline(way, 3, colour, 0, stroke);
      list->AddTriangleFilled(p(14.6f, 13.8f), p(10.4f, 13.2f), p(12.9f, 9.7f), colour);
      break;
    }
    case LightPreset::Flash:   // a bolt
      list->AddTriangleFilled(p(9.8f, 1.4f), p(8.4f, 8.8f), p(3.6f, 8.8f), colour);
      list->AddTriangleFilled(p(6.2f, 14.6f), p(7.6f, 7.2f), p(12.4f, 7.2f), colour);
      break;
    case LightPreset::Ring:
      list->AddCircle(centre, 5.1f * u, colour, 28, std::max(1.5f, 2.5f * u));
      break;
    case LightPreset::Softbox:   // the cloth from the side, and the sheet in front of it
      list->AddQuadFilled(p(2.2f, 6.2f), p(9.0f, 2.4f), p(9.0f, 13.6f), p(2.2f, 9.8f), colour);
      list->AddRectFilled(p(11.0f, 1.8f), p(13.2f, 14.2f), colour, u * 0.8f);
      break;
    default:
      DrawIcon(list, Icon::Light, centre, size, colour);
      break;
  }
}

bool DirectorUi::LightPresetList(LightPreset current, LightPreset* out) {
  bool chosen = false;
  const float width = px(262), height = px(40);
  ImDrawList* list = ImGui::GetWindowDrawList();
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  for (int i = 0; i < kLightPresets; ++i) {
    const LightPresetInfo& info = LightPresetAt(i);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##preset", ImVec2(width, height))) {
      *out = info.preset;
      chosen = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::PopID();
    NoteBox(std::string("light-preset:") + info.word);
    const bool hovered = ImGui::IsItemHovered(), now = info.preset == current;
    if (hovered) list->AddRectFilled(at, ImVec2(at.x + width, at.y + height), ImGui::GetColorU32(ImGuiCol_HeaderHovered), px(5));
    const ImU32 ink = now ? color::Accent() : hovered ? color::kText : Hex(0xD0D0D0);
    DrawLightIcon(list, info.preset, info.shape, ImVec2(at.x + px(20), at.y + height * 0.5f), px(18), ink);
    list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(at.x + px(40), at.y + px(4)), ink, info.name);
    DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(40), at.y + px(5) + fonts_.body->FontSize), width - px(48), color::kTextFaint, info.says);
  }
  ImGui::PopStyleVar();
  return chosen;
}

bool DirectorUi::LightPresetPopup(const char* id, ImVec2 at, bool above, LightPreset current, LightPreset* out) {
  ImGui::SetNextWindowPos(at, ImGuiCond_Always, ImVec2(0, above ? 1.0f : 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  const bool open = ImGui::BeginPopup(id);
  ImGui::PopStyleVar(2);
  if (!open) return false;
  const bool chosen = LightPresetList(current, out);
  ImGui::EndPopup();
  return chosen;
}

void DirectorUi::LightMenu(const char* id, ImVec2 at) {
  const float tall = px(12 + 40 * kLightPresets);
  LightPreset chosen = LightPreset::None;
  if (LightPresetPopup(id, ImVec2(at.x, std::min(at.y, ImGui::GetIO().DisplaySize.y - tall - px(8))), false, LightPreset::None, &chosen)) {
    AddOwnLight(chosen);
  }
}

void DirectorUi::ChooseLightPreset(const Item& item, LightPreset preset) {
  if (item.light_preset == preset) return;
  // One that was a point of light so far, and so was never pointed anywhere, shines the way the camera looks.
  const Item fresh;
  const LightAim now = LightAimOf(item);
  const SubjectAt with = GoesWithAt(item);
  CameraView view;
  const bool point = item.light_preset == LightPreset::None && !HasDirection(item) && item.light_yaw == fresh.light_yaw &&
                     item.light_pitch == fresh.light_pitch && host_->View(&view);
  if (Item* to = doc_->EditItem(item.id, "Light preset", "light-preset")) {
    TakePreset(to, preset);
    if (point) PutLight(to, now.position, view.yaw, view.pitch, with);
  }
  doc_->EndGesture();
}

void DirectorUi::StoreLight(const Item& item, LightValue which, const Item& to, const char* gesture) {
  const bool animated = !LightKeysOf(item, which).empty();
  const std::string name = kUndoNames[static_cast<int>(which)];
  Item* edit = doc_->EditItem(item.id, animated ? "Key " + name : "L" + name.substr(1), gesture);
  if (!edit) return;
  if (which == LightValue::Colour) {
    edit->light_hue = to.light_hue;
    edit->light_saturation = to.light_saturation;
  }
  const float value = which == LightValue::Bright ? to.light_bright : which == LightValue::Reach ? to.light_reach : static_cast<float>(to.light_colour);
  if (animated) {
    SetLookKey(&LightKeysOf(*edit, which), doc_->playhead(), ClampLightValue(which, value));
  } else if (which == LightValue::Bright) {
    edit->light_bright = value;
  } else if (which == LightValue::Reach) {
    edit->light_reach = value;
  } else {
    edit->light_colour = to.light_colour;
  }
}

void DirectorUi::LightKeyMark(const Item& item, LightValue which, const std::string& box) {
  const int frame = doc_->playhead();
  const bool here = KeyedAt(item, which, frame);
  const std::string name = kUndoNames[static_cast<int>(which)];
  const bool hit = KeyMark(("##" + box).c_str(), box, here ? 2 : LightKeysOf(item, which).empty() ? 0 : 1,
                           here ? std::string("A key is here: click to take it away")
                                : "Key the " + name + " at the playhead: it then changes over the film from key to key");
  if (!hit) return;
  Item* edit = doc_->EditItem(item.id, here ? "Remove key of " + name : "Key " + name);
  if (!edit) return;
  std::vector<LookKey>* keys = &LightKeysOf(*edit, which);
  if (here) {
    RemoveLookKey(keys, frame);
    return;
  }
  const double time = doc_->time();
  const float value = which == LightValue::Bright   ? LightBrightAt(item, time)
                      : which == LightValue::Reach ? LightReachAt(item, time)
                                                    : static_cast<float>(LightColourAt(item, time));
  if (BentAt(*keys, frame)) InsertLookKey(keys, frame);   // its curve runs on as it did
  SetLookKey(keys, frame, ClampLightValue(which, value));
}

void DirectorUi::LightPresetRow(const Item& item) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  label_indent_ = KeyGutter();
  RowLabel("Preset");
  label_indent_ = 0;
  ImVec2 min = ImGui::GetCursorScreenPos();
  const ImVec2 max(at.x + row_width_, min.y + px(28));
  const float side = px(22);
  int number = 0;
  float widest = 0;   // of the names, so that the well stays as it is from one to the next
  for (int i = 0; i < kLightPresets; ++i) {
    number = LightPresetAt(i).preset == item.light_preset ? i + 1 : number;
    widest = std::max(widest, TextWidth(fonts_.body, LightPresetAt(i).name));
  }
  const std::string title = LightKindTitle(item), count = number ? std::to_string(number) + "/" + std::to_string(kLightPresets) : std::string();
  const float count_width = TextWidth(fonts_.caption, "6/6") + px(8);
  // Wider than the other rows' where the longest name needs it.
  min.x = std::min(min.x, std::max(at.x + KeyGutter() + TextWidth(fonts_.body, "Preset") + px(10), max.x - side * 2 - px(26) - widest - count_width));
  ImDrawList* list = ImGui::GetWindowDrawList();
  ImGui::PushID("light-preset");
  Recessed(list, min, max, px(5), color::kInset);
  // No words at the arrows: they would lie over the name that changes.
  const auto step = [&](const char* id, float left, int by) {
    ImGui::SetCursorScreenPos(ImVec2(left, min.y));
    const bool hit = ImGui::InvisibleButton(id, ImVec2(side, px(28)));
    const bool hovered = ImGui::IsItemHovered();
    NoteBox(std::string("light:preset:") + (by < 0 ? "previous" : "next"));
    if (hovered) list->AddRectFilled(ImVec2(left + px(2), min.y + px(2)), ImVec2(left + side - px(2), max.y - px(2)), color::kRaised, px(4));
    const float x = left + side * 0.5f, y = min.y + px(14), r = px(3.6f) * static_cast<float>(by);
    const ImVec2 arrow[3] = {ImVec2(x - r * 0.5f, y - px(3.6f)), ImVec2(x + r * 0.5f, y), ImVec2(x - r * 0.5f, y + px(3.6f))};
    list->AddPolyline(arrow, 3, hovered ? color::kText : color::kTextDim, 0, std::max(1.0f, px(1.5f)));
    if (hit) ChooseLightPreset(item, NextLightPreset(item.light_preset, by));
  };
  step("##previous", min.x, -1);
  step("##next", max.x - side, 1);
  // The name between them opens the list.
  const float left = min.x + side, right = max.x - side;
  ImGui::SetCursorScreenPos(ImVec2(left, min.y));
  const bool clicked = ImGui::InvisibleButton("##name", ImVec2(std::max(1.0f, right - left), px(28)));
  const bool hovered = ImGui::IsItemHovered(), open = ImGui::IsPopupOpen("##presets");
  NoteBox("light:preset");
  if (hovered || open) list->AddRectFilled(ImVec2(left, min.y + px(2)), ImVec2(right, max.y - px(2)), color::kRaised, px(4));
  DrawLightIcon(list, item.light_preset, item.light_shape, ImVec2(left + px(13), min.y + px(14)), px(17), color::kText);
  const float text_x = left + px(26);
  const bool counted = !count.empty() && right - px(4) - count_width - text_x >= TextWidth(fonts_.body, title);
  DrawTextFit(list, fonts_.body, ImVec2(text_x, min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              right - text_x - (counted ? count_width : px(2)), color::kText, title);
  if (counted) {
    list->AddText(fonts_.caption, fonts_.caption->FontSize,
                  ImVec2(right - count_width + px(4), min.y + std::round((px(28) - fonts_.caption->FontSize) * 0.5f)), color::kTextFaint, count.c_str());
  }
  if (hovered && !open) Tooltip(std::string(LightKindSays(item)) + ". Click for the list", {});
  if (clicked) ImGui::OpenPopup("##presets");
  const float tall = px(12 + 40 * kLightPresets);
  const bool above = ImGui::GetIO().DisplaySize.y - max.y < tall && min.y > tall;
  LightPreset chosen = LightPreset::None;
  const float list_x = std::min(min.x, ImGui::GetIO().DisplaySize.x - px(282));
  if (LightPresetPopup("##presets", ImVec2(list_x, above ? min.y - px(4) : max.y + px(4)), above, item.light_preset, &chosen)) ChooseLightPreset(item, chosen);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

bool DirectorUi::HueField(const char* label, float* hue) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  const ImVec2 min = ImGui::GetCursorScreenPos(), max(at.x + row_width_, min.y + px(28));
  ImGui::PushID(label);
  ImGui::InvisibleButton("##hue", ImVec2(std::max(1.0f, max.x - min.x), px(28)));
  ImGui::PopID();
  field_box_ = Rect{min.x, min.y, max.x - min.x, px(28)};
  const bool active = ImGui::IsItemActive(), hovered = ImGui::IsItemHovered();
  const float band_x = min.x + px(6), band_w = max.x - min.x - px(12), band_y = max.y - px(8), band_h = std::max(3.0f, px(4));
  bool changed = false;
  if (active) {
    const float next = std::round(std::clamp((ImGui::GetIO().MousePos.x - min.x) / std::max(1.0f, max.x - min.x), 0.0f, 1.0f) * 360.0f);
    changed = next != *hue;
    *hue = next;
  }
  ImDrawList* list = ImGui::GetWindowDrawList();
  Recessed(list, min, max, px(5), hovered || active ? color::kInsetHover : color::kInset);
  for (int i = 0; i < 6; ++i) {
    const ImU32 a = Tint(ColourOf({60.0f * static_cast<float>(i), 1, 1})), b = Tint(ColourOf({60.0f * static_cast<float>(i + 1), 1, 1}));
    const float x0 = std::round(band_x + band_w * static_cast<float>(i) / 6), x1 = std::round(band_x + band_w * static_cast<float>(i + 1) / 6);
    list->AddRectFilledMultiColor(ImVec2(x0, band_y), ImVec2(x1, band_y + band_h), a, b, b, a);
  }
  const float x = std::round(band_x + band_w * std::clamp(*hue / 360.0f, 0.0f, 1.0f));
  const float half = std::max(1.0f, px(1.5f));
  list->AddRectFilled(ImVec2(x - half - Pixel(), band_y - px(3)), ImVec2(x + half + Pixel(), band_y + band_h + px(3)), Hex(0x101010), px(1.5f));
  list->AddRectFilled(ImVec2(x - half, band_y - px(3) + Pixel()), ImVec2(x + half, band_y + band_h + px(3) - Pixel()), color::kText, px(1));
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(min.x + px(8), min.y + std::round((px(19) - fonts_.body->FontSize) * 0.5f)), color::kText,
                Format("%.0f\xC2\xB0", *hue).c_str());
  Swatch(list, ImVec2(max.x - px(14), min.y + px(10)), px(5.5f), ColourOf({*hue, 1, 1}));
  if (hovered || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return changed;
}

void DirectorUi::ShowLightAtPlayhead(const Item& item, bool on) {
  Item shown = item;
  shown.hidden = false;
  if (on ? OwnLightOn(shown, doc_->playhead()) : item.keys.empty()) {
    if (Item* edit = doc_->EditItem(item.id, on ? "Show light" : "Hide light")) edit->hidden = !on;
  } else {
    KeyShownLight(on);   // with keys it is one more of them
  }
}

// `item` is a copy: the edits below change the document it is from.
void DirectorUi::DrawLightRows(const Item& item) {
  const double time = doc_->time();
  const int frame = doc_->playhead();
  const auto tip = [&](const char* text) {
    if (!ImGui::IsAnyItemActive() && ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y), ImVec2(field_box_.right(), field_box_.bottom()))) {
      Tooltip(text, {});
    }
  };
  // One of the rows that are the light's for the whole film. The names all start after the keyed ones' diamonds.
  const auto slide = [&](const char* label, const char* box, float* value, float low, float high, const std::string& text, const char* about) {
    label_indent_ = KeyGutter();
    const bool set = SliderField(label, value, low, high, text);
    label_indent_ = 0;
    boxes_[box] = field_box_;
    tip(about);
    light_sliding_ = light_sliding_ || set;
    return set;
  };
  const auto keyed = [&](LightValue which, const char* mark, const char* label, const char* box, float* percent, const std::string& text,
                         const char* about) {
    LightKeyMark(item, which, mark);
    return slide(label, box, percent, 0, 100, text, about);
  };

  LightPresetRow(item);
  {
    // Its keys switch it on and off over the film; without any, the switch is for all of it.
    const bool here = std::binary_search(item.keys.begin(), item.keys.end(), frame);
    const bool mark = KeyMark("##light-key-mark", "light:key", here ? 2 : item.keys.empty() ? 0 : 1,
                              here ? "A key is here: click to take it away" : "Key the light on or off, as it is, at the playhead");
    bool on = OwnLightOn(item, frame);
    const bool was = on;
    const bool turned = ToggleField("Visibility", &on);
    label_indent_ = 0;
    boxes_["light:visible"] = field_box_;
    tip(item.keys.empty() ? "The light is on or off" : "Keys the light on or off at the playhead");
    if (turned) ShowLightAtPlayhead(item, on);
    else if (mark && here) doc_->RemoveKey(item.id, frame);
    else if (mark) KeyShownLight(was);
  }
  if (!item.light_camera) {
    const LightAim aim = LightAimOf(item);
    float elevation = aim.position[1];
    label_indent_ = KeyGutter();
    const bool moved = NumberField("Height", "##light-elevation", &elevation, 0.02f, -10000.0f, 10000.0f, "%.2f m",
                                   "Raise or lower the light's height (or Shift+drag the light in the picture)");
    label_indent_ = 0;
    boxes_["light:elevation"] = field_box_;
    if (moved && !item.locked) {
      float to[3] = {aim.position[0], elevation, aim.position[2]};
      const SubjectAt with = GoesWithAt(item);
      if (Item* edit = doc_->EditItem(item.id, "Light height", "move-light")) MoveLight(edit, to, with);
      light_sliding_ = true;
    }
  }
  if (HasSheet(item)) {
    float roll = item.light_roll;
    if (slide("Rotate", "light:rotate", &roll, -180, 180, Format("%.0f\xC2\xB0", roll), "Turns the light about the way it shines")) {
      if (Item* to = doc_->EditItem(item.id, "Rotate light", "light-rotate")) to->light_roll = std::round(roll);
    }
  }
  float bright = LightBrightAt(item, time) * 100.0f;
  if (keyed(LightValue::Bright, "light:key:bright", "Intensity", "light:bright", &bright, Format("%.0f%%", bright), "How strong the light is")) {
    Item to = item;
    to.light_bright = std::round(bright) / 100.0f;
    StoreLight(item, LightValue::Bright, to, "light-bright");
  }
  if (HasSheet(item)) {
    float size = SheetSize(item);
    if (slide("Size", "light:size", &size, kSheetLeast, kSheetMost, Format("%.2f m", size),
              item.light_preset == LightPreset::Reflector ? "How large it is: a larger one gives more light"
                                                          : "How large it is: a larger one is softer")) {
      if (Item* to = doc_->EditItem(item.id, "Light size", "light-size")) SetSheetSize(to, std::round(size * 20.0f) / 20.0f);
    }
  }
  if (HasBeam(item)) {
    const float most = OuterAngleMost(item);
    float inner = InnerAngle(item), outer = item.light_cone;
    if (slide("Inner Beam Angle", "light:inner", &inner, kInnerLeast, most, Format("%.0f\xC2\xB0", inner), "The middle of the beam, where it is strongest")) {
      if (Item* to = doc_->EditItem(item.id, "Inner beam angle", "light-inner")) SetInnerAngle(to, std::round(inner));
    }
    if (slide("Outer Beam Angle", "light:outer", &outer, kConeLeast, most, Format("%.0f\xC2\xB0", outer), "Where the beam ends")) {
      if (Item* to = doc_->EditItem(item.id, "Outer beam angle", "light-outer")) SetOuterAngle(to, std::round(outer));
    }
  }
  if (host_->StudioLights().modes && IsStudioLight(item)) {
    static const Choice kModes[] = {
        {0.0f, "Everything", "Shines on everything"},
        {1.0f, "Characters", "Shines on people alone"},
        {2.0f, "Surroundings", "Shines on everything but people"},
    };
    Rect well;
    label_indent_ = KeyGutter();
    const int chosen = ChoiceField("Mode", kModes, 3, static_cast<float>(static_cast<int>(item.light_mode)), &well);
    label_indent_ = 0;
    boxes_["light:mode"] = well;
    if (chosen >= 0) {
      if (Item* to = doc_->EditItem(item.id, "Light mode")) to->light_mode = static_cast<LightMode>(chosen);
    }
  }
  const float metres = std::min(LightReachAt(item, time), RangeMost(item));
  float range = RangeShare(item, metres) * 100.0f;
  if (keyed(LightValue::Reach, "light:key:reach", "Range", "light:reach", &range, Format("%.0f%%", range) + Format(metres < 9.95f ? "  %.1f m" : "  %.0f m", metres), "How far the light goes")) {
    Item to = item;
    to.light_reach = RangeMetres(item, std::round(range) / 100.0f);
    StoreLight(item, LightValue::Reach, to, "light-reach");
  }
  const uint32_t rgb = LightColourAt(item, time);
  const HueSat colour = LightHueSat(item, rgb);
  const auto paint = [&](float hue, float saturation, const char* gesture) {
    Item to = item;
    to.light_colour = ChooseHueSat(&to, rgb, hue, saturation);
    StoreLight(item, LightValue::Colour, to, gesture);
    light_sliding_ = true;
  };
  float hue = colour.hue;
  LightKeyMark(item, LightValue::Colour, "light:key:colour");
  const bool hue_set = HueField("Hue", &hue);
  label_indent_ = 0;
  boxes_["light:hue"] = field_box_;
  tip("The colour of the light");
  if (hue_set) paint(hue, colour.saturation, "light-hue");
  float saturation = colour.saturation * 100.0f;
  if (keyed(LightValue::Colour, "light:key:saturation", "Saturation", "light:saturation", &saturation, Format("%.0f%%", saturation),
            "How strong the colour is: 0% is white")) {
    paint(colour.hue, std::round(saturation) / 100.0f, "light-saturation");
  }

  // The five the game has at once, and what becomes of one that is not among them.
  const StudioLightsNow studio = host_->StudioLights();
  std::string note;
  if (IsStudioLight(item) && !studio.why.empty()) {
    note = studio.why + ". This light shines every way, without shadows.";
  } else if (const LightPresetInfo* info = LightPresetOf(item.light_preset); info && studio.missing.find(info->name) != std::string::npos) {
    note = std::string("This version of the game has no ") + info->name + ". This light shines every way, without shadows.";
  } else if (OverTheStudio(doc_->shot(), item.id)) {
    note = "The game has " + std::to_string(kMostStudioLights) + " of these lights at once, and the film uses them. This one shines every way, without shadows.";
  }
  if (!note.empty()) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, note.c_str(), color::Accent());
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(8)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  } else if (item.light_preset == LightPreset::Reflector) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, "A reflector is a weak light. A larger one gives more.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(8)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }
}

}  // namespace gta6d::ui
