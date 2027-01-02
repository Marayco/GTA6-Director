#include "core/export_command.h"

#include <cmath>
#include <string>
#include <vector>

#include "check.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, e) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (e))

using namespace gta6d;

namespace {

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

ExportSource Source() {
  ExportSource source;
  source.film_fps = 60;
  source.film_speed = 1.0;
  source.film_length = 600;
  source.camera_keys = {30, 90, 270};
  source.picture_width = 1920;
  source.picture_height = 1030;
  return source;
}

// By default it is what it was: the
// camera's path, first key to last, at the film's rate and the picture's size.
void TheDefaultIsTheCamerasPath() {
  const ExportPlan plan = PlanExport(ExportSettings{}, Source());
  CHECK(plan.ok);
  CHECK_EQ(plan.first, 30);
  CHECK_EQ(plan.last, 270);
  CHECK_EQ(plan.fps, 60);
  CHECK_NEAR(plan.step, 1.0, 1e-9);
  CHECK_EQ(plan.frames, 241);
  CHECK_EQ(plan.width, 1920u);
  CHECK_EQ(plan.height, 1030u);
  CHECK_NEAR(plan.seconds, 241.0 / 60, 1e-9);
  CHECK(plan.estimate > 10);
  const std::string summary = ExportSummary(plan);
  CHECK(Has(summary, "1920 x 1030") && Has(summary, "60 fps") && Has(summary, "241 frames") && Has(summary, "to make"));
}

// Windows' H.264 encoders take 36,864 blocks of 16 x 16 at most; more is said before the film is played for its sound.
void AnMp4HasRoomForSoMuch() {
  const auto plan = [](int width, int height, ExportFormat format) {
    ExportSettings settings;
    settings.width = width;
    settings.height = height;
    settings.format = format;
    return PlanExport(settings, Source());
  };
  CHECK(plan(3840, 2160, ExportFormat::Mp4).ok);
  CHECK(plan(4096, 2304, ExportFormat::Mp4).ok);
  CHECK(plan(5120, 1440, ExportFormat::Mp4).ok);
  const ExportPlan large = plan(7680, 4320, ExportFormat::Mp4);
  CHECK(!large.ok && Has(large.problem, "4096 x 2304"));
  CHECK(!plan(5120, 2160, ExportFormat::Mp4).ok);
  CHECK(plan(7680, 4320, ExportFormat::PngSequence).ok);
  ExportSource wide = Source();
  wide.picture_width = 5120;
  wide.picture_height = 2880;
  CHECK(!PlanExport(ExportSettings{}, wide).ok);
}

void TheStretchIsChosen() {
  ExportSettings whole;
  whole.range = ExportRange::WholeFilm;
  ExportPlan plan = PlanExport(whole, Source());
  CHECK(plan.ok && plan.first == 0 && plan.last == 599 && plan.frames == 600);
  ExportSettings custom;
  custom.range = ExportRange::Custom;
  custom.in = 100;
  custom.out = 159;
  plan = PlanExport(custom, Source());
  CHECK(plan.ok && plan.first == 100 && plan.last == 159 && plan.frames == 60);
  custom.out = 9000;   // brought inside the film
  CHECK_EQ(PlanExport(custom, Source()).last, 599);
  custom.out = 100;    // nothing between: no video, and the reason in words
  plan = PlanExport(custom, Source());
  CHECK(!plan.ok && Has(plan.problem, "after"));
  ExportSource one = Source();
  one.camera_keys = {30};
  plan = PlanExport(ExportSettings{}, one);
  CHECK(!plan.ok && Has(plan.problem, "two keys"));
  CHECK(PlanExport(whole, one).ok);   // the whole film needs no keys
}

// A rate of its own: a 60 fps film made at 30 has a frame of the video every two of the film; at
// the film's speed 0.25, four times as many frames.
void TheRateAndTheSpeed() {
  ExportSettings thirty;
  thirty.fps = 30;
  ExportPlan plan = PlanExport(thirty, Source());
  CHECK(plan.ok && plan.fps == 30);
  CHECK_NEAR(plan.step, 2.0, 1e-9);
  CHECK_EQ(plan.frames, 121);
  CHECK_NEAR(plan.seconds, 121.0 / 30, 1e-9);
  ExportSource slow = Source();
  slow.film_speed = 0.25;
  plan = PlanExport(ExportSettings{}, slow);
  CHECK_NEAR(plan.step, 0.25, 1e-9);
  CHECK_EQ(plan.frames, 961);
  // The editor supplies a float. At a tenth of the speed the last camera key
  // lands on sample 2400 at 60 fps and 1200 at 30 fps, counting from zero.
  slow.film_speed = 0.1f;
  plan = PlanExport(ExportSettings{}, slow);
  CHECK_EQ(plan.frames, 2401);
  CHECK_NEAR(plan.first + (plan.frames - 1) * plan.step, plan.last, 1e-9);
  CHECK_EQ(PlanExport(thirty, slow).frames, 1201);
  slow.film_speed = 0.05f;
  CHECK_EQ(PlanExport(thirty, slow).frames, 2401);
  slow.film_speed = 0.10001f;   // a genuinely different speed still ends between samples
  CHECK_EQ(PlanExport(thirty, slow).frames, 1200);
  slow.camera_keys = {0, 1000000000};
  slow.film_length = 1000000001;
  CHECK(!PlanExport(thirty, slow).ok);   // too many output frames for the writer
  thirty.fps = 1000;   // brought into its range
  CHECK_EQ(PlanExport(thirty, Source()).fps, kExportFpsMost);
}

// A speed ramp makes the video longer or shorter than its stretch of the film: the plan counts the frames that are made.
void TheFramesOfASpeedRamp() {
  ExportSource source = Source();
  source.speed_keys = {SpeedKey{30, 1.0f}, SpeedKey{90, 0.1f}, SpeedKey{150, 0.1f}, SpeedKey{210, 1.0f}};
  ExportSettings settings;
  settings.game_audio = false;   // the film is played through for it once, however many pictures there are
  for (const int fps : {0, 30}) {
    for (const float speed : {1.0f, 0.5f}) {
      settings.fps = fps;
      source.film_speed = speed;
      const ExportPlan plan = PlanExport(settings, source);
      const auto made = BuildRampedFrames(30, 270, 60, plan.fps, speed, source.speed_keys);
      CHECK(plan.ok && plan.first == 30 && plan.last == 270);
      CHECK_EQ(plan.frames, static_cast<int>(made.size()));
      CHECK_NEAR(plan.seconds, static_cast<double>(made.size()) / plan.fps, 1e-9);
      ExportSource even = source;
      even.speed_keys.clear();
      const ExportPlan without = PlanExport(settings, even);
      CHECK(plan.frames > without.frames * 2);
      CHECK_NEAR(plan.estimate / without.estimate, static_cast<double>(plan.frames) / without.frames, 1e-9);
    }
  }
  settings.fps = 0;
  source.film_speed = 1.0;
  CHECK(Has(ExportSummary(PlanExport(settings, source)), std::to_string(PlanExport(settings, source).frames) + " frames"));
  source.speed_keys = {SpeedKey{0, 2.0f}};
  CHECK_EQ(PlanExport(settings, source).frames, 121);
}

// A size of its own, never larger than the picture, even for an MP4.
void TheSize() {
  uint32_t w = 0, h = 0;
  ExportSize(1920, 1030, 0, true, &w, &h);
  CHECK(w == 1920 && h == 1030);
  ExportSize(1921, 1031, 0, true, &w, &h);
  CHECK(w == 1920 && h == 1030);
  ExportSize(1921, 1031, 0, false, &w, &h);
  CHECK(w == 1921 && h == 1031);
  ExportSize(1920, 1080, 720, true, &w, &h);
  CHECK(w == 1280 && h == 720);
  ExportSize(1920, 1030, 720, true, &w, &h);
  CHECK(h == 720 && w % 2 == 0 && std::abs(static_cast<int>(w) - 1342) <= 1);
  ExportSize(1280, 720, 1080, true, &w, &h);   // never above the picture
  CHECK(w == 1280 && h == 720);
  ExportSettings small;
  small.height = 720;
  const ExportPlan plan = PlanExport(small, Source());
  CHECK(plan.height == 720 && plan.width % 2 == 0);
  ExportSource unknown = Source();
  unknown.picture_width = unknown.picture_height = 0;
  CHECK(PlanExport(small, unknown).ok && PlanExport(small, unknown).width == 0);
  CHECK(Has(ExportSummary(PlanExport(small, unknown)), "picture"));
}

void PresetsSetTheFileAndTheCare() {
  ExportSettings settings;
  settings.range = ExportRange::WholeFilm;
  settings.fps = 30;
  ApplyPreset(ExportPreset::Editing, &settings);
  CHECK(settings.format == ExportFormat::Png16Sequence);
  CHECK(settings.range == ExportRange::WholeFilm && settings.fps == 30);   // the stretch and rate stay
  ExportPreset seen = ExportPreset::Quick;
  CHECK(PresetOf(settings, &seen) && seen == ExportPreset::Editing);
  ApplyPreset(ExportPreset::Best, &settings);
  CHECK(settings.format == ExportFormat::Mp4 && settings.quality == ExportQuality::Best && settings.settle_ms > 75);
  CHECK(PresetOf(settings, &seen) && seen == ExportPreset::Best);
  ApplyPreset(ExportPreset::Quick, &settings);
  CHECK(PresetOf(settings, &seen) && seen == ExportPreset::Quick);
  // The default is Quick with the motion blur of the Look page.
  CHECK(!PresetOf(ExportSettings{}, &seen));
  ExportSettings begins;
  begins.samples = 1;
  begins.shutter = 0.0f;
  begins.from_look = false;
  CHECK(PresetOf(begins, &seen) && seen == ExportPreset::Quick);
  settings.quality = ExportQuality::Good;
  CHECK(!PresetOf(settings, &seen));
  CHECK_EQ(std::string(ExportPresetName(ExportPreset::Editing)), std::string("For editing"));
}

void OptionsByCommand() {
  ExportSettings settings;
  std::string error;
  CHECK(ApplyExportOption("preset", "editing", &settings, &error));
  CHECK(settings.format == ExportFormat::Png16Sequence);
  CHECK(ApplyExportOption("range", "custom", &settings, &error) && settings.range == ExportRange::Custom);
  CHECK(ApplyExportOption("in", "12", &settings, &error) && settings.in == 12);
  CHECK(ApplyExportOption("out", "48", &settings, &error) && settings.out == 48);
  CHECK(ApplyExportOption("fps", "24", &settings, &error) && settings.fps == 24);
  CHECK(ApplyExportOption("fps", "film", &settings, &error) && settings.fps == 0);
  CHECK(ApplyExportOption("height", "1080", &settings, &error) && settings.height == 1080);
  CHECK(ApplyExportOption("height", "picture", &settings, &error) && settings.height == 0);
  CHECK(ApplyExportOption("format", "mp4", &settings, &error) && settings.format == ExportFormat::Mp4);
  CHECK(ApplyExportOption("quality", "good", &settings, &error) && settings.quality == ExportQuality::Good);
  CHECK(ApplyExportOption("interface", "show", &settings, &error) && !settings.hide_interface);
  CHECK(ApplyExportOption("settle", "200", &settings, &error) && settings.settle_ms == 200);
  CHECK(!ApplyExportOption("fps", "0", &settings, &error) && !error.empty());
  CHECK(!ApplyExportOption("format", "bogus", &settings, &error));
  CHECK(!ApplyExportOption("colour", "red", &settings, &error) && Has(error, "colour"));
  CHECK(!ApplyExportOption("settle", "5", &settings, &error));
  CHECK_EQ(settings.settle_ms, 200);   // a wrong value leaves it as it was
}

void CommandFrameRanges() {
  auto source = Source();
  source.film_fps = 30;
  source.film_length = 1485;
  source.camera_keys = {0, 1484};
  size_t at = 0;
  std::string error;
  const auto parse = [&](const std::vector<std::string>& tokens) {
    ExportSettings settings;
    CHECK(ParseExportCommand(tokens, &at, &settings, &error));
    return settings;
  };
  const auto direct = parse({"video", "export", "in=30", "out=180", "fps=30", "height=720", "clip.mp4"});
  CHECK(at == 6 && direct.range == ExportRange::Custom);
  const auto plan = PlanExport(direct, source);
  CHECK(plan.ok && plan.first == 30 && plan.last == 180 && plan.frames == 151);
  const auto queued = parse({"queue", "add", "folder=clips", "out=180", "in=30", "Film A", "Film B"});
  CHECK(at == 5 && queued.folder == "clips" && queued.range == ExportRange::Custom);
  CHECK(PlanExport(queued, source).frames == 151);
  const auto whole = parse({"video", "export", "range=film", "in=30", "out=180"});
  CHECK(whole.range == ExportRange::WholeFilm);
  ExportSettings restored;
  ReadExportSettings(ExportSettingsValue(whole), &restored);
  CHECK(restored.range == ExportRange::WholeFilm && restored.in == 30 && restored.out == 180);
  CHECK(parse({"queue", "add", "out=180", "in=30", "range=camera"}).range == ExportRange::CameraKeys);
  CHECK(parse({"video", "export", "fps=30"}).range == ExportSettings{}.range);
  CHECK(parse({"queue", "add", "out=20"}).range == ExportRange::Custom);
  ExportSettings invalid;
  CHECK(!ParseExportCommand({"video", "export", "in=30"}, &at, &invalid, &error) && Has(error, "out="));
  CHECK(!ParseExportCommand({"queue", "add", "out=bad"}, &at, &invalid, &error));
}

void KeptInTheSettingsFile() {
  ExportSettings settings;
  settings.range = ExportRange::Custom;
  settings.in = 5;
  settings.out = 95;
  settings.fps = 24;
  settings.height = 1080;
  settings.format = ExportFormat::PngSequence;
  settings.quality = ExportQuality::Best;
  settings.hide_interface = false;
  settings.settle_ms = 300;
  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back.range == settings.range && back.in == 5 && back.out == 95 && back.fps == 24 && back.height == 1080);
  CHECK(back.format == settings.format && back.quality == settings.quality && !back.hide_interface && back.settle_ms == 300);
  // What it says wrongly stays as it was.
  json::Value wrong = json::Value::Object();
  wrong.Set("fps", json::Value::Number(-3));
  wrong.Set("format", json::Value::String("bogus"));
  wrong.Set("settle", json::Value::String("long"));
  ExportSettings kept = settings;
  ReadExportSettings(wrong, &kept);
  CHECK(kept.fps == 24 && kept.format == ExportFormat::PngSequence && kept.settle_ms == 300);
}

