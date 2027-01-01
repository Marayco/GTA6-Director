#pragma once

// A controller flying the free camera: what its sticks, triggers and buttons ask of a step, in one of two layouts,
// and what the interface says about them. No Windows and no game here: plugin/gamepad.cpp reads the controller.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gta6d {

// The buttons, by the bits XInput gives them.
enum PadButton : uint16_t {
  kPadUp = 0x0001,
  kPadDown = 0x0002,
  kPadLeft = 0x0004,
  kPadRight = 0x0008,
  kPadLeftStick = 0x0040,
  kPadRightStick = 0x0080,
  kPadLeftBumper = 0x0100,
  kPadRightBumper = 0x0200,
  kPadA = 0x1000,
  kPadB = 0x2000,
  kPadX = 0x4000,
  kPadY = 0x8000,
};

// The controller as it is read: the sticks from -1 to 1, right and up being more, the triggers from 0 to 1.
struct PadState {
  uint16_t buttons = 0;
  float left_x = 0, left_y = 0;
  float right_x = 0, right_y = 0;
  float left_trigger = 0, right_trigger = 0;
};

// Standard: the left stick moves the camera and the right one looks, as in a game.
// Drone: as a drone's two sticks go (mode 2). The left one climbs and turns, the right one flies ahead and aside along
// the ground whatever the camera looks at, and the triggers tilt the camera.
enum class PadLayout : uint8_t { Standard, Drone };

struct PadSettings {
  bool on = true;
  PadLayout layout = PadLayout::Standard;
  float dead_zone = 0.24f;    // of a stick's way: XInput's own, for a worn one
  float response = 1.8f;      // the power a stick's way is raised to: 1 even, more finer near the middle
  float look_speed = 110.0f;  // degrees a second with the stick at its end
  bool invert_look = false;   // pushing the look stick away looks down

  bool operator==(const PadSettings& o) const {
    return on == o.on && layout == o.layout && dead_zone == o.dead_zone && response == o.response &&
           look_speed == o.look_speed && invert_look == o.invert_look;
  }
  bool operator!=(const PadSettings& o) const { return !(*this == o); }
};
inline constexpr float kPadDeadZoneMost = 0.4f;
inline constexpr float kPadResponseMost = 3.0f;
inline constexpr float kPadLookLeast = 20.0f, kPadLookMost = 300.0f;
// The same with each number brought into its range, and one that is no number put to its default.
PadSettings CleanPad(PadSettings settings);

// A stick after its dead zone and its response: 0 inside the zone, and from there to 1 without a step at its edge. The
// zone is round and the way it is pushed is kept, so a slow diagonal does not stick to an axis.
void ShapeStick(float x, float y, const PadSettings& settings, float* out_x, float* out_y);
// The same for a trigger.
float ShapeTrigger(float pressed, const PadSettings& settings);

// What the sticks, the triggers and the held buttons ask of the flight.
struct PadFlight {
  float forward = 0;   // -1..1, where the camera looks
  float ahead = 0;     // -1..1, along the ground
  float right = 0;     // -1..1
  float up = 0;        // -1..1
  float turn = 0;      // radians a second to the right
  float look_up = 0;   // radians a second
  float roll = 0;      // -1..1, right being more
  float zoom = 0;      // -1..1, in being more
  bool fast = false;

  bool idle() const {
    return forward == 0 && ahead == 0 && right == 0 && up == 0 && turn == 0 && look_up == 0 && roll == 0 && zoom == 0;
  }
};
PadFlight FlightOf(const PadState& pad, const PadSettings& settings);

// What a press of a button does, once.
enum class PadPress : uint8_t { Faster, Slower, Level, KeyHere, PlayPause, Undo, LightOrCamera };

// The presses since the last look at the buttons. The buttons that change the speed go on while they are held.
class PadPresses {
 public:
  // Those of `buttons` at `seconds` (any clock that only goes on), in the order of PadPress.
  std::vector<PadPress> Step(uint16_t buttons, double seconds);
  // The buttons held now count as pressed before: for a controller just taken, whose held button is no press.
  void Hold(uint16_t buttons);

 private:
  uint16_t held_ = 0;
  double repeat_at_ = 0;
};

// One row of a layout as the interface shows it: the control and what it does.
struct PadRow {
  const char* control;
  const char* does;
};
const std::vector<PadRow>& PadRows(PadLayout layout, bool dualsense = false);

// What the game's own controls do, for keeping them still while the controller flies the camera: on foot, in a vehicle,
// at the phone and in the menus. As its natives take them.
struct PadControl {
  int type;          // whose control it is: 0 the player's, 1 the camera's, 2 the menus'
  uint32_t action;   // the hash of its name (Joaat, core/model_key.h)
};
const std::vector<PadControl>& PadControls();

}  // namespace gta6d
