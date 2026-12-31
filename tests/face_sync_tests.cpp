#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_file.h"
#include "core/body_track.h"
#include "core/face_frames.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

fs::path FreshDir(const char* name) {
  const fs::path folder = fs::temp_directory_path() / "gta6d-face-sync-tests" / name;
  std::error_code ec;
  fs::remove_all(folder, ec);
  fs::create_directories(folder, ec);
  return folder;
}

void TestHalfFloatRoundTrip() {
  const float samples[] = {0.0f, -0.0f, 0.001f, 0.125f, 0.5f, 1.0f, -1.0f, 3.25f, -12.5f, 100.0f};
  for (float v : samples) {
    const uint16_t h = FacePackFloat(v);
    CHECK(h != kFaceUnset);
    const float back = FaceUnpackFloat(h);
    CHECK(std::isfinite(back));
    CHECK(std::fabs(back - v) <= std::max(0.001f, std::fabs(v) * 0.002f));
  }
  CHECK(FacePackFloat(std::numeric_limits<float>::quiet_NaN()) == kFaceUnset);
  CHECK(FacePackFloat(std::numeric_limits<float>::infinity()) == kFaceUnset);
  CHECK(FacePackFloat(-std::numeric_limits<float>::infinity()) == kFaceUnset);
  CHECK(FacePackFloat(1e30f) != kFaceUnset);
  CHECK(FacePackFloat(-1e30f) != kFaceUnset);
  const float unset = FaceUnpackFloat(kFaceUnset);
  uint32_t raw = 0;
  std::memcpy(&raw, &unset, 4);
  CHECK(raw == 0xFFFFFFFFu);
}

void TestTimelineCompressionInterpolationAndBinary() {
  FaceTimeline tl;
  FaceTimelineWriter writer(&tl);
  const FaceChannelId ids[3] = {
      {0x11111111u, 1, 0},
      {0x22222222u, 2, 0},
      {0x33333333u, 1, 1},
  };
  for (int i = 0; i < 80; ++i) {
    const double t = i * 0.05;
    const uint16_t vals[4] = {
        FacePackFloat(static_cast<float>(std::sin(t * 2.0))),
        FacePackFloat(static_cast<float>(0.5 * std::cos(t))),
        FacePackFloat(static_cast<float>(i < 20 ? 0.0f : 0.75f)),
        i % 10 == 0 ? kFaceUnset : FacePackFloat(0.25f),
    };
    CHECK(writer.Add(t, ids, 3, vals, 4));
  }
  CHECK(tl.channels.size() == 3);
  CHECK(tl.total_floats() == 4);
  CHECK(tl.times.size() == 80);

  // Midpoint interpolation accuracy.
  std::vector<uint16_t> out;
  CHECK(tl.Sample(1.025, &out));
  CHECK(out.size() == 4);
  const float expected_ch0 = 0.5f * (std::sin(1.0f * 2.0f) + std::sin(1.05f * 2.0f));
  CHECK(std::fabs(FaceUnpackFloat(out[0]) - expected_ch0) < 0.01f);

  // Binary round-trip.
  std::vector<uint8_t> bin;
  tl.WriteBinary(&bin);
  CHECK(!bin.empty());
  FaceTimeline back;
  CHECK(back.ReadBinary(bin.data(), bin.size()));
  CHECK(back.channels == tl.channels);
  CHECK(back.times == tl.times);
  CHECK(back.data == tl.data);

  // Reject truncated / corrupt binary.
  FaceTimeline bad;
  CHECK(!bad.ReadBinary(bin.data(), bin.size() - 1));
  std::vector<uint8_t> flipped = bin;
  flipped[0] ^= 0xFF;
  CHECK(!bad.ReadBinary(flipped.data(), flipped.size()));
}

void TestBodyFileV3WithFaceSectionRoundTrip() {
  const fs::path folder = FreshDir("v3-faces");
  BodyLayout layout;
  layout.groups.push_back({0xFA123456u, 8});

  BodyFile original;
  original.tracks.resize(1);
  BodyTrack& tr = original.tracks[0];
  tr.model = 0x6B13B6B43F959856ull;
  tr.feet_below = 0.96f;

  BodyWriter bw(&tr, kBodyProfileLossless);
  std::vector<BodyBone> bones(8);
  FaceTimelineWriter fw(&tr.face);
  const FaceChannelId fids[2] = {{0xAAAABBBBu, 1, 0}, {0xCCCCDDDDu, 2, 1}};
  for (int i = 0; i < 40; ++i) {
    const double t = i * 0.05;
    BodyBone root;
    root.place[0] = static_cast<float>(i) * 0.03f;
    root.place_is = BodyIs::Value;
    root.turn_is = BodyIs::Rest;
    CHECK(bw.Add(t, layout, root, bones.data(), bones.size()));
    const uint16_t fvals[3] = {
        FacePackFloat(static_cast<float>(std::sin(t * 3.0))),
        FacePackFloat(static_cast<float>(std::cos(t * 1.5))),
        FacePackFloat(0.42f),
    };
    CHECK(fw.Add(t, fids, 2, fvals, 3));
  }
  bw.Finish();
  SayWhoIsSeenToTheEnd(&original.tracks);

  std::string id, err;
  CHECK(WriteBodyFile(folder, original, BodyFileFormat::Auto, {}, &id, &err));
  BodyFile loaded;
  CHECK(ReadBodyFile(BodyPathIn(folder, id), &loaded, &err));
  CHECK(loaded.tracks.size() == 1);
  CHECK(!loaded.tracks[0].face.empty());
  CHECK(loaded.tracks[0].face.channels.size() == 2);
  CHECK(loaded.tracks[0].face.times.size() == 40);

  std::vector<uint16_t> orig_v, load_v;
  CHECK(original.tracks[0].face.Sample(0.77, &orig_v));
  CHECK(loaded.tracks[0].face.Sample(0.77, &load_v));
  CHECK(orig_v == load_v);
}

}  // namespace

int main() {
  TestHalfFloatRoundTrip();
  TestTimelineCompressionInterpolationAndBinary();
  TestBodyFileV3WithFaceSectionRoundTrip();
  return test::Finish("face_sync_tests");
}
