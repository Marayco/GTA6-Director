#pragma once

// What the editor draws a light of the film with: a small icon for each kind, and the chosen one's lamp in the picture.

#include "core/film.h"
#include "core/light_lamp.h"
#include "imgui.h"

namespace gta6d::ui {

// The icon of a light's preset, or of the shape an older one has, in a square of `size` pixels around `centre`.
void DrawLightIcon(ImDrawList* list, LightPreset preset, LightShape shape, ImVec2 centre, float size, ImU32 colour);

// The lamp over the picture that lies at `min`, `size` large, in the light's colour (0xRRGGBB): faint while the light is
// off. `scale` is the editor's.
void DrawLamp(ImDrawList* list, const LampPicture& lamp, ImVec2 min, ImVec2 size, uint32_t rgb, bool on, float scale);

}  // namespace gta6d::ui