// Smaller, each pixel is the mean of what it covers in linear light: a fine pattern of black and
// white is a grey as bright as the pattern (188 of 255), not 128.
void AFrameMadeSmaller() {
  std::vector<uint8_t> checker(4 * 4 * 3);
  for (uint32_t y = 0; y < 4; ++y) {
    for (uint32_t x = 0; x < 4; ++x) {
      const uint8_t v = (x + y) % 2 ? 255 : 0;
      for (int c = 0; c < 3; ++c) checker[(y * 4 + x) * 3 + c] = v;
    }
  }
  std::vector<uint8_t> out;
  ShrinkRgb(checker.data(), 4, 4, 4, 2, 2, &out);
  CHECK_EQ(out.size(), size_t{2 * 2 * 3});
  for (const uint8_t v : out) CHECK(std::abs(static_cast<int>(v) - 188) <= 1);
  // One colour stays that colour, at a size that does not divide.
  std::vector<uint8_t> flat(5 * 3 * 3);
  for (size_t i = 0; i < flat.size(); i += 3) {
    flat[i] = 200;
    flat[i + 1] = 40;
    flat[i + 2] = 90;
  }
  ShrinkRgb(flat.data(), 5, 3, 5, 3, 2, &out);
  CHECK_EQ(out.size(), size_t{3 * 2 * 3});
  for (size_t i = 0; i < out.size(); i += 3) {
    CHECK(std::abs(out[i] - 200) <= 1 && std::abs(out[i + 1] - 40) <= 1 && std::abs(out[i + 2] - 90) <= 1);
  }
  // A row longer than the picture (the read frame's own stride) is read as wide as the picture.
  std::vector<uint8_t> wide(6 * 2 * 3, 255);
  for (uint32_t y = 0; y < 2; ++y) {
    for (int c = 0; c < 3; ++c) wide[(y * 6 + 4) * 3 + c] = wide[(y * 6 + 5) * 3 + c] = 0;   // past the width
  }
  ShrinkRgb(wide.data(), 4, 2, 6, 2, 1, &out);
  for (const uint8_t v : out) CHECK(v == 255);
}

