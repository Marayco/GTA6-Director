// The menus at the left of the top bar: File, Edit, View, Timeline, Effects, Settings, Help.
// Every item is an action of the registry (director_ui.cpp BuildActions), so a menu, the
// palette, the shortcut sheet and the keys always agree on what a thing is called and does.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "core/motion.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"

namespace gta6d::ui {
namespace {

constexpr const char* kMenus[] = {"File", "Edit", "View", "Timeline", "Effects", "Settings", "Help"};
constexpr int kMenuCount = static_cast<int>(sizeof(kMenus) / sizeof(kMenus[0]));

}  // namespace

float DirectorUi::DrawMenuBar(ImVec2 pos, float height) {
  ImDrawList* list = ImGui::GetWindowDrawList();
  float x = pos.x;
  int open_now = -1;
  for (int i = 0; i < kMenuCount; ++i) {
    const char* name = kMenus[i];
    const float width = TextWidth(fonts_.body, name) + px(18);
    const ImVec2 min(x, pos.y);
    const ImVec2 max(x + width, pos.y + height);
    char popup[32];
    std::snprintf(popup, sizeof(popup), "##menu-%s", name);
    ImGui::SetCursorScreenPos(min);
    ImGui::PushID(i);
    const bool clicked = ImGui::InvisibleButton("##menu", ImVec2(width, height));
    const bool pressed = ImGui::IsItemActivated();
    // While a menu is open the bar's other items are behind it; the pointer sliding along the
    // bar opens the menu it is over, as in any program.
    const bool over = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
    ImGui::PopID();
    // A press on the open menu's own name closes it (the press outside it already has) and
    // the click that follows must not open it again.
    if (pressed && menu_open_ == i) menu_closing_ = i;
    if (clicked) {
      if (menu_closing_ == i) {
        menu_closing_ = -1;
      } else {
        ImGui::OpenPopup(popup);
      }
    } else if (over && menu_open_ >= 0 && menu_open_ != i) {
      ImGui::OpenPopup(popup);
    }
    const bool open = ImGui::IsPopupOpen(popup);
    if (open || over) ButtonFace(list, min, max, px(5), open ? Face::Held : Face::Hover);
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(min.x + px(9), std::round(min.y + (height - fonts_.body->FontSize) * 0.5f)),
                  open || over ? color::kText : Hex(0xD0D0D0), name);

    // A menu hangs from the bar's lower edge under its name, as from any program's menu bar.
    ImGui::SetNextWindowPos(ImVec2(min.x, layout_.top.bottom()));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(10), px(4)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
    const bool shown = ImGui::BeginPopup(popup);
    ImGui::PopStyleVar(3);
    if (shown) {
      open_now = i;
      // A menu fades in as it opens, the whole of it: its window is its own draw list.
      if (menu_shown_ != i) {
        menu_shown_ = i;
        menu_in_ = settings_.motion ? 0.0f : 1.0f;
      }
      menu_in_ = std::min(1.0f, menu_in_ + (in_ ? std::max(0.0f, in_->dt) : 1.0f) / 0.12f);
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
      ImGui::PushFont(fonts_.body);
      ImGui::Dummy(ImVec2(px(230), 0));   // no narrower than this, so short menus do not look cramped
      DrawMenu(i);
      ImGui::PopFont();
      ImGui::PopStyleVar();
      if (menu_in_ < 1.0f) Fade(ImGui::GetWindowDrawList(), 0, EaseOut(menu_in_));
      ImGui::EndPopup();
    }
    x += width + px(2);
  }
  if (open_now < 0) menu_shown_ = -1;
  menu_open_ = open_now;
  return x;
}

bool DirectorUi::MenuAction(const char* id, const char* label, bool checked, bool enabled) {
  const Action* action = FindAction(id);
  if (!action) return false;
  const std::string shortcut = ShortcutText(*action);
  const bool chosen = MenuRow(label ? label : action->title.c_str(), shortcut.empty() ? nullptr : shortcut.c_str(), checked, enabled);
  if (chosen) action->run();
  return chosen;
}

