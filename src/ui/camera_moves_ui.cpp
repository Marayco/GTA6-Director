// Edit > Create camera move: a small window over the outliner that makes a ready-made move (core/camera_moves.h)
// from the view that is framed. The move is in the film while it is being chosen, so the picture, the timeline and Play
// show it as it will be: every change replaces it, Apply leaves it there as one step to undo, and Cancel takes it out
// again and puts the view back.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "imgui_internal.h"
#include "core/camera_rig.h"
#include "core/cast.h"
#include "core/timecode.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

constexpr char kMoveGesture[] = "ready-move";
constexpr char kMoveLabel[] = "Add camera move";
constexpr char kNoRoom[] = "There is no room for the move here: put the playhead earlier, or make the film longer.";
constexpr float kShortestMove = 0.2f;   // seconds

constexpr Choice kEases[] = {
    {static_cast<float>(ReadyMoveEase::Both), "Both ends", "It starts and stops softly"},
    {static_cast<float>(ReadyMoveEase::Start), "Start", "It starts softly and is at its speed at the end"},
    {static_cast<float>(ReadyMoveEase::End), "End", "It is at its speed from the start and stops softly"},
    {static_cast<float>(ReadyMoveEase::None), "Steady", "One speed from start to end"},
};

// What the two ways of a kind are called.
struct Ways {
  const char* one;
  const char* other;
};
Ways WaysOf(ReadyMoveKind kind) {
  switch (kind) {
    case ReadyMoveKind::Crane: return {"Up", "Down"};
    case ReadyMoveKind::Push:
    case ReadyMoveKind::DollyZoom: return {"In", "Out"};
    default: return {"Left", "Right"};
  }
}
const char* TipOf(ReadyMoveKind kind) {
  switch (kind) {
    case ReadyMoveKind::Push: return "The camera goes towards what it looks at, or away from it";
    case ReadyMoveKind::Slide: return "The camera goes sideways";
    case ReadyMoveKind::Crane: return "The camera goes straight up or down";
    case ReadyMoveKind::Orbit: return "The camera goes around the subject and keeps looking at it";
    case ReadyMoveKind::DollyZoom: return "The camera goes in while the lens widens, or out while it narrows: the subject keeps its size";
    case ReadyMoveKind::Roll: return "The camera tips to a side where it stands";
  }
  return "";
}
// As the menu calls them.
const char* KindName(ReadyMoveKind kind) {
  switch (kind) {
    case ReadyMoveKind::Push: return "Push in or pull out";
    case ReadyMoveKind::Slide: return "Slide";
    case ReadyMoveKind::Crane: return "Crane";
    case ReadyMoveKind::Orbit: return "Orbit";
    case ReadyMoveKind::DollyZoom: return "Dolly zoom";
    case ReadyMoveKind::Roll: return "Roll";
  }
  return "";
}

// A camera whose keys are its path: one that a move can be put into.
bool TakesMoves(const Item* camera) {
  return camera && camera->kind == ItemKind::Camera && camera->rig == CameraRig::Own && !IsPlayerView(*camera) &&
         !camera->phone_portrait && camera->phone_seed == 0 && !EmptyPhone(*camera);
}

}  // namespace

void DirectorUi::QuickMove(bool out) {
  CameraView start;
  if (!host_->KeyView(&start)) {
    Notify("Turn on the free camera first.");
    return;
  }
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  const int first = shot.capture_in >= 0 ? shot.capture_in : doc_->playhead();
  const int last = shot.capture_out >= 0 ? shot.capture_out : std::min(shot.length - 1, first + fps * 2);
  // Without a range the move has what is left of the film: less than half a second of it is a jump, not a move.
  const int least = shot.capture_out >= 0 ? 1 : std::max(1, fps / 2);
  if (last - first < least) {
    Notify(kNoRoom, 2);
    return;
  }
  EndMovePanel(true);
  ReadyMove move;
  move.other_way = out;
  MoveKeys keys;
  std::string error;
  if (!MakeReadyMove(start, move, first, last, fps, {}, &keys, &error)) {
    Notify(error, 2);
    return;
  }
  Item camera;
  camera.name = out ? "Dolly out" : "Dolly in";
  camera.kind = ItemKind::Camera;
  PutMoveKeys(keys, &camera);
  StopPlayback();
  doc_->AddCopy(std::move(camera), kMoveLabel);
  doc_->SetPlayhead(first);
  doc_->SetLookingThrough(true);
  through_for_player_view_ = false;
  Notify("New camera ready. F3 previews the move.");
}

