// The chosen light moved with the controls that fly the camera, while the camera stands still, as the game's photo mode has
// it: the switch between the two on the Light page and its key, the moment the camera gets its controls back
// (core/light_flight.h), and the light put where the camera is or back to how its preset begins.

#include <algorithm>
#include <string>
#include <vector>

#include "core/keymap.h"
#include "core/light_flight.h"
#include "core/light_place.h"
#include "core/light_preset.h"
#include "ui/director_ui.h"
#include "ui/light_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr char kFlight[] = "fly-light";   // the gesture: one flight is one step of undo

}  // namespace

// What there is to a light by the names it goes by in the photo mode, for the search of actions as well.
void DirectorUi::LightActions(const std::function<void(const char*, const char*, const char*, std::function<void()>)>& add) {
  for (int i = 0; i < kLightPresets; ++i) {
    const LightPresetInfo& info = LightPresetAt(i);
    add((std::string("add-light-") + info.word).c_str(), (std::string("Add a light: ") + info.name).c_str(), "Light", [this, preset = info.preset] {
      if (host_->MakesLights()) AddOwnLight(preset);
      else StartPickingLight();
    });
  }
  const auto page = [this] {
    page_ = Page::Light;
    panels_.right = true;
  };
  add("lighting", "Lighting: preset, intensity, beam angle, size, range, hue, saturation", "Light", page);
  add("lighting-more", "Lighting: visibility, rotate, inner and outer beam angle", "Light", page);
  add("light-camera", "Move the light, or the camera", "Light", [this] { SwitchLightOrCamera(); });
  add("light-snap", "Snap the light to the camera", "Light", [this] { SnapLightToCamera(); });
  add("light-restore", "Restore default: the light as its preset begins", "Light", [this] { RestoreLight(); });
}

const Item* DirectorUi::OwnLightShown() const {
  if (page_ != Page::Light || !panels_.right || panels_.clean) return nullptr;
  const int shown = ShownLight();
  for (const Item& item : doc_->shot().items) {
    if (item.id == shown) return item.light == LightKind::Own ? &item : nullptr;
  }
  return nullptr;
}

std::string DirectorUi::LightFlightRefused() const {
  const Item* light = OwnLightShown();
  if (!light) return "Choose a light on the Light page first.";
  if (light->light_camera) return light->name + " moves with the camera.";
  if (light->locked) return "Unlock the light first.";
  if (!host_->CanFly()) return "Turn the free camera on first (" + FreeCamKey() + ").";
  if (!host_->CanFlyLight()) return "Lights cannot be flown here. Drag one in the picture instead.";
  if (ToolInPicture()) return "Finish placing first (Esc).";
  const auto queue = host_->Queue();
  const bool export_runs = host_->VideoState().busy || host_->StillState().busy || (queue && queue->running);
  if (export_runs || phone_take_.armed() || phone_take_.active()) return "The camera is in use.";
  return {};
}

void DirectorUi::SwitchLightOrCamera() {
  if (flown_light_ != 0) {
    EndLightFlight();
    return;
  }
  if (const std::string why = LightFlightRefused(); !why.empty()) {
    Notify(why, 2);
    return;
  }
  StopPlayback();
  doc_->EndGesture();
  flown_light_ = OwnLightShown()->id;
  flown_film_ = doc_->serial();
  host_->FlyLight();   // from here on the controls are the light's
}

void DirectorUi::EndLightFlight() {
  if (flown_light_ == 0) return;
  flown_light_ = 0;
  doc_->EndGesture();
  host_->LetLight();
}

void DirectorUi::KeepLightFlight() {
  if (flown_light_ == 0) return;
  const std::vector<Item>& items = doc_->shot().items;
  const bool there = std::any_of(items.begin(), items.end(), [this](const Item& item) { return item.id == flown_light_; });
  if (!there || in_->recording || doc_->playing() || doc_->serial() != flown_film_ || !LightFlightRefused().empty()) {
    EndLightFlight();
    return;
  }
  // Another light chosen on the page is the one that moves from there on.
  const Item light = *OwnLightShown();
  if (light.id != flown_light_) doc_->EndGesture();
  flown_light_ = light.id;
  const LightMove move = host_->FlyLight();
  if (!move.any()) return;
  const LightAim now = LightAimOf(light);
  const SubjectAt with = GoesWithAt(light);
  if (Item* to = doc_->EditItem(light.id, "Move light", kFlight)) FlyLight(to, now, move, with);
}

std::string DirectorUi::LightFlightHint() const {
  const Item* light = OwnLightShown();
  const std::string key = ChordText(settings_.keys.Get("light-camera"));
  const bool pad = PadFlies();
  return "Moving " + (light ? light->name : std::string("the light")) + (pad ? " with the controller, or hold" : ". Hold") +
         " right mouse: WASD + Q/E move it, the mouse turns it, the wheel goes in and out. " +
         (key.empty() ? "" : key + (pad ? ", " : " or ")) + (pad ? "Y or Esc" : "Esc") + ": back to the camera.";
}

