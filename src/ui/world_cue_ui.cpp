// Explosions, lightning, and on-demand cinematic effects (core/world_blasts.h, core/world_effects.h):
// - World page "Effects, explosions & lightning" panel (Fireworks showcase + 8 verified GTA VI categories,
//   attach to actor/vehicle/prop & bone, adjustable size, intensity, duration, RGB tint, audio, zero-flicker Aim/Here/Remove).
// - Draggable explosion & lightning markers on the timeline ruler (with snapping, single undo gesture, Delete removal).
// - Dedicated Effects track row with draggable markers and right-edge-resizable duration bars.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/own_light.h"
#include "core/timecode.h"
#include "core/timeline_snap.h"
#include "core/world_blasts.h"
#include "core/world_effects.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

constexpr ImU32 kBurst = IM_COL32(0xF2, 0x8C, 0x28, 0xFF);
constexpr ImU32 kBolt = IM_COL32(0x9C, 0xD2, 0xFF, 0xFF);
constexpr float kSightReach = 1500.0f;  // metres from the camera to what it looks at

// Verified ADD_EXPLOSION kinds offered in the quick Explosion dropdown.
const std::vector<DropdownOption>& BlastKinds() {
  static const std::vector<DropdownOption> kinds = {
      {5, "Fireball (Car)", "Medium fireball + shockwave"},
      {15, "Large fireball", "Large gas canister blast"},
      {39, "Tanker fireball", "Massive fuel tanker explosion"},
      {21, "Firework burst", "Native firework burst + boom"},
      {53, "Flashbang", "Bright flashbang detonation"},
      {61, "Electric car (EV)", "EV battery arc explosion"},
      {58, "Breach charge", "Tactical wall/door breach"},
      {7, "Black smoke", "Petrol pump smoke blast"},
      {1, "Small", "Compact sticky-bomb blast"},
      {56, "Sparks (Heli)", "High-spark metallic blast"},
  };
  return kinds;
}

const std::vector<DropdownOption>& CategoryOptions() {
  static const std::vector<DropdownOption> opts = [] {
    std::vector<DropdownOption> list;
    for (int i = 0; i < kEffectCategoryCount; ++i) {
      const auto cat = static_cast<EffectCategory>(i);
      int count = 0;
      for (const EffectPreset& p : EffectCatalog()) {
        if (p.category == cat) ++count;
      }
      list.push_back({i, EffectCategoryName(cat), std::to_string(count) + " verified"});
    }
    return list;
  }();
  return opts;
}

std::vector<DropdownOption> PresetOptionsFor(EffectCategory category) {
  std::vector<DropdownOption> opts;
  const auto& cat = EffectCatalog();
  for (size_t i = 0; i < cat.size(); ++i) {
    if (cat[i].category == category) {
      opts.push_back({static_cast<int>(i), cat[i].title, cat[i].detail});
    }
  }
  return opts;
}

int PresetIndexOf(const std::string& id) {
  const auto& cat = EffectCatalog();
  for (size_t i = 0; i < cat.size(); ++i) {
    if (cat[i].id == id) return static_cast<int>(i);
  }
  return 0;
}

void DrawBolt(ImDrawList* list, ImVec2 middle, float size, ImU32 colour) {
  const float h = size * 0.5f, w = size * 0.28f;
  const ImVec2 upper[3] = {{middle.x + w * 0.5f, middle.y - h},
                           {middle.x - w, middle.y + h * 0.16f},
                           {middle.x + w * 0.3f, middle.y + h * 0.16f}};
  const ImVec2 lower[3] = {{middle.x - w * 0.5f, middle.y + h},
                           {middle.x + w, middle.y - h * 0.16f},
                           {middle.x - w * 0.3f, middle.y - h * 0.16f}};
  list->AddTriangleFilled(upper[0], upper[1], upper[2], colour);
  list->AddTriangleFilled(lower[0], lower[1], lower[2], colour);
}

void DrawCueIcon(ImDrawList* list, int kind, ImVec2 middle, float size, bool lit) {
  if (kind == kLightningBlast) DrawBolt(list, middle, size, lit ? Hex(0xFFFFFF) : kBolt);
  else DrawIcon(list, Icon::Star, middle, size, lit ? Hex(0xFFD08A) : kBurst);
}

void DrawEffectMarker(ImDrawList* list, const WorldEffect& fx, ImVec2 middle, float size, bool lit, bool picked) {
  const EffectPreset* p = FindEffectPreset(fx.preset);
  const uint32_t rgb = fx.tint
                           ? (static_cast<uint32_t>(fx.color[0]) << 16 | static_cast<uint32_t>(fx.color[1]) << 8 |
                              static_cast<uint32_t>(fx.color[2]))
                           : EffectCategoryColor(p ? p->category : EffectCategory::Fireworks);
  const ImU32 col = lit ? Blend(Hex(rgb), Hex(0xFFFFFF), 0.35f) : Hex(rgb);
  const ImU32 outline = picked ? color::kText : Hex(0x161214);
  if (p && p->kind == EffectKind::Lightning) {
    DrawBolt(list, middle, size + 2.0f * Pixel(), outline);
    DrawBolt(list, middle, size, col);
  } else {
    DrawIcon(list, Icon::Star, middle, size + 2.5f * Pixel(), outline);
    DrawIcon(list, Icon::Star, middle, size, col);
  }
}

const char* NameOf(int kind) {
  if (kind == kLightningBlast) return "Lightning";
  if (kind == 21) return "Firework";
  if (kind == 53) return "Flashbang";
  return "Explosion";
}

const Item* FindAttachable(const Shot& shot, int item_id) {
  if (item_id <= 0) return nullptr;
  for (const Item& item : shot.items) {
    if (item.id == item_id &&
        (item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle || item.kind == ItemKind::Prop)) {
      return &item;
    }
  }
  return nullptr;
}

const WorldEffect* FindEffectById(const std::vector<WorldEffect>& effects, int id) {
  if (id <= 0) return nullptr;
  for (const WorldEffect& fx : effects) {
    if (fx.id == id) return &fx;
  }
  return nullptr;
}

}  // namespace

bool DirectorUi::WhereTheCameraLooks(float at[3]) {
  CameraView view;
  if (!host_->View(&view)) return false;
  const float flat = std::cos(view.pitch);
  const float ahead[3] = {-std::sin(view.yaw) * flat, std::sin(view.pitch), -std::cos(view.yaw) * flat};
  float to[3];
  for (int i = 0; i < 3; ++i) to[i] = view.position[i] + ahead[i] * kSightReach;
  return host_->Ground(view.position, to, at);
}

namespace {
bool CameraSkyPoint(Host* host, float distance, float at[3]) {
  CameraView view;
  if (!host->View(&view)) return false;
  const float flat = std::cos(view.pitch);
  const float ahead[3] = {-std::sin(view.yaw) * flat, std::sin(view.pitch), -std::cos(view.yaw) * flat};
  for (int i = 0; i < 3; ++i) at[i] = view.position[i] + ahead[i] * distance;
  return true;
}
}  // namespace

void DirectorUi::AddWorldCue(int kind) {
  WorldBlast one;
  if (!WhereTheCameraLooks(one.at)) {
    Notify("Point the middle of the picture at the ground or a building first.");
    return;
  }
  one.frame = doc_->playhead();
  one.kind = kind;
  one.size = kind == kLightningBlast ? 1.0f : world_blast_size_;
  std::vector<WorldBlast> blasts = doc_->shot().blasts;
  const int inserted = PlaceBlast(&blasts, one);
  if (inserted < 0) {
    Notify("This scene has as many explosions as it can take.");
    return;
  }
  doc_->EditShot(kind == kLightningBlast ? "Add lightning" : "Add an explosion")->blasts = std::move(blasts);
  doc_->EndGesture();
  world_blast_picked_ = inserted;
  world_effect_selected_ = 0;
  world_cue_focus_ = true;
  Notify(std::string(NameOf(kind)) + " at " + FormatTimecode(one.frame, std::max(1, doc_->film().fps)) +
             ". Drag it on the timeline to retime.",
         1);
}