// In the next frame: an action can be asked for between two of them, by command.
void DirectorUi::OpenMovePanel(int kind) {
  move_panel_.asked = true;
  move_panel_.asked_kind = kind;
}

void DirectorUi::StartMovePanel(int kind) {
  MovePanel& panel = move_panel_;
  if (panel.open) {   // open already: the move goes on as one of that kind
    panel.focus = true;
    if (kind >= 0 && static_cast<ReadyMoveKind>(kind) != panel.move.kind) {
      ChooseMoveKind(static_cast<ReadyMoveKind>(kind));
      ShowMove();
    }
    return;
  }
  if (phone_take_.active() || in_->recording) {
    Notify("End the take first.");
    return;
  }
  CameraView start;
  if (!host_->KeyView(&start)) {
    Notify("Turn on the free camera first.");
    return;
  }
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  const int first = shot.capture_in >= 0 ? shot.capture_in : doc_->playhead();
  const int most = shot.length - 1 - first;
  const bool ranged = shot.capture_out >= 0;
  const int length = ranged ? shot.capture_out - first
                            : std::min(most, static_cast<int>(std::lround(panel.seconds * static_cast<float>(fps))));
  if (length < (ranged ? 1 : std::max(1, fps / 2))) {
    Notify(kNoRoom, 2);
    return;
  }
  // What the pointer has in hand would go on changing the film under the move, and close the window with its next step.
  if (placing_) EndPlacing(false);
  if (following_) EndFollowing(true);
  if (placing_vehicle_) EndPlacingVehicle(true);
  if (vehicle_following_) EndVehicleFollowing(true);
  if (props_.placing) EndPlacingProp(true);
  if (props_.following) EndPropFollowing(true);
  StopPlayback();
  panel.open = panel.focus = true;
  panel.start = start;
  panel.first = first;
  panel.length = length;
  panel.playhead = doc_->playhead();
  panel.for_player_view = through_for_player_view_;
  panel.document = doc_->serial();
  panel.step = 0;
  panel.camera = 0;
  panel.subjects.clear();
  panel.before = doc_->last_step();
  if (kind >= 0) ChooseMoveKind(static_cast<ReadyMoveKind>(kind));

  // Whether the picture is the film's camera's own at the playhead: Cancel then goes back to looking through it. A view
  // flown to since is put back as it was instead.
  const Item* camera = Camera();
  CameraView on_path;
  panel.through = doc_->looking_through() && camera &&
                  (IsPlayerView(*camera) ||
                   (CameraViewAt(*camera, doc_->time(), fps, RigPlanOf(*camera), &on_path) && SameView(on_path, start)));
  // The camera in use when it still waits for its keys; another one that has some is offered.
  panel.offered = TakesMoves(camera) ? camera->id : 0;
  panel.into = panel.offered != 0 && camera->keys.empty() ? panel.offered : 0;

  // About the actor or vehicle that is picked, when it is in the picture, else the one nearest its middle.
  PlanSource source = host_->CameraRigSource();
  source.fps = fps;
  const MoveAim picked = AimOf(shot, doc_->selected_id(), source);
  float point[3], u = 0, v = 0;
  const bool seen = picked && picked(first, point) && PictureOf(start, in_->picture_aspect, point, &u, &v) && u > 0 && u < 1 &&
                    v > 0 && v < 1;
  panel.subject = seen ? doc_->selected_id() : SubjectInView(shot, start, in_->picture_aspect, first, source);
  ShowMove();
  doc_->SetPlayhead(first);   // the first look is at what was framed, whatever the move does then
  SyncPlayheadUndo();
}

