#include "core/scene_preview.h"

#include <cmath>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/ram_preview.h"
#include "core/scene_previews.h"

using namespace gta6d;

namespace {

Bc1Frame Blocks(uint32_t width, uint32_t height, uint8_t value) {
  return std::make_shared<const std::vector<uint8_t>>(Bc1ByteSize(width, height), value);
}

ScenePreview Of(int frames, double seconds) {
  ScenePreview preview;
  preview.width = 32;
  preview.height = 16;
  preview.seconds = seconds;
  for (int i = 0; i < frames; ++i) preview.frames.push_back(Blocks(32, 16, static_cast<uint8_t>(i + 1)));
  return preview;
}

void ASceneIsAFewDozenFrames() {
  CHECK(PreviewGap(84, 24) == 2);       // 3.5 s: 12 a second, 42 of them
  CHECK(PreviewGap(240, 60) == 5);      // 4 s: 48
  CHECK(PreviewGap(3600, 60) == 75);    // a minute: 48 all the same
  CHECK(PreviewGap(1, 24) >= 1 && PreviewGap(0, 0) >= 1);
  uint32_t w = 0, h = 0;
  PreviewSize(1920, 1080, &w, &h);
  CHECK(w == 384 && h == 216);
  PreviewSize(1080, 1920, &w, &h);
  CHECK(w % 4 == 0 && h == 216 && w == 120);
}

void ItPlaysOverAndOver() {
  const ScenePreview preview = Of(42, 3.5);
  CHECK(PreviewFrameAt(preview, 0) == 0 && PreviewFrameAt(preview, -1) == 0);
  CHECK(PreviewFrameAt(preview, 1.76) == 21);
  CHECK(PreviewFrameAt(preview, 3.49) == 41 && PreviewFrameAt(preview, 3.9) == 41);   // it rests on its last
  CHECK(PreviewFrameAt(preview, 4.01) == 0);
  CHECK(PreviewFrameAt(Of(48, 60), 5.99) == 47);    // a long scene in six seconds
  CHECK(PreviewFrameAt(Of(1, 0), 7) == 0 && PreviewFrameAt(ScenePreview(), 1) == -1);
}

void ItComesBackFromItsFile() {
  const std::string bytes = PreviewBytes(Of(5, 2.25));
  ScenePreview read;
  std::string error;
  CHECK(ReadPreview(bytes, &read, &error));
  CHECK(read.width == 32 && read.height == 16 && read.frames.size() == 5 && std::fabs(read.seconds - 2.25) < 1e-6);
  CHECK(read.frames[3]->front() == 4);
  // Cut short, or something else: refused, and what was there stays.
  CHECK(!ReadPreview(std::string_view(bytes).substr(0, bytes.size() - 1), &read, &error) && read.frames.size() == 5);
  CHECK(!ReadPreview("{\"kind\":\"film\"}", &read, &error) && !ReadPreview("", &read, &error));
  std::string huge = bytes;
  huge[8] = huge[9] = huge[10] = static_cast<char>(0xFF);
  CHECK(!ReadPreview(huge, &read, &error));
  CHECK(PreviewPathOf("C:\\Films\\SC_01.gta6film") == "C:\\Films\\Previews\\SC_01.preview" && PreviewPathOf("").empty());
}

void TheReelIsTheFilmAsLastSeen() {
  PreviewReel reel;
  int slot = -1;
  for (int frame = 0; frame < 100; ++frame) {
    if (reel.Wants(7, 0, frame, 5, &slot)) reel.Take(7, 0, 5, slot, 32, 16, Blocks(32, 16, static_cast<uint8_t>(slot)));
  }
  ScenePreview seen = reel.Of(7, 0, 0, 99, 25);
  CHECK(seen.frames.size() == 20 && std::fabs(seen.seconds - 4) < 1e-6 && seen.frames[3]->front() == 3);
  CHECK(reel.Of(7, 0, 50, 74, 25).frames.size() == 5);
  // Played again, each picture takes the place of the one before.
  CHECK(reel.Wants(7, 0, 0, 5, &slot) && slot == 0 && !reel.Wants(7, 0, 4, 5, &slot));
  reel.Take(7, 0, 5, 0, 32, 16, Blocks(32, 16, 99));
  CHECK(reel.Of(7, 0, 0, 99, 25).frames.size() == 20 && reel.Of(7, 0, 0, 99, 25).frames[0]->front() == 99);
  // Another film: nothing of the first, and a picture of the first that comes late is not taken.
  CHECK(reel.Of(8, 0, 0, 99, 25).frames.empty());
  CHECK(reel.Wants(8, 0, 10, 5, &slot));
  reel.Take(7, 0, 5, 3, 32, 16, Blocks(32, 16, 1));
  CHECK(reel.Of(8, 0, 0, 99, 25).frames.empty() && reel.Of(7, 0, 0, 99, 25).frames.empty());
  // From a video: as if it had played.
  reel.Fill(9, 0, 40, 2, Of(10, 1));
  CHECK(reel.Of(9, 0, 40, 59, 24).frames.size() == 10 && reel.Of(9, 0, 0, 39, 24).frames.empty());
}

void AVideoGivesItsPreview() {
  PreviewTaker taker(85, 24);
  std::vector<uint8_t> rgb(1920 * 1080 * 3);
  for (size_t i = 0; i < rgb.size(); i += 3) {
    rgb[i] = 200;
    rgb[i + 1] = 40;
    rgb[i + 2] = 40;
  }
  std::vector<uint16_t> deep(320 * 240 * 3, 0x8080);
  for (int i = 0; i < 4; ++i) {
    if (taker.Wants(i)) taker.Take(rgb.data(), nullptr, 1920, 1080, 1920);
  }
  const ScenePreview made = taker.Made();
  CHECK(made.frames.size() == 2 && made.width == 384 && made.height == 216 && std::fabs(made.seconds - 85 / 24.0) < 1e-6);
  std::vector<uint8_t> back;
  CHECK(DecodeBc1ToRgba(made.frames[0]->data(), made.frames[0]->size(), 384, 216, &back));
  CHECK(std::abs(back[0] - 200) < 10 && std::abs(back[1] - 40) < 10 && std::abs(back[2] - 40) < 10);
  PreviewTaker other(24, 24);
  other.Take(nullptr, deep.data(), 320, 240, 320);
  CHECK(other.Made().frames.size() == 1 && other.Made().width == 288);
}

ScenePreviews::State Wait(ScenePreviews* previews, const std::string& film, std::shared_ptr<const ScenePreview>* found) {
  uint64_t id = 0;
  for (int i = 0; i < 200; ++i) {
    found->reset();
    const auto state = previews->Find(film, found, &id);
    if (state != ScenePreviews::State::Reading) return state;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return ScenePreviews::State::Reading;
}

void TheyAreKeptBesideTheFilms() {
  namespace fs = std::filesystem;
  using State = ScenePreviews::State;
  const fs::path folder = fs::temp_directory_path() / "gta6d-preview-tests";
  std::error_code ignored;
  fs::remove_all(folder, ignored);
  fs::create_directories(folder);
  const std::string one = (folder / "One.gta6film").u8string(), two = (folder / "Two.gta6film").u8string();
  std::shared_ptr<const ScenePreview> found;
  {
    ScenePreviews previews;
    CHECK(Wait(&previews, one, &found) == State::None && !found);
    previews.Put(one, Of(6, 1));
    previews.Copy(one, two);
    previews.Stop();   // what waited is written all the same
  }
  CHECK(fs::exists(folder / "Previews" / "One.preview") && fs::exists(folder / "Previews" / "Two.preview"));
  {
    ScenePreviews previews;
    CHECK(Wait(&previews, two, &found) == State::Ready && found && found->frames.size() == 6);
    previews.Remove(two);
    previews.Stop();
  }
  CHECK(!fs::exists(folder / "Previews" / "Two.preview"));
  fs::remove_all(folder, ignored);
}

}  // namespace

int main() {
  ASceneIsAFewDozenFrames();
  ItPlaysOverAndOver();
  ItComesBackFromItsFile();
  TheReelIsTheFilmAsLastSeen();
  AVideoGivesItsPreview();
  TheyAreKeptBesideTheFilms();
  return test::Finish("scene_preview_tests");
}
