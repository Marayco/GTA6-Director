#include "core/export_settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

#include "core/over_rows.h"
#include "core/real_lens.h"
#include "core/still_settings.h"

namespace gta6d {

namespace {

struct PresetValues {
  ExportFormat format;
  ExportQuality quality;
  int settle_ms;
  float supersample;
  int samples;
  float shutter;
};

// Best and For editing are drawn at twice the size; For editing keeps every shade the game drew. Both have a film camera's
// motion blur, each frame made of as many of the game's as it asks for.
PresetValues ValuesOf(ExportPreset preset) {
  switch (preset) {
    case ExportPreset::Best:
      return {ExportFormat::Mp4, ExportQuality::Best, 150, 2.0f, kSamplesFitted, 0.5f};
    case ExportPreset::Editing:
      return {ExportFormat::Png16Sequence, ExportQuality::Best, 150, 2.0f, kSamplesFitted, 0.5f};
    case ExportPreset::Quick:
    default:
      return {ExportFormat::Mp4, ExportQuality::High, 75, 1.0f, 1, 0.0f};
  }
}

bool ParseInt(std::string_view text, int* out) {
  if (text.empty()) return false;
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size()) return false;
  *out = value;
  return true;
}

std::string Duration(double seconds) {
  char text[48];
  if (seconds < 90) {
    std::snprintf(text, sizeof(text), "%.0f s", std::max(1.0, std::round(seconds)));
  } else {
    std::snprintf(text, sizeof(text), "%.0f min", std::round(seconds / 60));
  }
  return text;
}

float ToLinear(uint8_t v) {
  const float c = v / 255.0f;
  return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

uint8_t FromLinear(double c) {
  c = std::clamp(c, 0.0, 1.0);
  const double s = c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055;
  return static_cast<uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255));
}

// FromLinear without a power for each colour: a picture's six million of them took most of the 0.2 s it took to make one
// frame of a video smaller (2026-12-22). `from[k]` is the least light that is written as k, found with FromLinear itself, so
// what comes out is the same; `guess[i]` what the light i / kGuesses is written as, from where it is a step or two.
struct LightSteps {
  static constexpr int kGuesses = 4096;
  double from[257] = {};
  uint8_t guess[kGuesses + 1] = {};
  LightSteps() {
    from[256] = std::numeric_limits<double>::infinity();
    for (int k = 1; k < 256; ++k) {
      double low = 0, high = 1;
      for (int i = 0; i < 60; ++i) {
        const double middle = (low + high) / 2;
        (FromLinear(middle) >= k ? high : low) = middle;
      }
      from[k] = high;
    }
    for (int i = 0; i <= kGuesses; ++i) guess[i] = FromLinear(static_cast<double>(i) / kGuesses);
  }
  uint8_t Of(double light) const {
    if (!(light > 0)) return 0;
    if (light >= 1) return 255;
    int k = guess[static_cast<int>(light * kGuesses)];
    while (light >= from[k + 1]) ++k;
    return static_cast<uint8_t>(k);
  }
};

const float* LinearTable8() {
  static const std::array<float, 256> table = [] {
    std::array<float, 256> out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = ToLinear(static_cast<uint8_t>(i));
    return out;
  }();
  return table.data();
}

// Contiguous pre-normalized filter spans: two allocations instead of W + H heap vectors, and no per-pixel divisions.
struct FlatCover {
  uint32_t first = 0;
  uint32_t offset = 0;
  uint32_t count = 0;
};

struct FlatCovers {
  std::vector<FlatCover> spans;
  std::vector<float> weights;
};

FlatCovers BuildFlatCovers(uint32_t from, uint32_t to, double scale) {
  FlatCovers out;
  out.spans.resize(to);
  const size_t approx = scale < 1.0 ? static_cast<size_t>(to) * 2
                                    : static_cast<size_t>(to) * (static_cast<size_t>(std::ceil(scale)) + 2);
  out.weights.reserve(approx);
  const double offset = std::max(0.0, (from - to * scale) * 0.5);
  for (uint32_t o = 0; o < to; ++o) {
    const double a = offset + o * scale, b = offset + (o + 1) * scale;
    FlatCover& span = out.spans[o];
    span.offset = static_cast<uint32_t>(out.weights.size());
    if (scale < 1.0) {
      const double p = std::clamp((a + b - 1.0) * 0.5, 0.0, static_cast<double>(from - 1));
      span.first = static_cast<uint32_t>(p);
      const double t = p - span.first;
      out.weights.push_back(static_cast<float>(1.0 - t));
      if (t > 0.0 && span.first + 1u < from) out.weights.push_back(static_cast<float>(t));
      span.count = static_cast<uint32_t>(out.weights.size()) - span.offset;
      continue;
    }
    span.first = static_cast<uint32_t>(std::floor(a));
    double total = 0.0;
    for (uint32_t i = span.first; i < from && i < b; ++i) {
      total += std::max(0.0, std::min<double>(i + 1, b) - std::max<double>(i, a));
    }
    if (total > 0.0) {
      const double inv = 1.0 / total;
      for (uint32_t i = span.first; i < from && i < b; ++i) {
        const double w = std::max(0.0, std::min<double>(i + 1, b) - std::max<double>(i, a));
        out.weights.push_back(static_cast<float>(w * inv));
      }
    }
    span.count = static_cast<uint32_t>(out.weights.size()) - span.offset;
  }
  return out;
}

}  // namespace

