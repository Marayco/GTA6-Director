#pragma once

// The probe layer: generic, engine-agnostic commands served over the pipe. They read and
// write memory through KinHook's fault-contained helpers, so a bad address is an error reply
// and never a crash in the host.

#include <windows.h>

#include <string>

#include "core/game_build.h"
#include "plugin/game_image.h"
#include "kinhook/core/target.hpp"

namespace gta6d {

inline constexpr char kPluginVersion[] = "0.3.3-beta1";

struct Context {
  HMODULE self{nullptr};
  DWORD pid{0};
  kinhook::target::ModuleInfo exe;     // the process's own executable: the layer the game runs in
  game_image::Image game;            // the game's image in it; base 0 when there is none
  const KnownBuild* build{nullptr};  // nullptr: not the supported build of the game
};

// Runs one command line and returns the one-line JSON reply. Sets *unload when the plugin
// has been asked to leave the process.
std::string Execute(const Context& context, const std::string& line, bool* unload);

}  // namespace gta6d
