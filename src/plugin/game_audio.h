#pragma once

#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gta6d {

// Private per-export pagefile mapping shared with gta6d.exe. Stereo PCM follows.
struct AudioPass {
  LONG milliseconds, stop;   // stop: 1 not wanted any more, 2 enough
  DWORD count;
  char error[192];           // or, with sound, what it says of it
};

// Asked every few milliseconds of a recording, with its seconds so far.
enum class SoundGoes {
  On,
  Enough,   // what is recorded is all that is wanted
  Stop,     // it is not wanted any more
};

// Windows process loopback. No microphone or desktop-wide fallback. At most `seconds` of it.
bool CaptureGameAudio(uint32_t pid, double seconds, const std::function<SoundGoes(double)>& goes,
                      std::vector<int16_t>* stereo, std::string* error);

// Whether the tool that records it is where it is looked for.
bool GameAudioToolThere();

}  // namespace gta6d
