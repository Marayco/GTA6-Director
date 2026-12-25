#include "core/scene_preview.h"

#include <atomic>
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
  // The project of a film that is still open was removed in Explorer: its picture does not make one of that name again.
  {
    ScenePreviews previews;
    previews.Put((folder / "Gone" / "Three.gta6film").u8string(), Of(6, 1));
    previews.Stop();
  }
  CHECK(!fs::exists(folder / "Gone"));
  fs::remove_all(folder, ignored);
}

// The colour in the middle of a place of the sheet.
std::vector<int> ColourAt(const Bc1Frame& sheet, int place) {
  std::vector<uint8_t> rgba;
  if (!sheet || !DecodeBc1ToRgba(sheet->data(), sheet->size(), kStillSheetWidth, kStillSheetHeight, &rgba)) return {};
  const size_t x = place % kStillsAcross * kStillWidth + kStillWidth / 2, y = place / kStillsAcross * kStillHeight + kStillHeight / 2;
  const uint8_t* at = &rgba[(y * kStillSheetWidth + x) * 4];
  return {at[0], at[1], at[2]};
}

// A list shows each scene's middle frame, small, on one sheet for all of them.
void AListHasASmallPictureOfEach() {
  namespace fs = std::filesystem;
  using State = ScenePreviews::State;
  const fs::path folder = fs::temp_directory_path() / "gta6d-still-tests";
  std::error_code ignored;
  fs::remove_all(folder, ignored);
  fs::create_directories(folder);
  const auto film = [&](int i) { return (folder / ("Scene " + std::to_string(i) + ".gta6film")).u8string(); };
  const auto comes_to = [](ScenePreviews* previews, const std::string& of, State wanted, int* place) {
    for (int i = 0; i < 300; ++i) {
      if (previews->Still(of, place) == wanted) return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };
  const auto plain = [](uint8_t red, uint8_t green) {
    std::vector<uint8_t> rgba(384 * 216 * 4, 255), bc1;
    for (size_t i = 0; i < rgba.size(); i += 4) {
      rgba[i] = red;
      rgba[i + 1] = green;
      rgba[i + 2] = 0;
    }
    CHECK(EncodeBc1FromSurface(rgba.data(), 384 * 4, 384, 216, kDxgiFormatR8G8B8A8Unorm, &bc1));
    return std::make_shared<const std::vector<uint8_t>>(bc1);
  };
  ScenePreview one, two;
  one.width = two.width = 384;
  one.height = two.height = 216;
  one.frames = {plain(255, 0), plain(0, 255), plain(255, 0)};   // green in the middle
  two.frames = {plain(255, 0)};
  int place = -1, other = -1;
  uint64_t first = 0, second = 0;
  ScenePreviews previews;
  CHECK(!previews.StillSheet(&first) && first == 0);
  CHECK(comes_to(&previews, film(1), State::None, &place));
  std::atomic<bool> written{false};
  previews.Put(film(1), one);
  CHECK(previews.Work([&] { written = fs::exists(folder / "Previews" / "Scene 1.preview"); }));   // its turn comes after what waits
  CHECK(comes_to(&previews, film(1), State::Ready, &place) && written);
  std::vector<int> colour = ColourAt(previews.StillSheet(&first), place);
  CHECK(colour.size() == 3 && colour[0] < 40 && colour[1] > 200);
  previews.Put(film(2), two);
  CHECK(comes_to(&previews, film(2), State::Ready, &other));
  colour = ColourAt(previews.StillSheet(&second), other);
  CHECK(other != place && second != first && colour.size() == 3 && colour[0] > 200 && colour[1] < 40);
  CHECK(ColourAt(previews.StillSheet(&second), place)[1] > 200);
  // More in sight than there is room for: the rest goes without, and those that have one keep theirs.
  int unused = -1;
  for (int i = 1; i <= kStills; ++i) previews.Still(film(i), &unused);
  CHECK(previews.Still(film(kStills + 1), &unused) == State::None);
  CHECK(previews.Still(film(1), &unused) == State::Ready && unused == place);
  previews.Forget(film(1));
  CHECK(previews.Still(film(1), &unused) == State::Reading);
  previews.Stop();
  CHECK(!previews.Work([] {}));
  // What is no preview has no picture, and a film of another shape is cut to its middle.
  StillPlace where;
  CHECK(!FindStill("G6PVIEW1", &where) && !FindStill(std::string(24, 'x'), &where) && StillOf("short", 384, 216).empty());
  const std::vector<uint8_t> wide(Bc1ByteSize(516, 216));
  CHECK(StillOf(std::string(wide.begin(), wide.end()), 516, 216).size() == Bc1ByteSize(kStillWidth, kStillHeight));
  std::vector<uint8_t> sheet;
  PutStill(wide, 0, &sheet);
  PutStill({}, 99, &sheet);
  CHECK(sheet.size() == Bc1ByteSize(kStillSheetWidth, kStillSheetHeight));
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
  AListHasASmallPictureOfEach();
  return test::Finish("scene_preview_tests");
}
