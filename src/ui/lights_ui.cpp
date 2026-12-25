// The film's lights in the editor (core/light_track.h): one of the level's lamps or lights taken into the film,
// switched on and off at its keys.
// The outliner lists them, the Light page keys one, the picture shows where they are, and the
// timeline shows when the film has each one on.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/cast.h"
#include "core/light_track.h"
#include "core/own_light.h"
#include "core/studio_light.h"
#include "core/timecode.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr float kPickReachMetres = 60.0f;   // the level's lights offered while picking: this near the camera
constexpr size_t kPickMost = 96;            // and at most this many, the nearest
constexpr double kPickReadSeconds = 0.5;    // read again this often while picking (a lamp may go out)
constexpr float kMarkerReach = 0.022f;      // of the picture's height, around a marker
constexpr float kFrameMetres = 3.0f;        // a double click brings the camera this far from the light

std::string LightDistance(float metres) {
  if (metres < 0) return {};
  return metres < 10.0f ? Format("%.1f m", metres) : Format("%.0f m", metres);
}

// "Lamp, on" / "Spot light, off, held by the film".
// Looked for and not there: a light the level has not (any more), or another level's.
bool Missing(const FilmLightNow& now) { return now.looked && !now.found; }

std::string NowText(LightKind kind, const FilmLightNow& now) {
  if (!now.looked) return LightKindTitle(kind);   // just added: the host has not looked yet
  if (!now.found) return std::string(LightKindTitle(kind)) + ", not found here";
  std::string text = std::string(LightKindTitle(kind)) + (now.on ? ", on" : ", off");
  if (now.shared) {
    text += ", held by another light of the film";
  } else if (now.held) {
    text += ", held by the film";
  }
  return text;
}

bool Own(const Item& item) { return item.kind == ItemKind::Light && item.light == LightKind::Own; }

// "On, warm" / "Off": one of the film's own, as the film has it at `frame`.
std::string OwnText(const Item& item, int frame) {
  if (item.hidden) return "Off for the whole film";
  std::string text = OwnLightOn(item, frame) ? "On" : "Off";
  for (const LightColour& colour : kLightColours) {
    if (colour.rgb != LightColourAt(item, frame)) continue;
    std::string name = colour.name;
    name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
    text += ", " + name;
  }
  if (item.light_shape != LightShape::Point) text += item.light_shape == LightShape::Spot ? ", spot" : ", softbox";
  return text;
}

ImU32 LightTint(uint32_t rgb) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255); }

}  // namespace

int DirectorUi::ShownLight() const {
  int shown = 0;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Light) continue;
    if (shown == 0 || item.id == light_) shown = item.id;
    if (item.id == light_) break;
  }
  return shown;
}

void DirectorUi::StartPickingLight() {
  if (!host_->CanLight()) {
    Notify("The level's lights cannot be reached here.", 2);
    return;
  }
  if (host_->MakesLights()) {
    AddOwnLight();
    return;
  }
  CameraView view;
  if (!host_->View(&view)) {
    Notify("Turn the free camera on first (" + FreeCamKey() + "): a light is picked in the picture.", 2);
    return;
  }
  if (placing_) EndPlacing(false);
  if (following_) EndFollowing(true);
  if (walk_actor_ != 0) EndWalkTool();
  if (drive_vehicle_ != 0) EndDriveTool(true);   // drive_tool.cpp: the drive drawn so far stays
  // vehicles_ui.cpp: the vehicles leave the picture's clicks to the lights while one is picked, so one
  // carried is put down, as Select your actor puts it down, and one turned with the mouse keeps its turn.
  if (placing_vehicle_) EndPlacingVehicle(true);
  if (vehicle_following_) EndVehicleFollowing(true);
  if (props_.placing) EndPlacingProp(true);
  if (props_.following) EndPropFollowing(true);
  picking_light_ = true;
  light_under_ = 0;
  level_lights_at_ = -1;   // read in the next frame
  lights_open_ = true;   // the chip at the foot of the picture says what a click does
}

void DirectorUi::EndPickingLight() {
  picking_light_ = false;
  light_under_ = 0;
  level_lights_.clear();
}

void DirectorUi::AddLightFrom(const LightInfo& light) {
  if (light.item != 0) {
    for (const Item& item : doc_->shot().items) {
      if (item.id == light.item) Notify(item.name + " is that light already.");
    }
    light_ = light.item;
    page_ = Page::Light;
    panels_.right = true;
    return;
  }
  const auto used = [this](const std::string& name) {
    for (const Item& item : doc_->shot().items) {
      if (item.kind == ItemKind::Light && item.name == name) return true;
    }
    return false;
  };
  int number = 1;
  while (used("Light " + std::to_string(number))) ++number;
  const std::string name = "Light " + std::to_string(number);
  // The add and where the light is are one undo step. The selection stays on the camera it was on:
  // the picture is seen through the selected camera.
  const int id = doc_->AddItem(ItemKind::Light, name, "add-light", false);
  if (Item* item = doc_->EditItem(id, "Add light", "add-light")) {
    item->light = light.kind;
    for (int i = 0; i < 3; ++i) item->position[i] = light.position[i];
    item->detail = LightKindTitle(light.kind);
  }
  doc_->EndGesture();
  light_ = id;
  page_ = Page::Light;
  panels_.right = true;
  std::string kind = LightKindTitle(light.kind);   // "Spot light" -> "a spot light"
  if (!kind.empty()) kind[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(kind[0])));
  Notify(name + " added: a " + kind + ", " + (light.on ? "on" : "off") + " now. On or Off at the playhead keys it.", 1);
}