std::vector<Cover> Covers(uint32_t from, uint32_t to, double scale) {
  std::vector<Cover> covers(to);
  const double offset = std::max(0.0, (from - to * scale) * 0.5);
  for (uint32_t o = 0; o < to; ++o) {
    const double a = offset + o * scale, b = offset + (o + 1) * scale;
    if (scale < 1.0) {
      const double p = std::clamp((a + b - 1.0) * 0.5, 0.0, double(from - 1));
      Cover& c = covers[o];
      c.first = static_cast<uint32_t>(p);
      const double t = p - c.first;
      c.weights.push_back(1.0 - t);
      if (t > 0) c.weights.push_back(t);
      continue;
    }
    Cover& cover = covers[o];
    cover.first = static_cast<uint32_t>(std::floor(a));
    for (uint32_t i = cover.first; i < from && i < b; ++i) {
      const double w = std::min<double>(i + 1, b) - std::max<double>(i, a);
      cover.weights.push_back(std::max(0.0, w));
    }
  }
  return covers;
}

float NearestSupersample(float value) {
  if (!std::isfinite(value)) return 1.0f;
  float best = kSupersamples[0];
  for (const float choice : kSupersamples) {
    if (std::fabs(choice - value) < std::fabs(best - value)) best = choice;
  }
  return best;
}

bool ParseSupersample(std::string_view text, float* out) {
  if (!text.empty() && (text.back() == 'x' || text.back() == 'X')) text.remove_suffix(1);
  if (text.empty() || text.size() > 8) return false;
  const std::string copy(text);
  char* end = nullptr;
  const double value = std::strtod(copy.c_str(), &end);
  if (end != copy.c_str() + copy.size() || !std::isfinite(value)) return false;
  for (const float choice : kSupersamples) {
    if (std::fabs(choice - value) < 0.01) {
      *out = choice;
      return true;
    }
  }
  return false;
}

double ExpectedPresentRate(float supersample) {
  // Measured (see the header), joined by straight lines between.
  const float s = std::clamp(supersample, 1.0f, 2.0f);
  if (s <= 1.5f) return 30.0 + (s - 1.0f) / 0.5f * (11.0 - 30.0);
  return 11.0 + (s - 1.5f) / 0.5f * (5.0 - 11.0);
}

double SlowerRate(double expected, double now) { return now > 0 ? std::clamp(now, 2.0, expected) : expected; }
double ReadingSeconds(double rate) { return std::max(0.05, 1.5 / rate); }

void ApplyPreset(ExportPreset preset, ExportSettings* settings) {
  const PresetValues values = ValuesOf(preset);
  settings->format = values.format;
  settings->quality = values.quality;
  settings->settle_ms = values.settle_ms;
  settings->supersample = values.supersample;
  settings->samples = values.samples;
  settings->shutter = values.shutter;
  settings->blur_quality = MotionBlurQuality::High;
  settings->from_look = false;
  settings->wheels = false;
  settings->lens = 0;
  settings->hide_interface = true;
}

void MoveCustomIn(ExportSettings* settings, int frame, int last) {
  last = std::max(1, last);
  settings->in = std::clamp(frame, 0, last - 1);
  settings->out = std::clamp(settings->out, settings->in + 1, last);
}

void MoveCustomOut(ExportSettings* settings, int frame, int last) {
  settings->out = std::clamp(frame, 1, std::max(1, last));
  settings->in = std::clamp(settings->in, 0, settings->out - 1);
}

bool PresetOf(const ExportSettings& settings, ExportPreset* out) {
  for (const ExportPreset preset : {ExportPreset::Quick, ExportPreset::Best, ExportPreset::Editing}) {
    const PresetValues values = ValuesOf(preset);
    if (settings.format == values.format && settings.quality == values.quality &&
        settings.settle_ms == values.settle_ms && settings.supersample == values.supersample &&
        settings.samples == values.samples && settings.shutter == values.shutter &&
        settings.blur_quality == MotionBlurQuality::High && !settings.from_look && settings.lens == 0 && settings.hide_interface) {
      *out = preset;
      return true;
    }
  }
  return false;
}

const char* ExportPresetName(ExportPreset preset) {
  switch (preset) {
    case ExportPreset::Best:
      return "Best";
    case ExportPreset::Editing:
      return "For editing";
    default:
      return "Quick";
  }
}

const char* ExportRangeName(ExportRange range) {
  switch (range) {
    case ExportRange::WholeFilm:
      return "film";
    case ExportRange::Custom:
      return "custom";
    default:
      return "camera";
  }
}

const char* ExportFormatName(ExportFormat format) {
  switch (format) {
    case ExportFormat::PngSequence:
      return "png";
    case ExportFormat::Png16Sequence:
      return "png16";
    case ExportFormat::Sound:
      return "wav";
    case ExportFormat::HevcMp4:
      return "h265";
    case ExportFormat::ProRes422HQ:
      return "prores";
    case ExportFormat::Vp9WebM:
      return "webm";
    case ExportFormat::Gif:
      return "gif";
    default:
      return "mp4";
  }
}