// Every shade comes out as the whole calculation has it, on however many threads and without its powers: a picture of
// noise, tall enough to be shared among them, pixel by pixel.
void AFrameMadeSmallerIsTheSameToTheLastShade() {
  constexpr uint32_t kWide = 96, kHigh = 192, kNewWide = 64, kNewHigh = 128;   // 1.5 to one, as 1080 to 720
  std::vector<uint8_t> noise(kWide * kHigh * 3);
  uint32_t seed = 7;
  for (size_t i = 0; i < noise.size(); ++i) {
    seed = seed * 1664525u + 1013904223u;
    // A dark half: the steps between the shades are finest there.
    noise[i] = static_cast<uint8_t>((seed >> 24) >> (i / 3 % kWide < kWide / 2 ? 0 : 4));
  }
  const auto linear = [](uint8_t v) {
    const float c = v / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
  };
  std::vector<uint8_t> out;
  ShrinkRgb(noise.data(), kWide, kHigh, kWide, kNewWide, kNewHigh, &out);
  CHECK_EQ(out.size(), size_t{kNewWide * kNewHigh * 3});
  int off = 0;
  for (uint32_t y = 0; y < kNewHigh; ++y) {
    for (uint32_t x = 0; x < kNewWide; ++x) {
      for (uint32_t c = 0; c < 3; ++c) {
        // Two old pixels to a new one each way: a whole one and half of its neighbour.
        const uint32_t x0 = x * 3 / 2, y0 = y * 3 / 2;
        const double wx0 = x % 2 ? 0.5 : 1.0, wy0 = y % 2 ? 0.5 : 1.0;
        double sum = 0;
        for (uint32_t j = 0; j < 2; ++j) {
          for (uint32_t i = 0; i < 2; ++i) {
            sum += (i ? 1.5 - wx0 : wx0) * (j ? 1.5 - wy0 : wy0) * linear(noise[((y0 + j) * kWide + x0 + i) * 3 + c]);
          }
        }
        const double light = sum / 2.25;
        const double shade = light <= 0.0031308 ? light * 12.92 : 1.055 * std::pow(light, 1 / 2.4) - 0.055;
        // The last digits may fall either side of a step's very edge.
        const double exact = shade * 255;
        if (std::fabs(exact - std::floor(exact) - 0.5) > 1e-9 && std::lround(exact) != out[(y * kNewWide + x) * 3 + c]) ++off;
      }
    }
  }
  CHECK_EQ(off, 0);
}

// A
// video may be drawn at 1.5 or 2 times the picture's size (the game makes it smaller itself), and
// its frames written with every shade the game drew (16-bit PNG).
void TheBestIsDrawnLargerAndKeepsEveryShade() {
  ExportSettings settings;
  CHECK_NEAR(settings.supersample, 1.0, 1e-9);   // the default stays Quick
  ApplyPreset(ExportPreset::Best, &settings);
  CHECK_NEAR(settings.supersample, 2.0, 1e-9);
  CHECK(settings.format == ExportFormat::Mp4);
  ApplyPreset(ExportPreset::Editing, &settings);
  CHECK(settings.format == ExportFormat::Png16Sequence && settings.supersample == 2.0f);
  ExportPreset seen = ExportPreset::Quick;
  CHECK(PresetOf(settings, &seen) && seen == ExportPreset::Editing);
  settings.supersample = 1.0f;   // one's own
  CHECK(!PresetOf(settings, &seen));
  ApplyPreset(ExportPreset::Quick, &settings);
  CHECK_NEAR(settings.supersample, 1.0, 1e-9);

  std::string error;
  CHECK(ApplyExportOption("supersample", "1.5", &settings, &error) && settings.supersample == 1.5f);
  CHECK(ApplyExportOption("supersample", "2x", &settings, &error) && settings.supersample == 2.0f);
  CHECK(!ApplyExportOption("supersample", "4", &settings, &error) && settings.supersample == 2.0f);
  CHECK(ApplyExportOption("format", "png16", &settings, &error) && settings.format == ExportFormat::Png16Sequence);
  CHECK_EQ(std::string(ExportFormatName(ExportFormat::Png16Sequence)), std::string("png16"));

  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back == settings);
  json::Value wrong = json::Value::Object();
  wrong.Set("supersample", json::Value::Number(9));
  ExportSettings kept = settings;
  ReadExportSettings(wrong, &kept);
  CHECK(kept.supersample == 2.0f);

  // A 16-bit PNG frame need not be of even size; drawn larger, it takes longer to make.
  ExportSource odd = Source();
  odd.picture_width = 1921;
  odd.picture_height = 1031;
  ExportSettings deep;
  deep.format = ExportFormat::Png16Sequence;
  ExportPlan plan = PlanExport(deep, odd);
  CHECK(plan.ok && plan.width == 1921 && plan.height == 1031);
  const double plain = plan.estimate;
  deep.supersample = 2.0f;
  plan = PlanExport(deep, odd);
  CHECK(plan.estimate > plain * 2);
  CHECK(ExpectedPresentRate(1.0f) > ExpectedPresentRate(1.5f) && ExpectedPresentRate(1.5f) > ExpectedPresentRate(2.0f));
  CHECK_NEAR(NearestSupersample(1.4f), 1.5, 1e-9);
  CHECK_NEAR(NearestSupersample(0.2f), 1.0, 1e-9);
  CHECK_NEAR(NearestSupersample(9.0f), 2.0, 1e-9);
}