void DirectorUi::AddOwnLight() {
  CameraView view;
  if (!host_->View(&view)) {
    Notify("Turn the free camera on first (" + FreeCamKey() + "): a light is put in front of the camera.", 2);
    return;
  }
  const auto used = [this](const std::string& name) {
    for (const Item& item : doc_->shot().items) {
      if (item.kind == ItemKind::Light && item.name == name) return true;
    }
    return false;
  };
  int number = 1;
  while (used("Light " + std::to_string(number))) ++number;
  const std::string name = "Light " + std::to_string(number);
  // As a light of the level's: one undo step, and the selection stays on its camera.
  const int id = doc_->AddItem(ItemKind::Light, name, "add-light", false);
  if (Item* item = doc_->EditItem(id, "Add light", "add-light")) {
    item->light = LightKind::Own;
    NewLightPlace(view, item->position);
    item->detail = LightKindTitle(LightKind::Own);
  }
  doc_->EndGesture();
  light_ = id;
  page_ = Page::Light;
  panels_.right = true;
  lights_open_ = true;
  Notify(name + " added in front of the camera. Drag its marker in the picture to move it.", 1);
}

void DirectorUi::KeyShownLight(bool on) {
  const int shown = ShownLight();
  if (shown == 0) {
    Notify("Add a light first: the + of the Lights in the outliner.", 2);
    return;
  }
  // A playing film plays on, as a camera key does.
  if (doc_->KeyLight(shown, on)) {
    Notify(std::string(on ? "On" : "Off") + " at " + FormatTimecode(doc_->playhead(), std::max(1, doc_->film().fps)) + ".",
           1);
  } else {
    Notify(std::string("It is ") + (on ? "on" : "off") + " there already.");
  }
}

void DirectorUi::RemoveLight(int item_id) {
  const int before = doc_->selected_id();
  doc_->Select(item_id);
  const Item* item = doc_->selected();
  if (!item || item->kind != ItemKind::Light) {
    doc_->Select(before);
    return;
  }
  const std::string name = item->name;
  const bool own = Own(*item);
  if (key_picks_.item == item_id) {
    ClearPicks(&key_picks_);
    key_focus_ = false;
  }
  if (light_drag_ == item_id) light_drag_ = 0;
  doc_->RemoveSelected();   // the host gives it back to the level as soon as the film lets go of it
  if (before != item_id) doc_->Select(before);
  Notify(own ? "Removed " + name + ". Ctrl+Z brings it back."
             : "Removed " + name + ": it is as the level has it again. Ctrl+Z brings it back.",
         1);
}

