#include "core/video_writer.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/disk_room.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))

using namespace gta6d;

namespace {

std::wstring TempFile(const wchar_t* name) {
  wchar_t folder[MAX_PATH];
  GetTempPathW(MAX_PATH, folder);
  return std::wstring(folder) + name;
}

void Nv12OfPlainColours() {
  std::vector<uint8_t> out;
  const std::vector<uint8_t> white(4 * 2 * 3, 255);
  RgbToNv12(white.data(), 4, 2, &out);
  CHECK_EQ(out.size(), size_t{4 * 2 + 4});
  CHECK_EQ(out[0], 235);
  CHECK_EQ(out[8], 128);
  CHECK_EQ(out[9], 128);
  const std::vector<uint8_t> black(4 * 2 * 3, 0);
  RgbToNv12(black.data(), 4, 2, &out);
  CHECK_EQ(out[0], 16);
  CHECK_EQ(out[8], 128);
  std::vector<uint8_t> red(4 * 2 * 3, 0);
  for (size_t i = 0; i < red.size(); i += 3) red[i] = 255;
  RgbToNv12(red.data(), 4, 2, &out);
  CHECK(out[0] > 55 && out[0] < 70);     // dark
  CHECK(out[8] < 110);                   // away from blue
  CHECK(out[9] > 230);                   // far towards red
}

void BitrateGrowsWithThePicture() {
  CHECK(VideoBitrate(1920, 1080, 60, 1) > VideoBitrate(1280, 720, 60, 1));
  CHECK(VideoBitrate(1920, 1080, 60, 2) > VideoBitrate(1920, 1080, 60, 1));
  CHECK(VideoBitrate(1920, 1080, 60, 0) < VideoBitrate(1920, 1080, 60, 1));
  CHECK_EQ(VideoBitrate(1920, 1080, 60, 7), VideoBitrate(1920, 1080, 60, 1));
  CHECK(VideoBitrate(16, 16, 1, 0) >= 400000u);
}

// A picture with red above green on the left and blue on the right, brighter with each frame.
std::vector<uint8_t> Picture(uint32_t width, uint32_t height, int frame) {
  std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3, 0);
  const uint8_t level = static_cast<uint8_t>(100 + frame * 5);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      uint8_t* p = rgb.data() + (static_cast<size_t>(y) * width + x) * 3;
      if (x >= width / 2) {
        p[2] = level;
      } else if (y < height / 2) {
        p[0] = level;
      } else {
        p[1] = level;
      }
    }
  }
  return rgb;
}

void AVideoIsWrittenAndReadsBack() {
  const std::wstring path = TempFile(L"gta6d-video-writer-test.mp4");
  DeleteFileW(path.c_str());
  std::string error;
  {
    VideoWriter writer;
    // An odd picture: the video is the even part of it.
    const bool opened = writer.Open(path, 321, 241, 30, VideoBitrate(320, 240, 30, 1), &error);
    CHECK(opened);
    if (!opened) {
      std::printf("  %s\n", error.c_str());
      return;
    }
    CHECK_EQ(writer.width(), 320u);
    CHECK_EQ(writer.height(), 240u);
    bool wrote = true;
    for (int i = 0; i < 24 && wrote; ++i) wrote = writer.Write(Picture(321, 241, i).data(), 321, &error);
    CHECK(wrote);
    CHECK_EQ(writer.frames(), uint64_t{24});
    CHECK(writer.Close(&error));
    CHECK(!writer.Close(&error));   // once
  }
  VideoInfo info;
  const bool read = ReadVideoInfo(path, &info, &error);
  CHECK(read);
  if (!read) std::printf("  %s\n", error.c_str());
  CHECK_EQ(info.width, 320u);
  CHECK_EQ(info.height, 240u);
  CHECK_EQ(info.frames, uint64_t{24});
  CHECK(std::fabs(info.fps - 30.0) < 0.01);
  CHECK(std::fabs(info.seconds - 0.8) < 0.05);

  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgb;
  const bool got = ReadVideoFrame(path, 12, &width, &height, &rgb, &error);
  CHECK(got);
  if (got) {
    const auto at = [&](uint32_t x, uint32_t y) { return rgb.data() + (static_cast<size_t>(y) * width + x) * 3; };
    const uint8_t* top_left = at(40, 30);
    const uint8_t* bottom_left = at(40, 200);
    const uint8_t* right = at(280, 120);
    // The colours come back near what went in (frame 12: 160), the right way up.
    CHECK(top_left[0] > 130 && top_left[1] < 40 && top_left[2] < 40);
    CHECK(bottom_left[1] > 130 && bottom_left[0] < 40 && bottom_left[2] < 40);
    CHECK(right[2] > 130 && right[0] < 40 && right[1] < 40);
  }
  CHECK(!ReadVideoFrame(path, 24, &width, &height, &rgb, &error));   // no such frame
  DeleteFileW(path.c_str());
}

