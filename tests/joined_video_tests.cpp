#include "core/joined_video.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "check.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

// What the encoder was given: each frame's first pixel, and the sound in one run.
struct Seen {
  std::vector<int> red, blue;
  std::vector<int16_t> sound;
  int opened = 0, closed = 0;
  uint32_t width = 0, height = 0;
  int fails_at = -1;
};

class Recorder : public JoinSink {
 public:
  explicit Recorder(Seen* seen) : seen_(seen) {}
  bool Open(uint32_t width, uint32_t height, int, std::string*) override {
    ++seen_->opened;
    seen_->width = width;
    seen_->height = height;
    return true;
  }
  bool Frame(const uint8_t* rgb, uint32_t stride, std::string* error) override {
    if (static_cast<int>(seen_->red.size()) == seen_->fails_at) {
      *error = "the card gave up";
      return false;
    }
    seen_->red.push_back(rgb[0]);
    // The last pixel, so that a row that begins at the wrong place is seen.
    seen_->blue.push_back(rgb[(static_cast<size_t>(stride) * (seen_->height - 1) + seen_->width - 1) * 3 + 2]);
    return true;
  }
  bool Sound(const int16_t* pcm, uint32_t samples, std::string*) override {
    seen_->sound.insert(seen_->sound.end(), pcm, pcm + size_t{2} * samples);
    return true;
  }
  bool Close(std::string*) override {
    ++seen_->closed;
    return true;
  }

 private:
  Seen* seen_;
};

constexpr uint32_t kWide = 32, kHigh = 18;

// Frame `value` of a scene: its number in the red of the first pixel and the blue of the last.
std::vector<uint8_t> Picture(int value, uint32_t stride = kWide) {
  std::vector<uint8_t> rgb(static_cast<size_t>(stride) * kHigh * 3, 9);
  rgb[0] = static_cast<uint8_t>(value);
  rgb[(static_cast<size_t>(stride) * (kHigh - 1) + kWide - 1) * 3 + 2] = static_cast<uint8_t>(value);
  return rgb;
}

JoinScene Scene(int number, int frames, double fade_out = 0, int fps = 30) {
  JoinScene scene;
  scene.number = number;
  scene.width = kWide;
  scene.height = kHigh;
  scene.fps = fps;
  scene.frames = frames;
  scene.fade_out = fade_out;
  return scene;
}

// Frames `from` to `to` of the scene, its pictures counted from `first`, its sound a level of `level` all through.
bool Give(JoinedVideo* video, int from, int to, int first, int level, uint32_t stride = kWide) {
  std::string error;
  for (int i = from; i < to; ++i) {
    const std::vector<int16_t> pcm(video->SamplesAt(i) * size_t{2}, static_cast<int16_t>(level));
    if (!video->Write(Picture(first + i, stride).data(), stride, level ? pcm.data() : nullptr, &error)) return false;
  }
  return true;
}

void ACrossfadeHasRoomInBothScenes() {
  CHECK(CrossfadeFrames(1.0, 30, 300) == 30);
  CHECK(CrossfadeFrames(0.5, 25, 300) == 13);
  CHECK(CrossfadeFrames(1.0, 30, 41) == 20);   // half of a short scene
  CHECK(CrossfadeFrames(1.0, 30, 1) == 0 && CrossfadeFrames(0, 30, 300) == 0);
  CHECK(CrossfadeSeconds(0.05) == 0 && CrossfadeSeconds(-3) == 0 && CrossfadeSeconds(std::nan("")) == 0);
  CHECK(CrossfadeSeconds(1.25) == 1.25 && CrossfadeSeconds(90) == kMostCrossfade);
  CHECK(JoinedFrames({90, 60, 40}, {0, 1.0, 0}, 30) == 90 + 60 + 40 - 30);
  CHECK(JoinedFrames({90, 20, 40}, {5, 1.0, 1.0}, 30) == 90 + 20 + 40 - 10 - 10);
  CHECK(JoinedFrames({}, {}, 30) == 0);
}

void AStraightCutIsEveryFrameOfBoth() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 5), &error));
  CHECK(Give(&video, 0, 5, 10, 0) && video.SceneWhole());
  CHECK(video.Begin(Scene(1, 3), &error));
  CHECK(Give(&video, 0, 3, 100, 0));
  CHECK(!video.Write(Picture(1).data(), kWide, nullptr, &error));   // more than the scene said
  CHECK(video.Finish(&error) && video.frames() == 8);
  CHECK((seen.red == std::vector<int>{10, 11, 12, 13, 14, 100, 101, 102}) && seen.blue == seen.red);
  CHECK(seen.opened == 1 && seen.closed == 1 && seen.sound.empty());
}