const char* ExportFormatLabel(ExportFormat format) {
  switch (format) {
    case ExportFormat::PngSequence:
      return "PNG frames";
    case ExportFormat::Png16Sequence:
      return "PNG 16-bit";
    case ExportFormat::Sound:
      return "Sound (WAV)";
    case ExportFormat::HevcMp4:
      return "H.265 MP4";
    case ExportFormat::ProRes422HQ:
      return "ProRes 422 HQ";
    case ExportFormat::Vp9WebM:
      return "VP9 WebM";
    case ExportFormat::Gif:
      return "GIF";
    default:
      return "H.264 MP4";
  }
}

const char* GifDitherName(GifDither dither) {
  switch (dither) {
    case GifDither::FloydSteinberg:
      return "floyd";
    case GifDither::Bayer:
      return "bayer";
    case GifDither::None:
      return "none";
    default:
      return "sierra";
  }
}

const char* ExportQualityName(ExportQuality quality) {
  switch (quality) {
    case ExportQuality::Good:
      return "good";
    case ExportQuality::Best:
      return "best";
    default:
      return "high";
  }
}

void ExportSize(uint32_t width, uint32_t height, int height_wanted, bool even, uint32_t* out_width,
                uint32_t* out_height) {
  uint32_t w = width, h = height;
  if (width && height && height_wanted > 0 && static_cast<uint32_t>(height_wanted) < height) {
    h = static_cast<uint32_t>(height_wanted);
    w = static_cast<uint32_t>(std::lround(static_cast<double>(width) * h / height));
  }
  if (even) {
    w &= ~1u;
    h &= ~1u;
  }
  *out_width = w;
  *out_height = h;
}

bool FitsH264(uint32_t width, uint32_t height) {
  return static_cast<uint64_t>((width + 15) / 16) * ((height + 15) / 16) <= 36864;
}

float MostLookBlur(float still, const std::vector<LookKey>& keys) {
  float most = keys.empty() ? still : 0.0f;
  for (const LookKey& key : keys) most = std::max(most, key.value / 100.0f);   // a curve goes no higher than its keys
  return std::clamp(most, 0.0f, 1.0f);
}

int VideoSamples(const ExportSettings& settings, bool drives) {
  if (settings.lens > 0) return std::clamp(settings.lens, kLeastGlassFrames, kMostGlassFrames);
  if (Fitted(settings)) {
    const MotionBlurSpec spec = MotionBlurSpecOf(settings.blur_quality);
    return drives ? spec.driving_est : spec.usual_est;
  }
  return std::clamp(settings.samples, Separate(settings) ? kLeastLayerSamples : 1, kMostVideoSamples);
}