void DirectorUi::AddWorldEffect(const std::string& preset_id) {
  const EffectPreset* preset = FindEffectPreset(preset_id);
  if (!preset) preset = &EffectCatalog().front();
  const int fps = std::max(1, doc_->film().fps);
  float at[3] = {0.0f, 0.0f, 0.0f};
  const bool allow_sky = preset->category == EffectCategory::Fireworks || preset->kind == EffectKind::PtfxOnce ||
                         preset->kind == EffectKind::PtfxLooped || preset->kind == EffectKind::Explosion ||
                         preset->kind == EffectKind::Lightning;
  if (!WhereTheCameraLooks(at)) {
    if (!allow_sky || !CameraSkyPoint(host_, preset->category == EffectCategory::Fireworks ? 45.0f : 15.0f, at)) {
      Notify("Point the camera where you want to place the effect.");
      return;
    }
  }
  WorldEffect fx = MakeWorldEffect(preset->id, doc_->playhead(), at, fps);
  std::vector<WorldEffect> effects = doc_->shot().effects;
  const int idx = PlaceEffect(&effects, std::move(fx));
  if (idx < 0) {
    Notify("This scene has as many effects as it can take.");
    return;
  }
  const int new_id = effects[static_cast<size_t>(idx)].id;
  doc_->EditShot(std::string("Add ") + preset->title)->effects = std::move(effects);
  doc_->EndGesture();
  world_effect_selected_ = new_id;
  world_blast_picked_ = -1;
  world_cue_focus_ = true;
  Notify(std::string(preset->title) + " placed at " + FormatTimecode(doc_->playhead(), fps) +
             ". Drag it in the 3D viewport to move, or on the timeline to retime.",
         1);
}

void DirectorUi::RemovePickedWorldCue() {
  if (world_effect_selected_ > 0) {
    std::vector<WorldEffect> effects = doc_->shot().effects;
    if (RemoveEffect(&effects, world_effect_selected_)) {
      doc_->EditShot("Remove effect")->effects = std::move(effects);
      doc_->EndGesture();
    }
    world_effect_selected_ = 0;
    world_cue_focus_ = false;
    return;
  }
  const std::vector<WorldBlast>& blasts = doc_->shot().blasts;
  if (world_blast_picked_ >= 0 && world_blast_picked_ < static_cast<int>(blasts.size()) &&
      PlacedBlast(blasts[static_cast<size_t>(world_blast_picked_)])) {
    std::vector<WorldBlast> now = blasts;
    now.erase(now.begin() + static_cast<std::ptrdiff_t>(world_blast_picked_));
    doc_->EditShot("Remove explosion")->blasts = std::move(now);
    doc_->EndGesture();
  }
  world_blast_picked_ = -1;
  world_cue_focus_ = false;
}

