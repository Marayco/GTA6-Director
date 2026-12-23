// Two actors together. With two
// actors picked the Actor page has a Together row and the actor menu a "Together with" row, both
// with the same list: what the two do with each other by the game's own behaviour (core/duo_acts.h:
// a fight, a chase, one threatening the other), and the game's scenes for two (core/duo_list.h: two
// on a sofa turned to each other), for which the two are put beside each other first.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/act_clips.h"
#include "core/duo_acts.h"
#include "core/performance.h"
#include "core/timecode.h"
#include "core/duo_list.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

const Item* ActorOf(const Shot& shot, int item_id) {
  for (const Item& item : shot.items) {
    if (item.id == item_id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

// What one does to the other in an act, for its row: "Jason attacks Lucia".
std::string ActRow(const DuoAct& act, const std::string& first, const std::string& second) {
  const std::string id = act.id;
  if (id == "attack") return first + " attacks " + second;
  if (id == "chase") return first + " chases " + second;
  if (id == "threaten") return first + " threatens " + second;
  if (id == "finish") return first + " attacks " + second + " on the ground";
  if (id == "knock-out") return first + " stands over " + second + ", knocked out";
  return act.name;
}

// How long an act's clip is when it is put on the timeline: drag its end for longer.
constexpr float kActSeconds = 6.0f;

}  // namespace

// The act on the row of the one who leads it, at the playhead, in one undo step (core/act_clips.h): the film plays
// it there, and both are back on their marks after it.
void DirectorUi::PutActOnTimeline(int first, int second, const std::string& id) {
  const Item* a = ActorOf(doc_->shot(), first);
  const Item* b = ActorOf(doc_->shot(), second);
  const DuoAct* act = FindDuoAct(id);
  if (!a || !b || !act) return;
  const int fps = std::max(1, doc_->film().fps);
  Clip clip;
  clip.start = doc_->playhead();
  clip.length = std::max(1, static_cast<int>(std::lround(kActSeconds * static_cast<float>(fps))));
  clip.label = ActClipLabel(id, second);
  std::vector<Clip> clips = a->clips;
  const int index = PlaceClip(&clips, clip, doc_->shot().length);
  if (index < 0) {
    Notify("There is no room on " + a->name + "'s track at the playhead. Move the playhead, or make the film longer.", 2);
    return;
  }
  const std::string a_name = a->name, b_name = b->name;
  const int placed = clips[static_cast<size_t>(index)].start;
  if (Item* edit = doc_->EditItem(first, std::string("Add ") + act->name)) edit->clips = std::move(clips);
  // An act going on by hand between them is over: the film's takes its place.
  if (!host_->DuoActOf(first).empty()) host_->StageDuoStop(first);
  if (!host_->DuoActOf(second).empty()) host_->StageDuoStop(second);
  clip_item_ = first;
  clip_index_ = index;
  clip_last_ = -1;
  clip_focus_ = true;
  walk_focus_ = false;
  drive_focus_ = false;
  panels_.timeline = true;
  Notify(DuoActTip(*act, a_name, b_name) + ", from " + FormatTimecode(placed, fps) + " on " + a_name +
             "'s track. Drag its ends to time it.",
         1);
}

int DirectorUi::DuoOther(int item_id) const {
  if (picks_.size() != 2 || !picks_.count(item_id)) return 0;
  for (int pick : picks_) {
    if (pick != item_id && ActorOf(doc_->shot(), pick)) return pick;
  }
  return 0;
}

// The two put where the pair's scenes belong, in one undo step, and each told its half.
void DirectorUi::PlayDuo(const Duo& duo, int first, int second) {
  const Item* a = ActorOf(doc_->shot(), first);
  const Item* b = ActorOf(doc_->shot(), second);
  const ActorInfo* a_here = ActorInfoOf(first);
  const ActorInfo* b_here = ActorInfoOf(second);
  float a_feet[3], b_feet[3];
  if (!a || !b || !a_here || !b_here || !ActorFeet(*a, a_feet) || !ActorFeet(*b, b_feet)) {
    Notify("Both actors must be in the game for a scene for two.", 2);
    return;
  }
  const std::string a_name = a->name, b_name = b->name;
  if (const bool a_off = !OnItsMark(*a); a_off || !OnItsMark(*b)) {
    // Their marks would move, and with them all they did before.
    Notify((a_off ? a_name : b_name) + " has left their mark by now. Put the playhead before that, or use Fight, Chase or Threaten.", 2);
    return;
  }
  const uint64_t a_ped = a_here->id, b_ped = b_here->id;
  if (!host_->DuoActOf(first).empty()) host_->StageDuoStop(first);
  if (!host_->DuoActOf(second).empty()) host_->StageDuoStop(second);
  // On the line through the two, around the middle between them, their fronts to the camera's side
  // (two at one place: as the first faces).
  float radians = 0;
  const float own = ActorHeading(*a, &radians) ? radians * 57.29578f : a->heading;
  CameraView view;
  const float degrees = host_->View(&view) ? DuoFacing(a_feet, b_feet, view.position, own) : own;
  const float middle[3] = {(a_feet[0] + b_feet[0]) * 0.5f, (a_feet[1] + b_feet[1]) * 0.5f, (a_feet[2] + b_feet[2]) * 0.5f};
  DuoSpot left, right;
  DuoSpots(duo, middle, degrees, &left, &right);
  const bool first_left = FirstStandsLeft(a_feet, b_feet, degrees);
  const DuoSpot& a_spot = first_left ? left : right;
  const DuoSpot& b_spot = first_left ? right : left;
  MarkActor(first, a_spot.position, "Put two together", "duo");
  FaceActor(first, a_spot.degrees, "Put two together", "duo");
  MarkActor(second, b_spot.position, "Put two together", "duo");
  FaceActor(second, b_spot.degrees, "Put two together", "duo");
  doc_->EndGesture();
  host_->StagePlayClip(a_ped, first_left ? duo.left_path : duo.right_path);
  host_->StagePlayClip(b_ped, first_left ? duo.right_path : duo.left_path);
  Notify(a_name + " and " + b_name + ": " + duo.group + ", " + duo.name + ".");
}

// The list's rows for the actors `first` and `second`, inside a popup or a menu.
void DirectorUi::DuoRows(int first, int second) {
  const Item* a = ActorOf(doc_->shot(), first);
  const Item* b = ActorOf(doc_->shot(), second);
  if (!a || !b) return;
  const std::string a_name = a->name, b_name = b->name;
  int partner = 0;
  bool leads = false;
  const std::string now = host_->DuoActOf(first, &partner, &leads);
  const bool together = !now.empty() && partner == second;
  // What they do now is stopped from here too: an act, or the scenes they were told.
  const ActorInfo* a_here = ActorInfoOf(first);
  const ActorInfo* b_here = ActorInfoOf(second);
  const uint64_t a_ped = a_here ? a_here->id : 0, b_ped = b_here ? b_here->id : 0;
  const bool scenes = (a_ped && host_->Performing(a_ped)) || (b_ped && host_->Performing(b_ped));
  // An act of the film's (its clip under the playhead) is the timeline's to end: only one started by hand is stopped here.
  const bool film_act = ActsAt(doc_->shot(), static_cast<double>(doc_->playhead())).count(first) > 0;
  if ((!now.empty() && !film_act) || scenes) {
    if (MenuRow(now.empty() ? "Stop: they stand again" : "Stop: back on their marks")) {
      if (!now.empty()) host_->StageDuoStop(first);
      if (a_ped) host_->StageStop(a_ped);
      if (b_ped) host_->StageStop(b_ped);
      Notify(now.empty() ? "They stand again." : "They stand on their marks again.");
    }
    NoteBox("duo:stop");
    ImGui::Separator();
  }
  if (host_->CanDuoAct()) {
    const bool both = a_ped && b_ped;
    for (const DuoAct& act : kDuoActs) {
      ImGui::PushID(act.id);
      const bool playing = together && now == act.id;
      if (act.first == act.second) {
        if (MenuRow(act.name, nullptr, playing, both)) PutActOnTimeline(first, second, act.id);
        NoteBox(std::string("duo-act:") + act.id);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          Tooltip(both ? DuoActTip(act, a_name, b_name) + ", on the timeline from the playhead" : "Both actors must be in the game", {});
        }
      } else if (BeginMenuRow(act.name, both)) {
        for (int turn = 0; turn < 2; ++turn) {
          const bool swapped = turn == 1;
          ImGui::PushID(turn);
          if (MenuRow(ActRow(act, swapped ? b_name : a_name, swapped ? a_name : b_name).c_str(), nullptr,
                      playing && leads != swapped)) {
            PutActOnTimeline(swapped ? second : first, swapped ? first : second, act.id);
          }
          NoteBox(std::string("duo-act:") + act.id + (swapped ? ":2" : ":1"));
          if (ImGui::IsItemHovered()) {
            Tooltip(DuoActTip(act, swapped ? b_name : a_name, swapped ? a_name : b_name) + ", on the timeline from the playhead", {});
          }
          ImGui::PopID();
        }
        ImGui::EndMenu();
      }
      if (act.first != act.second) NoteBox(std::string("duo-act:") + act.id);
      ImGui::PopID();
    }
  }
  if (!duos_.empty()) {
    if (host_->CanDuoAct()) ImGui::Separator();
    const std::vector<std::string> groups = DuoGroups(duos_);
    for (size_t g = 0; g < groups.size(); ++g) {
      ImGui::PushID(static_cast<int>(g));
      if (BeginMenuRow(groups[g].c_str())) {
        int row = 0;
        for (const Duo& duo : duos_) {
          if (duo.group != groups[g]) continue;
          ImGui::PushID(row);
          const Duo chosen = duo;
          if (MenuRow(duo.name.c_str())) PlayDuo(chosen, first, second);
          NoteBox("duo-scene:" + std::to_string(g) + ":" + std::to_string(row));
          if (ImGui::IsItemHovered()) {
            Tooltip(chosen.stand == DuoStand::Face
                        ? "The two are put opposite each other where they stand, and each plays its half of the scene"
                        : "The two are put beside each other where they stand, their fronts to the camera, and each plays its "
                          "half of the scene",
                    {});
          }
          ImGui::PopID();
          ++row;
        }
        ImGui::EndMenu();
      }
      NoteBox("duo-group:" + std::to_string(g));
      ImGui::PopID();
    }
  }
  if (!host_->CanDuoAct() && duos_.empty()) MenuRow("Nothing for two in this game yet", nullptr, false, false);
}

// The Actor page's Together row: with two actors picked, or for an actor in an act (to stop it).
void DirectorUi::DrawDuo(int item_id, const std::string& name) {
  int partner = 0;
  bool leads = false;
  const std::string now = host_->DuoActOf(item_id, &partner, &leads);
  const int other = now.empty() ? DuoOther(item_id) : partner;
  const Item* with = other ? ActorOf(doc_->shot(), other) : nullptr;
  if (!with) return;
  const std::string other_name = with->name;
  const DuoAct* act = now.empty() ? nullptr : FindDuoAct(now);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel("Together");
  const ImVec2 box_min = ImGui::GetCursorScreenPos();
  const ImVec2 box_max(at.x + row_width_, box_min.y + px(28));
  ImGui::PushID("duo");
  const bool clicked = ImGui::InvisibleButton("##box", ImVec2(std::max(1.0f, box_max.x - box_min.x), px(28)));
  const bool hovered = ImGui::IsItemHovered();
  NoteBox("duo");
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool open = ImGui::IsPopupOpen("##duo-list");
  Recessed(list, box_min, box_max, px(5), hovered || open ? color::kInsetHover : color::kInset);
  const std::string text = !act                        ? "With " + other_name + "..."
                           : act->first == act->second ? std::string(act->name) + " with " + other_name
                                                       : ActRow(*act, leads ? name : other_name, leads ? other_name : name);
  DrawTextFit(list, fonts_.body, ImVec2(box_min.x + px(8), box_min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)),
              box_max.x - box_min.x - px(30), act ? color::kText : color::kTextDim, text);
  const ImVec2 tip(box_max.x - px(13), box_min.y + px(14));
  list->AddTriangleFilled(ImVec2(tip.x - px(4), tip.y - px(2)), ImVec2(tip.x + px(4), tip.y - px(2)), ImVec2(tip.x, tip.y + px(3)),
                          hovered || open ? color::kText : color::kTextDim);
  if (hovered && !open) {
    Tooltip(act ? DuoActTip(*act, leads ? name : other_name, leads ? other_name : name)
                : "What " + name + " and " + other_name + " do with each other: a fight, a chase, a scene for two",
            {});
  }
  if (clicked) {
    duos_ = host_->Duos();
    ImGui::OpenPopup("##duo-list");
  }
  // Under the box, its right edge at the box's (as the Weapon row's list: the page is at the
  // window's right edge).
  ImGui::SetNextWindowPos(ImVec2(box_max.x, box_max.y + px(4)), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
  ImGui::SetNextWindowSizeConstraints(ImVec2(box_max.x - box_min.x, 0), ImVec2(px(420), px(520)));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, px(7));
  if (ImGui::BeginPopup("##duo-list")) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(px(18), px(8)));
    ImGui::PushFont(fonts_.body);
    DuoRows(item_id, other);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar(2);
  ImGui::PopID();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