ExportPlan PlanExport(const ExportSettings& requested, const ExportSource& source) {
  ExportPlan plan;
  // Keep shared export preferences unchanged when switching cameras.
  // A height-only preset names the short edge, as in the resolution list.
  ExportSettings settings = WithLook(requested, source.look_blur);
  if (source.viewfinder) settings.lens = 0;
  if (source.portrait) {
    if (settings.width == 0) {
      settings.width = settings.height > 0 ? settings.height : 1080;
      if (settings.width <= 7680) settings.height = settings.width * 16 / 9;
    } else if (settings.width > settings.height) {
      std::swap(settings.width, settings.height);
    }
    if (int64_t(settings.width) * 16 != int64_t(settings.height) * 9) {
      plan.problem = "Vertical cameras need 9:16 dimensions, such as 1080 x 1920.";
      return plan;
    }
  }
  const int film_fps = std::max(1, source.film_fps);
  plan.fps = settings.fps > 0 ? std::clamp(settings.fps, kExportFpsLeast, kExportFpsMost) : film_fps;
  double speed = source.film_speed > 0 && std::isfinite(source.film_speed) ? source.film_speed : 1.0;
  // Document stores speed as a float. Promoting 0.1f directly makes each step
  // slightly too long and drops the last key. Recover exact decimal settings
  // only when they round-trip to the supplied speed.
  const double hundredths = std::round(speed * 100.0) / 100.0;
  if (hundredths > 0 && static_cast<float>(hundredths) == speed) speed = hundredths;
  plan.step = speed * film_fps / plan.fps;
  const int last_frame = std::max(0, source.film_length - 1);
  switch (settings.range) {
    case ExportRange::CameraKeys:
      if (source.camera_keys.size() < 2) {
        plan.problem = "Place two keys or more on the camera: the video is its path from the first key to the last.";
        return plan;
      }
      plan.first = source.camera_keys.front();
      plan.last = source.camera_keys.back();
      break;
    case ExportRange::WholeFilm:
      plan.first = 0;
      plan.last = last_frame;
      break;
    case ExportRange::Custom:
      plan.first = std::clamp(settings.in, 0, last_frame);
      plan.last = std::clamp(settings.out, 0, last_frame);
      break;
  }
  if (plan.last <= plan.first) {
    plan.problem = settings.range == ExportRange::WholeFilm ? "The film has no length to make a video of."
                                                            : "The last frame has to come after the first.";
    return plan;
  }
  const double intervals = std::floor((static_cast<double>(plan.last) - plan.first) / plan.step + 1e-6);
  if (intervals >= std::numeric_limits<int>::max()) {
    plan.problem = "Too many video frames. Choose a shorter range or a lower frame rate.";
    return plan;
  }
  plan.frames = static_cast<int>(intervals) + 1;
  if (!source.speed_keys.empty()) {   // as the video is made (plugin/director.cpp, WriteVideo)
    const auto ramped = BuildRampedFrames(plan.first, plan.last, film_fps, plan.fps, source.film_speed, source.speed_keys);
    if (!ramped.empty()) plan.frames = static_cast<int>(ramped.size());
  }
  plan.seconds = static_cast<double>(plan.frames) / plan.fps;
  // The film is played through for its sound at its own rate, whatever its speed is.
  const double sounds = TakesSound(settings) ? (plan.last - plan.first) / static_cast<double>(film_fps) + 1.0 : 0.0;
  if (settings.format == ExportFormat::Sound) {   // of no size
    plan.sound = true;
    plan.estimate = sounds;
    plan.ok = true;
    return plan;
  }
  ExportSize(source.picture_width, source.picture_height, settings.height, NeedsEvenSize(settings),
             &plan.width, &plan.height);
  if (settings.width != 0) {
    if (settings.width < 16 || settings.height < 16 || settings.width > 7680 || settings.height > 7680 ||
        static_cast<int64_t>(settings.width) * settings.height > 7680 * 4320) {
      plan.problem = "Choose dimensions of at least 16 px and at most 33.2 megapixels (7680 px per side).";
      return plan;
    }
    if (NeedsEvenSize(settings) && ((settings.width | settings.height) & 1)) {
      plan.problem = settings.format == ExportFormat::Mp4 ? "H.264 requires even width and height."
                                                          : "This video format requires even width and height.";
      return plan;
    }
    plan.width = static_cast<uint32_t>(settings.width);
    plan.height = static_cast<uint32_t>(settings.height);
  }
  if (settings.format == ExportFormat::Mp4 && !FitsH264(plan.width, plan.height)) {
    plan.problem = "An MP4 has room for about 9.4 megapixels, as 4096 x 2304. Choose a smaller size, H.265, ProRes, or PNG.";
    return plan;
  }
  const double settle = std::clamp(settings.settle_ms, kExportSettleLeast, kExportSettleMost) / 1000.0;
  // Each frame waits for its settling and for the game to draw it a few times; drawn larger, the
  // game draws far fewer frames a second, and it first takes a while to make its buffers again.
  const float supersample = NearestSupersample(settings.supersample);
  const double rate = SlowerRate(ExpectedPresentRate(supersample), source.rate);
  // As the host gives each frame its time (plugin/director.cpp, WriteVideo): the settle, then a few of
  // the game's frames with some room, then reading and writing.
  double each = std::max({0.12, settle + 0.045, settle + kExportFramesEach / rate * 1.15 + 0.045});
  // Made of several: the opening, then each sample's frames and its reading, and the world's clock asked once.
  if (Sampled(settings)) {
    const int samples = VideoSamples(settings, source.drives);
    const double reading = ReadingSeconds(rate);
    const auto made_of = [&](int count, double read) {
      return kOpeningFrames / rate * 1.15 + count * (kSampleFrames / rate * 1.15 + read) + 0.08;
    };
    each = made_of(samples, reading);
    if (Separate(settings)) {
      // Some of the frames' depth is read too, and what is made of them. Then the film once more, without its people.
      const double depths = kLeastLayerSamples * reading + 0.15;
      each += depths;
      if (settings.layers.Hides()) each += made_of(settings.layers.Plate() ? samples : kLeastLayerSamples, settings.layers.Plate() ? reading : 0.0) + depths;
    }
  }
  if (Separate(settings)) plan.layers = LayersWords(settings.layers);
  plan.lens = settings.lens > 0;
  plan.estimate = plan.frames * each + (supersample > 1.0f ? 2.0 + kSupersampleSettleFrames / rate : 0.0) + sounds;
  plan.ok = true;
  return plan;
}

ExportBand BandOf(const ExportSettings& settings, const ExportPlan& plan, int film_length, bool window_open) {
  ExportBand band;
  const bool custom = settings.range == ExportRange::Custom;
  if (!(window_open || custom) || !(plan.ok || custom) || film_length < 1) return band;
  band.shown = true;
  band.ok = plan.ok;
  const int end = film_length - 1;
  band.first = std::max(0, std::min(end, custom ? settings.in : plan.first));
  band.last = std::max(band.first, std::min(end, custom ? settings.out : plan.last));
  return band;
}