void DirectorUi::DrawWorldCueSection() {
  if (!host_->CanBlowUp()) return;
  const int fps = std::max(1, doc_->film().fps), playhead = doc_->playhead();
  const std::vector<WorldBlast> blasts = doc_->shot().blasts;
  const std::vector<WorldEffect> effects = doc_->shot().effects;
  if (world_effect_selected_ > 0 && !FindEffectById(effects, world_effect_selected_)) world_effect_selected_ = 0;
  if (world_blast_picked_ >= static_cast<int>(blasts.size()) ||
      (world_blast_picked_ >= 0 && !PlacedBlast(blasts[static_cast<size_t>(world_blast_picked_)]))) {
    world_blast_picked_ = -1;
  }

  Section("Effects, explosions & fireworks", false);
  ImDrawList* const list = ImGui::GetWindowDrawList();
  ImVec2 at = ImGui::GetCursorScreenPos();
  const float right = at.x + row_width_;
  const bool any_placed = !effects.empty() || std::any_of(blasts.begin(), blasts.end(), PlacedBlast);
  if (!any_placed) {
    Note(fonts_.caption, at.x, at.y, row_width_,
         "Pick an effect and click Place, then drag its marker in the 3D viewport like an object (Alt+drag snaps to ground).");
    at.y += px(34);
    ImGui::SetCursorScreenPos(at);
  }
  ImGui::PushID("world-cues");

  // --- Step 1: Simple Pick & Place (3 clean rows, one Place button) ---
  const EffectCategory browse_cat =
      static_cast<EffectCategory>(std::clamp(world_effect_category_, 0, kEffectCategoryCount - 1));
  const EffectPreset* browse_preset = FindEffectPreset(world_effect_preset_);
  if (!browse_preset || browse_preset->category != browse_cat) {
    const auto opts = PresetOptionsFor(browse_cat);
    browse_preset = !opts.empty() ? &EffectCatalog()[static_cast<size_t>(opts.front().value)] : &EffectCatalog().front();
    world_effect_preset_ = browse_preset->id;
  }

  int picked_cat = static_cast<int>(browse_cat);
  if (DropdownField("fx-cat", "Category", CategoryOptions(), picked_cat,
                    "Fireworks, Explosions & Lightning, Smoke, Fire, Sparks, Water, Leaves/Cash, Bonus FX", &picked_cat)) {
    world_effect_category_ = std::clamp(picked_cat, 0, kEffectCategoryCount - 1);
    const auto opts = PresetOptionsFor(static_cast<EffectCategory>(world_effect_category_));
    if (!opts.empty()) {
      browse_preset = &EffectCatalog()[static_cast<size_t>(opts.front().value)];
      world_effect_preset_ = browse_preset->id;
    }
  }

  const std::vector<DropdownOption> preset_opts = PresetOptionsFor(
      static_cast<EffectCategory>(std::clamp(world_effect_category_, 0, kEffectCategoryCount - 1)));
  int picked_preset = PresetIndexOf(browse_preset->id);
  if (DropdownField("fx-preset", "Effect", preset_opts, picked_preset, browse_preset->detail, &picked_preset)) {
    if (picked_preset >= 0 && picked_preset < static_cast<int>(EffectCatalog().size())) {
      browse_preset = &EffectCatalog()[static_cast<size_t>(picked_preset)];
      world_effect_preset_ = browse_preset->id;
      world_effect_category_ = static_cast<int>(browse_preset->category);
    }
  }

  at = ImGui::GetCursorScreenPos();
  const std::string place_label = std::string("Place ") + browse_preset->title;
  if (TextButton("##add-effect", place_label.c_str(), ImVec2(at.x, at.y + px(2)), ImVec2(right, at.y + px(30)),
                 "Place " + std::string(browse_preset->title) + " at " + FormatTimecode(playhead, fps) +
                     " in 3D space. Drag its marker in the viewport to position it")) {
    AddWorldEffect(browse_preset->id);
  }
  NoteBox("world-cue:add-effect");
  at.y += px(38);
  ImGui::SetCursorScreenPos(at);

  // --- Step 2: Clean placed list (just [Icon] Name  Timecode  [X] — drag in 3D to move, drag on timeline to retime) ---
  const float row = px(28), button = px(24);
  int pending_fx_remove_id = 0;
  for (size_t i = 0; i < effects.size(); ++i) {
    const WorldEffect& fx = effects[i];
    const EffectPreset* p = FindEffectPreset(fx.preset);
    ImGui::PushID(100000 + fx.id);
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton("##fx-row", ImVec2(std::max(1.0f, row_width_ - button - px(8)), row - px(2)));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) Tooltip("Click to select & move in 3D viewport (or edit X/Y/Z, size, color). Drag on timeline to retime.", {});
    const bool is_sel = world_effect_selected_ == fx.id;
    if (clicked) {
      if (is_sel) {
        world_effect_selected_ = 0;
      } else {
        StopPlayback();
        doc_->SetPlayhead(fx.frame);
        world_effect_selected_ = fx.id;
        world_blast_picked_ = -1;
        world_cue_focus_ = true;
      }
    }
    RowPlate(list, at, ImVec2(right, at.y + row - px(2)), is_sel || fx.frame == playhead, hovered);
    const float middle = at.y + (row - px(2)) * 0.5f;
    DrawEffectMarker(list, fx, ImVec2(at.x + px(14), middle), px(11), hovered, is_sel);
    std::string label = (p ? std::string(p->title) : fx.preset) + "  " + FormatTimecode(fx.frame, fps);
    if (const Item* attached = FindAttachable(doc_->shot(), fx.attach_item)) label += " [" + attached->name + "]";
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(28), std::round(middle - fonts_.body->FontSize * 0.5f)),
                row_width_ - px(36) - button, is_sel || hovered ? color::kText : Hex(0xC8C8C8), label.c_str());
    const float top = at.y + std::round((row - px(2) - button) * 0.5f);
    const bool remove = IconButton("##remove", Icon::Close, ImVec2(right - button, top), button, "Remove effect", {});
    NoteBox("world-fx-remove:" + std::to_string(i));
    ImGui::PopID();
    at.y += row;
    if (pending_fx_remove_id == 0 && remove) pending_fx_remove_id = fx.id;
  }

  int pending_blast_remove_idx = -1;
  for (size_t i = 0; i < blasts.size(); ++i) {
    const WorldBlast& one = blasts[i];
    if (!PlacedBlast(one)) continue;
    ImGui::PushID(static_cast<int>(i));
    ImGui::SetCursorScreenPos(at);
    const bool clicked = ImGui::InvisibleButton("##row", ImVec2(std::max(1.0f, row_width_ - button - px(8)), row - px(2)));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) Tooltip("Click to select & drag in the 3D viewport. Drag on the timeline to retime.", {});
    const bool is_sel = world_blast_picked_ == static_cast<int>(i);
    if (clicked) {
      if (is_sel) {
        world_blast_picked_ = -1;
      } else {
        StopPlayback();
        doc_->SetPlayhead(one.frame);
        world_blast_picked_ = static_cast<int>(i);
        world_effect_selected_ = 0;
        world_cue_focus_ = true;
      }
    }
    RowPlate(list, at, ImVec2(right, at.y + row - px(2)), is_sel || one.frame == playhead, hovered);
    const float middle = at.y + (row - px(2)) * 0.5f;
    DrawCueIcon(list, one.kind, ImVec2(at.x + px(14), middle), px(12), is_sel);
    DrawTextFit(list, fonts_.body, ImVec2(at.x + px(28), std::round(middle - fonts_.body->FontSize * 0.5f)),
                row_width_ - px(36) - button, is_sel || hovered ? color::kText : Hex(0xC8C8C8),
                (std::string(NameOf(one.kind)) + "  " + FormatTimecode(one.frame, fps)).c_str());
    const float top = at.y + std::round((row - px(2) - button) * 0.5f);
    const bool remove = IconButton("##remove", Icon::Close, ImVec2(right - button, top), button, "Remove it", {});
    NoteBox("world-cue-remove:" + std::to_string(i));
    ImGui::PopID();
    at.y += row;
    if (pending_blast_remove_idx < 0 && remove) pending_blast_remove_idx = static_cast<int>(i);
  }
  ImGui::SetCursorScreenPos(at);

  // --- Step 3: Compact Inspector ONLY for the currently selected placed cue ---
  if (const WorldEffect* sel = FindEffectById(effects, world_effect_selected_)) {
    const EffectPreset* sp = FindEffectPreset(sel->preset);
    if (!sp) sp = &EffectCatalog().front();
    ImGui::Dummy(ImVec2(row_width_, px(6)));
    const ImVec2 head = ImGui::GetCursorScreenPos();
    const std::string heading = std::string("Selected: ") + sp->title;
    list->AddText(fonts_.caption, fonts_.caption->FontSize, head, color::Accent(), heading.c_str());
    EtchH(list, head.x + TextWidth(fonts_.caption, heading) + px(10), right, head.y + fonts_.caption->FontSize * 0.55f);
    ImGui::SetCursorScreenPos(ImVec2(head.x, head.y + fonts_.caption->FontSize + px(6)));
    ImGui::Dummy(ImVec2(row_width_, 0));

    const auto edit_selected = [&](const char* label, const char* gesture, const auto& fn) {
      std::vector<WorldEffect> now = doc_->shot().effects;
      bool changed = false;
      for (WorldEffect& fx : now) {
        if (fx.id != world_effect_selected_) continue;
        fn(&fx);
        changed = true;
        break;
      }
      if (changed) doc_->EditShot(label, gesture)->effects = std::move(now);
    };

    // Position (drag in 3D viewport or fine-tune X/Y/Z here like a prop)
    if (sel->attach_item == 0) {
      float pos[3] = {sel->at[0], sel->at[1], sel->at[2]};
      bool pos_changed = false;
      pos_changed |= NumberField("X", "##fx-x", &pos[0], 0.05f, -100000.0f, 100000.0f, "%.2f", "World X position (or drag marker in 3D)");
      pos_changed |= NumberField("Y", "##fx-y", &pos[1], 0.05f, -100000.0f, 100000.0f, "%.2f", "World height Y (or drag marker in 3D)");
      pos_changed |= NumberField("Z", "##fx-z", &pos[2], 0.05f, -100000.0f, 100000.0f, "%.2f", "World Z position (or drag marker in 3D)");
      if (pos_changed) {
        edit_selected("Move effect", "world-fx-pos", [&](WorldEffect* fx) {
          fx->at[0] = pos[0];
          fx->at[1] = pos[1];
          fx->at[2] = pos[2];
        });
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    }

    float fx_scale_pct = sel->scale * 100.0f;
    if (SliderField("Size", &fx_scale_pct, 15.0f, 400.0f,
                    std::to_string(static_cast<int>(std::lround(fx_scale_pct))) + "%")) {
      const float next_scale = std::clamp(fx_scale_pct * 0.01f, kLeastEffectScale, kMostEffectScale);
      edit_selected("Effect size", "world-fx-scale", [&](WorldEffect* fx) { fx->scale = next_scale; });
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();

    if (sp->kind != EffectKind::Lightning) {
      float fx_dur_s = static_cast<float>(sel->duration) / static_cast<float>(fps);
      char dur_buf[32];
      if (fx_dur_s < 0.05f) std::snprintf(dur_buf, sizeof(dur_buf), "One-shot");
      else std::snprintf(dur_buf, sizeof(dur_buf), "%.1f s", fx_dur_s);
      if (SliderField("Duration", &fx_dur_s, 0.0f, 30.0f, dur_buf)) {
        const float snapped = fx_dur_s < 0.15f ? 0.0f : fx_dur_s;
        const int frames = static_cast<int>(std::lround(snapped * static_cast<float>(fps)));
        edit_selected("Effect duration", "world-fx-duration", [&](WorldEffect* fx) { fx->duration = frames; });
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    }

    if (sp->kind == EffectKind::PtfxLooped || sp->kind == EffectKind::PtfxOnce) {
      float fx_int_pct = sel->intensity * 100.0f;
      if (SliderField("Intensity", &fx_int_pct, 10.0f, 200.0f,
                      std::to_string(static_cast<int>(std::lround(fx_int_pct))) + "%")) {
        const float next_int = std::clamp(fx_int_pct * 0.01f, kLeastEffectIntensity, kMostEffectIntensity);
        edit_selected("Effect intensity", "world-fx-intensity", [&](WorldEffect* fx) { fx->intensity = next_int; });
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();

      bool fx_tint = sel->tint;
      if (ToggleField("Custom color", &fx_tint)) {
        edit_selected("Toggle effect color", "", [&](WorldEffect* fx) { fx->tint = fx_tint; });
        doc_->EndGesture();
      }
      if (fx_tint) {
        float rgb[3] = {static_cast<float>(sel->color[0]) / 255.0f, static_cast<float>(sel->color[1]) / 255.0f,
                        static_cast<float>(sel->color[2]) / 255.0f};
        const ImVec2 col_at = ImGui::GetCursorScreenPos();
        RowLabel("Color");
        ImGui::SetNextItemWidth(std::max(1.0f, row_width_ - (ImGui::GetCursorScreenPos().x - col_at.x)));
        if (ImGui::ColorEdit3("##fx-color", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) {
          edit_selected("Effect color", "world-fx-color", [&](WorldEffect* fx) {
            for (int c = 0; c < 3; ++c) {
              fx->color[c] = static_cast<uint8_t>(std::clamp(std::lround(rgb[c] * 255.0f), 0l, 255l));
            }
          });
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
        ImGui::SetCursorScreenPos(ImVec2(col_at.x, col_at.y + px(30)));
        ImGui::Dummy(ImVec2(row_width_, 0));
      }
    }

    if (sp->firework_audio || sp->kind == EffectKind::Explosion || sp->kind == EffectKind::Lightning) {
      bool fx_aud = sel->audible;
      if (ToggleField("Sound", &fx_aud)) {
        edit_selected("Effect sound", "", [&](WorldEffect* fx) { fx->audible = fx_aud; });
        doc_->EndGesture();
      }
    }

    // Optional attachment at the bottom (never required — defaults to free in 3D world)
    std::vector<DropdownOption> attach_opts;
    attach_opts.push_back({0, "None (free in world)", "Move freely like an object"});
    for (const Item& item : doc_->shot().items) {
      if (item.kind == ItemKind::Actor) attach_opts.push_back({item.id, item.name, "Actor"});
      else if (item.kind == ItemKind::Vehicle) attach_opts.push_back({item.id, item.name, "Vehicle"});
      else if (item.kind == ItemKind::Prop) attach_opts.push_back({item.id, item.name, "Prop"});
    }
    int picked_attach = sel->attach_item;
    if (DropdownField("fx-attach", "Attach (opt.)", attach_opts, sel->attach_item,
                      "Optional: follow an actor, vehicle, or prop instead of staying in world space", &picked_attach)) {
      edit_selected("Attach effect", "", [&](WorldEffect* fx) {
        if (fx->attach_item == 0 && picked_attach != 0) fx->at[0] = fx->at[1] = fx->at[2] = 0.0f;
        fx->attach_item = picked_attach;
      });
      doc_->EndGesture();
    }
    if (const Item* attach_target = FindAttachable(doc_->shot(), sel->attach_item)) {
      if (attach_target->kind != ItemKind::Prop) {
        const bool is_veh = attach_target->kind == ItemKind::Vehicle;
        std::vector<DropdownOption> bone_opts;
        for (int b = 0; b < kEffectAttachBoneCount; ++b) {
          bone_opts.push_back({b, EffectAttachBoneName(static_cast<EffectAttachBone>(b), is_veh), ""});
        }
        int picked_bone = static_cast<int>(sel->attach_bone);
        if (DropdownField("fx-bone", is_veh ? "Mount" : "Bone", bone_opts, picked_bone,
                          "Which part of the entity carries the effect", &picked_bone)) {
          edit_selected("Change effect mount", "", [&](WorldEffect* fx) {
            fx->attach_bone = static_cast<EffectAttachBone>(std::clamp(picked_bone, 0, kEffectAttachBoneCount - 1));
          });
          doc_->EndGesture();
        }
      }
      float off[3] = {sel->at[0], sel->at[1], sel->at[2]};
      bool off_changed = false;
      off_changed |= NumberField("Offset X", "##fx-ox", &off[0], 0.02f, -15.0f, 15.0f, "%+.2f m", "Side offset from mount");
      off_changed |= NumberField("Offset Y", "##fx-oy", &off[1], 0.02f, -15.0f, 15.0f, "%+.2f m", "Height offset from mount");
      off_changed |= NumberField("Offset Z", "##fx-oz", &off[2], 0.02f, -15.0f, 15.0f, "%+.2f m", "Forward offset from mount");
      if (off_changed) {
        edit_selected("Move effect offset", "world-fx-offset", [&](WorldEffect* fx) {
          fx->at[0] = off[0];
          fx->at[1] = off[1];
          fx->at[2] = off[2];
        });
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    }

    // Bottom action row: Test effect/firework (+ On the ground side-by-side when free in world)
    {
      const char* test_label = sp->category == EffectCategory::Fireworks ? "Test firework"
                               : sp->kind == EffectKind::Explosion       ? "Test explosion"
                               : sp->kind == EffectKind::Lightning       ? "Test lightning"
                                                                         : "Test effect";
      const ImVec2 btn_at = ImGui::GetCursorScreenPos();
      const float top = btn_at.y + px(4), bottom = btn_at.y + px(30);
      if (sel->attach_item == 0) {
        const float mid = btn_at.x + std::round(row_width_ * 0.5f);
        if (TextButton("##fx-test", test_label, ImVec2(btn_at.x, top), ImVec2(mid - px(2), bottom),
                       "Fire a live preview of this effect right now")) {
          host_->TestWorldEffect(*sel);
          Notify(std::string("Testing ") + sp->title + "...", 1);
        }
        if (TextButton("##fx-ground", "On the ground", ImVec2(mid + px(2), top), ImVec2(right, bottom),
                       "Drop this effect onto the ground directly underneath it")) {
          float floor = 0.0f;
          if (FloorUnder(sel->at, &floor)) {
            edit_selected("Drop effect to ground", "", [&](WorldEffect* fx) { fx->at[1] = floor; });
            doc_->EndGesture();
          } else {
            Notify("No ground found directly under this effect.");
          }
        }
      } else {
        if (TextButton("##fx-test", test_label, ImVec2(btn_at.x, top), ImVec2(right, bottom),
                       "Fire a live preview of this effect right now")) {
          host_->TestWorldEffect(*sel);
          Notify(std::string("Testing ") + sp->title + "...", 1);
        }
      }
      ImGui::SetCursorScreenPos(ImVec2(btn_at.x, btn_at.y + px(36)));
      ImGui::Dummy(ImVec2(row_width_, 0));
    }
  } else if (world_blast_picked_ >= 0 && world_blast_picked_ < static_cast<int>(blasts.size()) &&
             PlacedBlast(blasts[static_cast<size_t>(world_blast_picked_)])) {
    const WorldBlast& b = blasts[static_cast<size_t>(world_blast_picked_)];
    ImGui::Dummy(ImVec2(row_width_, px(6)));
    float pos[3] = {b.at[0], b.at[1], b.at[2]};
    bool pos_changed = false;
    pos_changed |= NumberField("X", "##bl-x", &pos[0], 0.05f, -100000.0f, 100000.0f, "%.2f", "World X position");
    pos_changed |= NumberField("Y", "##bl-y", &pos[1], 0.05f, -100000.0f, 100000.0f, "%.2f", "World height Y");
    pos_changed |= NumberField("Z", "##bl-z", &pos[2], 0.05f, -100000.0f, 100000.0f, "%.2f", "World Z position");
    if (pos_changed) {
      std::vector<WorldBlast> now = blasts;
      for (int c = 0; c < 3; ++c) now[static_cast<size_t>(world_blast_picked_)].at[c] = pos[c];
      doc_->EditShot("Move explosion", "world-blast-pos")->blasts = std::move(now);
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    if (b.kind != kLightningBlast) {
      int picked_blast = b.kind;
      if (DropdownField("blast-kind", "Blast type", BlastKinds(), b.kind, "Explosion style", &picked_blast)) {
        std::vector<WorldBlast> now = blasts;
        now[static_cast<size_t>(world_blast_picked_)].kind = picked_blast;
        doc_->EditShot("Change explosion")->blasts = std::move(now);
        doc_->EndGesture();
      }
      float blast_pct = b.size * 100.0f;
      if (SliderField("Blast size", &blast_pct, 25.0f, 300.0f,
                      std::to_string(static_cast<int>(std::lround(blast_pct))) + "%")) {
        std::vector<WorldBlast> now = blasts;
        now[static_cast<size_t>(world_blast_picked_)].size = std::clamp(blast_pct * 0.01f, 0.25f, 3.0f);
        doc_->EditShot("Resize explosion", "world-blast-size")->blasts = std::move(now);
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) doc_->EndGesture();
    }
  }

  ImGui::PopID();
  ImGui::Dummy(ImVec2(row_width_, px(6)));

  if (pending_fx_remove_id > 0) {
    std::vector<WorldEffect> now = doc_->shot().effects;
    if (RemoveEffect(&now, pending_fx_remove_id)) {
      doc_->EditShot("Remove effect")->effects = std::move(now);
      doc_->EndGesture();
      if (world_effect_selected_ == pending_fx_remove_id) world_effect_selected_ = 0;
    }
  }
  if (pending_blast_remove_idx >= 0 && pending_blast_remove_idx < static_cast<int>(blasts.size())) {
    std::vector<WorldBlast> now = blasts;
    now.erase(now.begin() + static_cast<std::ptrdiff_t>(pending_blast_remove_idx));
    doc_->EditShot("Remove an explosion")->blasts = std::move(now);
    doc_->EndGesture();
    if (world_blast_picked_ == pending_blast_remove_idx) world_blast_picked_ = -1;
  }
}

bool DirectorUi::EffectsInPicture(ImDrawList* list, const CameraView& view, float aspect, bool hovered, bool flying) {
  const Shot& shot = doc_->shot();
  const bool any_fx = !shot.effects.empty();
  const bool any_blasts = std::any_of(shot.blasts.begin(), shot.blasts.end(), PlacedBlast);
  const bool shown = (any_fx || any_blasts) && !in_->recording && !doc_->playing();

  const ImGuiIO& io = ImGui::GetIO();
  const float u = (io.MousePos.x - monitor_.x) / monitor_.w;
  const float v = (io.MousePos.y - monitor_.y) / monitor_.h;

  // Continue active 3D drag on a placed WorldEffect or WorldBlast.
  if (world_fx_3d_drag_id_ > 0) {
    const WorldEffect* held = FindEffectById(shot.effects, world_fx_3d_drag_id_);
    if (!held || held->attach_item != 0 || !shown || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (world_fx_3d_moved_) doc_->EndGesture();
      world_fx_3d_drag_id_ = 0;
      world_fx_3d_moved_ = false;
    } else {
      float to[3] = {};
      bool ok = false;
      if (io.KeyAlt) {
        bool grounded = false;
        ok = PlaceAt(view, aspect, u - world_fx_3d_du_, v - world_fx_3d_dv_, held->at[1], to, &grounded);
      } else {
        ok = DragLight(view, aspect, u - world_fx_3d_du_, v - world_fx_3d_dv_, held->at, to);
      }
      if (ok && std::fabs(to[0] - held->at[0]) + std::fabs(to[1] - held->at[1]) + std::fabs(to[2] - held->at[2]) > 0.002f) {
        std::vector<WorldEffect> now = shot.effects;
        for (WorldEffect& fx : now) {
          if (fx.id != world_fx_3d_drag_id_) continue;
          for (int c = 0; c < 3; ++c) fx.at[c] = to[c];
          break;
        }
        doc_->EditShot("Move effect", "drag-fx-3d")->effects = std::move(now);
        world_fx_3d_moved_ = true;
      }
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      return true;
    }
  }
  if (world_blast_3d_drag_idx_ >= 0) {
    const bool valid = world_blast_3d_drag_idx_ < static_cast<int>(shot.blasts.size()) &&
                       PlacedBlast(shot.blasts[static_cast<size_t>(world_blast_3d_drag_idx_)]);
    if (!valid || !shown || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (world_fx_3d_moved_) doc_->EndGesture();
      world_blast_3d_drag_idx_ = -1;
      world_fx_3d_moved_ = false;
    } else {
      const WorldBlast& held = shot.blasts[static_cast<size_t>(world_blast_3d_drag_idx_)];
      float to[3] = {};
      bool ok = false;
      if (io.KeyAlt) {
        bool grounded = false;
        ok = PlaceAt(view, aspect, u - world_fx_3d_du_, v - world_fx_3d_dv_, held.at[1], to, &grounded);
      } else {
        ok = DragLight(view, aspect, u - world_fx_3d_du_, v - world_fx_3d_dv_, held.at, to);
      }
      if (ok && std::fabs(to[0] - held.at[0]) + std::fabs(to[1] - held.at[1]) + std::fabs(to[2] - held.at[2]) > 0.002f) {
        std::vector<WorldBlast> now = shot.blasts;
        for (int c = 0; c < 3; ++c) now[static_cast<size_t>(world_blast_3d_drag_idx_)].at[c] = to[c];
        doc_->EditShot("Move explosion", "drag-blast-3d")->blasts = std::move(now);
        world_fx_3d_moved_ = true;
      }
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      return true;
    }
  }

  if (!shown) return false;

  const auto project = [&](const float world[3], ImVec2* out) {
    float pu = 0, pv = 0;
    if (!PictureOf(view, aspect, world, &pu, &pv)) return false;
    if (pu < -0.05f || pu > 1.05f || pv < -0.05f || pv > 1.05f) return false;
    *out = ImVec2(monitor_.x + pu * monitor_.w, monitor_.y + pv * monitor_.h);
    return true;
  };

  int under_fx_id = 0;
  int under_blast_idx = -1;
  ImVec2 under_at;
  std::string under_name;
  float best = 1.0f;
  const float r = px(10), reach = px(18);

  // Draw all free-in-world WorldEffects as draggable 3D markers.
  for (const WorldEffect& fx : shot.effects) {
    if (fx.attach_item != 0) continue;
    ImVec2 centre;
    if (!project(fx.at, &centre)) continue;
    const bool picked = world_effect_selected_ == fx.id;
    const EffectPreset* p = FindEffectPreset(fx.preset);
    const std::string title = p ? std::string(p->title) : fx.preset;

    // Drop a subtle guide line down to the ground when elevated (fireworks, mid-air flashbangs).
    float floor = 0.0f;
    if (picked && FloorUnder(fx.at, &floor) && fx.at[1] - floor > 0.15f) {
      const float ground_pt[3] = {fx.at[0], floor, fx.at[2]};
      ImVec2 g2d;
      if (project(ground_pt, &g2d)) {
        list->AddLine(centre, g2d, WithAlpha(color::Accent(), 110), std::max(1.0f, Pixel()));
        list->AddCircleFilled(g2d, px(3), WithAlpha(color::Accent(), 160), 12);
      }
    }

    MarkDot(list, centre, r, IM_COL32(0, 0, 0, 145));
    RoundMark(list, centre, picked ? r + px(2) : r, picked ? MarkState::Picked : MarkState::Quiet);
    DrawEffectMarker(list, fx, centre, px(12), picked, picked);
    const float dx = centre.x - io.MousePos.x, dy = centre.y - io.MousePos.y;
    const float d = std::sqrt(dx * dx + dy * dy) / reach;
    const bool hot = hovered && !flying && d < 1.0f;
    if (picked || hot) NameChip(list, 900000 + fx.id, ImVec2(centre.x, centre.y - r - px(6)), title);
    if (hovered && !flying && d < best) {
      best = d;
      under_fx_id = fx.id;
      under_blast_idx = -1;
      under_at = centre;
      under_name = title;
    }
  }

  // Draw all placed WorldBlasts (explosions / lightning) as draggable 3D markers.
  for (size_t i = 0; i < shot.blasts.size(); ++i) {
    const WorldBlast& one = shot.blasts[i];
    if (!PlacedBlast(one)) continue;
    ImVec2 centre;
    if (!project(one.at, &centre)) continue;
    const bool picked = world_blast_picked_ == static_cast<int>(i);
    const std::string title = NameOf(one.kind);
    MarkDot(list, centre, r, IM_COL32(0, 0, 0, 145));
    RoundMark(list, centre, picked ? r + px(2) : r, picked ? MarkState::Picked : MarkState::Quiet);
    DrawCueIcon(list, one.kind, centre, px(12), picked);
    const float dx = centre.x - io.MousePos.x, dy = centre.y - io.MousePos.y;
    const float d = std::sqrt(dx * dx + dy * dy) / reach;
    const bool hot = hovered && !flying && d < 1.0f;
    if (picked || hot) NameChip(list, 950000 + static_cast<int>(i), ImVec2(centre.x, centre.y - r - px(6)), title);
    if (hovered && !flying && d < best) {
      best = d;
      under_fx_id = 0;
      under_blast_idx = static_cast<int>(i);
      under_at = centre;
      under_name = title;
    }
  }

  if (under_fx_id == 0 && under_blast_idx < 0) return false;
  ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (ImGui::IsItemActivated()) {
    world_effect_selected_ = under_fx_id;
    world_blast_picked_ = under_blast_idx;
    world_fx_3d_drag_id_ = under_fx_id;
    world_blast_3d_drag_idx_ = under_blast_idx;
    world_fx_3d_du_ = (io.MousePos.x - under_at.x) / monitor_.w;
    world_fx_3d_dv_ = (io.MousePos.y - under_at.y) / monitor_.h;
    world_fx_3d_moved_ = false;
    world_cue_focus_ = true;
    page_ = Page::World;
    panels_.right = true;
  } else {
    Tooltip(under_name + ": drag to move in 3D (Alt+drag snaps to ground)", {});
  }
  return true;
}

// Draggable explosion & lightning markers right on the timeline ruler (returns true while mouse is owned by a cue drag).
bool DirectorUi::WorldCueRulerInput(float top, float height, float lane_x, float lane_w, float span) {
  const std::vector<WorldBlast>& blasts = doc_->shot().blasts;
  if (world_blast_drag_index_ < 0 && std::none_of(blasts.begin(), blasts.end(), PlacedBlast)) return false;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const int fps = std::max(1, doc_->film().fps);
  const auto x_of = [&](int frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const auto frame_of = [&](float x) { return static_cast<int>(std::round((x - lane_x) / std::max(1.0f, lane_w) * span)); };

  int over = -1;
  if (mouse.y >= top && mouse.y <= top + height) {
    float closest = px(8);
    for (size_t i = 0; i < blasts.size(); ++i) {
      if (!PlacedBlast(blasts[i])) continue;
      const float away = std::fabs(mouse.x - x_of(blasts[i].frame));
      if (away <= closest) {
        closest = away;
        over = static_cast<int>(i);
      }
    }
  }

  if (world_blast_drag_index_ < 0 && over >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) {
    StopPlayback();
    world_blast_picked_ = over;
    world_blast_drag_index_ = over;
    world_blast_drag_grab_ = frame_of(mouse.x) - blasts[static_cast<size_t>(over)].frame;
    world_blast_dragged_ = false;
    world_effect_selected_ = 0;
    world_cue_focus_ = true;
    cue_focus_ = false;
    clip_focus_ = false;
    walk_focus_ = false;
    drive_focus_ = false;
    actor_focus_ = false;
    key_focus_ = false;
    vehicle_focus_ = false;
    page_ = Page::World;
    panels_.right = true;
  }

  if (world_blast_drag_index_ >= 0) {
    if (world_blast_drag_index_ >= static_cast<int>(blasts.size())) {
      world_blast_drag_index_ = -1;
      return false;
    }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
        world_blast_dragged_ = true;
        const bool snap = !ImGui::GetIO().KeyAlt;
        const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
        int wanted = frame_of(mouse.x) - world_blast_drag_grab_;
        if (snap) {
          const std::vector<int> edges = SnapEdges(doc_->shot(), doc_->playhead(), fps, 0, -1, -1, -1, ActorPlansNow());
          wanted = SnapFrame(wanted, edges, reach, &snap_line_);
        }
        wanted = std::clamp(wanted, 0, std::max(0, doc_->shot().length - 1));
        if (wanted != blasts[static_cast<size_t>(world_blast_drag_index_)].frame) {
          std::vector<WorldBlast> now = blasts;
          WorldBlast moved = now[static_cast<size_t>(world_blast_drag_index_)];
          moved.frame = wanted;
          const int next_i = PlaceBlast(&now, moved, world_blast_drag_index_);
          if (next_i >= 0) {
            doc_->EditShot(moved.kind == kLightningBlast ? "Move lightning" : "Move explosion", "drag-world-cue")->blasts =
                std::move(now);
            world_blast_drag_index_ = next_i;
            world_blast_picked_ = next_i;
          }
        }
      }
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      return true;
    }
    if (!world_blast_dragged_ && world_blast_drag_index_ < static_cast<int>(doc_->shot().blasts.size())) {
      doc_->SetPlayhead(doc_->shot().blasts[static_cast<size_t>(world_blast_drag_index_)].frame);
    }
    doc_->EndGesture();
    world_blast_drag_index_ = -1;
    return true;
  }

  if (over >= 0) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const WorldBlast& one = blasts[static_cast<size_t>(over)];
    Tooltip(std::string(NameOf(one.kind)) + " at " + FormatTimecode(one.frame, fps), "Click to seek, drag to move, Del removes");
    return true;
  }
  return false;
}

// `near`: the frame of the one under the pointer, left as it is with none.
void DirectorUi::DrawWorldCueMarks(ImDrawList* list, float top, float height, float lane_x, float lane_w, float span, int* near) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const float middle = std::round(top + height - px(7));
  float closest = px(8);
  int lit = -1;
  const std::vector<WorldBlast>& blasts = doc_->shot().blasts;
  const auto x_of = [&](const WorldBlast& one) { return std::round(lane_x + lane_w * static_cast<float>(one.frame) / span); };
  for (size_t i = 0; i < blasts.size(); ++i) {
    const float away = std::fabs(mouse.x - x_of(blasts[i]));
    if (!PlacedBlast(blasts[i]) || mouse.y < top || mouse.y > top + height || away > closest) continue;
    closest = away;
    lit = static_cast<int>(i);
  }
  for (size_t i = 0; i < blasts.size(); ++i) {
    if (!PlacedBlast(blasts[i])) continue;
    const bool picked = world_cue_focus_ && world_blast_picked_ == static_cast<int>(i);
    const bool hot = lit == static_cast<int>(i) || world_blast_drag_index_ == static_cast<int>(i);
    const float sz = hot || picked ? px(14) : px(12);
    DrawCueIcon(list, blasts[i].kind, ImVec2(x_of(blasts[i]), middle), sz, hot || picked);
  }
  if (lit >= 0 && near) *near = blasts[static_cast<size_t>(lit)].frame;
}

// Dedicated Effects timeline row: shows draggable duration bars & burst icons for all WorldEffects and placed WorldBlasts.
void DirectorUi::EffectsTrackRow(ImDrawList* rows, float left, float header, float width, float row, float lane_x,
                                 float lane_w, float span) {
  const Shot& shot = doc_->shot();
  const int placed_blasts = static_cast<int>(std::count_if(shot.blasts.begin(), shot.blasts.end(), PlacedBlast));
  const int total_count = static_cast<int>(shot.effects.size()) + placed_blasts;
  if (total_count == 0 && world_effect_drag_id_ == 0 && world_blast_drag_index_ < 0) return;

  const ImVec2 at = ImGui::GetCursorScreenPos();
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const int fps = std::max(1, doc_->film().fps);
  const auto x_of = [&](int frame) { return std::round(lane_x + lane_w * static_cast<float>(frame) / span); };
  const auto frame_of = [&](float x) { return static_cast<int>(std::round((x - lane_x) / std::max(1.0f, lane_w) * span)); };

  ImGui::PushID("effects-track");
  if (ImGui::InvisibleButton("##head", ImVec2(header, row))) {
    page_ = Page::World;
    panels_.right = true;
  }
  const bool head_hovered = ImGui::IsItemHovered();
  ImGui::SameLine(0, 0);
  ImGui::InvisibleButton("##lane", ImVec2(std::max(1.0f, width - header), row));
  const bool lane_hovered = ImGui::IsItemHovered();
  const bool activated = ImGui::IsItemActivated();
  const bool active = ImGui::IsItemActive();
  const bool deactivated = ImGui::IsItemDeactivated();
  ImGui::PopID();

  // Hit test effects first (duration bars + icons), then placed blasts.
  int hit_fx_id = 0;
  bool hit_fx_end = false;
  int hit_blast_idx = -1;
  if (lane_hovered || activated) {
    for (size_t i = shot.effects.size(); i-- > 0;) {
      const WorldEffect& fx = shot.effects[i];
      if (fx.duration > 0) {
        const float x0 = x_of(fx.frame);
        const float x1 = std::max(x0 + px(10), x_of(fx.frame + fx.duration));
        if (mouse.x >= x0 - px(2) && mouse.x <= x1 + px(4)) {
          hit_fx_id = fx.id;
          hit_fx_end = mouse.x >= x1 - px(7) && (x1 - x0) >= px(14);
          break;
        }
      } else {
        if (std::fabs(mouse.x - x_of(fx.frame)) <= px(8)) {
          hit_fx_id = fx.id;
          break;
        }
      }
    }
    if (hit_fx_id == 0) {
      float best = px(8);
      for (size_t i = 0; i < shot.blasts.size(); ++i) {
        if (!PlacedBlast(shot.blasts[i])) continue;
        const float d = std::fabs(mouse.x - x_of(shot.blasts[i].frame));
        if (d <= best) {
          best = d;
          hit_blast_idx = static_cast<int>(i);
        }
      }
    }
  }

  if (activated) {
    world_effect_drag_id_ = 0;
    world_effect_drag_mode_ = 0;
    world_blast_drag_index_ = -1;
    if (hit_fx_id > 0) {
      const WorldEffect* fx = FindEffectById(shot.effects, hit_fx_id);
      if (fx) {
        StopPlayback();
        world_effect_selected_ = fx->id;
        world_blast_picked_ = -1;
        world_cue_focus_ = true;
        world_effect_drag_id_ = fx->id;
        world_effect_drag_mode_ = hit_fx_end ? 2 : 1;
        world_effect_drag_grab_ = frame_of(mouse.x) - (hit_fx_end ? (fx->frame + fx->duration) : fx->frame);
        world_effect_dragged_ = false;
        cue_focus_ = clip_focus_ = walk_focus_ = drive_focus_ = actor_focus_ = key_focus_ = vehicle_focus_ = false;
        page_ = Page::World;
        panels_.right = true;
      }
    } else if (hit_blast_idx >= 0) {
      StopPlayback();
      world_blast_picked_ = hit_blast_idx;
      world_effect_selected_ = 0;
      world_cue_focus_ = true;
      world_blast_drag_index_ = hit_blast_idx;
      world_blast_drag_grab_ = frame_of(mouse.x) - shot.blasts[static_cast<size_t>(hit_blast_idx)].frame;
      world_blast_dragged_ = false;
      cue_focus_ = clip_focus_ = walk_focus_ = drive_focus_ = actor_focus_ = key_focus_ = vehicle_focus_ = false;
      page_ = Page::World;
      panels_.right = true;
    }
  }

  if (active && world_effect_drag_id_ > 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    world_effect_dragged_ = true;
    const bool snap = !ImGui::GetIO().KeyAlt;
    const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
    const std::vector<int> edges =
        snap ? SnapEdges(doc_->shot(), doc_->playhead(), fps, 0, -1, -1, -1, ActorPlansNow()) : std::vector<int>();
    const WorldEffect* cur = FindEffectById(doc_->shot().effects, world_effect_drag_id_);
    if (cur) {
      if (world_effect_drag_mode_ == 1) {
        int wanted = frame_of(mouse.x) - world_effect_drag_grab_;
        wanted = snap ? (cur->duration > 0 ? SnapBlock(wanted, cur->duration, edges, reach, &snap_line_)
                                           : SnapFrame(wanted, edges, reach, &snap_line_))
                      : wanted;
        wanted = std::clamp(wanted, 0, std::max(0, doc_->shot().length - 1));
        if (wanted != cur->frame) {
          std::vector<WorldEffect> now = doc_->shot().effects;
          if (MoveEffect(&now, world_effect_drag_id_, wanted) >= 0) {
            doc_->EditShot("Move effect", "drag-world-effect")->effects = std::move(now);
          }
        }
      } else if (world_effect_drag_mode_ == 2) {
        int end_f = frame_of(mouse.x) - world_effect_drag_grab_;
        if (snap) end_f = SnapFrame(end_f, edges, reach, &snap_line_);
        const int dur = std::clamp(end_f - cur->frame, 1, std::max(1, doc_->shot().length - cur->frame));
        if (dur != cur->duration) {
          std::vector<WorldEffect> now = doc_->shot().effects;
          if (ResizeEffect(&now, world_effect_drag_id_, dur)) {
            doc_->EditShot("Resize effect duration", "drag-world-effect")->effects = std::move(now);
          }
        }
      }
    }
    ImGui::SetMouseCursor(world_effect_drag_mode_ == 2 ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
  } else if (active && world_blast_drag_index_ >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(3))) {
    world_blast_dragged_ = true;
    const bool snap = !ImGui::GetIO().KeyAlt;
    const double reach = static_cast<double>(px(8)) * span / std::max(1.0f, lane_w);
    int wanted = frame_of(mouse.x) - world_blast_drag_grab_;
    if (snap) {
      const std::vector<int> edges = SnapEdges(doc_->shot(), doc_->playhead(), fps, 0, -1, -1, -1, ActorPlansNow());
      wanted = SnapFrame(wanted, edges, reach, &snap_line_);
    }
    wanted = std::clamp(wanted, 0, std::max(0, doc_->shot().length - 1));
    const auto& cur_blasts = doc_->shot().blasts;
    if (world_blast_drag_index_ < static_cast<int>(cur_blasts.size()) &&
        wanted != cur_blasts[static_cast<size_t>(world_blast_drag_index_)].frame) {
      std::vector<WorldBlast> now = cur_blasts;
      WorldBlast moved = now[static_cast<size_t>(world_blast_drag_index_)];
      moved.frame = wanted;
      const int next_i = PlaceBlast(&now, moved, world_blast_drag_index_);
      if (next_i >= 0) {
        doc_->EditShot(moved.kind == kLightningBlast ? "Move lightning" : "Move explosion", "drag-world-cue")->blasts =
            std::move(now);
        world_blast_drag_index_ = next_i;
        world_blast_picked_ = next_i;
      }
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  }

  if (deactivated) {
    if (world_effect_drag_id_ > 0) {
      if (!world_effect_dragged_) {
        if (const WorldEffect* fx = FindEffectById(doc_->shot().effects, world_effect_drag_id_)) doc_->SetPlayhead(fx->frame);
      }
      doc_->EndGesture();
      world_effect_drag_id_ = 0;
      world_effect_drag_mode_ = 0;
    }
    if (world_blast_drag_index_ >= 0) {
      if (!world_blast_dragged_ && world_blast_drag_index_ < static_cast<int>(doc_->shot().blasts.size())) {
        doc_->SetPlayhead(doc_->shot().blasts[static_cast<size_t>(world_blast_drag_index_)].frame);
      }
      doc_->EndGesture();
      world_blast_drag_index_ = -1;
    }
  }

  if (lane_hovered && !active) {
    if (hit_fx_id > 0) {
      ImGui::SetMouseCursor(hit_fx_end ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
      if (const WorldEffect* fx = FindEffectById(doc_->shot().effects, hit_fx_id)) {
        const EffectPreset* p = FindEffectPreset(fx->preset);
        std::string tip = (p ? std::string(p->title) : fx->preset) + " at " + FormatTimecode(fx->frame, fps);
        if (fx->duration > 0) tip += Format(" (%.1f s)", static_cast<double>(fx->duration) / fps);
        Tooltip(tip, hit_fx_end ? "Drag end to resize duration" : "Click to select, drag to move, Del removes");
      }
    } else if (hit_blast_idx >= 0) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
      const WorldBlast& one = doc_->shot().blasts[static_cast<size_t>(hit_blast_idx)];
      Tooltip(std::string(NameOf(one.kind)) + " at " + FormatTimecode(one.frame, fps), "Click to seek, drag to move, Del removes");
    }
  }

  // Draw header plate & lane background.
  const bool track_hot = head_hovered || lane_hovered || world_cue_focus_;
  const ImVec2 pmin(left + px(6), at.y + px(2)), pmax(left + header - px(6), at.y + row - px(2));
  if (world_cue_focus_) {
    FillV(rows, pmin, pmax, Hex(0x3F3F3F), Hex(0x343434), px(5));
  } else if (track_hot) {
    rows->AddRectFilled(pmin, pmax, color::kRaised, px(5));
  }
  HLine(rows, left, left + header - Pixel(), at.y + row - Pixel(), Hex(0x0B0B0B));
  TapeStrip(rows, ImVec2(left + px(14), at.y + px(8)), ImVec2(left + px(19), at.y + row - px(8)), Hex(0xFF5CA8), px(1.5f));
  DrawIcon(rows, Icon::Star, ImVec2(left + px(34), at.y + row * 0.5f), px(14), world_cue_focus_ ? color::kText : Hex(0xFF8CC4));
  const std::string heading = "Effects (" + std::to_string(total_count) + ")";
  DrawTextFit(rows, fonts_.body, ImVec2(left + px(50), at.y + std::round((row - fonts_.body->FontSize) * 0.5f)),
              header - px(62), world_cue_focus_ ? color::kText : Hex(0xC8C8C8), heading);
  if (head_hovered) Tooltip("On-demand effects, fireworks, explosions & lightning. Click to open World panel.", {});

  const ImVec2 lane_min(left + header + Pixel(), at.y);
  const ImVec2 lane_max(left + width, at.y + row);
  rows->AddRectFilled(lane_min, lane_max, world_cue_focus_ ? Hex(0x1D1D1D) : track_hot ? Hex(0x181818) : Hex(0x141414));
  HLine(rows, lane_min.x, lane_max.x, at.y + row - Pixel(), Hex(0x0B0B0B));
  rows->PushClipRect(lane_min, lane_max, true);

  const float middle = std::round(at.y + row * 0.5f);
  const Shot& draw_shot = doc_->shot();
  // Draw durational effect bars first so point markers remain clearly visible on top.
  for (const WorldEffect& fx : draw_shot.effects) {
    if (fx.duration <= 0) continue;
    const EffectPreset* p = FindEffectPreset(fx.preset);
    const uint32_t rgb = fx.tint
                             ? (static_cast<uint32_t>(fx.color[0]) << 16 | static_cast<uint32_t>(fx.color[1]) << 8 |
                                static_cast<uint32_t>(fx.color[2]))
                             : EffectCategoryColor(p ? p->category : EffectCategory::Fireworks);
    const ImU32 tint = Hex(rgb);
    const bool picked = world_cue_focus_ && world_effect_selected_ == fx.id;
    const bool lit = picked || hit_fx_id == fx.id || world_effect_drag_id_ == fx.id;
    const ImVec2 bmin(x_of(fx.frame), at.y + px(4));
    const ImVec2 bmax(std::max(bmin.x + px(8), x_of(fx.frame + fx.duration)), at.y + row - px(5));
    SoftShadow(rows, bmin, bmax, px(4), px(2.0f), 60);
    FillV(rows, bmin, bmax, Blend(Hex(0x262626), tint, lit ? 0.65f : 0.45f),
          Blend(Hex(0x1A1A1A), tint, lit ? 0.48f : 0.30f), px(4));
    rows->AddRect(bmin, bmax, picked ? color::Accent() : Hex(0x080808), px(4), 0, picked ? std::max(1.0f, px(1.5f)) : Pixel());
    if (bmax.x - bmin.x >= px(14)) {
      VLine(rows, bmax.x - px(4), bmin.y + px(5), bmax.y - px(5), Hex(0xFFFFFF, lit ? 140u : 70u));
    }
    if (bmax.x - bmin.x > px(26)) {
      const std::string title = p ? std::string(p->title) : fx.preset;
      const ImVec4 clip(bmin.x + px(2), bmin.y, bmax.x - px(7), bmax.y);
      rows->AddText(fonts_.caption, fonts_.caption->FontSize,
                    ImVec2(bmin.x + px(7), std::round((bmin.y + bmax.y - fonts_.caption->FontSize) * 0.5f)),
                    lit ? color::kText : Hex(0xE0E0E0), title.c_str(), title.c_str() + title.size(), 0.0f, &clip);
    }
  }
  // Draw one-shot effect markers.
  for (const WorldEffect& fx : draw_shot.effects) {
    if (fx.duration > 0) continue;
    const bool picked = world_cue_focus_ && world_effect_selected_ == fx.id;
    const bool lit = hit_fx_id == fx.id || world_effect_drag_id_ == fx.id;
    DrawEffectMarker(rows, fx, ImVec2(x_of(fx.frame), middle), lit || picked ? px(15) : px(13), lit, picked);
  }
  // Draw placed WorldBlast (Explosion & Lightning) markers.
  for (size_t i = 0; i < draw_shot.blasts.size(); ++i) {
    if (!PlacedBlast(draw_shot.blasts[i])) continue;
    const bool picked = world_cue_focus_ && world_blast_picked_ == static_cast<int>(i);
    const bool lit = hit_blast_idx == static_cast<int>(i) || world_blast_drag_index_ == static_cast<int>(i);
    const float sz = lit || picked ? px(15) : px(13);
    const ImVec2 center(x_of(draw_shot.blasts[i].frame), middle);
    if (draw_shot.blasts[i].kind == kLightningBlast) {
      DrawBolt(rows, center, sz + 2.5f * Pixel(), picked ? color::kText : Hex(0x121A24));
    } else {
      DrawIcon(rows, Icon::Star, center, sz + 2.5f * Pixel(), picked ? color::kText : Hex(0x24160C));
    }
    DrawCueIcon(rows, draw_shot.blasts[i].kind, center, sz, lit || picked);
  }

  rows->PopClipRect();
}

}  // namespace gta6d::ui