// The game's 10 bits a channel as 16: black is 0, white 65535, and each of the 1024 shades comes
// back exactly when narrowed again.
void TenBitsWidenedLoseNothing() {
  CHECK_EQ(Widen10(0), 0);
  CHECK_EQ(Widen10(1023), 65535);
  CHECK_EQ(Widen8(0), 0);
  CHECK_EQ(Widen8(255), 65535);
  CHECK_EQ(Widen8(128), 128 * 257);
  bool exact = true;
  uint16_t last = 0;
  for (uint32_t v = 0; v < 1024; ++v) {
    const uint16_t wide = Widen10(v);
    if ((wide * 1023u + 32767u) / 65535u != v) exact = false;
    if (v > 0 && wide <= last) exact = false;
    last = wide;
  }
  CHECK(exact);
  // To 8 bits: rounded, and a row longer than the picture is read as wide as the picture.
  const uint16_t rgb[] = {0, 65535, 257 * 77, 128, 129, 32896, 9, 9, 9};
  std::vector<uint8_t> narrow;
  NarrowRgb16(rgb, 2, 1, 3, &narrow);
  CHECK_EQ(narrow.size(), size_t{6});
  CHECK(narrow.size() == 6 && narrow[0] == 0 && narrow[1] == 255 && narrow[2] == 77 && narrow[3] == 0 && narrow[4] == 1 &&
        narrow[5] == 128);
}

// Made smaller at 16 bits, as at 8: in linear light, a fine pattern of black and white is a grey as
// bright as the pattern.
void ADeepFrameMadeSmaller() {
  std::vector<uint16_t> checker(4 * 4 * 3);
  for (uint32_t y = 0; y < 4; ++y) {
    for (uint32_t x = 0; x < 4; ++x) {
      const uint16_t v = (x + y) % 2 ? 65535 : 0;
      for (int c = 0; c < 3; ++c) checker[(y * 4 + x) * 3 + c] = v;
    }
  }
  std::vector<uint16_t> out;
  ShrinkRgb16(checker.data(), 4, 4, 4, 2, 2, &out);
  CHECK_EQ(out.size(), size_t{2 * 2 * 3});
  for (const uint16_t v : out) CHECK(std::abs(static_cast<int>(v) - 48195) <= 40);
  std::vector<uint16_t> flat(5 * 3 * 3);
  for (size_t i = 0; i < flat.size(); i += 3) {
    flat[i] = 51400;
    flat[i + 1] = 10280;
    flat[i + 2] = 23130;
  }
  ShrinkRgb16(flat.data(), 5, 3, 5, 3, 2, &out);
  for (size_t i = 0; i < out.size(); i += 3) {
    CHECK(std::abs(out[i] - 51400) <= 2 && std::abs(out[i + 1] - 10280) <= 2 && std::abs(out[i + 2] - 23130) <= 2);
  }
  std::vector<uint16_t> wide(6 * 2 * 3, 65535);
  for (uint32_t y = 0; y < 2; ++y) {
    for (int c = 0; c < 3; ++c) wide[(y * 6 + 4) * 3 + c] = wide[(y * 6 + 5) * 3 + c] = 0;   // past the width
  }
  ShrinkRgb16(wide.data(), 4, 2, 6, 2, 1, &out);
  for (const uint16_t v : out) CHECK(v == 65535);
}

// The band on the timeline's ruler: where the export goes from and to.
void TheBandOnTheTimeline() {
  ExportSettings settings;
  const ExportSource source = Source();
  // The camera's path: only while the window is open.
  CHECK(!BandOf(settings, PlanExport(settings, source), 600, false).shown);
  ExportBand band = BandOf(settings, PlanExport(settings, source), 600, true);
  CHECK(band.shown && band.ok && band.first == 30 && band.last == 270);
  // One's own stretch: always, and it follows the frames chosen.
  settings.range = ExportRange::Custom;
  settings.in = 100;
  settings.out = 400;
  band = BandOf(settings, PlanExport(settings, source), 600, false);
  CHECK(band.shown && band.ok && band.first == 100 && band.last == 400);
  settings.out = 450;
  CHECK(BandOf(settings, PlanExport(settings, source), 600, false).last == 450);
  // Past the film's end it stops at the last frame; backwards it is shown, not made.
  settings.out = 900;
  CHECK(BandOf(settings, PlanExport(settings, source), 600, false).last == 599);
  settings.in = 300;
  settings.out = 200;
  band = BandOf(settings, PlanExport(settings, source), 600, false);
  CHECK(band.shown && !band.ok && band.first == 300 && band.last == 300);
  // A camera path of one key makes nothing: no band.
  ExportSource one = source;
  one.camera_keys = {30};
  CHECK(!BandOf(ExportSettings{}, PlanExport(ExportSettings{}, one), 600, true).shown);
}

// An end of one's own stretch dragged past the other takes it along: with no frame between them the stretch is none.
void TheEndsOfOnesOwnStretch() {
  ExportSettings settings;
  settings.range = ExportRange::Custom;
  settings.in = 50;
  settings.out = 150;
  MoveCustomIn(&settings, 100, 599);
  CHECK(settings.in == 100 && settings.out == 150);
  MoveCustomIn(&settings, 150, 599);
  CHECK(settings.in == 150 && settings.out == 151);
  MoveCustomIn(&settings, 200, 599);
  CHECK(settings.in == 200 && settings.out == 201);
  MoveCustomOut(&settings, 300, 599);
  CHECK(settings.in == 200 && settings.out == 300);
  MoveCustomOut(&settings, 40, 599);
  CHECK(settings.in == 39 && settings.out == 40);
  // At the film's ends there is still room for the other.
  MoveCustomIn(&settings, 599, 599);
  CHECK(settings.in == 598 && settings.out == 599);
  MoveCustomOut(&settings, 0, 599);
  CHECK(settings.in == 0 && settings.out == 1);
  MoveCustomIn(&settings, 5, 0);   // a film of one frame
  CHECK(settings.in == 0 && settings.out == 1);
  CHECK(PlanExport(settings, Source()).ok);
}

