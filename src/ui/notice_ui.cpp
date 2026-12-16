// One of the game's full-screen notices (Host::NoticeState, core/game_notice.h): a chip over the
// picture while it is up, with "Answer it" where the host does not answer by itself, and the World
// page's switch for whether it does.

#include <string>

#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

float DirectorUi::DrawNoticeChip(ImDrawList* list, float y, float chip_height) {
  const NoticeNow notice = host_->NoticeState();
  if (!notice.can) return y;
  // A notice that went by the host's keys is told of once: the film stood meanwhile.
  if (!notices_counted_) {
    notices_counted_ = true;
    notices_answered_ = notice.answered;
  } else if (notice.answered != notices_answered_) {
    notices_answered_ = notice.answered;
    Notify("The game showed a notice. It was answered, and the game goes on.", 1);
  }
  if (!notice.up) return y;
  const std::string label = notice.answering ? "The game shows a notice: answering it\xE2\x80\xA6"
                                             : "The game shows a notice and waits for its key";
  const std::string button = "Answer it";
  const float label_width = TextWidth(fonts_.caption, label);
  const float button_width = notice.answering ? 0.0f : TextWidth(fonts_.caption, button) + px(18);
  const float width = px(12) + label_width + (notice.answering ? px(12) : px(10) + button_width + px(3));
  const ImVec2 chip_min(std::round(monitor_.x + (monitor_.w - width) * 0.5f), y);
  const ImVec2 chip_max(chip_min.x + width, chip_min.y + chip_height);
  boxes_["notice:chip"] = Rect{chip_min.x, chip_min.y, width, chip_height};
  Glass(list, chip_min, chip_max, px(5), 235);
  list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(chip_min.x + px(12), chip_min.y + px(5)), color::kText,
                label.c_str());
  if (!notice.answering) {
    const ImVec2 min(chip_max.x - px(3) - button_width, chip_min.y + px(3));
    const ImVec2 max(chip_max.x - px(3), chip_max.y - px(3));
    boxes_["notice:button"] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton("##answer-notice", ImVec2(max.x - min.x, max.y - min.y));
    const bool hovered = ImGui::IsItemHovered();
    list->AddRectFilled(min, max, hovered ? color::Accent() : Shade(color::Accent(), 0.86f), px(3));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(min.x + px(9), chip_min.y + px(5)), color::kSeam,
                  button.c_str());
    if (hovered) {
      Tooltip("Presses the notice's keys for the game: the game's scripts, and a film that plays, stand until it is answered", "");
    }
    if (clicked) host_->AnswerNotice();
  }
  return chip_max.y + px(6);
}

// Whether the host answers the game's notices by itself: the person's setting, and kept.
void DirectorUi::DrawNoticeSwitch() {
  const NoticeNow notice = host_->NoticeState();
  if (!notice.can) return;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const ImVec2 min(at.x, at.y + px(2));
  const ImVec2 max(at.x + row_width_, at.y + px(30));
  boxes_["notice:switch"] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
  const char* label = notice.wish ? "Notices are answered: click to stop" : "Answer the game's notices";
  const char* tip = notice.wish ? "A full-screen notice of the game's (its autosave) stops the game's scripts, and a film that "
                                  "plays, until its key is pressed. The director presses it, with the editor up or not. Click to "
                                  "leave notices alone: a chip over the picture then offers to answer each"
                                : "A full-screen notice of the game's (its autosave) stops the game's scripts, and a film that "
                                  "plays, until its key is pressed. Click and the director presses it, with the editor up or not";
  if (TextButton("##notice-switch", label, min, max, tip)) {
    Settings next = settings_;
    next.answer_notices = !notice.wish;
    ChangeSettings(next);
    Notify(next.answer_notices ? "The game's notices are answered by the director."
                               : "The game's notices are left alone: answer one from the chip over the picture.",
           1);
  }
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(38)));
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