void DirectorUi::ChooseMoveKind(ReadyMoveKind kind) {
  MovePanel& panel = move_panel_;
  panel.amounts[static_cast<size_t>(panel.move.kind)] = panel.move.amount;
  panel.move.kind = kind;
  const float kept = panel.amounts[static_cast<size_t>(kind)];
  panel.move.amount = kept > 0 ? kept : ReadyMoveAmounts(kind).usual;
}

// Puts the move into the film as the window has it, in place of the one there. The step it makes is always the newest,
// or the window lets go of it (FollowMovePanel).
void DirectorUi::ShowMove() {
  MovePanel& panel = move_panel_;
  StopPlayback();
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  panel.length = std::clamp(panel.length, 1, std::max(1, shot.length - 1 - panel.first));
  const int last = panel.first + panel.length;
  PlanSource source = host_->CameraRigSource();
  source.fps = fps;
  const MoveAim aim = panel.move.kind == ReadyMoveKind::Roll ? MoveAim() : AimOf(shot, panel.subject, source);
  panel.moves = MovesBetween(aim, panel.first, last);
  MoveKeys keys;
  panel.error.clear();
  const bool made = MakeReadyMove(panel.start, panel.move, panel.first, last, fps, aim, &keys, &panel.error);
  panel.made = keys.amount;
  const std::string name = ReadyMoveName(panel.move.kind, panel.move.other_way);

  // A camera made for the move is changed where it is; anything else begins again from the film without the move.
  if (made && panel.step != 0 && panel.into == 0 && panel.camera != 0) {
    doc_->AmendItem(panel.camera, [&](Item* camera) {
      camera->name = name;
      camera->keys.clear();
      camera->views.clear();
      PutMoveKeys(keys, camera);
    });
    if (doc_->selected_id() != panel.camera) doc_->Select(panel.camera);
  } else {
    TakeMoveOut();
    if (!made) return;
    if (panel.into != 0) {
      if (Item* camera = doc_->EditItem(panel.into, kMoveLabel, kMoveGesture)) {
        PutMoveKeys(keys, camera);
        panel.camera = panel.into;
      }
      if (doc_->selected_id() != panel.into) doc_->Select(panel.into);
    } else {
      Item camera;
      camera.name = name;
      camera.kind = ItemKind::Camera;
      PutMoveKeys(keys, &camera);
      panel.camera = doc_->AddCopy(std::move(camera), kMoveLabel, kMoveGesture);
    }
    panel.step = doc_->last_step();
  }
  // Where the move ends is what a change of it changes most.
  doc_->SetPlayhead(last);
  SyncPlayheadUndo();
  doc_->SetLookingThrough(true);
  through_for_player_view_ = false;
}

void DirectorUi::TakeMoveOut() {
  MovePanel& panel = move_panel_;
  if (panel.step != 0 && doc_->last_step() == panel.step && !doc_->AbandonGesture(kMoveGesture)) doc_->Retract(panel.step);
  panel.step = 0;
  panel.camera = 0;
}

// The view and the playhead as they were when the window opened.
void DirectorUi::PutMoveViewBack() {
  const MovePanel& panel = move_panel_;
  StopPlayback();
  doc_->SetPlayhead(panel.playhead);
  SyncPlayheadUndo();
  doc_->SetLookingThrough(panel.through);
  through_for_player_view_ = panel.through && panel.for_player_view;
  if (!panel.through) host_->JumpCamera(panel.start, panel.start.position);
}

void DirectorUi::EndMovePanel(bool apply) {
  MovePanel& panel = move_panel_;
  if (!panel.open) return;
  FollowMovePanel();
  if (!panel.open) return;
  panel.open = false;
  if (apply && panel.step != 0) {
    StopPlayback();
    doc_->EndGesture();
    doc_->SetPlayhead(panel.first);
    SyncPlayheadUndo();
    doc_->SetLookingThrough(true);
    return;
  }
  TakeMoveOut();
  PutMoveViewBack();
}