// A picture whose sides are not whole blocks of sixteen (the game's window at any size): a decoder
// pads such a picture, and a frame read back must not lean.
void AnOddSizeReadsBackUpright() {
  const std::wstring path = TempFile(L"gta6d-video-writer-odd.mp4");
  DeleteFileW(path.c_str());
  std::string error;
  const uint32_t w = 310, h = 230;
  {
    VideoWriter writer;
    const bool opened = writer.Open(path, w, h, 30, VideoBitrate(w, h, 30, 1), &error);
    CHECK(opened);
    if (!opened) {
      std::printf("  %s\n", error.c_str());
      return;
    }
    bool wrote = true;
    for (int i = 0; i < 6 && wrote; ++i) wrote = writer.Write(Picture(w, h, 12).data(), w, &error);
    CHECK(wrote);
    CHECK(writer.Close(&error));
  }
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgb;
  const bool got = ReadVideoFrame(path, 3, &width, &height, &rgb, &error);
  CHECK(got);
  if (!got) std::printf("  %s\n", error.c_str());
  CHECK_EQ(width, w);
  CHECK_EQ(height, h);
  if (got && width == w && height == h) {
    const auto at = [&](uint32_t x, uint32_t y) { return rgb.data() + (static_cast<size_t>(y) * width + x) * 3; };
    // The line between the halves stands at the same place in every row.
    for (const uint32_t y : {6u, 60u, 110u, 170u, 222u}) {
      const uint8_t* left = at(w / 2 - 12, y);
      const uint8_t* right = at(w / 2 + 12, y);
      CHECK(left[2] < 40);
      CHECK(right[2] > 130 && right[0] < 40 && right[1] < 40);
    }
    // And the halves of the left side keep their rows.
    CHECK(at(20, 20)[0] > 130 && at(20, 20)[1] < 40);
    CHECK(at(20, 210)[1] > 130 && at(20, 210)[0] < 40);
  }
  DeleteFileW(path.c_str());
}

// The export's way (2026-12-08): the graphics card's encoder when there is one (the processor's
// otherwise), a whole picture every half second. The file reads back the same either way.
void TheCardsEncoderWithKeyframes() {
  const std::wstring path = TempFile(L"gta6d-video-writer-hardware.mp4");
  DeleteFileW(path.c_str());
  std::string error;
  const uint32_t w = 640, h = 360;
  bool hardware = false;
  {
    VideoWriter writer;
    VideoOptions options;
    options.bits_per_second = VideoBitrate(w, h, 30, 2);
    options.hardware = true;
    options.keyframe_every = 15;
    const bool opened = writer.Open(path, w, h, 30, options, &error);
    CHECK(opened);
    if (!opened) {
      std::printf("  %s\n", error.c_str());
      return;
    }
    hardware = writer.hardware();
    bool wrote = true;
    for (int i = 0; i < 30 && wrote; ++i) wrote = writer.Write(Picture(w, h, i).data(), w, &error);
    CHECK(wrote);
    if (!wrote) std::printf("  %s\n", error.c_str());
    CHECK(writer.Close(&error));
    CHECK(!writer.hardware());   // nothing open
  }
  std::printf("  encoder: %s\n", hardware ? "the graphics card's" : "the processor's");
  VideoInfo info;
  CHECK(ReadVideoInfo(path, &info, &error));
  CHECK_EQ(info.frames, uint64_t{30});
  CHECK(info.width == w && info.height == h);
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgb;
  const bool got = ReadVideoFrame(path, 20, &width, &height, &rgb, &error);
  CHECK(got);
  if (got && width == w && height == h) {
    const uint8_t* right = rgb.data() + (static_cast<size_t>(180) * w + 500) * 3;
    CHECK(right[2] > 160 && right[0] < 40 && right[1] < 40);   // frame 20: 200
  }
  DeleteFileW(path.c_str());
}

