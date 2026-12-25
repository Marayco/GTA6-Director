// What one of the film's own lights shines as and where it points, on the Light page: every way, or as a spot or a softbox
// with shadows (core/studio_light.h), alone or with an actor or a vehicle it goes with (core/light_place.h). And its shape in
// the picture, beside its marker.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/camera_rig.h"
#include "core/light_place.h"
#include "core/own_light.h"
#include "core/studio_light.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr float kDrawnMetres = 2.0f;   // how long a light's cone is drawn at the most

const Choice kShapes[] = {
    {0.0f, "Point", "Shines every way, without shadows"},
    {1.0f, "Spot", "A cone of light, with shadows"},
    {2.0f, "Softbox", "A soft sheet of light, with shadows"},
};

bool Followable(const Item& item) { return item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle; }

}  // namespace

PlanSource DirectorUi::LightPlans() const {
  PlanSource source = host_->CameraRigSource();
  source.fps = std::max(1, doc_->film().fps);
  return source;
}

LightAim DirectorUi::LightAimOf(const Item& light) const {
  const bool plans = light.light_follow != 0 || light.light_target != 0;
  return LightAimAt(doc_->shot(), light, doc_->scene_time(), plans ? LightPlans() : PlanSource{});
}

SubjectAt DirectorUi::GoesWithAt(const Item& light) const {
  if (light.light_follow == 0) return {};
  const SubjectPlan plan = PlanOf(doc_->shot(), light.light_follow, LightPlans());
  return plan ? plan(doc_->scene_time()) : SubjectAt{};
}

