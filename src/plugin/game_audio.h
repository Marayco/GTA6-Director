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

// Continuous process-loopback ring buffer shared with `gta6d.exe audio-ring` for retroactive recording.
// Stereo 48 kHz int16 PCM follows (capacity_frames * 2 int16 values).
inline constexpr DWORD kAudioRingCapacityFrames = 48000 * 4;  // 4 s ring (~768 KB)
struct AudioRingHeader {
  volatile LONG stop;           // plugin sets 1 to stop helper
  volatile LONG alive;          // helper sets 1 once capturing, 0 on exit
  volatile LONG64 write_frames; // monotonically increasing stereo frames written
  DWORD capacity_frames;        // ring capacity in stereo frames
  char error[192];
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

// Continuous background process-loopback stream for retroactive recording.
class GameAudioStream {
 public:
  GameAudioStream() = default;
  ~GameAudioStream() { Stop(); }
  GameAudioStream(const GameAudioStream&) = delete;
  GameAudioStream& operator=(const GameAudioStream&) = delete;

  bool Start(uint32_t pid, std::function<void(const int16_t*, size_t)> on_frames, std::string* error);
  void Stop();
  bool Running() const;
  std::string LastError() const;

 private:
  struct Impl;
  Impl* impl_ = nullptr;
};

// Whether the tool that records it is where it is looked for.
bool GameAudioToolThere();

}  // namespace gta6d
