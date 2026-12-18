#pragma once

// What a plugin could not take out of the game as it went. Its people and vehicles stay when the game's
// scripts stand at that moment (a notice up, a load): on 2026-12-16 a swap during an autosave notice left the
// film's three vehicles and eleven people in the game, and the next plugin made them all again beside them, a
// Como afloat on its own mark among them. The plugin that goes writes them in Documents\GTA6 Director, named
// after the game's process; the next takes them out once its scripts run. Nothing here touches a file.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct LeftEntity {
  bool vehicle = false;   // else a person
  bool object = false;    // a prop (core/hand_props.h): neither
  uint64_t a = 0, b = 0;  // the game's two cells for it
  uint64_t model = 0;     // its model's key: one that is no longer of this model is not the plugin's any more
};

// "left-behind-1234.txt" for the game's process 1234.
std::string LeftBehindName(uint32_t pid);
// A line each: "vehicle 0x<a> 0x<b> 0x<model>", "person ..." or "object ...".
std::string LeftText(const std::vector<LeftEntity>& left);
// What a file says; a line that cannot be read, or names no entity or no model, is passed over.
std::vector<LeftEntity> ReadLeftText(std::string_view text);

}  // namespace gta6d
