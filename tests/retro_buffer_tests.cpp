#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_track.h"
#include "core/retro_buffer.h"
#include "core/settings_io.h"

using namespace gta6d;

namespace {

void TestRetroSettingsClampAndJsonRoundTrip() {
  RetroSettings def;
  CHECK(!def.enabled);
  CHECK(def.duration_s == 30);
  CHECK(def.memory_mb == 256);
  CHECK(def.capture_audio);

  RetroSettings wild{true, 999, 10, false};
  wild = ClampRetroSettings(wild);
  CHECK(wild.enabled);
  CHECK(wild.duration_s == kRetroDurationMax);
  CHECK(wild.memory_mb == kRetroMemoryMinMb);
  CHECK(!wild.capture_audio);

  // Full settings.json round-trip + backward compatibility when missing.
  Settings s;
  s.retro_recording = {true, 45, 512, false};
  std::string err;
  Settings back;
  CHECK(SettingsFromText(SettingsToText(s), &back, &err));
  CHECK(back.retro_recording == s.retro_recording);

  Settings legacy;
  CHECK(SettingsFromText(R"({"format":"gta6-director-settings","version":2})", &legacy, &err));
  CHECK(legacy.retro_recording == RetroSettings{});
}

void TestRetroWindowDurationEviction() {
  RetroWindow win(10, 256);
  CHECK(win.empty());
  CHECK(!win.ShouldRotate(5.0, 5.9));
  CHECK(win.ShouldRotate(5.0, 6.0));

  std::vector<RetroSegmentMeta> evicted;
  for (int i = 0; i < 20; ++i) {
    RetroSegmentMeta seg;
    seg.id = static_cast<uint64_t>(i + 1);
    seg.start_s = static_cast<double>(i);
    seg.end_s = static_cast<double>(i + 1);
    seg.scene_bytes = 20000;
    seg.body_bytes = 80000;
    seg.audio_bytes = 192000;
    win.PushClosed(seg, &evicted);
  }
  // 20 one-second segments with 10 s window: should keep ~10-11 segments covering at least 10 s.
  CHECK(win.BufferedSeconds() >= 10.0 - 1e-6);
  CHECK(win.BufferedSeconds() <= 11.0 + 1e-6);
  CHECK(win.CutoffSeconds() >= 9.0 - 1e-6);
  CHECK(win.LatestSeconds() == 20.0);
  CHECK(evicted.size() >= 9);
  CHECK(win.TotalBytes() == win.SceneBytes() + win.BodyBytes() + win.AudioBytes());
}

void TestRetroWindowMemoryBudgetEviction() {
  // 64 MB budget, 30 s window, 20 MB per 1-second segment -> keeps at most 3 segments (60 MB <= 64 MB).
  RetroWindow win(30, 64);
  for (int i = 0; i < 10; ++i) {
    RetroSegmentMeta seg;
    seg.id = static_cast<uint64_t>(i + 1);
    seg.start_s = static_cast<double>(i);
    seg.end_s = static_cast<double>(i + 1);
    seg.body_bytes = 20ull * 1024ull * 1024ull;
    win.PushClosed(seg);
  }
  CHECK(win.SegmentCount() == 3);
  CHECK(win.TotalBytes() == 60ull * 1024ull * 1024ull);
  CHECK(win.TotalBytes() <= win.memory_limit_bytes());
  CHECK(win.CutoffSeconds() == 7.0);
}

void TestAudioRingBufferSegmentationAndWavWrite() {
  AudioRingBuffer ring;
  ring.SetLimits(5, 4ull * 1024ull * 1024ull);

  // Push 8 seconds of deterministic stereo sine/ramp in 0.25 s chunks.
  const size_t chunk_frames = kRetroAudioRate / 4;
  std::vector<int16_t> chunk(chunk_frames * 2);
  for (int c = 0; c < 32; ++c) {
    const int16_t tag = static_cast<int16_t>(100 + c * 10);
    for (size_t i = 0; i < chunk_frames; ++i) {
      chunk[i * 2] = tag;
      chunk[i * 2 + 1] = static_cast<int16_t>(-tag);
    }
    ring.Push(chunk.data(), chunk_frames, c * 0.25);
  }

  CHECK(ring.SegmentCount() <= 7);
  CHECK(ring.BufferedSeconds() >= 5.0 - 1e-3);
  CHECK(ring.TotalBytes() <= 4ull * 1024ull * 1024ull);

  double dur = 0.0;
  const std::vector<int16_t> snap = ring.Snapshot(3.0, &dur);
  CHECK(std::fabs(dur - 3.0) < 0.01);
  CHECK(snap.size() == 3 * kRetroAudioRate * 2);
  // Last sample should belong to the final pushed chunk (c = 31 -> tag = 410).
  CHECK(snap[snap.size() - 2] == 410);
  CHECK(snap[snap.size() - 1] == -410);

  // Write WAV file and verify RIFF/WAVE header + payload length.
  const std::filesystem::path wav_path = std::filesystem::temp_directory_path() / L"gta6d_retro_test.wav";
  std::string err;
  CHECK(WriteWavFile(wav_path, snap, kRetroAudioRate, &err));
  std::ifstream in(wav_path, std::ios::binary);
  CHECK(in.good());
  uint8_t hdr[44] = {};
  in.read(reinterpret_cast<char*>(hdr), 44);
  CHECK(std::memcmp(hdr, "RIFF", 4) == 0);
  CHECK(std::memcmp(hdr + 8, "WAVE", 4) == 0);
  CHECK(std::memcmp(hdr + 12, "fmt ", 4) == 0);
  CHECK(std::memcmp(hdr + 36, "data", 4) == 0);
  uint32_t data_bytes = 0;
  std::memcpy(&data_bytes, hdr + 40, 4);
  CHECK(data_bytes == snap.size() * sizeof(int16_t));
  in.close();
  std::error_code ec;
  std::filesystem::remove(wav_path, ec);
}

void TestPruneAndRebaseBodyTrack() {
  BodyTrack track;
  track.model = 0x12345678ull;
  BodyLayout layout;
  layout.groups.push_back({0x1111u, 2});
  BodyWriter writer(&track);

  // Write 10 seconds at 20 Hz (200 samples -> ~7 blocks of 32 samples).
  for (int i = 0; i < 200; ++i) {
    const double t = i * 0.05;
    BodyBone body;
    body.place_is = BodyIs::Value;
    body.place[0] = static_cast<float>(t);
    body.turn_is = BodyIs::Value;
    BodyBone bones[2];
    bones[0].turn_is = BodyIs::Value;
    bones[1].turn_is = BodyIs::Value;
    CHECK(writer.Add(t, layout, body, bones, 2));
  }
  writer.Finish();
  const size_t before_blocks = track.blocks.size();
  CHECK(before_blocks >= 5);

  // Prune everything before t = 6.0 s.
  const size_t dropped = PruneBodyTrackBlocks(&track, 6.0);
  CHECK(dropped >= 2);
  CHECK(!track.blocks.empty());
  CHECK(track.first() <= 6.0 + 0.05);
  CHECK(track.last() >= 9.9);

  // Rebase to t = 0 and verify BodyReader still interpolates accurately!
  const double base = track.first();
  RebaseBodyTrack(&track, base);
  WorkOut(&track);
  CHECK(track.first() < 0.01);
  CHECK(track.last() >= 9.9 - base - 0.05);

  BodyReader reader;
  BodyPose pose;
  CHECK(reader.At(track, 1.5, &pose));
  CHECK(pose.bones.size() == 2);
  CHECK(std::fabs(pose.body.place[0] - static_cast<float>(base + 1.5)) < 0.1f);
}

}  // namespace

int main() {
  TestRetroSettingsClampAndJsonRoundTrip();
  TestRetroWindowDurationEviction();
  TestRetroWindowMemoryBudgetEviction();
  TestAudioRingBufferSegmentationAndWavWrite();
  TestPruneAndRebaseBodyTrack();
  return test::Finish("retro_buffer_tests");
}
