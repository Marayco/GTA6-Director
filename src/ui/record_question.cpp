// Record's two questions: before it, hide or show the editor, or always do the same, where Show director keeps the
// whole editor on screen while the person plays in its picture; and after it, Keep or Discard over the picture, the
// take already in the film so that it can
// be played first.

#include <algorithm>
#include <cmath>
#include <string>

#include "core/settings_io.h"
#include "core/take.h"
#include "imgui_internal.h"
#include "ui/director_ui.h"
#include "ui/record_badge.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }

}  // namespace

void DirectorUi::AskToRecord(int actor) {
  if (!host_->CanRecord()) {
    Notify("Recording needs the game, with the free camera on.", 2);
    return;
  }
  const auto queue = host_->Queue();
  const bool video = host_->VideoState().busy || (queue && queue->running);
  if (video || host_->StillState().busy) {
    Notify(video ? "A video is being made. Record once it is done." : "A still is being taken. Record once it is done.");
    return;
  }
  if (record_question_.open) return;
  // An actor's path: they play it in the game's own picture, and the count begins at once.
  if (actor != 0) {
    Record(actor, settings_.record_director == RecordDirector::Show);
    return;
  }
  switch (settings_.record_director) {
    case RecordDirector::Hide:
      Record(actor, false);
      return;
    case RecordDirector::Show:
      Record(actor, true);
      return;
    case RecordDirector::Ask:
      break;
  }
  record_question_ = RecordQuestion{true, actor, false, ImGui::GetFrameCount()};
}

void DirectorUi::Record(int actor, bool show_director) {
  StopPlayback();
  if (actor != 0) {
    host_->RecordTake(actor, show_director);
  } else {
    host_->Record(show_director);
  }
}

// The key that ends a take, as the game's timer says it (plugin/overlay.cpp StopKey): Record's, else the free
// camera's.
std::string DirectorUi::EndTakeText() const {
  Chord stop = settings_.keys.Get("record");
  if (stop.key == 0) stop = settings_.keys.Get("free-camera");
  return stop.key != 0 ? ChordText(stop) + " ends the recording." : "Record again ends it.";
}

void DirectorUi::AnswerRecordQuestion(bool show_director) {
  if (!record_question_.open) return;
  const RecordQuestion asked = record_question_;
  record_question_ = RecordQuestion{};
  if (asked.remember) {
    Settings next = settings_;
    next.record_director = show_director ? RecordDirector::Show : RecordDirector::Hide;
    ChangeSettings(next);
    Notify(std::string("Record ") + (show_director ? "shows" : "hides") +
               " the director from now on: Settings, Editor, While recording changes it.",
           1);
  }
  Record(asked.actor, show_director);
}

