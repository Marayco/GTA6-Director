#pragma once

// A video file written frame by frame: H.264 in an MP4, encoded by Windows' own Media Foundation
// (on the processor: the game has the graphics card). Nothing here knows about the game.

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d {

// Red, green and blue (8 bits each, rows top to bottom) as NV12, the layout the encoder takes: a
// plane of brightness, then the colour at half the size each way, its two parts side by side
// (BT.709, 16 to 235). `width` and `height` are even.
void RgbToNv12(const uint8_t* rgb, uint32_t width, uint32_t height, std::vector<uint8_t>* out);

// The bits a second a video of this size and rate is given: `quality` 0 (small file) to 2 (as
// clean as the encoder gets it); anything else counts as 1.
uint32_t VideoBitrate(uint32_t width, uint32_t height, uint32_t fps, int quality);

// Output codec / container family written by VideoWriter.
enum class VideoCodec {
  H264,         // H.264 MP4 via Windows Media Foundation
  H265,         // H.265 / HEVC MP4 via Windows Media Foundation HEVC MFT, falling back to FFmpeg libx265
  ProRes422HQ,  // Apple ProRes 422 HQ 10-bit MOV via FFmpeg (prores_ks)
  Vp9,          // VP9 + Opus WebM via FFmpeg (libvpx-vp9 + libopus)
  Gif,          // Animated GIF via FFmpeg two-pass optimized palette + dithering (silent)
};

// Locates ffmpeg.exe next to the host/plugin module, in %LOCALAPPDATA%\GTA6 Director, or on PATH.
// Returns an empty string if FFmpeg is not available.
std::wstring FindFfmpegExecutable();

// How a video is encoded.
struct VideoOptions {
  VideoCodec codec = VideoCodec::H264;
  uint32_t bits_per_second = 0;   // 0: VideoBitrate at quality
  int quality = 1;                // 0: Good, 1: High, 2: Best
  int gif_dither = 0;             // 0: sierra2_4a, 1: floyd_steinberg, 2: bayer, 3: none
  bool deep_16bit = false;        // true when caller feeds 16-bit per-channel RGB via Write16() (ProRes 422 HQ)
  bool prefer_mf_hevc = true;     // H265: try Windows Media Foundation HEVC before FFmpeg fallback
  // The graphics card's encoder when Windows offers one for this picture (it leaves the processor
  // to the game); the processor's when it does not, or when this is false.
  bool hardware = true;
  uint32_t keyframe_every = 0;    // frames from one whole picture to the next (an editor scrubs by them); 0: the encoder's own
  bool audio = false;
  int card_fails_at = -1;         // for the tests: the card's encoder is tried whatever became of it before, and gives up at this frame, or at the end when that is after it
};

class VideoWriter {
 public:
  VideoWriter();
  ~VideoWriter();
  VideoWriter(const VideoWriter&) = delete;
  VideoWriter& operator=(const VideoWriter&) = delete;

  // Starts a file. The encoder takes even sizes only: an odd width or height loses its last
  // column or row. Open, Write, WriteAudio and Close are called on one thread; RGB->NV12 conversion
  // and Media Foundation encoding overlap asynchronously on a dedicated bounded-queue writer thread.
  // The card's encoder may take the picture's form and then give up at a frame (no video memory left, a recorder has
  // it). At the first frame the file is started again with the processor's; later than that the video ends there, and
  // the next one is made with the processor's.
  bool Open(const std::wstring& path, uint32_t width, uint32_t height, uint32_t fps, uint32_t bits_per_second,
            std::string* error);   // on the processor
  bool Open(const std::wstring& path, uint32_t width, uint32_t height, uint32_t fps, const VideoOptions& options,
            std::string* error);
  // The next frame: `rgb` is a picture of the size given to Open (8 bits a channel, rows top to
  // bottom, `stride_width` pixels to a row: the picture's own width, which may be the odd one).
  bool Write(const uint8_t* rgb, uint32_t stride_width, std::string* error);
  // The next 16-bit per-channel frame (rgb48le, rows top to bottom, `stride_width` pixels to a row):
  // preserves full 10-bit/16-bit dynamic range for ProRes 422 HQ.
  bool Write16(const uint16_t* rgb16, uint32_t stride_width, std::string* error);
  bool WriteAudio(const int16_t* pcm, uint32_t frames, std::string* error);
  // Finishes the file. Without it the file cannot be played.
  bool Close(std::string* error);

  uint32_t width() const;
  uint32_t height() const;
  uint64_t frames() const;
  bool hardware() const;   // the open file goes through the graphics card's encoder

 private:
  struct Impl;
  Impl* impl_;
};

struct VideoInfo {
  uint32_t width = 0;
  uint32_t height = 0;
  double fps = 0;
  double seconds = 0;     // as the file says
  uint64_t frames = 0;    // counted by decoding every one
};
// Reads a video file back: what the tests and the `video info` command check an export with.
bool ReadVideoInfo(const std::wstring& path, VideoInfo* out, std::string* error);
// Frame `index` of a video file (0 the first), decoded: red, green, blue, rows top to bottom.
bool ReadVideoFrame(const std::wstring& path, uint64_t index, uint32_t* width, uint32_t* height,
                    std::vector<uint8_t>* rgb, std::string* error);

}  // namespace gta6d