void StereoAudioIsMuxed() {
  const auto path = TempFile(L"gta6d-stereo.mp4");
  VideoOptions options;
  options.audio = true;
  VideoWriter writer;
  std::string error;
  CHECK(writer.Open(path, 320, 240, 24, options, &error));
  std::vector<int16_t> pcm(4000);
  for (int i = 0; i < 24; ++i) {
    if (!writer.Write(Picture(320, 240, i).data(), 320, &error) ||
        !writer.WriteAudio(pcm.data(), 2000, &error)) {
      CHECK(false);
      break;
    }
  }
  CHECK(writer.Close(&error));
  VideoInfo info;
  CHECK(ReadVideoInfo(path, &info, &error));
  CHECK_EQ(info.frames, uint64_t{24});
  DeleteFileW(path.c_str());
}

// A video stopped before its first frame: the file cannot be finished, and is let go of so that it can be removed.
void AFileWithoutFramesIsLetGoOf() {
  const std::wstring path = TempFile(L"gta6d-video-no-frames.mp4");
  DeleteFileW(path.c_str());
  std::string error;
  VideoWriter writer;
  CHECK(writer.Open(path, 320, 240, 30, 1000000, &error));
  CHECK(!writer.Close(&error));
  CHECK(!error.empty());
  VideoInfo info;
  CHECK(!ReadVideoInfo(path, &info, &error));
  DeleteFileW(path.c_str());
  CHECK(GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES);
}

// The disk is nearly full after 40 of its 100 frames (core/disk_room.h), or somebody stops it there: what there is plays.
void AVideoThatEndsEarlyPlays() {
  const std::wstring path = TempFile(L"gta6d-video-ends-early.mp4");
  DeleteFileW(path.c_str());
  std::string error;
  {
    VideoWriter writer;
    CHECK(writer.Open(path, 320, 240, 30, VideoBitrate(320, 240, 30, 1), &error));
    uint64_t free = 600ull << 20;
    for (int i = 0; i < 100 && RoomLeft(free, true); ++i, free = i < 40 ? free : 400ull << 20) {
      if (!writer.Write(Picture(320, 240, i).data(), 320, &error)) {
        CHECK(false);
        break;
      }
    }
    CHECK(writer.Close(&error));
  }
  VideoInfo info;
  CHECK(ReadVideoInfo(path, &info, &error));
  CHECK_EQ(info.frames, uint64_t{40});
  DeleteFileW(path.c_str());
}