// Both pictures go on in it, and the video is shorter by its length.
void ACrossfadeMixesWhatMoves() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 10, 0.1), &error));   // 3 frames
  CHECK(Give(&video, 0, 10, 0, 0));
  CHECK(seen.red.size() == 7);                      // the last three wait
  CHECK(video.Begin(Scene(1, 8), &error));
  CHECK(Give(&video, 0, 8, 200, 0));
  CHECK(video.Finish(&error) && video.frames() == 15 && video.frames() == JoinedFrames({10, 8}, {0, 0.1}, 30));
  // 7 with 200 at a quarter, 8 with 201 at a half, 9 with 202 at three quarters.
  CHECK((seen.red == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 55, 105, 154, 203, 204, 205, 206, 207}));
  CHECK(seen.blue == seen.red);
}

// The scene after is so short that it takes less of the crossfade: the rest of the frames held back come as they are.
void AShortSceneTakesLessOfIt() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 20, 0.3), &error));   // 9 frames
  CHECK(Give(&video, 0, 20, 0, 0) && seen.red.size() == 11);
  CHECK(video.Begin(Scene(1, 4, 0.3), &error));    // 2 in, 2 out
  CHECK(seen.red.size() == 18);
  CHECK(Give(&video, 0, 4, 100, 0) && seen.red.size() == 20);
  CHECK(video.Begin(Scene(2, 30), &error));
  CHECK(Give(&video, 0, 30, 200, 0) && video.Finish(&error));
  CHECK(video.frames() == 20 + 4 + 30 - 2 - 2 && video.frames() == JoinedFrames({20, 4, 30}, {0, 0.3, 0.3}, 30));
  for (int i = 0; i < 18; ++i) CHECK(seen.red[static_cast<size_t>(i)] == i);
}

// The sound is as long as the pictures to the sample, at a rate that does not divide it, and as loud all through.
void TheSoundCrossesOver() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), true, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 70, 0.5, 29), &error));
  CHECK(Give(&video, 0, 70, 0, 8000));
  CHECK(video.Begin(Scene(1, 50, 0, 29), &error));
  CHECK(Give(&video, 0, 50, 0, 8000));
  CHECK(video.Begin(Scene(2, 11, 0, 29), &error));
  CHECK(Give(&video, 0, 11, 0, 0));   // a scene without sound is silent
  CHECK(video.Finish(&error));
  const int64_t frames = JoinedFrames({70, 50, 11}, {0, 0.5, 0}, 29);
  CHECK(video.frames() == frames && static_cast<int64_t>(seen.sound.size()) == 2 * SoundBefore(frames, 29));
  const size_t fade_from = static_cast<size_t>(SoundBefore(70 - 15, 29)) * 2, fade_to = static_cast<size_t>(SoundBefore(70, 29)) * 2;
  CHECK(seen.sound[fade_from - 1] == 8000 && seen.sound[fade_to + 1] == 8000 && seen.sound.back() == 0);
  const int middle = seen.sound[(fade_from + fade_to) / 2];
  CHECK(middle > 11200 && middle < 11400);   // two equal sounds: sin + cos of 45 degrees
  int step = 0;
  for (size_t i = fade_from; i + 2 < fade_to; i += 2) step = std::max(step, std::abs(seen.sound[i + 2] - seen.sound[i]));
  CHECK(step < 5);   // no jump from one frame's sound to the next
  // Loud against loud stays within the numbers there are.
  const std::vector<int16_t> loud(20, 32767);
  std::vector<int16_t> mixed(20);
  MixSound(loud.data(), loud.data(), 10, 0, 1, mixed.data());
  CHECK(*std::max_element(mixed.begin(), mixed.end()) == 32767 && *std::min_element(mixed.begin(), mixed.end()) > 0);
}

// The game was too slow for the sound of the second of three scenes: that one is silent, and the third has its own where its pictures are.
void ASilentSceneMovesNoSound() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), true, {});
  std::string error;
  const int frames[3] = {31, 47, 22}, level[3] = {8000, 0, 5000};
  for (int i = 0; i < 3; ++i) {
    CHECK(video.Begin(Scene(i, frames[i], 0, 29), &error));
    CHECK(Give(&video, 0, frames[i], 0, level[i]) && video.SceneWhole());
  }
  CHECK(video.Finish(&error) && video.frames() == 100);
  CHECK(static_cast<int64_t>(seen.sound.size()) == 2 * SoundBefore(100, 29));
  const size_t second = static_cast<size_t>(SoundBefore(31, 29)) * 2, third = static_cast<size_t>(SoundBefore(78, 29)) * 2;
  CHECK(seen.sound[second - 1] == 8000 && seen.sound[second] == 0 && seen.sound[third - 1] == 0 && seen.sound[third] == 5000);
  CHECK(seen.sound.back() == 5000);
}