// At the foot of the picture, where its corner is free: that the controls are the light's, what has to be held for them, and
// the key that gives them back.
void DirectorUi::DrawLightFlightChip(ImDrawList* list) {
  const Item* light = OwnLightShown();
  if (flown_light_ == 0 || !light) return;
  const std::string text = "Moving " + light->name, key = ChordText(settings_.keys.Get("light-camera")), back = "Camera";
  const char* const hold = "hold right mouse";
  const float tall = KeyCapHeight(true) + px(8), icon = px(27);
  const float words = TextWidth(fonts_.body, text), cap = key.empty() ? TextWidth(fonts_.caption, "Esc") + px(12) : KeyCap(list, ImVec2(), key, false, true);
  const ImVec2 min(monitor_.x + px(10), monitor_.y + monitor_.h - tall - px(10));
  const float hold_width = TextWidth(fonts_.caption, hold) + px(10);
  ImVec2 max(min.x + icon + words + hold_width + px(14) + cap + px(6) + TextWidth(fonts_.caption, back) + px(10), min.y + tall);
  const bool roomy = max.x <= monitor_.right() - px(10);
  if (!roomy) max.x -= hold_width;
  Glass(list, min, max, px(5), 215);
  const uint32_t rgb = LightColourAt(*light, doc_->time());
  DrawLightIcon(list, light->light_preset, light->light_shape, ImVec2(min.x + px(14), (min.y + max.y) * 0.5f), px(16),
                IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255));
  const auto middle = [&](const ImFont* font) { return min.y + std::round((tall - font->FontSize) * 0.5f); };
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(min.x + icon, middle(fonts_.body)), color::kText, text.c_str());
  if (roomy) list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + icon + words + px(10), middle(fonts_.caption)), color::kTextDim, hold);
  const float cap_x = max.x - px(10) - TextWidth(fonts_.caption, back) - px(6) - cap;
  KeyCap(list, ImVec2(cap_x, min.y + px(4)), key.empty() ? "Esc" : key, true, true);
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(cap_x + cap + px(6), middle(fonts_.caption)), color::kTextDim, back.c_str());
  boxes_["light:flying"] = Rect{min.x, min.y, max.x - min.x, tall};
}

void DirectorUi::DrawLightControls(const Item& item) {
  if (item.light_camera || !host_->CanFlyLight()) return;
  static const Choice kControls[] = {
      {1.0f, "Light", "The keys, the mouse and the controller move the light. The camera stands still"},
      {0.0f, "Camera", "The keys, the mouse and the controller fly the camera"},
  };
  const bool light = flown_light_ != 0;
  Rect well;
  const float share = label_share_;
  label_share_ = std::min(share, 0.45f);   // a short name, and two words that need the room
  label_indent_ = KeyGutter();
  const int chosen = ChoiceField("Controls", kControls, 2, light ? 1.0f : 0.0f, &well);
  label_indent_ = 0;
  label_share_ = share;
  boxes_["light:controls"] = well;
  if (chosen >= 0 && (chosen == 0) != light) SwitchLightOrCamera();
}

void DirectorUi::SnapLightToCamera() {
  const Item* light = OwnLightShown();
  CameraView view;
  if (!light) {
    Notify("Choose a light on the Light page first.", 2);
  } else if (light->locked) {
    Notify("Unlock the light first.", 2);
  } else if (light->light_camera) {
    Notify(light->name + " moves with the camera.", 2);
  } else if (!host_->View(&view)) {
    Notify("Turn the free camera on first (" + FreeCamKey() + ").", 2);
  } else {
    const SubjectAt with = GoesWithAt(*light);
    if (Item* to = doc_->EditItem(light->id, "Snap light to camera")) {
      to->light_target = 0;   // it looks as the camera does
      PutLight(to, view.position, view.yaw, view.pitch, with);
    }
  }
}

void DirectorUi::RestoreLight() {
  const Item* light = OwnLightShown();
  if (!light || light->light_preset == LightPreset::None) {
    Notify("Choose a light with a preset on the Light page first.", 2);
  } else if (light->locked) {
    Notify("Unlock the light first.", 2);
  } else if (Item* to = doc_->EditItem(light->id, "Restore default")) {
    RestorePreset(to, doc_->playhead());
  }
}

void DirectorUi::DrawLightButtons(const Item& item) {
  const bool snap = !item.light_camera, restore = item.light_preset != LightPreset::None;
  if (!snap && !restore) return;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float middle = snap && restore ? at.x + std::round(row_width_ * 0.5f) : snap ? at.x + row_width_ + px(2) : at.x - px(2);
  const float top = at.y + px(2), bottom = at.y + px(30);
  if (snap) {
    if (TextButton("##light-snap", "Snap to camera", ImVec2(at.x, top), ImVec2(middle - px(2), bottom),
                   "Puts the light where the camera is, shining the way it looks")) {
      SnapLightToCamera();
    }
    NoteBox("light:snap");
  }
  if (restore) {
    if (TextButton("##light-restore", "Restore default", ImVec2(middle + px(2), top), ImVec2(at.x + row_width_, bottom),
                   "Its values as the preset begins. The light stays where it is")) {
      RestoreLight();
    }
    NoteBox("light:restore");
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(38)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