// An undo takes the move out and puts the view back. Any other change of the film while the window is open leaves the
// move there as it is: the film has gone on from it.
void DirectorUi::FollowMovePanel() {
  MovePanel& panel = move_panel_;
  if (!panel.open) return;
  const bool same_film = panel.document == doc_->serial();
  if (same_film && doc_->last_step() == (panel.step != 0 ? panel.step : panel.before)) return;
  panel.open = false;
  if (!same_film) return;
  if (doc_->last_step() == panel.before) {
    doc_->AbandonGesture(kMoveGesture);   // the undo cut it: the next move is one of its own
    PutMoveViewBack();
  } else if (panel.step != 0) {
    Notify("The film was changed: the camera move stays in it.");
  }
}

bool DirectorUi::NumberField(const char* label, const char* id, float* value, float a_pixel, float least, float most,
                             const char* format, const std::string& tip) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  RowLabel(label);
  const ImVec2 min = ImGui::GetCursorScreenPos();
  const float width = row_width_ - (min.x - at.x);
  ImDrawList* list = ImGui::GetWindowDrawList();
  Recessed(list, min, ImVec2(min.x + width, min.y + px(28)), px(5), color::kInset);
  PushWellField();
  ImGui::SetCursorScreenPos(min);
  ImGui::SetNextItemWidth(width);
  // At the left of the well, as the other fields have theirs: Dear ImGui would centre it.
  const bool typing = ImGui::GetActiveID() == ImGui::GetID(id) && ImGui::GetIO().WantTextInput;
  if (!typing) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  const bool changed = ImGui::DragFloat(id, value, a_pixel, least, most, format, ImGuiSliderFlags_AlwaysClamp);
  if (!typing) ImGui::PopStyleColor();
  field_box_ = Rect{min.x, min.y, width, px(28)};
  if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) Tooltip(tip + ". Drag sideways, or double-click to type", {});
  if (!typing) {
    list->AddText(fonts_.body, fonts_.body->FontSize,
                  ImVec2(min.x + px(8), min.y + std::round((px(28) - fonts_.body->FontSize) * 0.5f)), color::kText,
                  Format(format, *value).c_str());
  }
  PopWellField();
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  ImGui::Dummy(ImVec2(row_width_, 0));
  return changed && std::isfinite(*value);
}

