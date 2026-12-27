#include "ui/ui_parts.h"
#include "core/cast.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "imgui_internal.h"
#include "ui/ui_style.h"

namespace gta6d::ui {

std::string Format(const char* format, double value) {
  char text[48];
  std::snprintf(text, sizeof(text), format, value);
  return text;
}

bool InputString(const char* id, std::string* text, ImGuiInputTextFlags flags) {
  char buffer[256];
  strncpy_s(buffer, text->c_str(), _TRUNCATE);
  if (!ImGui::InputText(id, buffer, sizeof(buffer), flags)) return false;
  *text = buffer;
  return true;
}

bool TitleField(const char* id, std::string* text, ImVec2 pos, float width, float height, float pad, float rounding) {
  const ImVec2 max(pos.x + width, pos.y + height);
  ImDrawList* list = ImGui::GetWindowDrawList();
  const bool active = ImGui::GetActiveID() == ImGui::GetID(id);
  if (active || ImGui::IsMouseHoveringRect(pos, max)) {
    Recessed(list, pos, max, rounding, active ? color::kInsetHover : color::kInset);
  }
  if (active) FocusRim(list, pos, max, rounding);
  ImGui::SetCursorScreenPos(pos);
  PushWellStyle(pad, height);
  ImGui::SetNextItemWidth(width);
  const bool changed = InputString(id, text);
  PopWellStyle();
  return changed;
}

void PushWellStyle(float pad_x, float height) {
  for (const ImGuiCol slot : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive}) {
    ImGui::PushStyleColor(slot, ImVec4(0, 0, 0, 0));
  }
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(pad_x, std::round((height - ImGui::GetFontSize()) * 0.5f)));
}

void PopWellStyle() {
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(3);
}

void FocusRim(ImDrawList* list, ImVec2 min, ImVec2 max, float rounding) {
  list->AddRect(min, max, WithAlpha(color::Accent(), 170), rounding, 0, Pixel());
}

void Note(ImFont* font, float x, float y, float width, const char* text) {
  Note(font, x, y, width, text, color::kTextFaint);
}

std::vector<std::vector<ImVec2>> ProjectPath(const CameraView& view, float aspect, const Rect& area,
                                             const std::vector<WalkPoint>& path) {
  std::vector<std::vector<ImVec2>> runs;
  for (size_t i = 1; i < path.size(); ++i) {
    float uv[4];
    if (!PictureSegment(view, aspect, path[i - 1].data(), path[i].data(), uv)) continue;
    // Bent by a fisheye the line is a curve: drawn in short pieces.
    constexpr float kPiece = 0.03f;   // of the picture
    const float length = std::max(std::fabs(uv[2] - uv[0]), std::fabs(uv[3] - uv[1]));
    const int pieces = view.fisheye > 0.001f ? std::clamp(static_cast<int>(std::ceil(length / kPiece)), 1, 40) : 1;
    const auto at = [&](int piece) {
      const float f = static_cast<float>(piece) / static_cast<float>(pieces);
      float u = uv[0] + (uv[2] - uv[0]) * f, v = uv[1] + (uv[3] - uv[1]) * f;
      BendInPicture(view, aspect, &u, &v);
      return ImVec2(area.x + area.w * u, area.y + area.h * v);
    };
    ImVec2 last = at(0);
    for (int piece = 1; piece <= pieces; ++piece) {
      const ImVec2 next = at(piece);
      if (last.x == next.x && last.y == next.y) continue;
      if (runs.empty() || std::fabs(runs.back().back().x - last.x) > 0.01f || std::fabs(runs.back().back().y - last.y) > 0.01f) runs.push_back({last});
      runs.back().push_back(next);
      last = next;
    }
  }
  return runs;
}