// Broken off in the middle and made again: no frame twice and none left out, in the crossfade too.
void ASceneMadeAgainGoesOnWhereItWas() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 10, 0.1), &error));
  CHECK(Give(&video, 0, 8, 0, 0) && !video.SceneWhole());
  CHECK(!video.Begin(Scene(1, 8), &error));                 // the first is not whole
  CHECK(!video.Begin(Scene(0, 11, 0.1), &error));           // nor the same any more
  CHECK(video.Begin(Scene(0, 10, 0.1), &error) && Give(&video, 0, 10, 0, 0) && video.SceneWhole());
  CHECK(video.Begin(Scene(1, 8), &error) && Give(&video, 0, 2, 200, 0));
  CHECK(video.Begin(Scene(1, 8), &error) && Give(&video, 0, 8, 200, 0));
  CHECK(video.Finish(&error) && !video.broken());
  CHECK((seen.red == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 55, 105, 154, 203, 204, 205, 206, 207}));
}

void AnotherSizeOrRateIsRefused() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(!video.Begin(Scene(1, 5), &error) && !video.Begin(Scene(0, 0), &error));
  CHECK(video.Begin(Scene(0, 5), &error) && Give(&video, 0, 5, 0, 0));
  JoinScene other = Scene(1, 5);
  other.width = 18;
  CHECK(!video.Begin(other, &error) && error.find("18x18") != std::string::npos && error.find("32x18") != std::string::npos);
  CHECK(!video.Begin(Scene(1, 5, 0, 25), &error));
  CHECK(!video.broken());   // the right one may still come
  CHECK(video.Begin(Scene(1, 5), &error));
  CHECK(!video.Finish(&error));   // not whole
}

void AnEncoderThatGivesUpEndsIt() {
  Seen seen;
  seen.fails_at = 3;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 5), &error) && !Give(&video, 0, 5, 0, 0) && video.broken());
  CHECK(!video.Begin(Scene(0, 5), &error) && !video.Finish(&error));
}

// Rows with more pixels than the picture has, as the game's may.
void WiderRowsAreRead() {
  Seen seen;
  JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
  std::string error;
  CHECK(video.Begin(Scene(0, 10, 0.1), &error) && Give(&video, 0, 10, 0, 0, kWide + 5));
  CHECK(video.Begin(Scene(1, 8), &error) && Give(&video, 0, 8, 200, 0, kWide + 3));
  CHECK(video.Finish(&error) && seen.blue == seen.red && seen.red[8] == 105);
}

// Two scenes through the real encoder: the file has every frame, and the sound's track is as long.
void AFileOfTwoScenes() {
  const fs::path folder = fs::temp_directory_path() / "gta6d-joined-video-test";
  fs::remove_all(folder);
  const fs::path file = folder / "Two scenes.mp4";
  std::string error;
  constexpr uint32_t w = 320, h = 180;
  {
    JoinedVideo video(JoinIntoFile(file.u8string(), 1, true), true, folder.u8string());
    const auto scene = [&](int number, int frames, double out) {
      JoinScene one = Scene(number, frames, out);
      one.width = w;
      one.height = h;
      return one;
    };
    const auto give = [&](int frames, uint8_t grey) {
      const std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3, grey);
      for (int i = 0; i < frames; ++i) {
        const std::vector<int16_t> pcm(video.SamplesAt(i) * size_t{2}, 500);
        if (!video.Write(rgb.data(), w, pcm.data(), &error)) return false;
      }
      return true;
    };
    CHECK(video.Begin(scene(0, 30, 0.5), &error) && give(30, 30));
    int kept = 0;
    for (const auto& one : fs::directory_iterator(folder)) kept += one.path().extension() == ".tmp";
    CHECK(kept == 1);
    CHECK(video.Begin(scene(1, 45, 0), &error) && give(45, 220));
    CHECK(video.Finish(&error));
    CHECK(video.frames() == 60);
    if (!error.empty()) std::printf("  %s\n", error.c_str());
  }
  int files = 0;
  for (const auto& one : fs::directory_iterator(folder)) files += one.is_regular_file();
  CHECK(files == 1);   // nothing left of what was held back
  VideoInfo info;
  CHECK(ReadVideoInfo(file.wstring(), &info, &error));
  CHECK(info.frames == 60 && info.width == w && info.height == h && std::fabs(info.fps - 30) < 0.1 && std::fabs(info.seconds - 2.0) < 0.1);
  const auto grey_at = [&](uint64_t index) {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgb;
    if (!ReadVideoFrame(file.wstring(), index, &width, &height, &rgb, &error)) return -1;
    return static_cast<int>(rgb[(static_cast<size_t>(height / 2) * width + width / 2) * 3]);
  };
  const int before = grey_at(5), middle = grey_at(22), after = grey_at(50);
  CHECK(before >= 0 && before < 45 && middle > 100 && middle < 150 && after > 205);
  fs::remove_all(folder);
}