// `item` is a copy: the edits below change the document it is from.
void DirectorUi::DrawLightShape(const Item& item) {
  const StudioLightsNow studio = host_->StudioLights();
  const bool shaped = item.light_shape != LightShape::Point;
  const auto edit = [&](const char* label, const char* gesture = "") { return doc_->EditItem(item.id, label, gesture); };
  const auto tip = [&](const char* text) {
    if (!ImGui::IsAnyItemActive() && ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y),
                                                                ImVec2(field_box_.x + field_box_.w, field_box_.y + field_box_.h))) {
      Tooltip(text, {});
    }
  };
  const auto slide = [&](const char* label, float value, float low, float high, const std::string& text, const char* about,
                         const char* undo, float Item::*member, float share) {
    const bool set = SliderField(label, &value, low, high, text);
    boxes_[std::string("light:") + label] = field_box_;
    tip(about);
    if (!set) return;
    if (Item* to = edit(undo, undo)) to->*member = value / share;
    light_sliding_ = true;
  };

  if (studio.can || shaped) {
    Rect well;
    const int chosen = ChoiceField("Shape", kShapes, 3, static_cast<float>(static_cast<int>(item.light_shape)), &well);
    boxes_["light:shape"] = well;
    if (chosen >= 0 && chosen != static_cast<int>(item.light_shape)) {
      const LightAim now = LightAimOf(item);
      const SubjectAt with = GoesWithAt(item);
      const Item fresh;
      CameraView view;
      // One that has not been pointed anywhere yet shines the way the camera looks.
      const bool unpointed = !shaped && item.light_yaw == fresh.light_yaw && item.light_pitch == fresh.light_pitch;
      const bool point = unpointed && host_->View(&view);
      if (Item* to = edit("Light shape")) {
        to->light_shape = static_cast<LightShape>(chosen);
        if (point) PutLight(to, now.position, view.yaw, view.pitch, with);
      }
    }
  }
  if (item.light_shape == LightShape::Spot) {
    slide("Cone", item.light_cone, kConeLeast, kConeMost, Format("%.0f\xC2\xB0", item.light_cone), "How wide the cone of light is",
          "Light cone", &Item::light_cone, 1.0f);
    slide("Soft edge", item.light_edge * 100.0f, 0.0f, 100.0f, Format("%.0f%%", item.light_edge * 100.0f),
          "How far the light fades towards the cone's edge", "Light edge", &Item::light_edge, 100.0f);
  } else if (item.light_shape == LightShape::Soft) {
    slide("Width", item.light_width, kSheetLeast, kSheetMost, Format("%.1f m", item.light_width),
          "How wide the softbox is: larger is softer", "Light width", &Item::light_width, 1.0f);
    slide("Height", item.light_height, kSheetLeast, kSheetMost, Format("%.1f m", item.light_height),
          "How high the softbox is: larger is softer", "Light height", &Item::light_height, 1.0f);
  }
  if (shaped) {
    bool shadows = item.light_shadows;
    if (ToggleField("Shadows", &shadows)) {
      if (Item* to = edit("Light shadows")) to->light_shadows = shadows;
    }
    boxes_["light:shadows"] = field_box_;
    std::string note;
    if (!studio.why.empty()) {
      note = studio.why + ". This light shines every way, without shadows.";
    } else if (OverTheStudio(doc_->shot(), item.id)) {
      note = "The game has " + std::to_string(kMostStudioLights) + " spots and softboxes at once, and the film uses them. This one shines "
             "every way, without shadows.";
    }
    if (!note.empty()) {
      const ImVec2 at = ImGui::GetCursorScreenPos();
      Note(fonts_.caption, at.x, at.y, row_width_, note.c_str(), color::Accent());
      ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(8)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
  }

  // Whom it goes with, and at whom it shines.
  std::vector<DropdownOption> people;
  bool with_there = false, target_there = false;
  for (const Item& one : doc_->shot().items) {
    if (!Followable(one)) continue;
    people.push_back({one.id, one.name, one.kind == ItemKind::Vehicle ? "Vehicle" : "Actor"});
    with_there = with_there || one.id == item.light_follow;
    target_there = target_there || one.id == item.light_target;
  }
  if (!item.light_camera && !people.empty()) {
    std::vector<DropdownOption> options{{0, "Nothing", "Stays where it is"}};
    options.insert(options.end(), people.begin(), people.end());
    const int current = with_there ? item.light_follow : 0;
    int chosen = current;
    const bool changed = DropdownField("light-with", "Goes with", options, current,
                                       "The light goes with an actor or a vehicle and keeps its distance", &chosen);
    bool turns = item.light_turns;
    const bool turned = current != 0 && ToggleField("Turns with it", &turns);
    if (current != 0) {
      boxes_["light:turns"] = field_box_;
      tip("On: it stays on the same side, as if it were mounted there. Off: it only moves along");
    }
    if (changed || turned) {
      Item moved = item;
      if (FollowWith(&moved, doc_->shot(), changed ? chosen : current, turns, doc_->scene_time(), LightPlans())) {
        if (Item* to = edit(changed ? "Light goes with" : "Light turns with it")) *to = moved;
      } else if (chosen != 0) {
        Notify("The film has no place for them at the playhead. Go to a moment they are in.", 2);
      }
    }
  }
  if (shaped) {
    if (!people.empty()) {
      std::vector<DropdownOption> options{{0, "Its own direction", item.light_camera ? "As the camera looks" : "Turn and Tilt"}};
      options.insert(options.end(), people.begin(), people.end());
      const int current = target_there ? item.light_target : 0;
      int chosen = current;
      if (DropdownField("light-at", "Shines at", options, current, "Keeps an actor or a vehicle in its light", &chosen)) {
        const LightAim now = LightAimOf(item);
        const SubjectAt with = GoesWithAt(item);
        if (Item* to = edit("Aim light")) {
          to->light_target = chosen;
          if (chosen == 0) PutLight(to, now.position, now.yaw, now.pitch, with);   // it stays pointed as it was
        }
      }
    }
    if (!item.light_camera && !target_there) {
      slide("Turn", item.light_yaw, -180.0f, 180.0f, Format("%.0f\xC2\xB0", item.light_yaw), "Which way round it shines", "Turn light",
            &Item::light_yaw, 1.0f);
      slide("Tilt", item.light_pitch, -90.0f, 90.0f, Format("%.0f\xC2\xB0", item.light_pitch), "Up or down: -90\xC2\xB0 is straight down",
            "Tilt light", &Item::light_pitch, 1.0f);
    }
    if (!item.light_camera) {
      const ImVec2 at = ImGui::GetCursorScreenPos();
      if (TextButton("##light-as-camera", "Put at the camera", ImVec2(at.x, at.y + px(2)), ImVec2(at.x + row_width_, at.y + px(30)),
                     "Puts the light where the camera is now, shining the way it looks")) {
        CameraView view;
        const SubjectAt with = GoesWithAt(item);
        if (item.locked) {
          Notify("Unlock the light first.", 2);
        } else if (!host_->View(&view)) {
          Notify("Turn the free camera on first (" + FreeCamKey() + ").", 2);
        } else if (Item* to = edit("Put light at the camera")) {
          to->light_target = 0;
          PutLight(to, view.position, view.yaw, view.pitch, with);
        }
      }
      NoteBox("light:as-camera");
      ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
  }
}

// The cone or the sheet of the light the page shows, in the picture.
void DirectorUi::DrawLightCone(ImDrawList* list, const CameraView& view, float aspect, const Item& item, const LightAim& aim) {
  if (item.light_shape == LightShape::Point) return;
  const StudioLight light = StudioLightOf(item, aim, doc_->scene_time());
  const float up[3] = {light.across[1] * light.forward[2] - light.across[2] * light.forward[1],
                       light.across[2] * light.forward[0] - light.across[0] * light.forward[2],
                       light.across[0] * light.forward[1] - light.across[1] * light.forward[0]};
  const auto place = [&](float along, float x, float y, ImVec2* out) {
    float world[3];
    for (int i = 0; i < 3; ++i) world[i] = light.position[i] + light.forward[i] * along + light.across[i] * x + up[i] * y;
    float u = 0, v = 0;
    if (!PictureOf(view, aspect, world, &u, &v) || std::fabs(u) > 8.0f || std::fabs(v) > 8.0f) return false;
    *out = ImVec2(monitor_.x + u * monitor_.w, monitor_.y + v * monitor_.h);
    return true;
  };
  const ImU32 line = WithAlpha(color::Accent(), OwnLightOn(item, doc_->playhead()) ? 200 : 100);
  const auto stroke = [&](const ImVec2& a, const ImVec2& b) {
    list->AddLine(a, b, IM_COL32(0, 0, 0, 14), px(6.0f));
    list->AddLine(a, b, IM_COL32(0, 0, 0, 24), px(3.5f));
    list->AddLine(a, b, line, 1.25f * s_);
  };
  const float length = std::min(kDrawnMetres, light.reach);
  ImVec2 from, to;
  if (light.soft) {
    ImVec2 corner[4];
    const float w = light.width * 0.5f, h = light.height * 0.5f;
    if (place(0, -w, -h, &corner[0]) && place(0, w, -h, &corner[1]) && place(0, w, h, &corner[2]) && place(0, -w, h, &corner[3])) {
      for (int i = 0; i < 4; ++i) stroke(corner[i], corner[(i + 1) % 4]);
    }
    if (place(0, 0, 0, &from) && place(length * 0.5f, 0, 0, &to)) stroke(from, to);
    return;
  }
  // As far along as its circle stays at the length: a wide cone is drawn short.
  const float half = std::min(light.outer * 0.5f, 1.4f);
  const float along = length * std::cos(half), radius = length * std::sin(half);
  constexpr int kPoints = 28;
  ImVec2 before;
  bool had = false;
  for (int i = 0; i <= kPoints; ++i) {
    const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(kPoints);
    ImVec2 now;
    const bool has = place(along, radius * std::cos(angle), radius * std::sin(angle), &now);
    if (has && had) stroke(before, now);
    if (has && i < kPoints && i % (kPoints / 4) == 0 && place(0, 0, 0, &from)) stroke(from, now);
    before = now;
    had = has;
  }
}

}  // namespace gta6d::ui
