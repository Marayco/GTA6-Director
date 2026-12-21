#pragma once

#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gta6d {

// Private per-export pagefile mapping shared with gta6d.exe. Stereo PCM follows.
struct AudioPass {
  LONG milliseconds, stop;
  DWORD count;
  char error[192];
};

// Windows process loopback. No microphone or desktop-wide fallback.
bool CaptureGameAudio(uint32_t pid, double seconds, const std::function<bool(double)>& advance,
                      std::vector<int16_t>* stereo, std::string* error);

}  // namespace gta6d