// Where a saved file went, as its note says it (regression, 2026-12-08: a still saved by command in
// another folder was said to be "in Documents\GTA6 Director\Stills").
void TheNoteNamesTheFolderItWentTo() {
  const std::string stills = "C:\\Users\\someone\\Documents\\GTA6 Director\\Stills";
  const std::string shown = "Documents\\GTA6 Director\\Stills";
  CHECK_EQ(SavedWhere(stills + "\\Still 1.png", stills, shown), "in Documents\\GTA6 Director\\Stills");
  // Case and the kind of slash do not matter on Windows.
  CHECK_EQ(SavedWhere("c:/users/someone/documents/gta6 director/stills/Still 1.png", stills, shown),
           "in Documents\\GTA6 Director\\Stills");
  // Anywhere else: that folder, whole.
  CHECK_EQ(SavedWhere("D:\\Renders\\shot.png", stills, shown), "in D:\\Renders");
  // A folder in it: from the editor's own on.
  CHECK_EQ(SavedWhere(stills + "\\Shot 7\\Shot 7.mp4", stills, shown), "in Documents\\GTA6 Director\\Stills\\Shot 7");
  CHECK_EQ(SavedWhere(stills + " of mine\\shot.png", stills, shown), "in " + stills + " of mine");
  // A folder of frames is named as it is, wherever it lies.
  CHECK_EQ(SavedWhere("D:\\Renders\\frames", "C:\\Videos", "Documents\\GTA6 Director\\Videos"), "in D:\\Renders");
  // A bare name and an unknown home: nothing to say but the known folder's name.
  CHECK_EQ(SavedWhere("shot.png", stills, shown), "in Documents\\GTA6 Director\\Stills");
  CHECK_EQ(SavedWhere("D:\\Renders\\shot.png", "", shown), "in D:\\Renders");
}

// A full disk: the MP4's index is written last, so what there was of it opens nowhere, and its note said where to find it.
void AFailedVideoSaysWhatIsLeft() {
  const std::string why = "a frame could not be written (the disk is full)";
  CHECK_EQ(FailedVideoNote(false, 0, 600, why, "Night.mp4", false), "No video: " + why + ".");
  CHECK_EQ(FailedVideoNote(false, 40, 600, why, "Night.mp4", true),
           "The video stopped at frame 40 of 600: " + why + ". What was written is in Night.mp4.");
  CHECK_EQ(FailedVideoNote(false, 40, 600, why, "Night.mp4", false),
           "The video stopped at frame 40 of 600: " + why + ". The file would not play, so it was not kept.");
  // Pictures are whole each by itself, whatever became of the list beside them.
  CHECK_EQ(FailedVideoNote(true, 40, 600, why, "Night", false),
           "The frames stopped at frame 40 of 600: " + why + ". What was written is in Night.");
  CHECK_EQ(FailedVideoNote(false, 40, 600, why, "", true), "The video stopped at frame 40 of 600: " + why + ".");   // a queue's
}

// Its layers are one tick, off at first and all of them when it is on. They cost time that is told, and are kept with the
// person's settings, but not whom they cut out: those are of a film.
void ItsLayers() {
  ExportSettings settings;
  std::string error;
  ExportSource source;
  source.film_fps = 30;
  source.film_length = 300;
  source.camera_keys = {0, 299};
  source.picture_width = 1920;
  source.picture_height = 1080;
  const ExportPlan bare = PlanExport(settings, source);
  CHECK(bare.ok && bare.layers.empty() && ExportSummary(bare).find("with") == std::string::npos);
  CHECK(!settings.separate && !Separate(settings) && Fitted(settings) && VideoSamples(settings) == kFittedUsual);
  settings.separate = true;
  CHECK_EQ(PlanExport(settings, source).layers, "depth, green screen, matte, clean plate and overlays");
  settings = ExportSettings();

  CHECK(ApplyExportOption("layers", "depth", &settings, &error) && Sampled(settings) && VideoSamples(settings) == 8 && !Fitted(settings) && settings.samples == kSamplesFitted);
  const ExportPlan depth = PlanExport(settings, source);
  CHECK(ApplyExportOption("layers", "depth,matte", &settings, &error));
  const ExportPlan matte = PlanExport(settings, source);
  CHECK(ApplyExportOption("layers", "all", &settings, &error));
  const ExportPlan all = PlanExport(settings, source);
  CHECK(depth.ok && matte.ok && all.ok);
  CHECK(bare.estimate < depth.estimate && depth.estimate < matte.estimate && matte.estimate < all.estimate);
  CHECK_EQ(matte.layers, "depth and matte");
  CHECK(ExportSummary(matte).find(" frames, with depth and matte: about ") != std::string::npos);
  settings.samples = 16;
  CHECK(VideoSamples(settings) == 16);

  CHECK(ApplyExportOption("depth-far", "200", &settings, &error) && settings.layers.far_metres == 200);
  CHECK(ApplyExportOption("who", "3,7", &settings, &error) && settings.layers.who.size() == 2);
  const ExportSettings before = settings;
  for (const char* wrong : {"on", "", "depth,sky"}) CHECK(!ApplyExportOption("layers", wrong, &settings, &error) && settings == before);
  for (const char* wrong : {"0", "20000", "far"}) CHECK(!ApplyExportOption("depth-far", wrong, &settings, &error) && settings == before);
  CHECK(!ApplyExportOption("who", "x", &settings, &error) && settings == before);

  ExportSettings read;
  ReadExportSettings(ExportSettingsValue(settings), &read);
  CHECK(read.layers.who.empty() && read.layers.far_metres == 200 && read.layers.depth && read.layers.green && read.layers.matte && read.layers.clean);
  read.layers.who = settings.layers.who;
  CHECK(read.layers == settings.layers && read.separate);
  // Turned off, those chosen are there again the next time.
  CHECK(ApplyExportOption("layers", "depth,matte", &settings, &error) && ApplyExportOption("layers", "none", &settings, &error));
  CHECK(!Separate(settings) && !Separate(ExportSettings()) && PlanExport(settings, source).layers.empty());
  ExportSettings off;
  ReadExportSettings(ExportSettingsValue(settings), &off);
  CHECK(!off.separate && off.layers.depth && off.layers.matte && !off.layers.green && !off.layers.clean);
  CHECK(off != ExportSettings());

  // One or the other: through the real lens there are none, and those chosen stay chosen.
  CHECK(ApplyExportOption("layers", "depth,matte", &settings, &error) && ApplyExportOption("lens", "64", &settings, &error));
  CHECK(settings.separate && !Separate(settings) && VideoSamples(settings) == 64 && PlanExport(settings, source).layers.empty());
  ExportSource phone = source;
  phone.viewfinder = true;   // which is not taken through it
  CHECK_EQ(PlanExport(settings, phone).layers, "depth and matte");
  CHECK(ApplyExportOption("lens", "off", &settings, &error) && Separate(settings));

  // A choice kept from before an overlay could be a layer has them with the others; one made since is as it was made.
  json::Value kept;
  std::string bad;
  ExportSettings since;
  CHECK(json::Parse("{\"separate\":true,\"layers\":\"depth\"}", &kept, &bad));
  ReadExportSettings(kept, &since);
  CHECK(LayersText(since.layers) == "depth,overlays");
  CHECK(json::Parse("{\"separate\":true,\"layers\":\"depth\",\"overlay-layers\":false}", &kept, &bad));
  ReadExportSettings(kept, &since);
  CHECK(LayersText(since.layers) == "depth");

  // A video that waits from before there were layers.
  json::Value old;
  std::string why;
  CHECK(json::Parse("{\"format\":\"mp4\",\"depth\":true,\"matte\":false}", &old, &why));
  ExportSettings had;
  ReadExportSettings(old, &had);
  CHECK(Separate(had) && LayersText(had.layers) == "depth");
  CHECK(json::Parse("{\"depth\":true,\"matte\":true}", &old, &why));
  ReadExportSettings(old, &had);
  CHECK(Separate(had) && LayersText(had.layers) == "depth,clean");
  CHECK(json::Parse("{\"depth\":false,\"matte\":false}", &old, &why));
  ExportSettings none;
  ReadExportSettings(old, &none);
  CHECK(!none.separate && none == ExportSettings());
}