// The editor's own question, centred over the dimmed workspace: Show director, and Hide director, which Enter
// presses, with "Always remember this option" under them on the left. Esc, or a click outside, records nothing.
void DirectorUi::DrawRecordQuestion() {
  if (!record_question_.open) return;
  const float pad = px(20);
  const char* title = "Record";
  const std::string text = "Hide director shows only the recording's timer over the game.\nShow director keeps the editor "
                           "on screen, and you play in its picture.\n" +
                           EndTakeText();
  const char* remember_label = "Always remember this option";
  const float square = px(16);
  const float hide_w = DialogButtonWidth("Hide director");
  const float show_w = DialogButtonWidth("Show director");
  const float row_w = square + px(8) + TextWidth(fonts_.body, remember_label);
  const float width = std::min(std::max(px(500), pad * 2 + row_w + px(24) + show_w + px(10) + hide_w), in_->width - px(40));
  const float text_width = width - pad * 2;
  const float body_height = fonts_.body->CalcTextSizeA(fonts_.body->FontSize, FLT_MAX, text_width, text.c_str()).y;
  const float button_height = px(32);
  const float height = pad + fonts_.title->FontSize + px(10) + body_height + px(22) + button_height + pad;
  const Rect panel = BeginDialog("##record-question", width, height);
  ImDrawList* list = ImGui::GetWindowDrawList();
  const ImVec2 panel_min = Min(panel);
  const ImVec2 panel_max(panel.right(), panel.bottom());
  boxes_["record:question"] = panel;
  float y = panel_min.y + pad;
  list->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(panel_min.x + pad, y), color::kText, title);
  y += fonts_.title->FontSize + px(10);
  list->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(panel_min.x + pad, y), color::kTextDim, text.c_str(), nullptr,
                text_width);

  // Hide director at the far right (Enter), Show director to its left.
  const ImVec2 hide_min(panel_max.x - pad - hide_w, panel_max.y - pad - button_height);
  const ImVec2 show_min(hide_min.x - px(10) - show_w, hide_min.y);
  // Asked in this very frame: the Enter or the click that asked is still down, and answers nothing.
  const bool fresh = ImGui::GetFrameCount() <= record_question_.asked_frame;
  const bool show = DialogButton("Show director", show_min, show_w, 0);
  NoteBox("record:show");
  const bool hide = DialogButton("Hide director", hide_min, hide_w, 1) ||
                    (!fresh && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
  NoteBox("record:hide");

  // Always remember this option: a small square sunk into the panel, ticked when on; the row is one button.
  const ImVec2 row_min(panel_min.x + pad, hide_min.y);
  const ImVec2 row_max(row_min.x + row_w, hide_min.y + button_height);
  ImGui::SetCursorScreenPos(row_min);
  const bool toggled = ImGui::InvisibleButton("##record-remember", ImVec2(row_max.x - row_min.x, row_max.y - row_min.y));
  NoteBox("record:remember");
  const bool hovered = ImGui::IsItemHovered();
  const ImVec2 box_min(row_min.x, std::round(row_min.y + (button_height - square) * 0.5f));
  const ImVec2 box_max(box_min.x + square, box_min.y + square);
  Recessed(list, box_min, box_max, px(3), hovered ? color::kInsetHover : color::kInset);
  if (record_question_.remember) {
    const float t = std::max(1.5f, px(2));
    list->AddLine(ImVec2(box_min.x + square * 0.24f, box_min.y + square * 0.52f),
                  ImVec2(box_min.x + square * 0.43f, box_min.y + square * 0.72f), color::kText, t);
    list->AddLine(ImVec2(box_min.x + square * 0.43f, box_min.y + square * 0.72f),
                  ImVec2(box_min.x + square * 0.78f, box_min.y + square * 0.30f), color::kText, t);
  }
  list->AddText(fonts_.body, fonts_.body->FontSize,
                ImVec2(box_max.x + px(8), std::round(row_min.y + (button_height - fonts_.body->FontSize) * 0.5f)),
                hovered ? color::kText : color::kTextDim, remember_label);
  if (hovered) Tooltip("Record does the same each time from now on; Settings, Editor, While recording changes it", "");
  const bool outside = !fresh && ImGui::IsMouseClicked(0) && !ImGui::IsMouseHoveringRect(panel_min, panel_max, false);
  ImGui::End();

  if (toggled) record_question_.remember = !record_question_.remember;
  if (show) {
    AnswerRecordQuestion(true);
  } else if (hide) {
    AnswerRecordQuestion(false);
  } else if (outside) {
    record_question_ = RecordQuestion{};
  }
}

