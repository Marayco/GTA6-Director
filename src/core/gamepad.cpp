#include "core/gamepad.h"

#include <algorithm>
#include <cmath>

#include "core/model_key.h"

namespace gta6d {
namespace {

constexpr float kRadians = 0.01745329252f;
constexpr double kRepeatAfter = 0.45;   // seconds a speed button is held before it goes on by itself
constexpr double kRepeatEvery = 0.12;

float InRange(float value, float least, float most, float otherwise) {
  return std::isfinite(value) ? std::clamp(value, least, most) : otherwise;
}

// How far a stick or a trigger is pushed, past the dead zone and bent by the response: 0 to 1.
float Shaped(float pushed, const PadSettings& settings) {
  if (!(pushed > settings.dead_zone)) return 0;
  const float past = (std::min(pushed, 1.0f) - settings.dead_zone) / (1.0f - settings.dead_zone);
  return std::pow(past, settings.response);
}

float Held(const PadState& pad, uint16_t less, uint16_t more) {
  return ((pad.buttons & more) ? 1.0f : 0.0f) - ((pad.buttons & less) ? 1.0f : 0.0f);
}

}  // namespace

PadSettings CleanPad(PadSettings settings) {
  const PadSettings usual;
  settings.dead_zone = InRange(settings.dead_zone, 0.0f, kPadDeadZoneMost, usual.dead_zone);
  settings.response = InRange(settings.response, 1.0f, kPadResponseMost, usual.response);
  settings.look_speed = InRange(settings.look_speed, kPadLookLeast, kPadLookMost, usual.look_speed);
  return settings;
}

void ShapeStick(float x, float y, const PadSettings& settings, float* out_x, float* out_y) {
  *out_x = *out_y = 0;
  if (!std::isfinite(x) || !std::isfinite(y)) return;
  const float pushed = std::sqrt(x * x + y * y);
  const float shaped = Shaped(pushed, settings);
  if (shaped <= 0) return;
  *out_x = x / pushed * shaped;
  *out_y = y / pushed * shaped;
}

float ShapeTrigger(float pressed, const PadSettings& settings) {
  return std::isfinite(pressed) ? Shaped(pressed, settings) : 0.0f;
}

PadFlight FlightOf(const PadState& pad, const PadSettings& wanted) {
  const PadSettings settings = CleanPad(wanted);
  float left_x = 0, left_y = 0, right_x = 0, right_y = 0;
  ShapeStick(pad.left_x, pad.left_y, settings, &left_x, &left_y);
  ShapeStick(pad.right_x, pad.right_y, settings, &right_x, &right_y);
  const float triggers = ShapeTrigger(pad.right_trigger, settings) - ShapeTrigger(pad.left_trigger, settings);
  const float look = settings.look_speed * kRadians;
  const float tilt = settings.invert_look ? -look : look;

  PadFlight out;
  if (settings.layout == PadLayout::Drone) {
    out.up = left_y;
    out.turn = left_x * look;
    out.ahead = right_y;
    out.right = right_x;
    out.look_up = triggers * tilt;
  } else {
    out.forward = left_y;
    out.right = left_x;
    out.up = triggers;
    out.turn = right_x * look;
    out.look_up = right_y * tilt;
  }
  out.roll = Held(pad, kPadLeftBumper, kPadRightBumper);
  out.zoom = Held(pad, kPadLeft, kPadRight);
  out.fast = (pad.buttons & kPadLeftStick) != 0;
  return out;
}

std::vector<PadPress> PadPresses::Step(uint16_t buttons, double seconds) {
  const uint16_t pressed = static_cast<uint16_t>(buttons & ~held_);
  constexpr uint16_t kSpeed = kPadUp | kPadDown;
  bool speed = (pressed & kSpeed) != 0;
  if (speed) {
    repeat_at_ = seconds + kRepeatAfter;
  } else if ((buttons & kSpeed) && seconds >= repeat_at_) {
    speed = true;
    repeat_at_ = seconds + kRepeatEvery;
  }
  std::vector<PadPress> out;
  // Both at once ask for neither.
  if (speed && (buttons & kSpeed) == kPadUp) out.push_back(PadPress::Faster);
  if (speed && (buttons & kSpeed) == kPadDown) out.push_back(PadPress::Slower);
  if (pressed & kPadRightStick) out.push_back(PadPress::Level);
  if (pressed & kPadA) out.push_back(PadPress::KeyHere);
  if (pressed & kPadX) out.push_back(PadPress::PlayPause);
  if (pressed & kPadB) out.push_back(PadPress::Undo);
  if (pressed & kPadY) out.push_back(PadPress::LightOrCamera);
  held_ = buttons;
  return out;
}

void PadPresses::Hold(uint16_t buttons) {
  held_ = buttons;
  repeat_at_ = 1e300;   // a speed button held from before goes on only once it is pressed anew
}

const std::vector<PadRow>& PadRows(PadLayout layout, bool dualsense) {
  static const std::vector<PadRow> standard = {
      {"Left stick", "Move"},
      {"Right stick", "Look around"},
      {"RT, LT", "Up, down"},
      {"LB, RB", "Roll left, right"},
      {"D-pad up, down", "Change the fly speed"},
      {"D-pad right, left", "Zoom in, out"},
      {"Left stick click", "Faster while held"},
      {"Right stick click", "Level the camera"},
      {"A", "Camera key here"},
      {"X", "Play or pause"},
      {"B", "Undo"},
      {"Y", "Move the light, or the camera"},
  };
  static const std::vector<PadRow> drone = {
      {"Left stick", "Climb, sink and turn"},
      {"Right stick", "Fly ahead, back and aside, level"},
      {"RT, LT", "Tilt the camera up, down"},
      {"LB, RB", "Roll left, right"},
      {"D-pad up, down", "Change the fly speed"},
      {"D-pad right, left", "Zoom in, out"},
      {"Left stick click", "Faster while held"},
      {"Right stick click", "Level the camera"},
      {"A", "Camera key here"},
      {"X", "Play or pause"},
      {"B", "Undo"},
      {"Y", "Move the light, or the camera"},
  };
  if (dualsense) {
    const auto sony = [](std::vector<PadRow> rows) {
      constexpr const char* controls[] = {"Left stick", "Right stick", "R2, L2", "L1, R1", "D-pad up, down",
                                          "D-pad right, left", "L3", "R3", "Cross", "Square", "Circle", "Triangle"};
      for (size_t i = 0; i < rows.size() && i < sizeof(controls) / sizeof(*controls); ++i) rows[i].control = controls[i];
      return rows;
    };
    static const auto sony_standard = sony(standard);
    static const auto sony_drone = sony(drone);
    return layout == PadLayout::Drone ? sony_drone : sony_standard;
  }
  return layout == PadLayout::Drone ? drone : standard;
}

const std::vector<PadControl>& PadControls() {
  static const std::vector<PadControl> controls = [] {
    const char* const player[] = {
        "input_move_lr", "input_move_ud", "input_look_lr", "input_look_ud", "input_jump", "input_sprint", "input_phone",
        "input_attack", "input_aim", "input_enter", "input_duck", "input_cover", "input_reload", "input_melee_attack",
        "input_melee_block", "input_melee_grapple", "input_select_next_weapon", "input_select_prev_weapon",
        "input_open_wheel_menu", "input_next_camera", "input_look_behind", "input_detonate", "input_context",
        "input_context_a", "input_context_b", "input_context_x", "input_context_y", "input_context_lt",
        "input_context_rt", "input_special_ability", "input_hud_special", "input_character_wheel",
        "input_switch_character", "input_player_menu", "input_map",
        "input_veh_move_lr", "input_veh_move_ud", "input_veh_accelerate", "input_veh_brake", "input_veh_handbrake",
        "input_veh_exit", "input_veh_horn", "input_veh_headlight", "input_veh_attack", "input_veh_aim",
        "input_veh_next_radio", "input_veh_duck", "input_veh_fly_throttle_up", "input_veh_fly_throttle_down",
        "input_veh_fly_yaw_left", "input_veh_fly_yaw_right", "input_veh_fly_roll_lr", "input_veh_fly_pitch_ud",
    };
    const char* const menus[] = {
        "input_frontend_pause", "input_frontend_pause_alternate", "input_frontend_accept", "input_frontend_cancel",
        "input_frontend_select", "input_frontend_nav_up", "input_frontend_nav_down", "input_frontend_nav_left",
        "input_frontend_nav_right", "input_phone", "input_map",
    };
    std::vector<PadControl> out;
    for (const char* name : player) out.push_back({0, Joaat(name)});
    out.push_back({0, Joaat("input_frontend_pause")});
    out.push_back({1, Joaat("input_look_lr")});
    out.push_back({1, Joaat("input_look_ud")});
    for (const char* name : menus) out.push_back({2, Joaat(name)});
    return out;
  }();
  return controls;
}

}  // namespace gta6d