std::string ExportSummary(const ExportPlan& plan) {
  if (!plan.ok) return plan.problem;
  char text[160];
  if (plan.sound) {
    std::snprintf(text, sizeof(text), "The sound alone, %.1f s, 48 kHz stereo: about ", plan.seconds);
    return text + Duration(plan.estimate) + " to make";
  }
  std::string size = "the picture's size";
  if (plan.width && plan.height) {
    std::snprintf(text, sizeof(text), "%u x %u", plan.width, plan.height);
    size = text;
  }
  std::snprintf(text, sizeof(text), ", %d fps, %.1f s, %d frames%s", plan.fps, plan.seconds, plan.frames,
                plan.lens ? " through a real lens" : "");
  return size + text + (plan.layers.empty() ? "" : ", with " + plan.layers) + ": about " + Duration(plan.estimate) + " to make";
}

bool ApplyExportOption(std::string_view key, std::string_view value, ExportSettings* settings, std::string* error) {
  const auto wrong = [&](const char* what) {
    *error = std::string(key) + "=" + std::string(value) + ": " + what;
    return false;
  };
  int number = 0;
  if (key == "preset") {
    if (value == "quick") ApplyPreset(ExportPreset::Quick, settings);
    else if (value == "best") ApplyPreset(ExportPreset::Best, settings);
    else if (value == "editing") ApplyPreset(ExportPreset::Editing, settings);
    else return wrong("quick, best or editing");
    return true;
  }
  if (key == "range") {
    if (value == "camera") settings->range = ExportRange::CameraKeys;
    else if (value == "film") settings->range = ExportRange::WholeFilm;
    else if (value == "custom") settings->range = ExportRange::Custom;
    else return wrong("camera, film or custom");
    return true;
  }
  if (key == "in" || key == "out") {
    if (!ParseInt(value, &number) || number < 0) return wrong("a frame of the film");
    (key == "in" ? settings->in : settings->out) = number;
    return true;
  }
  if (key == "fps") {
    if (value == "film") {
      settings->fps = 0;
      return true;
    }
    if (!ParseInt(value, &number) || number < kExportFpsLeast || number > kExportFpsMost) return wrong("1 to 240, or film");
    settings->fps = number;
    return true;
  }
  if (key == "width") {
    if (!ParseInt(value, &number) || number < 16 || number > 7680) return wrong("16 to 7680 pixels");
    settings->width = number;
    return true;
  }
  if (key == "height") {
    if (value == "picture") {
      settings->height = 0;
      return true;
    }
    if (!ParseInt(value, &number) || number < 16 || number > 8640) return wrong("16 to 8640 pixels, or picture");
    settings->height = number;
    return true;
  }
  if (key == "format") {
    if (value == "mp4" || value == "h264") settings->format = ExportFormat::Mp4;
    else if (value == "h265" || value == "hevc") settings->format = ExportFormat::HevcMp4;
    else if (value == "prores" || value == "prores422hq" || value == "mov") settings->format = ExportFormat::ProRes422HQ;
    else if (value == "webm" || value == "vp9") settings->format = ExportFormat::Vp9WebM;
    else if (value == "gif") settings->format = ExportFormat::Gif;
    else if (value == "png") settings->format = ExportFormat::PngSequence;
    else if (value == "png16") settings->format = ExportFormat::Png16Sequence;
    else if (value == "wav") settings->format = ExportFormat::Sound;
    else return wrong("mp4, h265, prores, webm, gif, png, png16 or wav");
    return true;
  }
  if (key == "gif-dither" || key == "dither") {
    if (value == "sierra" || value == "sierra2" || value == "sierra2_4a") settings->gif_dither = GifDither::Sierra2;
    else if (value == "floyd" || value == "floyd_steinberg") settings->gif_dither = GifDither::FloydSteinberg;
    else if (value == "bayer") settings->gif_dither = GifDither::Bayer;
    else if (value == "none" || value == "off") settings->gif_dither = GifDither::None;
    else return wrong("sierra, floyd, bayer or none");
    return true;
  }
  if (key == "supersample") {
    if (!ParseSupersample(value, &settings->supersample)) return wrong("1, 1.5 or 2");
    return true;
  }
  if (key == "quality") {
    if (value == "good") settings->quality = ExportQuality::Good;
    else if (value == "high") settings->quality = ExportQuality::High;
    else if (value == "best") settings->quality = ExportQuality::Best;
    else return wrong("good, high or best");
    return true;
  }
  if (key == "interface") {
    if (value == "hide") settings->hide_interface = true;
    else if (value == "show") settings->hide_interface = false;
    else return wrong("hide or show");
    return true;
  }
  if (key == "settle") {
    if (!ParseInt(value, &number) || number < kExportSettleLeast || number > kExportSettleMost) {
      return wrong("40 to 1000 ms");
    }
    settings->settle_ms = number;
    return true;
  }
  if (key == "samples") {
    if (value == "auto") {
      settings->samples = kSamplesFitted;
      return true;
    }
    if (!ParseInt(value, &number) || number < 1 || number > kMostVideoSamples) return wrong("auto, or 1 to 32 frames of the game each");
    settings->samples = number;
    return true;
  }
  if (key == "lens") {
    if (!ParseGlassFrames(value, &settings->lens)) return wrong("off, or 32 to 256 frames through the glass");
    return true;
  }
  if (key == "blur") {
    if (value == "look") {
      settings->from_look = true;
      return true;
    }
    if (value == "on" || value == "true") {
      settings->from_look = false;
      if (!(settings->shutter > 0.0f)) settings->shutter = 0.5f;
      if (settings->samples == 1) settings->samples = kSamplesFitted;
      return true;
    }
    if (value == "off" || value == "false") number = 0;
    else if (!ParseInt(value, &number) || number < 0 || number > 360) return wrong("look, on, off, or 0 to 360 degrees of shutter");
    settings->from_look = false;
    settings->shutter = ShutterOfDegrees(number);
    return true;
  }
  if (key == "blur-intensity") {
    if (!ParseInt(value, &number) || number < 0 || number > 100) return wrong("0 to 100 percent");
    settings->from_look = false;
    settings->shutter = static_cast<float>(number) / 100.0f;
    if (number > 0 && settings->samples == 1) settings->samples = kSamplesFitted;
    return true;
  }
  if (key == "blur-quality") {
    if (value == "low" || value == "0") settings->blur_quality = MotionBlurQuality::Low;
    else if (value == "medium" || value == "1") settings->blur_quality = MotionBlurQuality::Medium;
    else if (value == "high" || value == "2") settings->blur_quality = MotionBlurQuality::High;
    else if (value == "maximum" || value == "max" || value == "3") settings->blur_quality = MotionBlurQuality::Maximum;
    else return wrong("low, medium, high or maximum");
    return true;
  }
  if (key == "streaks") {
    if (value == "on" || value == "true" || value == "1") settings->streaks = true;
    else if (value == "off" || value == "false" || value == "0") settings->streaks = false;
    else return wrong("on or off");
    return true;
  }
  if (key == "wheels") {
    // Deprecated toggle kept as a compatibility no-op: fast wheels blur naturally through the main motion blur pipeline.
    if (value == "on" || value == "true" || value == "1" || value == "off" || value == "false" || value == "0") {
      settings->wheels = false;
      return true;
    }
    return wrong("on or off");
  }
  if (key == "audio") {
    if (value == "on" || value == "true" || value == "1") settings->game_audio = true;
    else if (value == "off" || value == "false" || value == "0") settings->game_audio = false;
    else return wrong("on or off");
    return true;
  }
  if (key == "layers") {
    LayerChoice layers = settings->layers;
    if (!ParseLayers(value, &layers)) return wrong("none, all, or some of depth,green,matte,clean,overlays");
    settings->separate = layers.Any();
    if (settings->separate) settings->layers = std::move(layers);   // without them those chosen are kept for the next time
    return true;
  }
  if (key == "depth-far") {
    if (!ParseInt(value, &number) || number < kLeastDepthFar || number > kMostDepthFar) return wrong("1 to 10000 metres");
    settings->layers.far_metres = static_cast<float>(number);
    return true;
  }
  if (key == "who") {
    if (!ParseLayerWho(value, &settings->layers)) return wrong("all, or people and vehicles by their numbers, as 3,7");
    return true;
  }
  *error = "no option " + std::string(key) +
           " (preset, range, in, out, fps, height, format, quality, interface, settle, supersample, samples, lens, blur, streaks, wheels, audio, "
           "layers, depth-far, who)";
  return false;
}