// The film's lights in the outliner: a click shows one on the Light page, a double click also brings
// the camera to it.
void DirectorUi::DrawLightList(ImDrawList* list, float width) {
  if (!host_->CanLight()) {
    bool any = false;
    for (const Item& item : doc_->shot().items) any = any || item.kind == ItemKind::Light;
    if (!any) return;   // a host without lights lists those of a film made where there were some
  }
  ImGui::Dummy(ImVec2(width, px(8)));
  {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    EtchH(list, at.x + px(14), at.x + width - px(14), at.y);
  }
  int lights = 0;
  for (const Item& item : doc_->shot().items) lights += item.kind == ItemKind::Light ? 1 : 0;
  const std::string count = lights == 0 ? "None" : lights == 1 ? "1 light" : std::to_string(lights) + " lights";
  if (FoldHeader("Lights", &lights_open_, count, true,
                 host_->MakesLights() ? "Add a light in front of the camera"
                 : picking_light_     ? "Stop picking a light"
                                      : "Add a light: click one of the level's lights in the picture")) {
    if (picking_light_) {
      EndPickingLight();
    } else {
      StartPickingLight();
    }
  }
  if (!lights_open_) return;
  int remove = 0;
  int framed = 0;
  bool any = false;
  for (const Item& item : doc_->shot().items) {
    if (item.kind != ItemKind::Light) continue;
    any = true;
    const FilmLightNow now = host_->FilmLight(item.id);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = px(42);
    ImGui::PushID(item.id);
    if (ImGui::InvisibleButton("##light", ImVec2(width, height))) {
      light_ = item.id;
      page_ = Page::Light;
      panels_.right = true;
    }
    ImGui::SetItemAllowOverlap();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) framed = item.id;
    const bool hovered = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + width, at.y + height));
    const bool current = item.id == light_ && page_ == Page::Light;
    RowPlate(list, ImVec2(at.x + px(6), at.y + px(1)), ImVec2(at.x + width - px(6), at.y + height - px(1)), current, hovered);
    TapeStrip(list, ImVec2(at.x + px(14), at.y + px(10)), ImVec2(at.x + px(19), at.y + height - px(10)), Tape(item.tape),
              px(1.5f));
    // The bulb lit while the light is on in the game, dark while off, faint when it is not here.
    const bool own = Own(item);
    const ImU32 bulb = own ? (OwnLightOn(item, doc_->playhead()) ? LightTint(LightColourAt(item, doc_->time())) : color::kTextDim)
                       : Missing(now) ? WithAlpha(color::kTextDim, 90)
                       : now.found && now.on ? color::Accent()
                                             : color::kTextDim;
    DrawIcon(list, Icon::Light, ImVec2(at.x + px(36), at.y + height * 0.5f), px(17), bulb);
    const std::string distance = !hovered ? LightDistance(now.distance) : std::string();
    const float distance_width = distance.empty() ? 0.0f : TextWidth(fonts_.caption, distance) + px(8);
    const float text_x = at.x + px(54);
    const float room = width - (text_x - at.x) - (hovered ? px(40) : px(14)) - distance_width;
    const ImU32 name_colour =
        (!own && Missing(now)) || item.hidden ? color::kTextFaint : current ? color::kText : Hex(0xD0D0D0);
    DrawTextFit(list, fonts_.body, ImVec2(text_x, at.y + px(5)), room, name_colour, item.name);
    std::string caption = own ? OwnText(item, doc_->playhead()) : NowText(item.light, now);
    if (item.hidden && !own) caption += ", left to the level";
    DrawTextFit(list, fonts_.caption, ImVec2(text_x, at.y + px(6) + fonts_.body->FontSize + px(1)), room, color::kTextFaint,
                caption);
    if (!distance.empty()) {
      list->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(at.x + width - px(14) - TextWidth(fonts_.caption, distance),
                           at.y + std::round((height - fonts_.caption->FontSize) * 0.5f)),
                    color::kTextFaint, distance.c_str());
    }
    if (hovered) {
      if (IconButton("remove", Icon::Close, ImVec2(at.x + width - px(36), at.y + std::round((height - px(24)) * 0.5f)), px(24),
                     "Remove " + item.name + " from the film", {})) {
        remove = item.id;
      }
      if (!ImGui::IsItemHovered()) Tooltip(item.name + ": click to show it, double-click to bring the camera to it", {});
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + height));
    ImGui::Dummy(ImVec2(width, 0));
  }
  if (!any) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x + px(14), at.y + px(2), width - px(28),
         host_->MakesLights() ? "No lights yet. Click + to put one in front of the camera."
         : picking_light_     ? "Click a light in the picture: the lit dots are on, the dark ones off. Esc gives up."
                              : "No lights yet. Click + and then one of the level's lights in the picture to switch it on "
                                "and off in the film.");
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y));
  }
  // Last: both change what the rows were drawn from.
  if (framed != 0) {
    for (const Item& item : doc_->shot().items) {
      if (item.id != framed || item.light_camera) continue;
      const std::string name = item.name;
      if (!host_->FramePoint(LightAimOf(item).position, kFrameMetres)) Notify("The camera cannot be brought to " + name + " now.", 2);
      break;
    }
  }
  if (remove) RemoveLight(remove);
}

