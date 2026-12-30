#pragma once

// Background check for a newer GTA6 Director release on GitHub (Stable or Beta channel).
// Uses winhttp.dll dynamically (zero static import table entries) and shuts down cleanly on unload.

#include <string>
#include <vector>

#include "core/settings_io.h"

namespace gta6d::update_check {

struct State {
  bool available = false;
  bool is_beta = false;
  std::string version;
  std::string date;
  std::string url;
  std::vector<std::string> notes;
};

void Init();
bool Shutdown();
void SetChannel(UpdateChannel channel);
State Get();
bool Open(std::string* error);

}  // namespace gta6d::update_check