void GlowPath(ImDrawList* list, const std::vector<std::vector<ImVec2>>& runs, ImU32 line, float width, bool lit, float scale) {
  const auto px = [scale](float units) { return std::round(units * scale); };
  // The glow under it.
  const ImU32 wash = lit ? color::Accent() : IM_COL32(255, 255, 255, 255);
  constexpr float kGlow[][2] = {{24.0f, 9.0f}, {16.0f, 14.0f}, {10.0f, 22.0f}, {6.0f, 32.0f}};
  for (const std::vector<ImVec2>& run : runs) {
    if (run.size() < 2) continue;
    const int n = static_cast<int>(run.size());
    for (const auto& glow : kGlow) {
      const uint32_t alpha = static_cast<uint32_t>(glow[1] * (lit ? 1.0f : 0.6f));
      list->AddPolyline(run.data(), n, WithAlpha(wash, alpha), ImDrawFlags_None, px(glow[0]) + width);
    }
    list->AddPolyline(run.data(), n, IM_COL32(0, 0, 0, 120), ImDrawFlags_None, width + px(2));
    list->AddPolyline(run.data(), n, line, ImDrawFlags_None, width);
  }
}

void FadePathVertices(ImDrawList* list, int first) {
  constexpr float kOpacity = 0.30f;
  for (int i = first; i < list->VtxBuffer.Size; ++i) {
    ImU32& colour = list->VtxBuffer[i].col;
    colour = WithAlpha(colour, static_cast<uint32_t>((colour >> IM_COL32_A_SHIFT) * kOpacity));
  }
}

void Note(ImFont* font, float x, float y, float width, const char* text, ImU32 colour) {
  ImGui::SetCursorScreenPos(ImVec2(x, y));
  ImGui::PushFont(font);
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::PushTextWrapPos(x + width - ImGui::GetWindowPos().x);
  ImGui::TextUnformatted(text);
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

// A key: a small lit diamond with a dark rim, so it reads on any lane.
void KeyDiamond(ImDrawList* list, ImVec2 c, float r, ImU32 fill) {
  // The rim is drawn in device pixels, as the seams are, so it stays crisp at every scale.
  const float rim = Pixel();
  list->AddQuadFilled(ImVec2(c.x, c.y - r - rim), ImVec2(c.x + r + rim, c.y), ImVec2(c.x, c.y + r + rim),
                      ImVec2(c.x - r - rim, c.y), Hex(0x080808));
  list->AddQuadFilled(ImVec2(c.x, c.y - r + rim), ImVec2(c.x + r - rim, c.y), ImVec2(c.x, c.y + r - rim),
                      ImVec2(c.x - r + rim, c.y), fill);
  list->AddTriangleFilled(ImVec2(c.x, c.y - r + rim), ImVec2(c.x + r - rim, c.y), ImVec2(c.x - r + rim, c.y),
                          Hex(0xFFFFFF, 46));
}

namespace {

void PlainDiamond(ImDrawList* list, ImVec2 c, float r, ImU32 fill) {
  list->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), fill);
}

}  // namespace

float KeyPile::Put(ImVec2 c, float rest, ImU32 fill, const KeyLook& look) {
  const float r = KeyRadius(rest, look.size);
  if (look.picked || look.size > kKeyAtRest || look.flash.shown()) {
    above_.push_back({c, r, fill, look});
  } else {
    KeyDiamond(list_, c, r, fill);
  }
  return r;
}

void KeyPile::Finish() {
  for (const bool picked : {false, true}) {
    for (const Above& key : above_) {
      if (key.look.picked != picked) continue;
      const KeyFlash& flash = key.look.flash;
      if (flash.ring > 0) {
        PlainDiamond(list_, key.c, KeyRimRadius(key.r, flash.reach), WithAlpha(color::Accent(), static_cast<uint32_t>(flash.ring * 255.0f)));
      }
      const ImU32 fill = Blend(key.fill, color::Accent(), flash.lit);
      if (!picked) {
        KeyDiamond(list_, key.c, key.r, fill);
        continue;
      }
      PlainDiamond(list_, key.c, KeyRimRadius(key.r, kKeySeam), Hex(0x050505));
      PlainDiamond(list_, key.c, KeyRimRadius(key.r, kKeyRing), Hex(0xFFFFFF));
      PlainDiamond(list_, key.c, key.r, fill);
    }
  }
  above_.clear();
}

}  // namespace gta6d::ui