json::Value ExportSettingsValue(const ExportSettings& settings) {
  json::Value value = json::Value::Object();
  value.Set("range", json::Value::String(ExportRangeName(settings.range)));
  value.Set("in", json::Value::Number(settings.in));
  value.Set("out", json::Value::Number(settings.out));
  value.Set("width", json::Value::Number(settings.width));
  value.Set("folder", json::Value::String(settings.folder));
  value.Set("fps", json::Value::Number(settings.fps));
  value.Set("height", json::Value::Number(settings.height));
  value.Set("format", json::Value::String(ExportFormatName(settings.format)));
  value.Set("quality", json::Value::String(ExportQualityName(settings.quality)));
  if (settings.format == ExportFormat::Gif || settings.gif_dither != GifDither::Sierra2) {
    value.Set("gif-dither", json::Value::String(GifDitherName(settings.gif_dither)));
  }
  value.Set("interface", json::Value::String(settings.hide_interface ? "hide" : "show"));
  value.Set("settle", json::Value::Number(settings.settle_ms));
  value.Set("supersample", json::Value::Number(settings.supersample));
  value.Set("audio", json::Value::Bool(settings.game_audio));
  if (settings.samples == kSamplesFitted) value.Set("samples", json::Value::String("auto"));
  else value.Set("samples", json::Value::Number(settings.samples));
  value.Set("lens", json::Value::Number(settings.lens));
  if (settings.from_look) value.Set("blur", json::Value::String("look"));
  else value.Set("blur", json::Value::Number(DegreesOfShutter(settings.shutter)));
  value.Set("blur-quality", json::Value::String(MotionBlurQualityName(settings.blur_quality)));
  value.Set("streaks", json::Value::Bool(settings.streaks));
  value.Set("separate", json::Value::Bool(settings.separate));
  value.Set("layers", json::Value::String(LayersText(settings.layers)));
  value.Set("overlay-layers", json::Value::Bool(settings.layers.overlays));
  value.Set("depth-far", json::Value::Number(settings.layers.far_metres));
  return value;
}