// The card's encoder opens and then takes no frame (its memory is the game's, or a recorder has it). At the first frame
// the processor's begins the file again; later that video ends, and the next one is the processor's from the start.
void TheCardsEncoderGivesUp() {
  const std::wstring path = TempFile(L"gta6d-video-card-gives-up.mp4");
  const uint32_t w = 640, h = 360;
  VideoOptions options;
  options.bits_per_second = VideoBitrate(w, h, 30, 1);
  std::string error;
  {
    DeleteFileW(path.c_str());
    VideoWriter writer;
    options.card_fails_at = 0;
    CHECK(writer.Open(path, w, h, 30, options, &error));
    bool wrote = true;
    for (int i = 0; i < 10 && wrote; ++i) wrote = writer.Write(Picture(w, h, i).data(), w, &error);
    CHECK(wrote);
    if (!wrote) std::printf("  %s\n", error.c_str());
    CHECK(!writer.hardware());
    CHECK_EQ(writer.frames(), uint64_t{10});
    CHECK(writer.Close(&error));
    VideoInfo info;
    CHECK(ReadVideoInfo(path, &info, &error));
    CHECK_EQ(info.frames, uint64_t{10});
  }
  {
    DeleteFileW(path.c_str());
    VideoWriter writer;
    options.card_fails_at = 2;
    error.clear();
    CHECK(writer.Open(path, w, h, 30, options, &error));
    if (writer.hardware()) {   // else this computer has no such encoder
      CHECK(writer.Write(Picture(w, h, 0).data(), w, &error) && writer.Write(Picture(w, h, 1).data(), w, &error));
      CHECK(!writer.Write(Picture(w, h, 2).data(), w, &error) && !error.empty());
      std::string closing;
      writer.Close(&closing);
      options.card_fails_at = -1;
      DeleteFileW(path.c_str());
      CHECK(writer.Open(path, w, h, 30, options, &error) && !writer.hardware());
      CHECK(writer.Write(Picture(w, h, 0).data(), w, &error) && writer.Close(&error));
    }
  }
  {
    // One that says so only when the file is finished: the next video is not given to it again either.
    DeleteFileW(path.c_str());
    VideoWriter writer;
    options.card_fails_at = 1;
    error.clear();
    CHECK(writer.Open(path, w, h, 30, options, &error));
    if (writer.hardware()) {
      CHECK(writer.Write(Picture(w, h, 0).data(), w, &error));
      CHECK(!writer.Close(&error) && error.find("exported again") != std::string::npos);
      options.card_fails_at = -1;
      DeleteFileW(path.c_str());
      CHECK(writer.Open(path, w, h, 30, options, &error) && !writer.hardware());
      CHECK(writer.Write(Picture(w, h, 0).data(), w, &error) && writer.Close(&error));
    }
  }
  DeleteFileW(path.c_str());
}

void BadRequestsAreRefused() {
  VideoWriter writer;
  std::string error;
  CHECK(!writer.Open(TempFile(L"gta6d-video-none.mp4"), 8, 8, 30, 1000000, &error));
  CHECK(!writer.Open(TempFile(L"gta6d-video-none.mp4"), 320, 240, 0, 1000000, &error));
  const uint8_t pixel[3] = {0, 0, 0};
  CHECK(!writer.Write(pixel, 1, &error));
  CHECK(!writer.Close(&error));
  VideoInfo info;
  CHECK(!ReadVideoInfo(TempFile(L"gta6d-video-there-is-no-such-file.mp4"), &info, &error));
}

