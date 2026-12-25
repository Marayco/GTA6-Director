// The chosen light's lamp drawn over the picture (core/light_lamp.h says where it is): translucent plates, bright edges and
// the beam's circles, all in the light's own colour, over a dark edge that keeps them readable on a bright picture.

#include <algorithm>
#include <vector>

#include "ui/light_ui.h"
#include "ui/ui_style.h"

namespace gta6d::ui {

void DrawLamp(ImDrawList* list, const LampPicture& lamp, ImVec2 min, ImVec2 size, uint32_t rgb, bool on, float scale) {
  const ImU32 own = IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
  const ImU32 edge = Blend(own, IM_COL32(255, 255, 255, 255), 0.22f);   // a deep colour's edges still stand out
  const float lit = on ? 1.0f : 0.5f;
  const auto alpha = [&](float of) { return static_cast<uint32_t>(std::clamp(of * lit, 0.0f, 255.0f)); };
  std::vector<ImVec2> points;
  const auto place = [&](const std::vector<float>& uv) {
    points.clear();
    for (size_t i = 0; i + 1 < uv.size(); i += 2) points.push_back(ImVec2(min.x + uv[i] * size.x, min.y + uv[i + 1] * size.y));
  };
  // A little darkness in the plates, so that they are seen in front of a white sky too.
  for (const LampPlate& plate : lamp.plates) {
    place(plate.uv);
    list->AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), IM_COL32(0, 0, 0, alpha(26.0f * plate.alpha)));
    list->AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), WithAlpha(own, alpha(62.0f * plate.alpha)));
  }
  // Thicker where they are nearer, between a hairline and what still reads as a line.
  const auto thick = [&](const LampLine& line, float metres, float least, float most) {
    return std::clamp(line.metre * metres * size.y, least * scale, most * scale);
  };
  for (const bool shade : {true, false}) {
    for (const LampLine& line : lamp.lines) {
      place(line.uv);
      const ImU32 colour = shade ? IM_COL32(0, 0, 0, alpha(105.0f * line.alpha)) : WithAlpha(edge, alpha(245.0f * line.alpha));
      if (line.dots) {
        const float r = thick(line, 0.009f, 1.4f, 3.0f) + (shade ? scale : 0);
        for (const ImVec2& at : points) list->AddCircleFilled(at, r, colour, 12);
      } else {
        const float width = thick(line, 0.009f, 1.3f, 3.0f) + (shade ? 1.8f * scale : 0);
        list->AddPolyline(points.data(), static_cast<int>(points.size()), colour, line.closed ? ImDrawFlags_Closed : 0, width);
      }
    }
  }
}

}  // namespace gta6d::ui