void ReadExportSettings(const json::Value& value, ExportSettings* settings) {
  if (!value.is_object()) return;
  std::string ignored;
  for (const auto& [key, member] : value.members()) {
    if (key == "preset" || key == "who") continue;   // whom they cut out is a film's, not the person's for the next one
    if (key == "folder" && member.is_string()) { settings->folder = member.as_string(); continue; }
    if (key == "separate") {
      if (member.is_bool()) settings->separate = member.as_bool();
      continue;
    }
    if (key == "overlay-layers") continue;   // below
    if (key == "layers") {   // which, whether they are made or not
      LayerChoice layers = settings->layers;
      if (member.is_string() && ParseLayers(member.as_string(), &layers) && layers.Any()) settings->layers = std::move(layers);
      continue;
    }
    if (key == "width" && member.is_number()) {
      const double w = member.as_number();
      if (w >= 0 && w <= 7680) settings->width = static_cast<int>(w);
      continue;
    }
    if (member.is_bool()) {
      ApplyExportOption(key, member.as_bool() ? "on" : "off", settings, &ignored);
    } else if (member.is_string()) {
      ApplyExportOption(key, member.as_string(), settings, &ignored);
    } else if (member.is_number()) {
      const double n = member.as_number();
      if (key == "supersample") {   // 1.5 is no whole number
        char text[32];
        std::snprintf(text, sizeof(text), "%g", n);
        ParseSupersample(text, &settings->supersample);
        continue;
      }
      if (std::floor(n) != n || std::fabs(n) > 1e6) continue;
      // 0 is what the file says for "the film's" rate and "the picture's" height.
      if ((key == "fps" || key == "height") && n == 0) {
        (key == "fps" ? settings->fps : settings->height) = 0;
        continue;
      }
      ApplyExportOption(key, std::to_string(static_cast<int>(n)), settings, &ignored);
    }
  }
  // Written before an overlay could be a layer: with the others then, as it is for one who never chose.
  const json::Value* overlays = value.Find("overlay-layers");
  if (overlays && overlays->is_bool()) settings->layers.overlays = overlays->as_bool();
  else if (value.Find("layers")) settings->layers.overlays = true;
  // Written before there were layers: a depth, and what was called the clean plate and kept as "matte".
  const auto on = [&](const char* key) {
    const json::Value* pass = value.Find(key);
    return pass && pass->is_bool() && pass->as_bool();
  };
  if (!value.Find("separate") && (on("depth") || on("matte"))) {
    for (const Layer layer : kLayers) settings->layers.Set(layer, false);
    settings->layers.depth = on("depth");
    settings->layers.clean = on("matte");
    settings->separate = true;
  }
}

void TakeUpTheBlur(const json::Value& value, ExportSettings* settings) {
  if (!value.is_object() || value.Find("streaks") || !value.Find("samples") || settings->lens > 0) return;
  const bool none = settings->samples == 1 && settings->shutter == 0.0f, of_a_preset = settings->samples == 8 && settings->shutter == 0.5f;
  if (!none && !of_a_preset) return;
  settings->samples = kSamplesFitted;
  if (none) settings->from_look = true;   // one with a film camera's keeps that
}

void ShrinkRgb(const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride, uint32_t out_width,
               uint32_t out_height, std::vector<uint8_t>* out) {
  const size_t total_values = static_cast<size_t>(out_width) * out_height * 3;
  if (!rgb || !width || !height || !out_width || !out_height) {
    out->assign(total_values, 0);
    return;
  }
  out->resize(total_values);
  const float* linear = LinearTable8();
  // Fill the requested frame with a centred crop, without distorting the image.
  const double scale = std::min(double(width) / out_width, double(height) / out_height);
  const FlatCovers across = BuildFlatCovers(width, out_width, scale);
  const FlatCovers down = BuildFlatCovers(height, out_height, scale);
  static const LightSteps steps;
  OverRows(out_height, [&](uint32_t first, uint32_t last) {
    std::vector<float> row(static_cast<size_t>(out_width) * 3);
    const FlatCover* ax_spans = across.spans.data();
    const float* ax_weights = across.weights.data();
    const float* ay_weights = down.weights.data();
    for (uint32_t oy = first; oy < last; ++oy) {
      const FlatCover& cy = down.spans[oy];
      uint8_t* to = out->data() + static_cast<size_t>(oy) * out_width * 3;
      if (cy.count == 0) {
        std::fill_n(to, row.size(), uint8_t{0});
        continue;
      }
      std::fill(row.begin(), row.end(), 0.0f);
      for (uint32_t j = 0; j < cy.count; ++j) {
        const float wy = ay_weights[cy.offset + j];
        if (wy <= 0.0f) continue;
        const uint8_t* line = rgb + static_cast<size_t>(cy.first + j) * stride * 3;
        float* dst = row.data();
        for (uint32_t ox = 0; ox < out_width; ++ox, dst += 3) {
          const FlatCover& cx = ax_spans[ox];
          const float* wx = ax_weights + cx.offset;
          const uint8_t* p = line + static_cast<size_t>(cx.first) * 3;
          float r = 0.0f, g = 0.0f, b = 0.0f;
          for (uint32_t i = 0; i < cx.count; ++i, p += 3) {
            const float w = wx[i];
            r += w * linear[p[0]];
            g += w * linear[p[1]];
            b += w * linear[p[2]];
          }
          dst[0] += wy * r;
          dst[1] += wy * g;
          dst[2] += wy * b;
        }
      }
      for (size_t i = 0; i < row.size(); ++i) to[i] = steps.Of(row[i]);
    }
  });
}