// The light chosen in the outliner (the first, if none is): what it is, whether the film switches it,
// how it is now, and its keys: on or off from each of them on, as the level has it before the first.
void DirectorUi::DrawLightPage() {
  ImDrawList* list = ImGui::GetWindowDrawList();
  if (host_->MakesLights()) {
    const Item* lens = nullptr;
    for (const Item& light : doc_->shot().items) {
      if (Own(light) && light.light_camera && (!lens || light.id == light_)) lens = &light;
    }
    const int frame = doc_->playhead();
    const bool lit = lens && OwnLightOn(*lens, frame);
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float mid = top.x + row_width_ * 0.5f;
    const bool flash = TextButton("##camera-flash", "Camera flash", top, ImVec2(mid - px(2), top.y + px(30)),
                                  "Flash the active camera for 0.12 seconds at the playhead");
    NoteBox("light:flash");
    const bool toggle = TextButton("##camera-light", lit ? "Light off" : "Camera light", ImVec2(mid + px(2), top.y),
                                   ImVec2(top.x + row_width_, top.y + px(30)), "Switch the camera light from this frame");
    NoteBox("light:camera");
    if (flash || toggle) {
      if (lens && lens->locked) {
        Notify("Unlock the camera light first.", 2);
      } else {
        const int id = lens ? lens->id : doc_->AddItem(ItemKind::Light, "Camera light", "camera-light", false);
        if (Item* edit = doc_->EditItem(id, flash ? "Camera flash" : "Camera light", "camera-light")) {
          if (!lens) {
            edit->light = LightKind::Own;
            edit->light_camera = true;
            edit->light_colour = 0xFFFFFF;
            edit->light_bright = LightBrightOfPower(flash ? 3700.0f : 1500.0f);
          }
          edit->hidden = false;
          CameraLightCue(*edit, frame, doc_->film().fps, doc_->shot().length, flash);
          light_ = id;
          lights_open_ = true;
        }
        doc_->EndGesture();
      }
    }
    ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + px(39)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const int shown_id = ShownLight();
  const Item* chosen = nullptr;
  for (const Item& item : doc_->shot().items) {
    if (item.id == shown_id) chosen = &item;
  }
  if (!chosen) {
    Note(fonts_.body, at.x, at.y, row_width_,
         host_->MakesLights()
             ? "No lights yet. Add a light puts one in front of the camera: drag its marker in the picture to where it "
               "should be, and give it a colour here. It lights the film's stills and videos too."
             : host_->CanLight()
                   ? "No lights yet. Click Add a light, then one of the level's lights in the picture: the film switches it on "
                     "and off at its keys, and gives it back to the level as it was afterwards."
                   : "The level's lights cannot be reached here.");
    if (host_->CanLight()) {
      const ImVec2 button_at = ImGui::GetCursorScreenPos();
      if (TextButton("##add-light", picking_light_ ? "Stop picking" : "Add a light", ImVec2(button_at.x, button_at.y + px(8)),
                     ImVec2(button_at.x + row_width_, button_at.y + px(38)),
                     host_->MakesLights() ? "Puts a light in front of the camera"
                     : picking_light_     ? "Stop picking a light"
                                          : "Shows the level's lights in the picture: click one to add it")) {
        if (picking_light_) {
          EndPickingLight();
        } else {
          StartPickingLight();
        }
      }
      NoteBox("light:add");
      ImGui::SetCursorScreenPos(ImVec2(button_at.x, button_at.y + px(46)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
    return;
  }
  // Copies: the edits below change the document the item lies in.
  const Item item = *chosen;
  light_ = item.id;
  const int fps = std::max(1, doc_->film().fps);
  const FilmLightNow now = host_->FilmLight(item.id);
  const bool own = Own(item);

  TapeStrip(list, ImVec2(at.x, at.y + px(4)), ImVec2(at.x + px(5), at.y + px(46)), Tape(item.tape), px(1.5f));
  {
    ImGui::PushFont(fonts_.title);
    std::string typed = item.name;
    if (TitleField("##light-name", &typed, ImVec2(at.x + px(12), at.y + px(1)), row_width_ - px(12), px(30), px(6), px(5)) &&
        !typed.empty()) {
      if (Item* edit = doc_->EditItem(item.id, "Rename " + item.name, "name")) edit->name = typed;
    }
    if (ImGui::IsItemDeactivated()) doc_->EndGesture();
    ImGui::PopFont();
  }
  std::string caption = own ? OwnText(item, doc_->playhead()) : NowText(item.light, now);
  if (now.distance >= 0) caption += ", " + LightDistance(now.distance) + " away";
  DrawTextFit(list, fonts_.caption, ImVec2(at.x + px(18), at.y + px(32)), row_width_ - px(18), color::kTextFaint, caption);
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(52)));
  ImGui::Dummy(ImVec2(row_width_, 0));

  if (!own) {
    bool follows = !item.hidden;
    if (ToggleField("Switched by film", &follows)) {
      if (Item* edit = doc_->EditItem(item.id, follows ? "Switch light by the film" : "Leave light to the level")) {
        edit->hidden = !follows;
      }
    }
  } else {
    // What it is like, each with its key diamond before its name: a click keys the value at the playhead
    // or takes the key there away. With keys the row shows what they make of the value at the playhead,
    // and set there it is keyed there; without, it is the light's own for the whole film.
    const int light_id = item.id;
    const int frame = doc_->playhead();
    const double time = doc_->time();
    const auto keyed_at = [&](LightValue which) {
      const std::vector<LookKey>& keys = LightKeysOf(item, which);
      return std::any_of(keys.begin(), keys.end(), [frame](const LookKey& key) { return key.frame == frame; });
    };
    const auto mark = [&](LightValue which) {
      const bool here = keyed_at(which);
      const std::string title = LightValueTitle(which);
      ImGui::PushID(LightValueName(which));
      const bool hit = KeyMark("##key", std::string("light:key:") + LightValueName(which),
                               here ? 2 : LightKeysOf(item, which).empty() ? 0 : 1,
                               here ? std::string("A key is here: click to take it away")
                                    : "Key the light's " + title + " at the playhead: it then changes over the film from key to key");
      ImGui::PopID();
      return hit;
    };
    // Set by its row: a key at the playhead where it has keys, the light's own value where it has none.
    const auto store = [&](LightValue which, float value, const char* label, const char* gesture) {
      const bool animated = !LightKeysOf(item, which).empty();
      std::string plain = label;   // "Light brightness", or "Key light brightness" where it has keys
      plain[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(plain[0])));
      Item* edit = doc_->EditItem(light_id, animated ? std::string("Key ") + label : plain, gesture);
      if (!edit) return;
      if (animated) {
        SetLookKey(&LightKeysOf(*edit, which), frame, ClampLightValue(which, value));
      } else if (which == LightValue::Bright) {
        edit->light_bright = value;
      } else if (which == LightValue::Reach) {
        edit->light_reach = value;
      } else {
        edit->light_colour = static_cast<uint32_t>(value);
      }
    };
    // Its diamond clicked: the key here away, or the value as it is keyed here.
    const auto toggle = [&](LightValue which, float value, const char* label) {
      const bool here = keyed_at(which);
      Item* edit = doc_->EditItem(light_id, here ? std::string("Remove key of ") + label : std::string("Key ") + label);
      if (!edit) return;
      if (here) {
        RemoveLookKey(&LightKeysOf(*edit, which), frame);
      } else {
        std::vector<LookKey>* keys = &LightKeysOf(*edit, which);
        if (BentAt(*keys, frame)) InsertLookKey(keys, frame);   // its curve runs on as it did
        SetLookKey(keys, frame, ClampLightValue(which, value));
      }
    };
    const bool colour_mark = mark(LightValue::Colour);
    uint32_t colour = LightColourAt(item, time);
    const bool colour_chosen = LightColourField("Colour", &colour);
    label_indent_ = 0;
    if (colour_chosen) {
      store(LightValue::Colour, static_cast<float>(colour), "light colour", "");
    } else if (colour_mark) {
      toggle(LightValue::Colour, static_cast<float>(colour), "light colour");
    }
    const bool bright_mark = mark(LightValue::Bright);
    float bright = LightBrightAt(item, time) * 100.0f;
    const bool bright_set = SliderField("Brightness", &bright, 0.0f, 100.0f, Format("%.0f", bright));
    label_indent_ = 0;
    boxes_["light:bright"] = field_box_;
    if (bright_set) {
      store(LightValue::Bright, bright / 100.0f, "light brightness", "light-bright");
      light_sliding_ = true;
    } else if (bright_mark) {
      toggle(LightValue::Bright, bright / 100.0f, "light brightness");
    }
    const bool reach_mark = mark(LightValue::Reach);
    float reach = LightReachAt(item, time);
    const float reach_most = IsStudioLight(item) ? kStudioReachMost : kLightReachMost;
    const bool reach_set = SliderField("Reach", &reach, kLightReachLeast, reach_most, Format("%.0f m", std::min(reach, reach_most)));
    label_indent_ = 0;
    boxes_["light:reach"] = field_box_;
    if (reach_set) {
      store(LightValue::Reach, std::round(reach * 2.0f) * 0.5f, "light reach", "light-reach");
      light_sliding_ = true;
    } else if (reach_mark) {
      toggle(LightValue::Reach, reach, "light reach");
    }
    DrawLightShape(item);   // light_shape_ui.cpp
    // A slider's drag is one step of undo: it ends when the button is let go.
    if (light_sliding_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      doc_->EndGesture();
      light_sliding_ = false;
    }
    const ImVec2 button_at = ImGui::GetCursorScreenPos();
    if (TextButton("##light-here", item.light_camera ? "Detach from camera" : "Follow camera",
                   ImVec2(button_at.x, button_at.y + px(2)), ImVec2(button_at.x + row_width_, button_at.y + px(30)),
                   item.light_camera ? "Leave the light here in the scene" : "Move with the active lens throughout the shot")) {
      CameraView view;
      if (item.locked) {
        Notify("Unlock the light first.", 2);
      } else if (!host_->View(&view)) {
        Notify("Turn the free camera on first (" + FreeCamKey() + ").", 2);
      } else if (Item* edit = doc_->EditItem(item.id, item.light_camera ? "Detach light" : "Follow camera")) {
        // Preserve the state before the first key when moving between world and camera defaults.
        if (edit->keys.empty() || edit->keys.front() > 0) {
          edit->keys.insert(edit->keys.begin(), 0);
          edit->switches.insert(edit->switches.begin(), item.light_camera ? 0 : 1);
        }
        edit->light_camera = !item.light_camera;
        edit->light_follow = 0;
        for (int i = 0; i < 3; ++i) edit->position[i] = view.position[i];
        if (item.light_camera && item.light_shape != LightShape::Point) PutLight(edit, view.position, view.yaw, view.pitch, {});
        Notify(item.name + (edit->light_camera ? " follows the camera." : " stays here."), 1);
      }
    }
    NoteBox("light:here");
    ImGui::SetCursorScreenPos(ImVec2(button_at.x, button_at.y + px(36)));
    if (!item.light_camera) {
      Note(fonts_.caption, button_at.x, button_at.y + px(36), row_width_,
           "Drag the light's marker in the picture to move it in the scene.");
      ImGui::Dummy(ImVec2(row_width_, px(4)));
    } else {
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
  }

  // At the playhead: on or off from here on, a key at the playhead (a new one, or the one there).
  bool unkey_here = false;
  Section("At the playhead", false);
  {
    static const Choice kSwitch[] = {
        {1.0f, "On", "On from the playhead until the next key"},
        {0.0f, "Off", "Off from the playhead until the next key"},
    };
    const int here = LightAt(item, doc_->playhead());
    // One of the film's own is on where no key says otherwise.
    const float value = here == kLightAsTheLevelHasIt ? (own ? 1.0f : std::nanf("")) : static_cast<float>(here);
    // Its key diamond before the name, as the Look page's values have theirs: a click keys the light
    // as it is at the playhead, or takes the key there away.
    const bool keyed = std::binary_search(item.keys.begin(), item.keys.end(), doc_->playhead());
    const bool mark = KeyMark("##light-key-mark", "light:key", keyed ? 2 : item.keys.empty() ? 0 : 1,
                              keyed ? "A key is here: click to take it away" : "Key the light as it is at the playhead");
    Rect well;
    const int clicked = ChoiceField("Light", kSwitch, 2, value, &well);
    label_indent_ = 0;
    boxes_["light:switch"] = well;
    if (clicked >= 0) {
      KeyShownLight(clicked == 0);
    } else if (mark && keyed) {
      unkey_here = true;   // at the page's end: it changes the light the page is drawn from
    } else if (mark) {
      KeyShownLight(here != 0);
    }
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    const std::string note =
        here == kLightAsTheLevelHasIt
            ? (own ? item.keys.empty() ? "On for the whole film. Off keys it off from the playhead on."
                                       : "On until its first key."
                   : "Before its first key the light is as the level has it.")
            : keyed ? std::string("Keyed here, at ") + FormatTimecode(doc_->playhead(), fps) + "."
                    : std::string("As its key before the playhead says.");
    Note(fonts_.caption, note_at.x, note_at.y + px(2), row_width_, note.c_str());
    ImGui::SetCursorScreenPos(ImVec2(note_at.x, ImGui::GetCursorScreenPos().y + px(4)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  // Its keys: a click goes there, the x removes one.
  Section("Keys", false);
  int go_to = -1;
  int remove_key = -1;
  for (size_t i = 0; i < item.keys.size(); ++i) {
    const int frame = item.keys[i];
    const bool on = i >= item.switches.size() || item.switches[i] != 0;
    const ImVec2 row_at = ImGui::GetCursorScreenPos();
    const float height = px(30);
    ImGui::PushID(frame);
    if (ImGui::InvisibleButton("##light-key", ImVec2(row_width_, height))) go_to = frame;
    ImGui::SetItemAllowOverlap();
    const bool hovered = ImGui::IsMouseHoveringRect(row_at, ImVec2(row_at.x + row_width_, row_at.y + height));
    const bool here = frame == doc_->playhead();
    RowPlate(list, row_at, ImVec2(row_at.x + row_width_, row_at.y + height - px(1)), here, hovered);
    DrawIcon(list, Icon::Light, ImVec2(row_at.x + px(14), row_at.y + height * 0.5f), px(14),
             on ? color::Accent() : color::kTextFaint);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(row_at.x + px(30), row_at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                  here ? color::kText : Hex(0xD0D0D0), FormatTimecode(frame, fps).c_str());
    const char* word = on ? "On" : "Off";
    const float word_x = row_at.x + row_width_ - (hovered ? px(40) : px(10)) - TextWidth(fonts_.body, word);
    list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(word_x, row_at.y + std::round((height - fonts_.body->FontSize) * 0.5f)),
                  on ? color::Accent() : color::kTextDim, word);
    if (hovered) {
      if (IconButton("remove", Icon::Close, ImVec2(row_at.x + row_width_ - px(30), row_at.y + std::round((height - px(22)) * 0.5f)),
                     px(22), "Remove this key", {})) {
        remove_key = frame;
      }
      if (!ImGui::IsItemHovered()) Tooltip("Click to go to this key", {});
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(row_at.x, row_at.y + height));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }
  if (item.keys.empty()) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, note_at.x, note_at.y + px(2), row_width_,
         item.light_camera ? "Off until its first key. Click Camera flash or Camera light above." :
         own ? "No keys: the light is on for the whole film. Move the playhead and choose Off above to switch it there."
             : "No keys yet: the light is as the level has it. Move the playhead and choose On or Off above.");
    ImGui::SetCursorScreenPos(ImVec2(note_at.x, ImGui::GetCursorScreenPos().y + px(4)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  // How the game keeps it, when there is something to say.
  if (!own && (Missing(now) || now.fights > 0)) {
    const ImVec2 note_at = ImGui::GetCursorScreenPos();
    const std::string note =
        Missing(now) ? "The level has no " + std::string(LightKindTitle(item.light)) +
                         " where this one was: the film was made in another place, or the level changed."
                   : "The level switched it back " + std::to_string(now.fights) +
                         (now.fights == 1 ? " time" : " times") + " while the film held it; the film switched it again.";
    Note(fonts_.caption, note_at.x, note_at.y + px(8), row_width_, note.c_str());
    ImGui::SetCursorScreenPos(ImVec2(note_at.x, ImGui::GetCursorScreenPos().y + px(4)));
    ImGui::Dummy(ImVec2(row_width_, 0));
  }

  // Last: they change the light the page was drawn from.
  if (go_to >= 0) {
    StopPlayback();
    doc_->SetPlayhead(go_to);
  }
  if (unkey_here && remove_key < 0) remove_key = doc_->playhead();
  if (remove_key >= 0 && doc_->RemoveKey(item.id, remove_key)) Notify("Key removed. Ctrl+Z brings it back.", 1);
}

// The level's lights as dots while the Lights' + picks one (lit ones in the accent, dark ones grey,
// those of the film ringed in their tape colour), and a ring at the light the Light page shows.
bool DirectorUi::LightsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying) {
  if (host_->MakesLights()) return OwnLightsInPicture(list, view, aspect, hovered, flying);
  const auto at = [&](const float world[3], ImVec2* out) {
    float u = 0, v = 0;
    if (!PictureOf(view, aspect, world, &u, &v)) return false;
    if (u < -0.05f || u > 1.05f || v < -0.05f || v > 1.05f) return false;
    *out = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    return true;
  };
  // The light the Light page shows: a ring around where it is, in its tape colour.
  if (page_ == Page::Light && panels_.right && !picking_light_) {
    for (const Item& item : doc_->shot().items) {
      if (item.id != ShownLight()) continue;
      ImVec2 centre;
      if (!at(item.position, &centre)) break;
      const float r = px(11);
      list->AddCircle(centre, r + px(1.5f), IM_COL32(0, 0, 0, 130), 32, px(3.5f));
      list->AddCircle(centre, r, Tape(item.tape), 32, px(2.0f));
      const FilmLightNow now = host_->FilmLight(item.id);
      DrawIcon(list, Icon::Light, centre, px(13), now.found && now.on ? color::Accent() : color::kTextDim);
      break;
    }
  }
  if (!picking_light_) return false;

  const double now_s = ImGui::GetTime();
  if (level_lights_at_ < 0 || now_s - level_lights_at_ >= kPickReadSeconds) {
    level_lights_ = host_->LevelLights(kPickReachMetres, kPickMost);
    level_lights_at_ = now_s;
  }
  // The one under the pointer: the nearest dot within reach, the nearer light of two on one spot.
  const ImGuiIO& io = ImGui::GetIO();
  const LightInfo* under = nullptr;
  float best = kMarkerReach * monitor_.h;
  for (const LightInfo& light : level_lights_) {
    ImVec2 centre;
    if (!at(light.position, &centre)) continue;
    const float dx = centre.x - io.MousePos.x, dy = centre.y - io.MousePos.y;
    const float d = std::sqrt(dx * dx + dy * dy);
    if (hovered && !flying && (d < best || (under && std::fabs(d - best) < px(1) && light.distance < under->distance))) {
      best = d;
      under = &light;
    }
  }
  light_under_ = under ? under->id : 0;
  // Farthest first, so that the near ones are drawn over them.
  std::vector<const LightInfo*> order;
  order.reserve(level_lights_.size());
  for (const LightInfo& light : level_lights_) order.push_back(&light);
  std::sort(order.begin(), order.end(), [](const LightInfo* a, const LightInfo* b) { return a->distance > b->distance; });
  for (const LightInfo* light : order) {
    ImVec2 centre;
    if (!at(light->position, &centre)) continue;
    const bool lit = light == under;
    const float r = lit ? px(9) : px(6.5f);
    list->AddCircleFilled(centre, r + px(2), IM_COL32(0, 0, 0, 150), 24);
    list->AddCircleFilled(centre, r, light->on ? color::Accent() : Hex(0x5A5A5A), 24);
    list->AddCircle(centre, r, light->on ? Shade(color::Accent(), 1.3f) : Hex(0x9A9A9A), 24, std::max(1.0f, px(1.2f)));
    if (light->item != 0) {
      // Already the film's: ringed in its tape colour.
      for (const Item& item : doc_->shot().items) {
        if (item.id == light->item) list->AddCircle(centre, r + px(4), Tape(item.tape), 24, px(2));
      }
    }
    if (lit) list->AddCircle(centre, r + px(7), color::kText, 24, px(1.5f));
  }
  // What a click does, in a chip at the foot of the picture.
  std::string text;
  if (under) {
    text = std::string(LightKindTitle(under->kind)) + (under->on ? ", on" : ", off");
    if (under->distance >= 0) text += ", " + LightDistance(under->distance);
    text += under->item != 0 ? ": in the film already (click to show it)" : ": click to add it to the film";
  } else {
    text = level_lights_.empty() ? "No lights within " + Format("%.0f m", kPickReachMetres) + " of the camera (Esc gives up)"
                                 : "Click a light to add it to the film: lit dots are on, grey ones off (Esc gives up)";
  }
  const float width = TextWidth(fonts_.caption, text) + px(14);
  const ImVec2 chip_min(monitor_.x + px(10), monitor_.y + monitor_.h - fonts_.caption->FontSize - px(18));
  const ImVec2 chip_max(chip_min.x + width, chip_min.y + fonts_.caption->FontSize + px(8));
  Glass(list, chip_min, chip_max, px(4), 200);
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(7), chip_min.y + px(4)), color::Accent(),
                text.c_str());
  if (under && !flying) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (ImGui::IsItemActivated() && !flying) {
    if (under) {
      const LightInfo chosen = *under;
      EndPickingLight();
      AddLightFrom(chosen);
    }
    return true;   // no actor is picked meanwhile
  }
  return true;
}

// A row of colours in one well: a click gives the light that colour. The one it has stands on a raised
// face.
bool DirectorUi::LightColourField(const char* label, uint32_t* rgb) {
  // The whole row, without a word before it: eight colours need the room, and say what they are.
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float height = px(28);
  const ImVec2 box_min(at.x + label_indent_, at.y);   // after the row's key diamond, where it has one
  const float cell = std::floor((row_width_ - label_indent_) / static_cast<float>(kLightColourCount));
  ImDrawList* list = ImGui::GetWindowDrawList();
  bool changed = false;
  ImGui::PushID(label);
  Recessed(list, box_min, ImVec2(box_min.x + cell * kLightColourCount, box_min.y + height), px(5), color::kInset);
  for (int i = 0; i < kLightColourCount; ++i) {
    const ImVec2 cell_min(box_min.x + cell * static_cast<float>(i), box_min.y);
    ImGui::SetCursorScreenPos(cell_min);
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##colour", ImVec2(cell, height)) && kLightColours[i].rgb != *rgb) {
      *rgb = kLightColours[i].rgb;
      changed = true;
    }
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    NoteBox(std::string("light:colour:") + kLightColours[i].name);
    if (hovered) Tooltip(kLightColours[i].name, {});
    if (kLightColours[i].rgb == *rgb) {
      const ImVec2 thumb_min(std::round(cell_min.x + px(2)), box_min.y + px(2));
      const ImVec2 thumb_max(std::round(cell_min.x + cell - px(2)), box_min.y + height - px(2));
      SoftShadow(list, thumb_min, thumb_max, px(4), px(3), 120);
      Raised(list, thumb_min, thumb_max, px(4), Hex(0x505050), Hex(0x3E3E3E));
    }
    ImVec2 min, max;
    Swatch(list, ImVec2(cell_min.x + cell * 0.5f, box_min.y + height * 0.5f), std::min(px(8), cell * 0.5f - px(4)),
           kLightColours[i].rgb, &min, &max);
    if (hovered) {
      list->AddRect(ImVec2(min.x - px(3), min.y - px(3)), ImVec2(max.x + px(3), max.y + px(3)), WithAlpha(color::kText, 110),
                    px(6), 0, Pixel());
    }
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return changed;
}

bool DirectorUi::OwnLightsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying) {
  const bool shown = page_ == Page::Light && panels_.right;
  const ImGuiIO& io = ImGui::GetIO();
  const float u = (io.MousePos.x - monitor_.x) / monitor_.w;
  const float v = (io.MousePos.y - monitor_.y) / monitor_.h;
  // The one the pointer holds goes where the pointer goes, until the button is let go.
  if (light_drag_ != 0) {
    const Item* held = nullptr;
    for (const Item& item : doc_->shot().items) {
      if (item.id == light_drag_ && Own(item)) held = &item;
    }
    if (!held || !shown || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (light_drag_moved_) doc_->EndGesture();
      light_drag_ = 0;
      light_drag_moved_ = false;
    } else {
      float to[3];
      const LightAim from = LightAimOf(*held);
      if (DragLight(view, aspect, u - light_drag_du_, v - light_drag_dv_, from.position, to)) {
        const float moved = std::fabs(to[0] - from.position[0]) + std::fabs(to[1] - from.position[1]) +
                            std::fabs(to[2] - from.position[2]);
        if (moved > 0.002f) {
          const SubjectAt with = GoesWithAt(*held);
          if (Item* edit = doc_->EditItem(light_drag_, "Move light", "move-light")) {
            MoveLight(edit, to, with);
            light_drag_moved_ = true;
          }
        }
      }
    }
  }
  if (!shown) return false;
  const auto at = [&](const float world[3], ImVec2* out) {
    float pu = 0, pv = 0;
    if (!PictureOf(view, aspect, world, &pu, &pv)) return false;
    if (pu < -0.05f || pu > 1.05f || pv < -0.05f || pv > 1.05f) return false;
    *out = ImVec2(monitor_.x + pu * monitor_.w, monitor_.y + pv * monitor_.h);
    return true;
  };
  // Every light of the film's own has a marker; the one the page shows is ringed in its tape colour.
  const int shown_id = ShownLight();
  const Item* under = nullptr;
  ImVec2 under_at;
  float best = px(16);
  for (const Item& item : doc_->shot().items) {
    if (!Own(item) || item.light_camera) continue;
    ImVec2 centre;
    const LightAim aim = LightAimOf(item);
    if (item.id == shown_id) DrawLightCone(list, view, aspect, item, aim);
    if (!at(aim.position, &centre)) continue;
    const bool on = OwnLightOn(item, doc_->playhead());
    const bool chosen = item.id == shown_id;
    const float r = chosen ? px(11) : px(8);
    list->AddCircleFilled(centre, r + px(1.5f), IM_COL32(0, 0, 0, 150), 32);
    list->AddCircle(centre, r, chosen ? Tape(item.tape) : Hex(0x9A9A9A), 32, px(chosen ? 2.0f : 1.2f));
    DrawIcon(list, Icon::Light, centre, chosen ? px(13) : px(10), on ? LightTint(LightColourAt(item, doc_->time())) : color::kTextDim);
    boxes_["light-marker:" + std::to_string(item.id)] = Rect{centre.x - r, centre.y - r, r * 2.0f, r * 2.0f};
    const float dx = centre.x - io.MousePos.x, dy = centre.y - io.MousePos.y;
    const float d = std::sqrt(dx * dx + dy * dy);
    if (hovered && !flying && light_drag_ == 0 && d < best) {
      best = d;
      under = &item;
      under_at = centre;
    }
  }
  if (light_drag_ != 0) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    return true;
  }
  if (!under) return false;
  ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (ImGui::IsItemActivated()) {
    light_ = under->id;
    light_drag_ = under->id;
    light_drag_du_ = (io.MousePos.x - under_at.x) / monitor_.w;
    light_drag_dv_ = (io.MousePos.y - under_at.y) / monitor_.h;
    light_drag_moved_ = false;
  } else {
    Tooltip(under->name + ": drag to move it", {});
  }
  return true;
}

}  // namespace gta6d::ui