void SmallerAndLarger() {
  // Made larger, a flat picture stays flat.
  std::vector<uint8_t> small(2 * 2 * 3, 180);
  std::vector<uint8_t> up;
  ShrinkRgb(small.data(), 2, 2, 2, 4, 4, &up);
  CHECK_EQ(up.size(), size_t{4 * 4 * 3});
  for (const uint8_t v : up) CHECK(std::abs(static_cast<int>(v) - 180) <= 1);
}

// Each frame may be made of several of the game's, spread over a
// film camera's shutter.
void FramesOfSeveralAndMotionBlur() {
  ExportSettings settings;
  // The Look page's motion blur without being asked, each frame of as many as it needs; without any each is one of the game's.
  CHECK(settings.samples == kSamplesFitted && settings.from_look && settings.streaks);
  CHECK(!Sampled(WithLook(settings, 0)) && Fitted(WithLook(settings, 0.25f)) && WithLook(settings, 0.25f).shutter == 0.25f);
  ApplyPreset(ExportPreset::Quick, &settings);
  CHECK(settings.samples == 1 && settings.shutter == 0.0f && !settings.from_look && !Sampled(settings));   // Quick stays one frame
  CHECK(!Sampled(WithLook(settings, 1)));   // whatever Look says
  ApplyPreset(ExportPreset::Best, &settings);
  CHECK(Fitted(settings) && settings.shutter == 0.5f && Sampled(settings));
  ExportPreset seen = ExportPreset::Quick;
  CHECK(PresetOf(settings, &seen) && seen == ExportPreset::Best);
  settings.shutter = 0.0f;   // one's own
  CHECK(!PresetOf(settings, &seen));
  CHECK(!Sampled(settings));   // without a shutter there is nothing to fit them to
  ApplyPreset(ExportPreset::Editing, &settings);
  CHECK(Fitted(settings) && settings.shutter == 0.5f);
  ApplyPreset(ExportPreset::Quick, &settings);
  CHECK(!Sampled(settings));

  std::string error;
  CHECK(ApplyExportOption("samples", "16", &settings, &error) && settings.samples == 16);
  CHECK(!ApplyExportOption("samples", "33", &settings, &error) && settings.samples == 16);
  CHECK(!ApplyExportOption("samples", "0", &settings, &error) && settings.samples == 16);
  CHECK(ApplyExportOption("blur", "180", &settings, &error) && settings.shutter == 0.5f);
  CHECK(DegreesOfShutter(settings.shutter) == 180 && !settings.from_look && WithLook(settings, 1).shutter == 0.5f);
  CHECK(ApplyExportOption("blur", "look", &settings, &error) && settings.from_look && WithLook(settings, 1).shutter == 1.0f);
  {
    ExportSettings looks;
    ReadExportSettings(ExportSettingsValue(settings), &looks);
    CHECK(looks.from_look && looks == settings);
    looks.from_look = false;
    ReadExportSettings(ExportSettingsValue(settings), &looks);
    CHECK(looks.from_look);
  }
  // The most a shot asks for of it: its keys stand in for the page's own value.
  CHECK(MostLookBlur(0.4f, {}) == 0.4f && MostLookBlur(3.0f, {}) == 1.0f);
  {
    std::vector<LookKey> keys;
    SetLookKey(&keys, 0, 0.0f);
    SetLookKey(&keys, 50, 30.0f);
    CHECK_NEAR(MostLookBlur(0.9f, keys), 0.3, 1e-6);
  }
  CHECK(ApplyExportOption("blur", "off", &settings, &error) && settings.shutter == 0.0f);
  CHECK(ApplyExportOption("blur", "360", &settings, &error) && settings.shutter == 1.0f);
  CHECK(!ApplyExportOption("blur", "400", &settings, &error) && settings.shutter == 1.0f);
  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back == settings);
  CHECK(ApplyExportOption("samples", "auto", &settings, &error) && Fitted(settings));
  CHECK(ApplyExportOption("streaks", "off", &settings, &error) && !settings.streaks && !ApplyExportOption("streaks", "far", &settings, &error));
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back == settings && Fitted(back) && !back.streaks);
  // One of the game's frames alone has no blur, whatever the shutter; through a real lens there are as many as its points; with layers
  // each frame has the same number.
  CHECK(ApplyExportOption("samples", "1", &settings, &error) && !Blurred(settings) && !Sampled(settings));
  settings = ExportSettings();
  settings.lens = 64;
  CHECK(Blurred(settings) && !Fitted(settings) && VideoSamples(settings) == 64);
  settings.lens = 0;
  settings.separate = true;
  CHECK(Blurred(settings) && !Fitted(settings) && VideoSamples(settings) == 8);

  // The editor's settings from before: what nobody had chosen is the new default, what somebody chose stays.
  const auto taken_up = [](int samples, int blur, bool newer) {
    json::Value kept_before = json::Value::Object();
    kept_before.Set("samples", json::Value::Number(samples));
    kept_before.Set("blur", json::Value::Number(blur));
    if (newer) kept_before.Set("streaks", json::Value::Bool(true));
    ExportSettings out;
    ReadExportSettings(kept_before, &out);
    TakeUpTheBlur(kept_before, &out);
    return out;
  };
  CHECK(taken_up(1, 0, false).from_look && taken_up(1, 0, false).samples == kSamplesFitted);
  CHECK(Fitted(taken_up(8, 180, false)) && !taken_up(8, 180, false).from_look && taken_up(8, 180, false).shutter == 0.5f);
  CHECK(taken_up(16, 180, false).samples == 16 && taken_up(4, 90, false).shutter == 0.25f && taken_up(8, 0, false).shutter == 0.0f);
  CHECK(!Sampled(taken_up(1, 0, true)));   // put off since

  // Fast wheels now blur naturally through the main motion blur pipeline when enabled, with no separate wheel-only toggle.
  // Legacy wheels=on/off options remain accepted as no-ops for backward compatibility with older scripts and settings.
  ExportSettings quick;
  ApplyPreset(ExportPreset::Quick, &quick);
  CHECK(!OpensForWheels(quick) && !Sampled(quick));
  CHECK(ApplyExportOption("wheels", "off", &quick, &error) && !OpensForWheels(quick));
  CHECK(ApplyExportOption("wheels", "on", &quick, &error) && !OpensForWheels(quick));
  CHECK(!ApplyExportOption("wheels", "some", &quick, &error));
  // Three unified motion blur controls: On/Off (blur=on|off), Intensity (blur-intensity=0..100), Quality (blur-quality=low..maximum).
  CHECK(ApplyExportOption("blur", "on", &quick, &error) && quick.shutter == 0.5f && !quick.from_look && Fitted(quick));
  CHECK(ApplyExportOption("blur-intensity", "75", &quick, &error) && std::fabs(quick.shutter - 0.75f) < 1e-5f);
  CHECK(!ApplyExportOption("blur-intensity", "120", &quick, &error));
  CHECK(ApplyExportOption("blur-quality", "low", &quick, &error) && quick.blur_quality == MotionBlurQuality::Low);
  CHECK(ApplyExportOption("blur-quality", "medium", &quick, &error) && quick.blur_quality == MotionBlurQuality::Medium);
  CHECK(ApplyExportOption("blur-quality", "high", &quick, &error) && quick.blur_quality == MotionBlurQuality::High);
  CHECK(ApplyExportOption("blur-quality", "maximum", &quick, &error) && quick.blur_quality == MotionBlurQuality::Maximum);
  CHECK(!ApplyExportOption("blur-quality", "ultra", &quick, &error));
  {
    ExportSettings kept;
    ReadExportSettings(ExportSettingsValue(quick), &kept);
    CHECK(kept == quick && kept.blur_quality == MotionBlurQuality::Maximum);
  }
  // Quality scales estimated temporal sampling accuracy cleanly from Low -> Medium -> High -> Maximum.
  {
    ExportSource src = Source();
    src.drives = true;
    ExportSettings lo = quick;
    lo.blur_quality = MotionBlurQuality::Low;
    ExportSettings med = quick;
    med.blur_quality = MotionBlurQuality::Medium;
    ExportSettings hi = quick;
    hi.blur_quality = MotionBlurQuality::High;
    ExportSettings mx = quick;
    mx.blur_quality = MotionBlurQuality::Maximum;
    CHECK(VideoSamples(lo, true) < VideoSamples(med, true));
    CHECK(VideoSamples(med, true) < VideoSamples(hi, true));
    CHECK(VideoSamples(hi, true) < VideoSamples(mx, true));
    CHECK(PlanExport(lo, src).estimate < PlanExport(mx, src).estimate);
  }
  // A frame of several takes longer: about as long again for each sample.
  {
    ExportSource timed;
    timed.film_fps = 30;
    timed.film_length = 300;
    timed.camera_keys = {0, 299};
    ExportSettings plain;
    ApplyPreset(ExportPreset::Quick, &plain);
    ExportSettings fine = plain;
    fine.samples = 8;
    fine.shutter = 0.5f;
    const ExportPlan a = PlanExport(plain, timed), b = PlanExport(fine, timed);
    CHECK(a.ok && b.ok && a.frames == b.frames);
    CHECK(b.estimate > a.estimate * 4);
    CHECK(PlanExport(ExportSettings(), timed).estimate == a.estimate);   // Look has none
    timed.look_blur = 0.5f;
    const double calm = PlanExport(ExportSettings(), timed).estimate;
    timed.drives = true;
    CHECK(calm > a.estimate && calm < b.estimate && PlanExport(ExportSettings(), timed).estimate > calm * 1.5);
  }
}

}  // namespace