// The take that came back (Host::TakeState): "Keep Recording 3?", its length, then Discard and Keep, at the top of
// the picture under the other chips. Nothing else waits on it: the take can be played, scrubbed and looked at first.
float DirectorUi::DrawTakeQuestion(ImDrawList* list, float y) {
  const TakeNow take = host_->TakeState();
  if (!take.asking || in_->recording) return y;
  const std::string question = "Keep " + (take.name.empty() ? std::string("this take") : take.name) + "?";
  char length[32];
  std::snprintf(length, sizeof(length), "%.1f s", take.seconds);
  const float question_w = TextWidth(fonts_.body, question);
  const float length_w = TextWidth(fonts_.caption, length);
  const float discard_w = DialogButtonWidth("Discard");
  const float keep_w = DialogButtonWidth("Keep");
  const float height = px(44);
  const float width = px(14) + question_w + px(8) + length_w + px(16) + discard_w + px(8) + keep_w + px(6);
  const ImVec2 min(std::round(monitor_.x + (monitor_.w - width) * 0.5f), y);
  const ImVec2 max(min.x + width, min.y + height);
  boxes_["take:question"] = Rect{min.x, min.y, width, height};
  SoftShadowOutside(list, min, max, px(8), px(15), 108);
  Raised(list, min, max, px(8), Hex(0x323232), Hex(0x252525));
  list->AddText(fonts_.body, fonts_.body->FontSize,
                ImVec2(min.x + px(14), std::round(min.y + (height - fonts_.body->FontSize) * 0.5f)), color::kText,
                question.c_str());
  list->AddText(fonts_.caption, fonts_.caption->FontSize,
                ImVec2(min.x + px(14) + question_w + px(8), std::round(min.y + (height - fonts_.caption->FontSize) * 0.5f)),
                color::kTextDim, length);
  const ImVec2 keep_min(max.x - px(6) - keep_w, min.y + px(6));
  const ImVec2 discard_min(keep_min.x - px(8) - discard_w, keep_min.y);
  const bool discard = DialogButton("Discard##take", discard_min, discard_w, 2);
  NoteBox("take:discard");
  if (ImGui::IsItemHovered()) Tooltip("Takes the recording out of the film, as if it had never been recorded", "");
  const bool keep = DialogButton("Keep##take", keep_min, keep_w, 1);
  NoteBox("take:keep");
  if (keep) {
    AnswerTake(true);
  } else if (discard) {
    AnswerTake(false);
  }
  return max.y + px(6);
}

void DirectorUi::AnswerTake(bool keep) {
  const TakeNow take = host_->TakeState();
  if (!take.asking) return;
  std::string said;
  const bool done = host_->AnswerTake(keep, &said);
  if (!said.empty()) Notify(said, done ? 1 : 2);
}

// A take recorded with the director shown: the picture is the game's as the person plays it, with the take's timer
// at its top right and a red edge round it, so the editor cannot be taken for one that listens.
void DirectorUi::DrawRecordingInPicture(ImDrawList* list) {
  if (!in_->recording) return;
  const float edge = std::max(1.0f, px(2));
  list->AddRect(ImVec2(monitor_.x + edge * 0.5f, monitor_.y + edge * 0.5f),
                ImVec2(monitor_.right() - edge * 0.5f, monitor_.bottom() - edge * 0.5f), color::kRecord, 0.0f, 0, edge);
  const float right = monitor_.right() - px(12);
  const float top = monitor_.y + px(12);
  const ImVec2 size = DrawRecordBadgeAt(list, fonts_, right, top, s_, in_->recording_seconds, in_->recording_stop, in_->recording_note,
                                        in_->recording_count);
  boxes_["recording:badge"] = Rect{right - size.x, top, size.x, size.y};
}

void DirectorUi::LetGoForATake() {
  ShowOnlyPicture(false);   // the take's timer and its red edge go with the panels
  record_question_ = RecordQuestion{};
  if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
    ImGui::ClosePopupToLevel(0, true);
  }
  if (placing_) EndPlacing(false);
  if (placing_vehicle_) EndPlacingVehicle(false);
  if (vehicle_following_) EndVehicleFollowing(false);
  if (props_.placing) EndPlacingProp(false);
  if (props_.following) EndPropFollowing(false);
  if (following_) EndFollowing(false);
  if (drive_vehicle_ != 0) EndDriveTool(false);
  if (walk_actor_ != 0) EndWalkTool();
  if (!capturing_key_.empty()) StopCapture();
  catalog_open_ = false;
  vehicle_picker_open_ = false;
  ClosePropPicker();
  CloseLightPicker();
  palette_open_ = false;
  ImGui::ClearActiveID();
}

}  // namespace gta6d::ui