void AdditionalCodecsEncodeAndReadBack() {
  const uint32_t w = 320, h = 180, fps = 24;
  constexpr int kFrames = 12;
  std::vector<int16_t> tone(48000 / fps * 2);
  for (size_t i = 0; i < tone.size() / 2; ++i) {
    const int16_t s = static_cast<int16_t>(std::sin(2.0 * 3.141592653589793 * 440.0 * static_cast<double>(i) / 48000.0) * 12000.0);
    tone[i * 2] = s;
    tone[i * 2 + 1] = s;
  }

  // 1. H.265 MP4 (MF HEVC or FFmpeg libx265 fallback) + audio.
  {
    const std::wstring path = TempFile(L"gta6d-video-hevc.mp4");
    DeleteFileW(path.c_str());
    VideoOptions opts;
    opts.codec = VideoCodec::H265;
    opts.quality = 1;
    opts.audio = true;
    std::string error;
    VideoWriter writer;
    const bool opened = writer.Open(path, w, h, fps, opts, &error);
    CHECK(opened);
    if (opened) {
      for (int i = 0; i < kFrames; ++i) {
        CHECK(writer.Write(Picture(w, h, i).data(), w, &error));
        CHECK(writer.WriteAudio(tone.data(), static_cast<uint32_t>(tone.size() / 2), &error));
      }
      CHECK(writer.Close(&error));
      VideoInfo info;
      CHECK(ReadVideoInfo(path, &info, &error));
      CHECK_EQ(info.width, w);
      CHECK_EQ(info.height, h);
      CHECK_EQ(info.frames, static_cast<uint64_t>(kFrames));
    }
    DeleteFileW(path.c_str());
  }

  if (FindFfmpegExecutable().empty()) return;

  // 2. ProRes 422 HQ 10-bit MOV fed from 16-bit RGB (Write16) + PCM audio.
  {
    const std::wstring path = TempFile(L"gta6d-video-prores.mov");
    DeleteFileW(path.c_str());
    VideoOptions opts;
    opts.codec = VideoCodec::ProRes422HQ;
    opts.quality = 1;
    opts.deep_16bit = true;
    opts.audio = true;
    std::string error;
    VideoWriter writer;
    CHECK(writer.Open(path, w, h, fps, opts, &error));
    std::vector<uint16_t> rgb16(static_cast<size_t>(w) * h * 3u);
    for (int i = 0; i < kFrames; ++i) {
      const std::vector<uint8_t> p8 = Picture(w, h, i);
      for (size_t k = 0; k < p8.size(); ++k) rgb16[k] = static_cast<uint16_t>(p8[k]) * 257u;
      CHECK(writer.Write16(rgb16.data(), w, &error));
      CHECK(writer.WriteAudio(tone.data(), static_cast<uint32_t>(tone.size() / 2), &error));
    }
    CHECK(writer.Close(&error));
    VideoInfo info;
    CHECK(ReadVideoInfo(path, &info, &error));
    CHECK_EQ(info.width, w);
    CHECK_EQ(info.height, h);
    CHECK_EQ(info.frames, static_cast<uint64_t>(kFrames));
    uint32_t fw = 0, fh = 0;
    std::vector<uint8_t> frame0;
    CHECK(ReadVideoFrame(path, 0, &fw, &fh, &frame0, &error));
    CHECK_EQ(fw, w);
    CHECK_EQ(fh, h);
    DeleteFileW(path.c_str());
  }

  // 3. VP9 + Opus WebM.
  {
    const std::wstring path = TempFile(L"gta6d-video-vp9.webm");
    DeleteFileW(path.c_str());
    VideoOptions opts;
    opts.codec = VideoCodec::Vp9;
    opts.quality = 0;
    opts.audio = true;
    std::string error;
    VideoWriter writer;
    CHECK(writer.Open(path, w, h, fps, opts, &error));
    for (int i = 0; i < kFrames; ++i) {
      CHECK(writer.Write(Picture(w, h, i).data(), w, &error));
      CHECK(writer.WriteAudio(tone.data(), static_cast<uint32_t>(tone.size() / 2), &error));
    }
    CHECK(writer.Close(&error));
    VideoInfo info;
    CHECK(ReadVideoInfo(path, &info, &error));
    CHECK_EQ(info.width, w);
    CHECK_EQ(info.height, h);
    CHECK_EQ(info.frames, static_cast<uint64_t>(kFrames));
    DeleteFileW(path.c_str());
  }

  // 4. Animated GIF with two-pass optimized palette + dithering.
  {
    const std::wstring path = TempFile(L"gta6d-video-palette.gif");
    DeleteFileW(path.c_str());
    VideoOptions opts;
    opts.codec = VideoCodec::Gif;
    opts.gif_dither = 1;  // floyd_steinberg
    std::string error;
    VideoWriter writer;
    CHECK(writer.Open(path, w, h, 15, opts, &error));
    for (int i = 0; i < 8; ++i) {
      CHECK(writer.Write(Picture(w, h, i).data(), w, &error));
    }
    CHECK(writer.Close(&error));
    VideoInfo info;
    CHECK(ReadVideoInfo(path, &info, &error));
    CHECK_EQ(info.width, w);
    CHECK_EQ(info.height, h);
    CHECK_EQ(info.frames, uint64_t{8});
    DeleteFileW(path.c_str());
  }
}

}  // namespace

int main() {
  Nv12OfPlainColours();
  BitrateGrowsWithThePicture();
  AVideoIsWrittenAndReadsBack();
  AnOddSizeReadsBackUpright();
  TheCardsEncoderWithKeyframes();
  StereoAudioIsMuxed();
  AFileWithoutFramesIsLetGoOf();
  AVideoThatEndsEarlyPlays();
  AdditionalCodecsEncodeAndReadBack();
  BadRequestsAreRefused();
  TheCardsEncoderGivesUp();   // last: the card's is not tried again after it
  return test::Finish("video_writer_tests");
}
