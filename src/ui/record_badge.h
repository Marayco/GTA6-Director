#pragma once

// What is drawn over the game while a take is recorded (record mode): at the top right of the
// picture, a red dot that breathes, the time the take has run and the key that ends it. Nothing
// else, and nothing that takes the mouse: the person is playing.

#include <string>

#include "ui/ui_style.h"

namespace gta6d::ui {

// Draws into the foreground of the current Dear ImGui frame. `width` and `height` are the
// picture's, `scale` the editor's (core/settings_io.h EditorScaleFor), `seconds` the take's so far,
// `stop_key` the key that ends the take as Settings > Keys names it ("F6"); empty leaves the
// hint out. `note`: a line under it, for what the person has to know before the take ends.
void DrawRecordBadge(const Fonts& fonts, float width, float height, float scale, double seconds,
                     const std::string& stop_key, const std::string& note = {});
// The same badge into `list`, its top right corner at (`right`, `top`): the editor's monitor while a take is
// recorded with the director shown. Returns its size.
ImVec2 DrawRecordBadgeAt(ImDrawList* list, const Fonts& fonts, float right, float top, float scale, double seconds,
                         const std::string& stop_key, const std::string& note = {});

}  // namespace gta6d::ui