void DeliveryDimensionsAndRate() {
  ExportSettings settings;
  settings.width = 3840;
  settings.height = 2160;
  settings.fps = 120;
  settings.folder = "D:\\Video Exports";
  auto plan = PlanExport(settings, Source());
  CHECK(plan.ok && plan.width == 3840 && plan.height == 2160);
  CHECK(plan.fps == 120 && plan.frames == 481);
  ExportSettings restored;
  ReadExportSettings(ExportSettingsValue(settings), &restored);
  CHECK(restored == settings);
  settings.width = 1919;
  CHECK(!PlanExport(settings, Source()).ok);
  settings.width = 1080;
  settings.height = 1920;
  settings.fps = 97;
  plan = PlanExport(settings, Source());
  CHECK(plan.ok && plan.width == 1080 && plan.height == 1920 && plan.fps == 97);
  std::vector<uint8_t> input(4 * 2 * 3, 0), out;
  for (int i : {1, 2, 5, 6}) for (int c = 0; c < 3; ++c) input[i*3+c] = 255;
  ShrinkRgb(input.data(), 4, 2, 4, 2, 2, &out);
  for (auto v : out) CHECK(v == 255);
}

void NoLensBehindAViewfinder() {
  ExportSource source = Source();
  ExportSettings settings;
  settings.lens = 64;
  CHECK(PlanExport(settings, source).lens);
  source.viewfinder = true;
  CHECK(!PlanExport(settings, source).lens);
}

void VerticalPhoneVideo() {
  ExportSource source = Source();
  source.portrait = true;
  ExportSettings settings;
  ExportPlan plan = PlanExport(settings, source);
  CHECK(plan.ok && plan.width == 1080 && plan.height == 1920);
  for (int height : kExportHeights) {
    settings.height = height;
    settings.width = height * 16 / 9;
    const auto saved = settings;
    plan = PlanExport(settings, source);
    CHECK(plan.ok && plan.width == static_cast<unsigned>(height) && plan.height == plan.width * 16 / 9);
    CHECK(settings == saved);
    const auto wide = PlanExport(settings, Source());
    CHECK(wide.ok && wide.width == plan.height && wide.height == plan.width);
  }
  settings.width = 1080;
  settings.height = 1920;
  CHECK(PlanExport(settings, source).width == 1080);
  settings.height = 1080;
  CHECK(!PlanExport(settings, source).ok);
  settings.width = 0;
  settings.height = 720;
  plan = PlanExport(settings, source);
  CHECK(plan.ok && plan.width == 720 && plan.height == 1280);
  // Only the nine middle columns of a 25 x 16 image should be kept.
  std::vector<uint8_t> input(25 * 16 * 3, 0), output;
  for (int row = 0; row < 16; ++row) {
    for (int col = 8; col < 17; ++col) input[(row * 25 + col) * 3] = 255;
  }
  ShrinkRgb(input.data(), 25, 16, 25, 9, 16, &output);
  CHECK(output.size() == 9 * 16 * 3);
  for (size_t i = 0; i < output.size(); i += 3) CHECK(output[i] == 255);
}

// Through a real lens: its frames stand in for the samples, no preset is lit, and the note says so.
void ThroughARealLens() {
  ExportSettings settings;
  std::string error;
  CHECK(settings.lens == 0 && Fitted(settings));
  CHECK(ApplyExportOption("lens", "64", &settings, &error) && settings.lens == 64);
  CHECK(Sampled(settings) && VideoSamples(settings) == 64);
  ExportPreset preset;
  CHECK(!PresetOf(settings, &preset));
  CHECK(!ApplyExportOption("lens", "5", &settings, &error) && Has(error, "32 to 256") && settings.lens == 64);
  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back.lens == 64);
  const ExportPlan plan = PlanExport(settings, Source());
  CHECK(plan.lens && Has(ExportSummary(plan), "through a real lens"));
  ExportSource slow = Source();
  slow.rate = 12.0;
  CHECK(PlanExport(settings, slow).estimate > plan.estimate * 2);
  ApplyPreset(ExportPreset::Best, &settings);
  CHECK(settings.lens == 0 && !PlanExport(settings, Source()).lens);
}