bool DirectorUi::MenuRow(const char* label, const char* keys, bool checked, bool enabled) {
  if (!enabled) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  const bool chosen = ImGui::MenuItem(label, keys, checked, enabled);
  if (!enabled) ImGui::PopStyleColor();
  return chosen;
}

bool DirectorUi::BeginMenuRow(const char* label, bool enabled) {
  // The colour is given back before what the menu shows is drawn: its rows are not greyed by it.
  if (!enabled) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  const bool open = ImGui::BeginMenu(label, enabled);
  if (!enabled) ImGui::PopStyleColor();
  return open;
}

void DirectorUi::DrawMenu(int menu) {
  switch (menu) {
    case 0: {   // File
      MenuAction("new-film");
      MenuAction("open-film", "Open a film...");
      MenuAction("save-film");
      MenuAction("save-film-as", "Save the film as...");
      ImGui::Separator();
      const StillNow still = host_->StillState();
      const VideoNow video = host_->VideoState();
      MenuAction("export-video", video.busy ? "Exporting a video..." : "Export video...", false, video.can && !video.busy);
      MenuAction("export-still", still.busy ? "Taking a still..." : "Export still...", false, still.can);
      if (BeginMenuRow("Export camera motion", !video.busy && Camera() != nullptr)) {
        MenuAction("export-ae");
        MenuAction("export-blender");
        ImGui::EndMenu();
      }
      MenuAction("take-still", "Take a still now", false, still.can && !still.busy);
      ImGui::Separator();
      if (host_->Queue()) {
        const int waiting = QueueWaiting();
        MenuAction("queue-add", nullptr, false, video.can && !video.busy);
        MenuAction("render-queue", waiting ? ("Render queue (" + std::to_string(waiting) + ")...").c_str() : "Render queue...", queue_open_, !video.busy);
        ImGui::Separator();
      }
      if (BeginMenuRow("Show folder")) {
        MenuAction("show-films", "Films");
        MenuAction("show-stills", "Stills");
        MenuAction("show-videos", "Videos");
        ImGui::EndMenu();
      }
      if (host_->HasWindow()) {
        ImGui::Separator();
        MenuAction("close-game");
      }
      break;
    }
    case 1: {   // Edit
      const std::string undo = CanUndoAny() ? "Undo " + UndoLabelAny() : std::string("Undo");
      const std::string redo = CanRedoAny() ? "Redo " + RedoLabelAny() : std::string("Redo");
      MenuAction("undo", undo.c_str(), false, CanUndoAny());
      MenuAction("redo", redo.c_str(), false, CanRedoAny());
      ImGui::Separator();
      const int state = KeyState();
      MenuAction("key", state == 3 ? "View already keyed" : state == 2 ? "Update the key at the playhead"
                                                                                  : "Key the camera at the playhead",
                 false, state == 1 || state == 2);
      MenuAction("unkey", nullptr, false, state >= 2);
      ImGui::Separator();
      MenuAction("add-camera");
      if (BeginMenuRow("Create camera move")) {
        MenuAction("move-push", "Push in or pull out...");
        MenuAction("move-slide", "Slide...");
        MenuAction("move-crane", "Crane...");
        MenuAction("move-orbit", "Orbit...");
        MenuAction("move-dolly-zoom", "Dolly zoom...");
        MenuAction("move-roll", "Roll...");
        ImGui::EndMenu();
      }
      MenuAction("remove-camera");
      ImGui::Separator();
      MenuAction("add-actor", "Add an actor...");
      ActorCopyRows();
      if (host_->CanLight()) {
        MenuAction("add-light", "Add a light", false);
      }
      if (host_->CanVehicle()) {
        MenuAction("add-vehicle", vehicle_picker_open_ ? "Close the vehicle picker" : "Add a vehicle...", vehicle_picker_open_);
      }
      if (host_->CanProp()) MenuAction("add-prop", props_.picker_open ? "Close the prop picker" : "Add a prop...", props_.picker_open);
      break;
    }
    case 2: {   // View
      MenuAction("jump-to-scene", "Jump camera to scene");
      ImGui::Separator();
      MenuAction("toggle-left", "Outliner", panels_.left);
      MenuAction("toggle-timeline", "Timeline", panels_.timeline);
      MenuAction("toggle-right", "Properties", panels_.right);
      MenuAction("picture-only");
      ImGui::Separator();
      MenuAction("cycle-camera");
      MenuAction("camera-monitor", "Camera monitor", camera_monitor_);
      MenuAction("guides", "Framing guides", guides_);
      MenuAction("camera-label", "Camera label", settings_.camera_label);
      MenuAction("aspect");
      if (host_->CanHideHud()) MenuAction("hide-hud", "Hide the game's HUD", host_->HudHidden());
      ImGui::Separator();
      MenuAction("page-camera", "Camera page", panels_.right && page_ == Page::Camera);
      MenuAction("page-look", "Look page", panels_.right && page_ == Page::Look);
      MenuAction("page-world", "World page", panels_.right && page_ == Page::World);
      MenuAction("page-light", "Light page", panels_.right && page_ == Page::Light);
      MenuAction("page-actor", "Actor page", panels_.right && page_ == Page::Actor);
      MenuAction("page-vehicle", "Vehicle page", panels_.right && page_ == Page::Vehicle);
      if (host_->CanProp()) MenuAction("page-prop", "Prop page", panels_.right && page_ == Page::Prop);
      if (host_->HasWindow()) {
        ImGui::Separator();
        MenuAction("full-screen", "Full screen", window_.full_screen);
      }
      break;
    }
    case 3: {   // Timeline
      const bool cine = CinematicCamera(doc_->shot(), doc_->selected_id()) != nullptr;
      MenuAction("cinematic", doc_->cinematic() ? "Stop cinematic" : "Play cinematic", false, cine || doc_->cinematic());
      MenuAction("cine-here", nullptr, false, cine);
      MenuAction("cine-segment", nullptr, false, cine);
      MenuAction("play", doc_->playing() ? "Pause" : "Play");
      MenuAction("record", "Record", false, host_->CanRecord());
      ImGui::Separator();
      MenuAction("timeline-graph", "Graph editor", graph_open_);
      MenuAction("timeline-zoom-in");
      MenuAction("timeline-zoom-out");
      MenuAction("timeline-fit", graph_open_ ? "Fit the graph" : "Show the whole film");
      ImGui::Separator();
      if (BeginMenuRow("Markers")) {
        MenuAction("marker");
        MenuAction("remove-marker", nullptr, false, doc_->shot().markers.count(doc_->playhead()) != 0);
        MenuAction("prev-marker");
        MenuAction("next-marker");
        if (!doc_->shot().markers.empty()) ImGui::Separator();
        for (const auto& [frame, name] : doc_->shot().markers) {
          const std::string title = std::to_string(frame) + "    " + name;
          if (ImGui::MenuItem(title.c_str())) { StopPlayback(); doc_->SetPlayhead(frame); }
        }
        ImGui::EndMenu();
      }
      if (BeginMenuRow("Time effects")) {
        MenuAction("bullet-time");
        MenuAction("freeze-range", nullptr, false, settings_.video.range == ExportRange::Custom);
        MenuAction("remove-freeze", nullptr, false, doc_->shot().FrozenAt(doc_->time()));
        ImGui::EndMenu();
      }
      MenuAction("workspace-in");
      MenuAction("workspace-out");
      MenuAction("workspace-clear", nullptr, false, settings_.video.range == ExportRange::Custom);
      ImGui::Separator();
      MenuAction("trim-start", nullptr, false, doc_->playhead() > 0);
      MenuAction("trim-end", nullptr, false, doc_->playhead() < doc_->shot().length - 1);
      MenuAction("trim-work-area", nullptr, false, settings_.video.range == ExportRange::Custom && settings_.video.out > settings_.video.in);
      ImGui::Separator();
      MenuAction("to-start");
      MenuAction("to-end");
      MenuAction("prev-key");
      MenuAction("next-key");
      MenuAction("step-back");
      MenuAction("step-forward");
      ImGui::Separator();
      const bool frozen = host_->Has(Knob::WorldFrozen) && host_->Get(Knob::WorldFrozen) > 0.5f;
      MenuAction("freeze", "World frozen", frozen, host_->Has(Knob::WorldFrozen));
      break;
    }
    case 4: {   // Effects
      if (BeginMenuRow("Add an overlay")) {
        OverlayAddRows();   // overlays_ui.cpp
        ImGui::EndMenu();
      }
      NoteBox("effects:add-overlay");
      ImGui::Separator();
      MenuAction("look-game", "Look: the game's own");
      MenuAction("look-natural", "Look: natural");
      MenuAction("look-film", "Look: film");
      struct EffectMenu {
        const char* id;
        Knob knob;
      };
      static const EffectMenu kEffectMenus[] = {
          {"dof-settings", Knob::LookDof},
          {"vignette-settings", Knob::LookVignette},
          {"grain-settings", Knob::LookGrain},
      };
      bool sep = false;
      for (const EffectMenu& one : kEffectMenus) {
        if (!HasSettings(one.knob)) continue;
        const Action* action = FindAction(one.id);
        if (!action) continue;
        if (!sep) {
          ImGui::Separator();
          sep = true;
        }
        const std::string label = action->title + "...";
        MenuAction(one.id, label.c_str());
      }
      break;
    }
    case 5: {   // Settings
      MenuAction("settings-keys", "Keys...");
      MenuAction("settings-flight", "Flying...");
      MenuAction("settings-playback", "Playback...");
      MenuAction("settings", "Settings...");
      break;
    }
    case 6: {   // Help
      MenuAction("shortcuts", "Keyboard shortcuts");
      MenuAction("palette", "Search actions");
      ImGui::Separator();
      if (FindAction("show-logs")) {   // in place of the zip, which this edition cannot make
        MenuAction("show-logs", "Open log folder");
        NoteBox("help:show-logs");
      } else {
        MenuAction("save-diagnostic", diagnostic_saving_.empty() ? "Save diagnostic" : "Saving diagnostic...", false, diagnostic_saving_.empty());
        NoteBox("help:save-diagnostic");
        MenuAction("show-diagnostics", "Open diagnostic folder");
        NoteBox("help:show-diagnostics");
        MenuAction("choose-diagnostics", "Change diagnostic folder...");
        NoteBox("help:choose-diagnostics");
        if (MenuRow("Open folder after saving", nullptr, settings_.open_diagnostics_after_save)) {
          Settings next = settings_;
          next.open_diagnostics_after_save = !next.open_diagnostics_after_save;
          ChangeSettings(next);
        }
        NoteBox("help:open-diagnostics-after-save");
      }
      if (FindAction("uninject-director")) {
        ImGui::Separator();
        MenuAction("uninject-director", "Uninject Director");
        NoteBox("help:uninject-director");
      }
      // Which one it is, for somebody who says what went wrong.
      const UpdateNow update = host_->UpdateState();
      if (update.available && !update.version.empty()) {
        ImGui::Separator();
        if (MenuRow(("New update available (v" + update.version + ")...").c_str())) {
          update_dismissed_.clear();
          open_update_popup_ = true;
        }
        NoteBox("help:update");
      }
      const std::string version = host_->Version();
      if (!version.empty()) {
        ImGui::Separator();
        MenuRow(("GTA6 Director " + version).c_str(), nullptr, false, false);
      }
      break;
    }
    default:
      break;
  }
}

}  // namespace gta6d::ui
