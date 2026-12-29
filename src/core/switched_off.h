#pragma once

// Parts of the director that reach far into the game and can each be kept from being used at all, without another build:
// the file switched-off.txt beside settings.json names them, one a line. Read once, when the plugin loads. A part named
// there is never hooked or called, and everything else goes on as in a game that does not have it.

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

enum class SwitchedPart {
  Hud,            // the game's interface told from its picture (plugin/interface_layer.h)
  StudioLights,   // the game's studio lights (plugin/studio_lights.h)
  BodyCapture,    // the movement of bodies taken while recording (plugin/body_capture.h)
  BodyPlayback,   // ... and played on the film's actors (plugin/body_player.h)
  BodyCloth,      // clothes that follow it (plugin/body_cloth.h)
  PadHold,        // the game's controls held while a controller flies the camera (plugin/gamepad.h)
  ScenePictures,  // the small pictures in the list of saved scenes (plugin/overlay.h SetStillSheet)
  Overlays,       // the film's overlays laid over the picture (plugin/overlay_pass.h)
  MarksDepth,     // the marks on the ground hidden by what stands in front of them (plugin/marks_pass.h)
  LightFlight,    // a light moved with the camera's controls while the camera stands still (plugin/light_hands.h)
  ReShadeEvents,  // ReShade's menu and texts told from its effects (plugin/reshade.h)
  PhysicsRest,    // the game's physics at rest while the film's world stands (plugin/physics_rest.h)
};
inline constexpr size_t kSwitchedParts = 12;

// As the file names it: "hud", "studio-lights", "body-capture", "body-playback", "body-cloth", "pad-hold", "scene-pictures",
// "overlays", "marks-depth", "light-flight", "reshade", "physics-rest".
const char* SwitchedPartName(SwitchedPart part);

struct SwitchedOff {
  std::array<bool, kSwitchedParts> off{};
  std::vector<std::string> unknown;   // names of no part, in the file's order
  bool Is(SwitchedPart part) const { return off[static_cast<size_t>(part)]; }
  bool any() const;
};

// Empty lines and what follows a # are passed over; large letters and the spaces around a name do not matter. As Notepad
// and PowerShell write it, in UTF-8 or UTF-16.
SwitchedOff ReadSwitchedOff(std::string_view text);

// What is off, and what was no name, for the log: "hud, pad-hold".
std::string SwitchedOffNames(const SwitchedOff& read);

}  // namespace gta6d