void ShrinkRgb16(const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride, uint32_t out_width,
                 uint32_t out_height, std::vector<uint16_t>* out) {
  const size_t total_values = static_cast<size_t>(out_width) * out_height * 3;
  if (!rgb || !width || !height || !out_width || !out_height) {
    out->assign(total_values, 0);
    return;
  }
  out->resize(total_values);
  const float* linear = Linear16Table();
  const uint16_t* srgb16 = Coded16Table();
  // Fill the requested frame with a centred crop, without distorting the image.
  const double scale = std::min(double(width) / out_width, double(height) / out_height);
  const FlatCovers across = BuildFlatCovers(width, out_width, scale);
  const FlatCovers down = BuildFlatCovers(height, out_height, scale);
  OverRows(out_height, [&](uint32_t first, uint32_t last) {
    std::vector<float> row(static_cast<size_t>(out_width) * 3);
    const FlatCover* ax_spans = across.spans.data();
    const float* ax_weights = across.weights.data();
    const float* ay_weights = down.weights.data();
    for (uint32_t oy = first; oy < last; ++oy) {
      const FlatCover& cy = down.spans[oy];
      uint16_t* to = out->data() + static_cast<size_t>(oy) * out_width * 3;
      if (cy.count == 0) {
        std::fill_n(to, row.size(), uint16_t{0});
        continue;
      }
      std::fill(row.begin(), row.end(), 0.0f);
      for (uint32_t j = 0; j < cy.count; ++j) {
        const float wy = ay_weights[cy.offset + j];
        if (wy <= 0.0f) continue;
        const uint16_t* line = rgb + static_cast<size_t>(cy.first + j) * stride * 3;
        float* dst = row.data();
        for (uint32_t ox = 0; ox < out_width; ++ox, dst += 3) {
          const FlatCover& cx = ax_spans[ox];
          const float* wx = ax_weights + cx.offset;
          const uint16_t* p = line + static_cast<size_t>(cx.first) * 3;
          float r = 0.0f, g = 0.0f, b = 0.0f;
          for (uint32_t i = 0; i < cx.count; ++i, p += 3) {
            const float w = wx[i];
            r += w * linear[p[0]];
            g += w * linear[p[1]];
            b += w * linear[p[2]];
          }
          dst[0] += wy * r;
          dst[1] += wy * g;
          dst[2] += wy * b;
        }
      }
      for (size_t i = 0; i < row.size(); ++i) to[i] = LinearToSrgb16(row[i], srgb16);
    }
  });
}

void NarrowRgb16(const uint16_t* rgb, uint32_t width, uint32_t height, uint32_t stride, std::vector<uint8_t>* out) {
  const size_t total = static_cast<size_t>(width) * height * 3;
  if (!rgb || stride < width) {
    out->assign(total, 0);
    return;
  }
  out->resize(total);
  OverRows(height, [&](uint32_t first, uint32_t last) {
    for (uint32_t y = first; y < last; ++y) {
      const uint16_t* from = rgb + static_cast<size_t>(y) * stride * 3;
      uint8_t* to = out->data() + static_cast<size_t>(y) * width * 3;
      for (size_t i = 0; i < static_cast<size_t>(width) * 3; ++i) {
        to[i] = static_cast<uint8_t>((from[i] * 255u + 32767u) / 65535u);
      }
    }
  });
}

std::string SavedWhere(const std::string& path, const std::string& folder, const std::string& shown) {
  const size_t slash = path.find_last_of("\\/");
  if (slash == std::string::npos) return "in " + shown;
  const std::string parent = path.substr(0, slash);
  // A folder as Windows compares it: one kind of slash, no case, no slash at the end.
  const auto same = [](std::string text) {
    for (char& c : text) {
      if (c == '/') c = '\\';
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    while (!text.empty() && text.back() == '\\') text.pop_back();
    return text;
  };
  const std::string in = same(parent), own = same(folder);
  if (!own.empty() && in == own) return "in " + shown;
  if (!own.empty() && in.size() > own.size() && in[own.size()] == '\\' && in.compare(0, own.size(), own) == 0) {
    return "in " + shown + parent.substr(own.size());
  }
  return "in " + parent;
}

std::string FailedVideoNote(bool png, int written, int frames, const std::string& why, const std::string& file, bool finished) {
  if (written <= 0) return "No video: " + why + ".";
  std::string note = std::string(png ? "The frames" : "The video") + " stopped at frame " + std::to_string(written) + " of " +
                     std::to_string(frames) + ": " + why + ".";
  if (file.empty()) return note;
  if (!png && !finished) return note + " The file would not play, so it was not kept.";
  return note + " What was written is in " + file + ".";
}

}  // namespace gta6d