// The sound of a stretch alone: one file, as long as the video of it is, of no size and with no layers, and made in about
// the time the film plays.
void TheSoundAlone() {
  ExportSettings settings;
  std::string error;
  CHECK(ExportEnd(settings) == std::string(".mp4") && TakesSound(settings) && !InFrames(settings));
  settings.game_audio = false;
  CHECK(!TakesSound(settings));
  settings.separate = true;
  CHECK(ApplyExportOption("format", "png", &settings, &error) && InFrames(settings) && ExportEnd(settings) == std::string() && Separate(settings));
  CHECK(ApplyExportOption("format", "wav", &settings, &error) && settings.format == ExportFormat::Sound);
  CHECK(ExportEnd(settings) == std::string(".wav") && TakesSound(settings) && !InFrames(settings) && !Separate(settings));
  CHECK(!ApplyExportOption("format", "mp3", &settings, &error) && Has(error, "wav"));
  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back.format == ExportFormat::Sound);
  ExportSource source = Source();
  source.picture_width = source.picture_height = 0;
  settings.width = 9999;   // of no matter
  for (const float speed : {1.0f, 0.25f}) {
    source.film_speed = speed;
    const ExportPlan sound = PlanExport(settings, source);
    const ExportPlan video = PlanExport(ExportSettings{}, source);
    CHECK(sound.ok && sound.sound && !video.sound && sound.frames == video.frames && sound.seconds == video.seconds);
    CHECK_NEAR(sound.estimate, 5.0, 1e-9);   // 240 frames at 60
    CHECK(Has(ExportSummary(sound), "sound alone") && !Has(ExportSummary(sound), "frames"));
    ExportSettings without;
    without.game_audio = false;
    CHECK_NEAR(video.estimate - PlanExport(without, source).estimate, 5.0, 1e-9);
  }
}

void AdditionalExportFormats() {
  ExportSettings settings;
  std::string error;
  CHECK(ApplyExportOption("format", "h265", &settings, &error) && settings.format == ExportFormat::HevcMp4);
  CHECK_EQ(std::string(ExportEnd(settings)), std::string(".mp4"));
  CHECK_EQ(std::string(ExportFormatName(settings.format)), std::string("h265"));
  CHECK(IsVideoFile(settings) && HasVideoQuality(settings) && SupportsAudio(settings) && !IsDeepFormat(settings));
  // H.265 / ProRes / VP9 allow 8K (unlike H.264 9.4 MP cap).
  ExportSettings big = settings;
  big.width = 7680;
  big.height = 4320;
  CHECK(PlanExport(big, Source()).ok);

  CHECK(ApplyExportOption("format", "prores", &settings, &error) && settings.format == ExportFormat::ProRes422HQ);
  CHECK_EQ(std::string(ExportEnd(settings)), std::string(".mov"));
  CHECK_EQ(std::string(ExportFormatName(settings.format)), std::string("prores"));
  CHECK(IsVideoFile(settings) && IsDeepFormat(settings) && HasVideoQuality(settings) && SupportsAudio(settings));
  big.format = ExportFormat::ProRes422HQ;
  CHECK(PlanExport(big, Source()).ok);

  CHECK(ApplyExportOption("format", "webm", &settings, &error) && settings.format == ExportFormat::Vp9WebM);
  CHECK_EQ(std::string(ExportEnd(settings)), std::string(".webm"));
  CHECK_EQ(std::string(ExportFormatName(settings.format)), std::string("webm"));
  CHECK(IsVideoFile(settings) && !IsDeepFormat(settings) && HasVideoQuality(settings) && SupportsAudio(settings));

  CHECK(ApplyExportOption("format", "gif", &settings, &error) && settings.format == ExportFormat::Gif);
  CHECK_EQ(std::string(ExportEnd(settings)), std::string(".gif"));
  CHECK_EQ(std::string(ExportFormatName(settings.format)), std::string("gif"));
  CHECK(IsVideoFile(settings) && !IsDeepFormat(settings) && !HasVideoQuality(settings) && !SupportsAudio(settings));
  settings.game_audio = true;
  CHECK(!TakesSound(settings));
  CHECK(ApplyExportOption("gif-dither", "floyd", &settings, &error) && settings.gif_dither == GifDither::FloydSteinberg);
  CHECK(ApplyExportOption("gif-dither", "bayer", &settings, &error) && settings.gif_dither == GifDither::Bayer);
  CHECK(ApplyExportOption("gif-dither", "none", &settings, &error) && settings.gif_dither == GifDither::None);
  CHECK(ApplyExportOption("gif-dither", "sierra", &settings, &error) && settings.gif_dither == GifDither::Sierra2);
  CHECK(!ApplyExportOption("gif-dither", "bogus", &settings, &error));

  // Odd dimensions allowed for GIF, refused for YUV codecs.
  ExportSettings odd_gif = settings;
  odd_gif.width = 321;
  odd_gif.height = 181;
  CHECK(PlanExport(odd_gif, Source()).ok);
  ExportSettings odd_prores = odd_gif;
  odd_prores.format = ExportFormat::ProRes422HQ;
  CHECK(!PlanExport(odd_prores, Source()).ok);

  // Settings JSON roundtrip for new formats + gif-dither.
  settings.format = ExportFormat::Gif;
  settings.gif_dither = GifDither::FloydSteinberg;
  ExportSettings back;
  ReadExportSettings(ExportSettingsValue(settings), &back);
  CHECK(back.format == ExportFormat::Gif && back.gif_dither == GifDither::FloydSteinberg);

  // Backward compatibility: default MP4 settings do not emit gif-dither.
  ExportSettings plain;
  CHECK(ExportSettingsValue(plain).Find("gif-dither") == nullptr);
}

int main() {
  AdditionalExportFormats();
  TheSoundAlone();
  ThroughARealLens();
  NoLensBehindAViewfinder();
  VerticalPhoneVideo();
  DeliveryDimensionsAndRate();
  FramesOfSeveralAndMotionBlur();
  TheNoteNamesTheFolderItWentTo();
  AFailedVideoSaysWhatIsLeft();
  TheBandOnTheTimeline();
  TheEndsOfOnesOwnStretch();
  TheDefaultIsTheCamerasPath();
  TheStretchIsChosen();
  AnMp4HasRoomForSoMuch();
  TheRateAndTheSpeed();
  TheFramesOfASpeedRamp();
  TheSize();
  PresetsSetTheFileAndTheCare();
  OptionsByCommand();
  CommandFrameRanges();
  KeptInTheSettingsFile();
  AFrameMadeSmaller();
  AFrameMadeSmallerIsTheSameToTheLastShade();
  TheBestIsDrawnLargerAndKeepsEveryShade();
  TenBitsWidenedLoseNothing();
  ADeepFrameMadeSmaller();
  ItsLayers();
  SmallerAndLarger();
  return test::Finish("export_settings_tests");
}