// The disk is nearly full in the middle of a scene: the video ends there, and has every picture there is.
void ItEndsInTheMiddleOfAScene() {
  std::string error;
  {
    Seen seen;
    JoinedVideo video(std::make_unique<Recorder>(&seen), true, {});
    CHECK(!video.FinishHere(&error));   // nothing of it yet
    CHECK(video.Begin(Scene(0, 10, 0.1), &error) && Give(&video, 0, 10, 0, 5));
    CHECK(video.Begin(Scene(1, 8), &error) && Give(&video, 0, 5, 200, 5));
    CHECK(!video.Finish(&error));       // that is for a whole one
    CHECK(video.FinishHere(&error) && video.frames() == 12 && seen.closed == 1);
    CHECK((seen.red == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 55, 105, 154, 203, 204}));
    CHECK(static_cast<int64_t>(seen.sound.size()) == 2 * SoundBefore(12, 30));
    CHECK(!video.FinishHere(&error) && seen.closed == 1);
  }
  {
    // In the crossfade; before the next scene's first picture; and in the end of a scene that was to cross over to another.
    for (const int of_the_second : {2, 0, -1}) {
      Seen seen;
      JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
      CHECK(video.Begin(Scene(0, 10, 0.1), &error) && Give(&video, 0, of_the_second < 0 ? 9 : 10, 0, 0));
      if (of_the_second >= 0) CHECK(video.Begin(Scene(1, 8), &error) && Give(&video, 0, of_the_second, 200, 0));
      CHECK(video.FinishHere(&error) && seen.closed == 1);
      const std::vector<int> want = of_the_second == 2   ? std::vector<int>{0, 1, 2, 3, 4, 5, 6, 55, 105}
                                    : of_the_second == 0 ? std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}
                                                         : std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8};
      CHECK(seen.red == want);
    }
  }
  {
    Seen seen;   // an encoder that gave up has nothing to finish
    seen.fails_at = 3;
    JoinedVideo video(std::make_unique<Recorder>(&seen), false, {});
    CHECK(video.Begin(Scene(0, 10), &error) && !Give(&video, 0, 10, 0, 0) && !video.FinishHere(&error) && seen.closed == 0);
  }
  // And the file of it plays.
  const fs::path folder = fs::temp_directory_path() / "gta6d joined early";
  fs::remove_all(folder);
  const fs::path file = folder / "Evening (being made).mp4";
  constexpr uint32_t w = 320, h = 180;
  {
    JoinedVideo video(JoinIntoFile(file.u8string(), 1, true), true, folder.u8string());
    for (int number = 0; number < 2; ++number) {
      JoinScene scene = Scene(number, 30, number == 0 ? 0.5 : 0);
      scene.width = w;
      scene.height = h;
      CHECK(video.Begin(scene, &error));
      const std::vector<uint8_t> grey(static_cast<size_t>(w) * h * 3, static_cast<uint8_t>(number == 0 ? 30 : 220));
      for (int i = 0; i < (number == 0 ? 30 : 21); ++i) CHECK(video.Write(grey.data(), w, nullptr, &error));
    }
    CHECK(video.FinishHere(&error));
  }
  VideoInfo info;
  CHECK(ReadVideoInfo(file.wstring(), &info, &error));
  CHECK(info.frames == 15 + 21);
  fs::remove_all(folder);
}

}  // namespace

int main() {
  ACrossfadeHasRoomInBothScenes();
  AStraightCutIsEveryFrameOfBoth();
  ACrossfadeMixesWhatMoves();
  AShortSceneTakesLessOfIt();
  TheSoundCrossesOver();
  ASilentSceneMovesNoSound();
  ASceneMadeAgainGoesOnWhereItWas();
  AnotherSizeOrRateIsRefused();
  AnEncoderThatGivesUpEndsIt();
  WiderRowsAreRead();
  AFileOfTwoScenes();
  ItEndsInTheMiddleOfAScene();
  return test::Finish("joined_video_tests");
}