void DirectorUi::DrawMovePanel() {
  MovePanel& panel = move_panel_;
  FollowMovePanel();
  if (panel.asked) {
    panel.asked = false;
    StartMovePanel(panel.asked_kind);
  }
  if (!panel.open || in_->recording) return;   // a take is the player's: the window waits for its end
  const Shot& shot = doc_->shot();
  const int fps = std::max(1, doc_->film().fps);
  const ReadyMoveKind kind = panel.move.kind;
  const bool rolls = kind == ReadyMoveKind::Roll;
  const bool about = !rolls && panel.subject != 0;
  const bool to_a_point = !rolls && !about && (kind == ReadyMoveKind::Orbit || kind == ReadyMoveKind::DollyZoom);
  const bool can_frame = about && (kind == ReadyMoveKind::Slide || kind == ReadyMoveKind::Crane);
  const bool can_follow = about && panel.moves;
  const int rows = 5 + (rolls ? 0 : 1) + (to_a_point ? 1 : 0) + (can_frame ? 1 : 0) + (can_follow ? 1 : 0) +
                   (panel.offered != 0 ? 1 : 0);
  const float strip = px(46);
  const float width = px(440);
  const float height = strip + px(10) + px(34) * static_cast<float>(rows) + px(8) + px(38) + px(32) + px(18);
  const ImVec2 anchor(px(10) + width, layout_.picture.y + px(10));   // over the outliner: the picture shows the move
  Rect content;
  const bool focus = panel.focus;
  panel.focus = false;
  bool open = true;
  bool changed = false;
  bool apply = false, cancel = false, play = false, here = false;
  if (BeginPopOut("##camera-move", "Camera move", ImVec2(width, height), ImVec2(width, height), &open, focus, &content, &anchor)) {
    const float page_width = row_width_;
    const float page_share = label_share_;
    row_width_ = content.w;
    label_share_ = 0.26f;
    ImGui::SetCursorScreenPos(ImVec2(content.x, content.y));
    const auto row = [&] { ImGui::SetCursorScreenPos(ImVec2(content.x, ImGui::GetCursorScreenPos().y)); };

    std::vector<DropdownOption> kinds;
    for (int i = 0; i < kReadyMoveKinds; ++i) kinds.push_back({i + 1, KindName(static_cast<ReadyMoveKind>(i)), {}});
    int chosen = 0;
    if (DropdownField("move-kind", "Move", kinds, static_cast<int>(kind) + 1, TipOf(kind), &chosen)) {
      ChooseMoveKind(static_cast<ReadyMoveKind>(chosen - 1));
      changed = true;
    }

    row();
    const Ways ways = WaysOf(kind);
    const Choice directions[] = {{0, ways.one, nullptr}, {1, ways.other, nullptr}};
    Rect well;
    const int way = ChoiceField("Direction", directions, 2, panel.move.other_way ? 1.0f : 0.0f, &well);
    boxes_["move-way"] = well;
    if (way >= 0 && (way == 1) != panel.move.other_way) {
      panel.move.other_way = way == 1;
      changed = true;
    }

    if (!rolls) {
      row();
      PlanSource source = host_->CameraRigSource();
      source.fps = fps;
      const bool around = kind == ReadyMoveKind::Orbit || kind == ReadyMoveKind::DollyZoom;
      if (panel.subjects.empty()) {   // once: a change of the film that is not the move's closes the window
        panel.subjects = {{0, {}, {}}};
        for (const Item& item : shot.items) {
          if (item.hidden || (item.kind != ItemKind::Actor && item.kind != ItemKind::Vehicle)) continue;
          const MoveAim aim = AimOf(shot, item.id, source);
          float point[3];
          if (aim && aim(panel.first, point)) panel.subjects.push_back({item.id, item.name, {}});
        }
      }
      panel.subjects.front().label = around ? "A point ahead" : "None";
      if (DropdownField("move-subject", "Subject", panel.subjects, panel.subject,
                        "Whom or what the move is about: it goes towards or around them", &panel.subject)) {
        changed = true;
      }
    }
    if (to_a_point) {
      row();
      changed = NumberField("Distance", "##move-ahead", &panel.move.ahead, 0.05f, 1.5f, 200.0f, "%.1f m",
                            "How far ahead of the camera the point is") || changed;
      boxes_["move-ahead"] = field_box_;
    }

    row();
    const ReadyMoveRange range = ReadyMoveAmounts(kind);
    const bool degrees = ReadyMoveInDegrees(kind);
    changed = NumberField("Amount", "##move-amount", &panel.move.amount, degrees ? 1.0f : 0.02f, range.least, range.most,
                          degrees ? "%.0f\xC2\xB0" : "%.1f m",
                          degrees ? "How far the camera turns" : "How far the camera goes") || changed;
    boxes_["move-amount"] = field_box_;

    row();
    const float most = static_cast<float>(std::max(1, shot.length - 1 - panel.first)) / static_cast<float>(fps);
    float seconds = static_cast<float>(panel.length) / static_cast<float>(fps);
    if (NumberField("Length", "##move-length", &seconds, 0.02f, std::min({kShortestMove, most, seconds}), most, "%.2f s",
                    "How long the move takes, from " + FormatTimecode(panel.first, fps) + " on")) {
      const int frames = std::max(1, static_cast<int>(std::lround(seconds * static_cast<float>(fps))));
      changed = changed || frames != panel.length;
      panel.length = frames;
      panel.seconds = seconds;
    }
    boxes_["move-length"] = field_box_;

    row();
    const int ease = ChoiceField("Ease", kEases, 4, static_cast<float>(panel.move.ease), &well);
    boxes_["move-ease"] = well;
    if (ease >= 0 && static_cast<ReadyMoveEase>(ease) != panel.move.ease) {
      panel.move.ease = static_cast<ReadyMoveEase>(ease);
      changed = true;
    }

    const auto toggle = [&](const char* label, const char* name, bool* value, const char* tip) {
      row();
      changed = ToggleField(label, value) || changed;
      boxes_[name] = field_box_;
      if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(field_box_.x, field_box_.y),
                                                                 ImVec2(field_box_.right(), field_box_.bottom()))) {
        Tooltip(tip, {});
      }
    };
    if (can_frame) toggle("Keep framed", "move-framed", &panel.move.framed, "The camera turns so that the subject stays where it is in the picture");
    if (can_follow) toggle("Follow", "move-follow", &panel.move.along, "The camera goes along with the subject as it moves");

    if (panel.offered != 0) {
      const auto camera = std::find_if(shot.items.begin(), shot.items.end(), [&](const Item& one) { return one.id == panel.offered; });
      const std::string named = camera != shot.items.end() ? camera->name : std::string("Camera");
      const Choice targets[] = {{0, "New camera", "The move gets a camera of its own"},
                                {1, named.c_str(), "The keys go onto this camera, in place of those it has in that time"}};
      row();
      const int target = ChoiceField("Keys on", targets, 2, panel.into != 0 ? 1.0f : 0.0f, &well);
      boxes_["move-target"] = well;
      if (target >= 0 && (target == 1) != (panel.into != 0)) {
        TakeMoveOut();
        panel.into = target == 1 ? panel.offered : 0;
        changed = true;
      }
    }
    row_width_ = page_width;
    label_share_ = page_share;

    // What it is, or why there is none; then the buttons.
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float y = ImGui::GetCursorScreenPos().y + px(6);
    const std::string span = FormatTimecode(panel.first, fps) + " to " + FormatTimecode(panel.first + panel.length, fps);
    std::string line = panel.error;
    if (line.empty()) {
      line = ReadyMoveName(kind, panel.move.other_way) + ", " + span + ".";
      if (panel.made < panel.move.amount - (degrees ? 0.5f : 0.05f)) {
        line += " It goes " + Format(degrees ? "%.0f\xC2\xB0" : "%.1f m", panel.made) + ": there is no more room from here.";
      }
    }
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(content.x, y),
                  panel.error.empty() ? color::kTextDim : color::kText, line.c_str(), nullptr, content.w);

    const float top = y + px(40);
    const float apply_width = std::max(px(84), DialogButtonWidth("Apply"));
    const float cancel_width = DialogButtonWidth("Cancel");
    const float play_width = std::max(px(76), DialogButtonWidth("Play"));
    float x = content.right() - apply_width;
    apply = DialogButton("Apply##move", ImVec2(x, top), apply_width, 1, panel.step != 0);
    NoteBox("move-apply");
    x -= px(8) + cancel_width;
    cancel = DialogButton("Cancel##move", ImVec2(x, top), cancel_width, 0);
    NoteBox("move-cancel");
    play = DialogButton(doc_->playing() ? "Stop##move" : "Play##move", ImVec2(content.x, top), play_width, 0, panel.step != 0);
    NoteBox("move-play");
    const float here_width = DialogButtonWidth("Start here");
    here = DialogButton("Start here##move", ImVec2(content.x + play_width + px(8), top), here_width, 0);
    if (ImGui::IsItemHovered()) Tooltip("The move starts from the view the camera has now: fly there first", {});
    NoteBox("move-here");
  }
  EndPopOut();

  if (here && !apply) {
    CameraView view;
    if (host_->KeyView(&view)) {
      panel.start = view;
      changed = true;
    }
  }
  if (changed) ShowMove();
  if (here) doc_->SetPlayhead(panel.first);
  if (play) {
    if (doc_->playing()) {
      StopPlayback();
    } else {
      doc_->SetLookingThrough(true);
      doc_->PlayRange(panel.first, panel.first + panel.length);
    }
  }
  if (apply) {
    EndMovePanel(true);
    Notify(ReadyMoveName(panel.move.kind, panel.move.other_way) + " added as camera keys. Ctrl+Z takes it back.", 1);
  } else if (cancel || !open) {
    EndMovePanel(false);
  }
}

}  // namespace gta6d::ui
