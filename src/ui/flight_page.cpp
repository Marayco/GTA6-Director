// Settings > Flying: how fast the free camera flies, how the mouse turns it, and the controller that flies it, with
// what its sticks and buttons do in the layout chosen (core/gamepad.h).

#include <algorithm>
#include <cmath>
#include <string>

#include "core/flight_settings.h"
#include "core/gamepad.h"
#include "ui/director_ui.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

namespace {

constexpr float kSlowestSpeed = 0.5f, kFastestSpeed = 50.0f;   // as the Camera page's row; plus and minus go further
constexpr float kMouseSliderLeast = 0.2f, kMouseSliderMost = 3.0f;

constexpr Choice kLayouts[] = {
    {0, "Standard", "The left stick moves the camera and the right one looks around, as in the game"},
    {1, "Drone", "The left stick climbs and turns, the right one flies level: ahead, back and aside"},
};

}  // namespace

void DirectorUi::DrawFlightPage(const Rect& area) {
  ImGui::SetCursorScreenPos(ImVec2(area.x, area.y));
  ImGui::BeginChild("##flight-settings", ImVec2(area.w, area.h), false,
                    ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
  SmoothScrolling();
  const float page_width = row_width_;
  const float page_share = label_share_;
  row_width_ = ImGui::GetContentRegionAvail().x;
  label_share_ = 0.34f;
  const float left = ImGui::GetCursorScreenPos().x;
  ImDrawList* list = ImGui::GetWindowDrawList();

  // A slider being dragged is kept when it is let go of: each change writes the settings' file.
  FlightSettings flight = flight_held_ ? flight_live_ : settings_.flight;

  // A section's title; with `changed`, the way back to what it starts with. True when that was clicked.
  const auto heading = [&](const char* title, bool first, bool changed) {
    const float y = ImGui::GetCursorScreenPos().y + (first ? 0.0f : px(14));
    list->AddText(fonts_.caption, fonts_.caption->FontSize, ImVec2(left, y), color::kTextDim, title);
    ImGui::PushID(title);
    const bool reset = changed && CaptionButton("##reset", "Reset", ImVec2(left + row_width_, y - px(4)), "As it was at first");
    if (changed) NoteBox(std::string("settings:reset-") + title);
    ImGui::PopID();
    EtchH(list, left, left + row_width_, y + px(20));
    ImGui::SetCursorScreenPos(ImVec2(left, y + px(28)));
    return reset;
  };
  const auto note = [&](const std::string& text, ImU32 colour) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    Note(fonts_.caption, at.x, at.y, row_width_, text.c_str(), colour);
    ImGui::SetCursorScreenPos(ImVec2(left, ImGui::GetCursorScreenPos().y + px(10)));
  };
  // Where a row's control was drawn, for whoever looks for it, and what it does under the pointer.
  const auto told = [&](const char* name, const char* tip) {
    boxes_[std::string("settings:") + name] = field_box_;
    const ImVec2 min(field_box_.x, field_box_.y);
    if (tip && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, ImVec2(field_box_.right(), field_box_.bottom()))) {
      Tooltip(tip, {});
    }
  };

  heading("Camera", true, false);
  if (host_->Has(Knob::FlySpeed)) {
    float speed = host_->Get(Knob::FlySpeed);
    if (SliderField("Fly speed", &speed, kSlowestSpeed, kFastestSpeed, Format("%.1f m/s", speed))) {
      host_->Set(Knob::FlySpeed, std::round(speed * 10.0f) / 10.0f);
    }
    told("fly-speed", "How far the free camera goes in a second. Minus and plus change it while it flies");
  }
  ToggleField("Gentle start and stop", &flight.gentle);
  told("gentle", "The camera gets under way and comes to rest over a moment, with the keys and with a controller");

  const FlightSettings usual;
  if (heading("Mouse", false, flight.mouse != usual.mouse || flight.invert_mouse != usual.invert_mouse)) {
    flight.mouse = usual.mouse;
    flight.invert_mouse = usual.invert_mouse;
  }
  if (SliderField("Sensitivity", &flight.mouse, kMouseSliderLeast, kMouseSliderMost, Format("%.2fx", flight.mouse))) {
    flight.mouse = std::round(flight.mouse * 20.0f) / 20.0f;
  }
  told("mouse", "How far the camera turns when the mouse moves with the right button held");
  ToggleField("Invert up and down", &flight.invert_mouse);
  told("invert-mouse", "Pushing the mouse away looks down");

  const PadNow pad = host_->Pad();
  if (pad.can || !pad.problem.empty()) {
    PadSettings first_pad;
    first_pad.on = flight.pad.on;
    if (heading("Controller", false, pad.can && flight.pad != first_pad)) flight.pad = first_pad;
    if (!pad.can) {
      note(pad.problem, color::kTextDim);
    } else {
      PadSettings& chosen = flight.pad;
      ToggleField("Fly with a controller", &chosen.on);
      told("pad", "While the free camera is on, a controller flies it and does not move the player");
      note(!chosen.on      ? "Off: a controller stays the game's."
           : !pad.problem.empty() ? pad.problem.c_str()   // none can be read
           : pad.connected ? "Connected. While you record a take or the editor is closed it plays the game as always."
           : pad.other     ? "The controller that is connected is not offered to games as an Xbox controller: it does not fly the "
                             "camera. Steam Input or the controller's own program can offer it as one."
                           : "None is connected. An Xbox controller, or one that Windows takes for one, works once plugged in.",
           color::kTextFaint);
      if (chosen.on) {
        Rect layouts;
        const int layout = ChoiceField("Layout", kLayouts, 2, static_cast<float>(chosen.layout), &layouts);
        boxes_["settings:pad-layout"] = layouts;
        if (layout >= 0) chosen.layout = static_cast<PadLayout>(layout);
        if (SliderField("Look speed", &chosen.look_speed, kPadLookLeast, kPadLookMost,
                        Format("%.0f\xC2\xB0 a second", chosen.look_speed))) {
          chosen.look_speed = std::round(chosen.look_speed / 5.0f) * 5.0f;
        }
        told("pad-look", "How fast the camera turns with the stick pushed all the way");
        if (SliderField("Response", &chosen.response, 1.0f, kPadResponseMost,
                        chosen.response < 1.05f ? std::string("Even") : Format("%.1f", chosen.response))) {
          chosen.response = std::round(chosen.response * 10.0f) / 10.0f;
        }
        told("pad-response", "Higher moves and turns more finely near the middle of a stick");
        float zone = chosen.dead_zone * 100.0f;
        if (SliderField("Dead zone", &zone, 0.0f, kPadDeadZoneMost * 100.0f, Format("%.0f%%", zone))) {
          chosen.dead_zone = std::round(zone) / 100.0f;
        }
        told("pad-dead-zone", "How far a stick is pushed before it does anything. Raise it when the camera drifts by itself");
        ToggleField("Invert look", &chosen.invert_look);
        told("pad-invert", "Pushing the look stick away looks down");

        // What each control does in the layout chosen.
        const float line = px(24);
        const float controls = std::round(row_width_ * label_share_);
        ImVec2 at = ImGui::GetCursorScreenPos();
        at.y += px(6);
        const std::vector<PadRow>& rows = PadRows(chosen.layout);
        boxes_["settings:pad-rows"] = Rect{at.x, at.y, row_width_, line * static_cast<float>(rows.size())};
        for (const PadRow& row : rows) {
          const float text_y = at.y + std::round((line - fonts_.body->FontSize) * 0.5f);
          DrawTextFit(list, fonts_.body, ImVec2(at.x, text_y), controls - px(10), color::kTextDim, row.control);
          DrawTextFit(list, fonts_.body, ImVec2(at.x + controls, text_y), row_width_ - controls, color::kText, row.does);
          EtchH(list, at.x, at.x + row_width_, at.y + line - px(1));
          at.y += line;
        }
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(row_width_, px(8)));
      }
    }
  }

  row_width_ = page_width;
  label_share_ = page_share;
  ImGui::EndChild();

  flight_held_ = flight != settings_.flight && ImGui::IsMouseDown(ImGuiMouseButton_Left);
  flight_live_ = flight;
  if (!flight_held_ && flight != settings_.flight) {
    Settings next = settings_;
    next.flight = flight;
    ChangeSettings(next);
  }
}

}  // namespace gta6d::ui
