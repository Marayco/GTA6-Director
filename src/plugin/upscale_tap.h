#pragma once

// The game's upscaler call, watched (for a world in matte white with shadows of a chosen
// depth). The game hands its picture, its depth and its motion to AMD's FidelityFX API (`ffxDispatch`, imported from
// amd_fidelityfx_loader_xbox.dll), which Vodka answers with DLSS. The plugin routes that import through itself and
// notes what the call carries: the sizes, the camera's near and far planes and field of view, and the depth's resource.
// Nothing is changed and nothing is drawn: the call goes on to Vodka as it came.

#include <cstdint>
#include <string>

namespace gta6d::upscale_tap {

struct Resource {
  uint64_t pointer = 0;       // the object the game passes
  uint64_t table = 0;         // its first eight bytes: a COM object's table of methods
  std::string table_module;   // the module that table lies in ("D3D12Core.dll" for a Direct3D 12 resource)
  uint32_t type = 0, format = 0, width = 0, height = 0, state = 0;
};

struct State {
  bool on = false;
  std::string problem;
  uint64_t calls = 0;          // every ffxDispatch
  uint64_t upscales = 0;       // of them the upscaler's
  uint64_t last_type = 0;      // the last call's header type
  uint64_t command_list = 0;
  std::string command_list_module;
  Resource color, depth, motion, output;
  uint32_t render_width = 0, render_height = 0, upscale_width = 0, upscale_height = 0;
  float jitter[2] = {0, 0};
  float near_plane = 0, far_plane = 0, fov = 0, meters = 0, pre_exposure = 0, frame_ms = 0;
  bool reset = false;
  uint32_t flags = 0;
  bool readable = true;        // false when the last call's description could not be read
};

// Routes the import through the plugin; false with a reason when it cannot.
// `which`: "ngx" (DLSS's evaluate in _nvngx.dll) or "xess" (xessD3D12Execute in libxess.dll).
bool Install(const std::string& which, std::string* error);
// Gives the import back and waits for calls still inside; false when it could not be given back cleanly.
bool Remove();
State Get();

}  // namespace gta6d::upscale_tap
