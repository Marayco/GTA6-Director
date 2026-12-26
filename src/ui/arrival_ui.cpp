// What stands in the picture's place while an opened scene comes in from another part of the map (core/scene_arrival.h): the
// scene's own preview, dimmed, its name, what is still on its way, and a way to see the picture as it is.
#include <algorithm>
#include <cmath>
#include <string>

#include "core/motion.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr double kSlowAfter = 15.0;   // seconds: from then on a PC short of memory is told of
constexpr ImU32 kDimmed = IM_COL32(112, 112, 112, 255);

ImVec2 Min(const Rect& r) { return ImVec2(r.x, r.y); }
ImVec2 Max(const Rect& r) { return ImVec2(r.right(), r.bottom()); }

}  // namespace

// The camera goes from where it is to the opened scene's first view.
void DirectorUi::BeginArrival(const CameraView& to) {
  CameraView from;
  if (!host_->Arrival().can || !host_->View(&from)) return;
  arrival_.Begin(std::hypot(to.position[0] - from.position[0], to.position[1] - from.position[1], to.position[2] - from.position[2]));
  arrival_frame_ = doc_->playhead();
  arrival_film_ = doc_->serial();
  for (int i = 0; i < 3; ++i) arrival_to_[i] = to.position[i];
  arrival_camera_ = CameraArrives();
  arrival_bar_ = 0;
}

void DirectorUi::FollowArrival() {
  if (!arrival_.on()) return;
  arrival_now_ = host_->Arrival();
  if (doc_->serial() != arrival_film_) {   // another film, that does not go anywhere
    arrival_.Drop();
    return;
  }
  CameraView view;
  const bool elsewhere = host_->View(&view) && arrival_camera_.Leaves(std::hypot(view.position[0] - arrival_to_[0], view.position[1] - arrival_to_[1],
                                                                                 view.position[2] - arrival_to_[2]));
  // The picture is wanted: the person flies or goes to something, the film has gone on, or something is being made of it.
  if (!arrival_now_.can || elsewhere || in_->recording || in_->steering || in_->ram_preview || catalog_open_ || doc_->playhead() != arrival_frame_ ||
      host_->VideoState().busy || host_->StillState().busy) {
    arrival_.Skip();
  }
  arrival_.Step(in_->dt, arrival_now_);
}

void DirectorUi::DrawArrival(ImDrawList* list) {
  if (!arrival_.on()) return;
  const int first = list->VtxBuffer.Size;
  list->PushClipRect(Min(monitor_), Max(monitor_), true);
  list->AddRectFilled(Min(monitor_), Max(monitor_), color::kWell);
  const std::string& film = doc_->file_path();
  // The host has one preview at a time: a scene pointed at in a list has it first.
  const PreviewNow preview = film.empty() || scene_hover_.shown > 0 ? PreviewNow{} : host_->Preview(film, arrival_.since());
  if (preview.state == PreviewNow::State::Ready && preview.texture && preview.aspect > 0) {
    // All of the monitor, cut where its shape is another.
    const float w = std::max(monitor_.w, monitor_.h * preview.aspect), h = std::max(monitor_.h, monitor_.w / preview.aspect);
    const ImVec2 min(monitor_.x + (monitor_.w - w) * 0.5f, monitor_.y + (monitor_.h - h) * 0.5f);
    list->AddImage(preview.texture, min, ImVec2(min.x + w, min.y + h), ImVec2(0, 0), ImVec2(1, 1), kDimmed);
  }

  const float pad = px(18), title = fonts_.title->FontSize, caption = fonts_.caption->FontSize;
  const std::string text = ArrivalText(arrival_, arrival_now_);
  const bool slow = arrival_now_.short_of_memory && arrival_.since() > kSlowAfter;
  const char* const why = "The PC is short of memory, so this takes longer.";
  const char* const button = "Show now";
  const float button_w = TextWidth(fonts_.body, button) + px(26), button_h = px(28);
  const float room = std::max(0.0f, monitor_.w - pad * 4);
  const float words = std::max({TextWidth(fonts_.title, FilmName().c_str()), TextWidth(fonts_.caption, text.c_str()),
                                slow ? TextWidth(fonts_.caption, why) : 0.0f, px(250)});
  const bool beside = words + button_w + pad * 3 <= room;   // a small monitor has the button under the words
  const float card_w = std::min(room, beside ? words + button_w + pad * 3 : std::max(words, button_w) + pad * 2);
  const float words_w = card_w - pad * 2 - (beside ? button_w + pad : 0.0f);
  float card_h = pad + title + px(7) + caption + (slow ? caption + px(5) : 0.0f) + px(13) + px(5) + pad;
  if (!beside) card_h += button_h + px(10);
  const ImVec2 min(std::round(monitor_.x + pad), std::round(monitor_.bottom() - pad - card_h));
  const ImVec2 max(std::round(min.x + card_w), std::round(min.y + card_h));
  Glass(list, min, max, px(7), 225);
  float y = min.y + pad;
  DrawTextFit(list, fonts_.title, ImVec2(min.x + pad, y), words_w, color::kText, FilmName().c_str());
  y += title + px(7);
  DrawTextFit(list, fonts_.caption, ImVec2(min.x + pad, y), words_w, color::kTextDim, text.c_str());
  y += caption;
  if (slow) {
    y += px(5);
    DrawTextFit(list, fonts_.caption, ImVec2(min.x + pad, y), words_w, color::kTextFaint, why);
    y += caption;
  }
  y += px(13);
  arrival_bar_ = settings_.motion ? Approach(arrival_bar_, arrival_.part(), in_->dt, 0.4f) : arrival_.part();
  const ImVec2 bar_min(min.x + pad, std::round(y)), bar_max(min.x + pad + words_w, std::round(y) + px(5));
  Recessed(list, bar_min, bar_max, px(2.5f), color::kInset);
  const float filled = std::round((bar_max.x - bar_min.x) * std::clamp(arrival_bar_, 0.0f, 1.0f));
  if (filled >= px(5)) list->AddRectFilled(bar_min, ImVec2(bar_min.x + filled, bar_max.y), color::Accent(), px(2.5f));

  const ImVec2 button_min(std::round(max.x - pad - button_w), beside ? std::round((min.y + max.y - button_h) * 0.5f) : std::round(max.y - pad - button_h));
  const ImVec2 button_max(button_min.x + button_w, button_min.y + button_h);
  boxes_["arrival"] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
  boxes_["arrival:show"] = Rect{button_min.x, button_min.y, button_w, button_h};
  if (TextButton("##arrival-show", button, button_min, button_max, "Shows the game's picture while the rest of the scene comes in")) {
    arrival_.Skip();
  }
  Fade(list, first, arrival_.shown());
  list->PopClipRect();
}

}  // namespace gta6d::ui
