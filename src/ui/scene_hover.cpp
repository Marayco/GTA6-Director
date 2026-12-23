// The preview that comes out beside a list of scenes when the pointer is over one: the scene as it plays through its
// camera, over and over
// while the pointer stays. In Open a film, the render queue and its list of saved films.
#include <algorithm>
#include <cmath>
#include <string>

#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

constexpr float kHoverWait = 0.12f;    // seconds: a pointer on its way over the list calls nothing up
constexpr float kHoverStays = 0.08f;   // from one row to the next it does not go and come again

}  // namespace

void DirectorUi::HoverScene(const std::string& name, const std::string& film, const std::string& film_else, const Rect& row, const Rect& panel) {
  SceneHover& hover = scene_hover_;
  if (hover.film != film) {
    // From one scene to the next the preview stays up; what it shows begins anew.
    const float shown = hover.shown;
    hover = SceneHover{};
    hover.shown = shown;
    hover.since = shown > 0 ? kHoverWait : 0.0f;
    hover.name = name;
    hover.film = film;
    hover.film_else = film_else;
  }
  hover.row = row;
  hover.panel = panel;
  hover.here = true;
}

void DirectorUi::DrawScenePreview() {
  SceneHover& hover = scene_hover_;
  if (hover.film.empty()) return;
  if (hover.here) {
    hover.here = false;
    hover.away = 0;
    hover.since += in_->dt;
  } else {
    hover.away += in_->dt;
    if (hover.away > kHoverStays) {
      hover = SceneHover{};
      return;
    }
  }
  const float playing = hover.since - kHoverWait;
  PreviewNow now = host_->Preview(hover.film, playing);   // asked at once, so that it is read by the time it shows
  if (now.state == PreviewNow::State::None && !hover.film_else.empty()) now = host_->Preview(hover.film_else, playing);
  if (playing < 0 || (now.state == PreviewNow::State::Reading && hover.shown <= 0)) return;
  hover.shown = settings_.motion ? Approach(hover.shown, 1.0f, in_->dt, 0.05f) : 1.0f;

  // Beside its window, on the side with more room, level with the row.
  const float pad = px(10), gap = px(8);
  const float right_room = in_->width - hover.panel.right(), left_room = hover.panel.x;
  const bool on_right = right_room >= left_room || right_room >= px(420);
  const float room = std::max(right_room, left_room) - gap * 2 - pad * 2;
  const float aspect = std::clamp(now.aspect, 0.3f, 4.0f);
  float w = std::min(px(400), std::max(room, px(160)));
  float h = std::round(w / aspect);
  if (h > px(320)) {
    h = px(320);
    w = std::round(h * aspect);
  }
  const float caption = fonts_.caption->FontSize, body = fonts_.body->FontSize;
  const float panel_w = std::max(w, px(200)) + pad * 2;
  const float panel_h = pad + h + px(9) + body + pad;
  const float x = on_right ? std::min(hover.panel.right() + gap, in_->width - panel_w - gap) : std::max(gap, hover.panel.x - gap - panel_w);
  const float y = std::clamp(hover.row.y + hover.row.h * 0.5f - panel_h * 0.5f, gap, std::max(gap, in_->height - panel_h - gap));
  const ImVec2 min(std::round(x), std::round(y)), max(std::round(x + panel_w), std::round(y + panel_h));

  ImDrawList* list = ImGui::GetForegroundDrawList();
  const int first = list->VtxBuffer.Size;
  SoftShadowOutside(list, min, max, px(8), px(26), 170);
  Raised(list, min, max, px(8), Hex(0x2B2B2B), Hex(0x242424));
  const ImVec2 picture_min(std::round(min.x + (panel_w - w) * 0.5f), min.y + pad), picture_max(picture_min.x + w, picture_min.y + h);
  std::string length;
  if (now.state == PreviewNow::State::Ready && now.texture) {
    list->AddImageRounded(now.texture, picture_min, picture_max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, px(4));
    if (now.seconds > 0) length = Format("%.1f s", now.seconds);
  } else {
    Recessed(list, picture_min, picture_max, px(4), color::kInset);
    if (now.state == PreviewNow::State::None) {
      const char* const lines[] = {"No picture of this scene yet.", "Play it once, or render it."};
      float line_y = std::round((picture_min.y + picture_max.y) * 0.5f - body - px(2));
      for (const char* line : lines) {
        list->AddText(fonts_.caption, caption, ImVec2(std::round((picture_min.x + picture_max.x - TextWidth(fonts_.caption, line)) * 0.5f), line_y),
                      color::kTextDim, line);
        line_y += body + px(4);
      }
    }
  }
  const float text_y = picture_max.y + px(9);
  const float length_w = length.empty() ? 0.0f : TextWidth(fonts_.caption, length) + px(12);
  DrawTextFit(list, fonts_.body, ImVec2(min.x + pad, text_y), panel_w - pad * 2 - length_w, color::kText, hover.name);
  if (!length.empty()) {
    list->AddText(fonts_.caption, caption, ImVec2(max.x - pad - length_w + px(12), text_y + std::round((body - caption) * 0.5f)),
                  color::kTextFaint, length.c_str());
  }
  Fade(list, first, hover.shown);
  boxes_["scene-preview"] = Rect{min.x, min.y, max.x - min.x, max.y - min.y};
}

}  // namespace gta6d::ui
