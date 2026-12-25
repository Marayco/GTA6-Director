#include "core/still_settings.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

#include "core/real_lens.h"

namespace gta6d {

namespace {

struct PresetValues {
  StillFormat format;
  float supersample;
  int samples;
  int parts;
};

// Best: every shade, twice the size from four parts, each the mean of sixteen of the game's frames.
PresetValues ValuesOf(StillPreset preset) {
  return preset == StillPreset::Quick ? PresetValues{StillFormat::Png, 1.0f, 1, 1} : PresetValues{StillFormat::Png16, 2.0f, 16, 2};
}

bool ParseInt(std::string_view text, int* out) {
  if (text.empty()) return false;
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size()) return false;
  *out = value;
  return true;
}

}  // namespace

void ApplyStillPreset(StillPreset preset, StillSettings* settings) {
  const PresetValues values = ValuesOf(preset);
  settings->format = values.format;
  settings->supersample = values.supersample;
  settings->samples = values.samples;
  settings->parts = values.parts;
  settings->lens = 0;
  settings->hide_interface = true;
}

bool StillPresetOf(const StillSettings& settings, StillPreset* out) {
  for (const StillPreset preset : {StillPreset::Quick, StillPreset::Best}) {
    const PresetValues values = ValuesOf(preset);
    if (settings.format == values.format && settings.supersample == values.supersample && settings.samples == values.samples &&
        settings.parts == values.parts && settings.lens == 0 && settings.hide_interface) {
      *out = preset;
      return true;
    }
  }
  return false;
}

int StillSamples(const StillSettings& settings) {
  if (settings.lens > 0) return std::clamp(settings.lens, kLeastGlassFrames, kMostGlassFrames);
  return std::clamp(settings.samples, settings.layers.Any() ? kLeastLayerSamples : 1, kMostStillSamples);
}

const char* StillFormatName(StillFormat format) { return format == StillFormat::Png16 ? "png16" : "png"; }

StillPlan PlanStill(const StillSettings& settings, uint32_t picture_width, uint32_t picture_height, bool portrait, double present_rate) {
  StillPlan plan;
  plan.lens = settings.lens > 0;
  const double rate = SlowerRate(ExpectedPresentRate(1.0f), present_rate), reading = ReadingSeconds(rate);
  plan.parts = std::clamp(settings.parts, 1, kMostStillParts);
  plan.samples = StillSamples(settings);
  ExportSize(picture_width * static_cast<uint32_t>(plan.parts), picture_height * static_cast<uint32_t>(plan.parts),
             settings.height, false, &plan.width, &plan.height);
  if (portrait) {
    const uint32_t units = std::min(plan.width / 9, plan.height / 16);
    plan.width = units * 9;
    plan.height = units * 16;
  }
  const float supersample = NearestSupersample(settings.supersample);
  plan.supersample = supersample;
  plan.drawn_width = static_cast<uint32_t>(std::lround(picture_width * static_cast<double>(supersample)));
  plan.drawn_height = static_cast<uint32_t>(std::lround(picture_height * static_cast<double>(supersample)));
  plan.bits = settings.format == StillFormat::Png16 ? 16 : 8;
  // Read and written in about half a second; drawn larger, the game first makes its buffers again
  // (1-2.5 s) and draws a few frames at its slower rate, and again when it goes back.
  plan.estimate = 0.5;
  if (supersample > 1.0f) plan.estimate += 2.0 + kSupersampleSettleFrames / ExpectedPresentRate(supersample);
  if (Sampled(settings)) {
    // Each view (the whole, and each part) settles, then its samples are drawn and read; the parts are joined.
    const int views = plan.parts > 1 ? plan.parts * plan.parts + 1 : 1;
    const double view = (kStillPartSettleFrames + plan.samples * kStillSampleFrames) / rate * 1.15 + plan.samples * reading;
    plan.estimate = 1.0 + views * view + (plan.parts > 1 ? 0.5 * plan.parts * plan.parts : 0.0);
  }
  plan.layers = LayersWords(settings.layers);
  if (settings.layers.Any()) {
    // Its views, each frame's depth read too; then the same views once more without the film's people.
    const int frames = plan.samples, tiles = plan.parts * plan.parts;
    const auto views = [&](int count, int each, double read) {
      return count * ((kStillPartSettleFrames + each * kStillSampleFrames) / rate * 1.15 + each * read);
    };
    plan.estimate = 1.0 + views(plan.parts > 1 ? tiles + 1 : 1, frames, reading) + tiles * kLeastLayerSamples * reading;
    if (settings.layers.Hides()) {
      const bool plate = settings.layers.Plate();
      plan.estimate += (plate ? kGoneFrames : kShapeGoneFrames) / rate +
                       views(plate && plan.parts > 1 ? tiles + 1 : tiles, plate ? frames : kLeastLayerSamples, plate ? 2 * reading : reading);
    }
    if (plan.parts > 1) plan.estimate += tiles;
  }
  return plan;
}

std::string StillSummary(const StillPlan& plan) {
  char text[200];
  std::string out = "the picture's size";
  if (plan.width && plan.height) {
    std::snprintf(text, sizeof(text), "%u x %u", plan.width, plan.height);
    out = text;
  }
  std::snprintf(text, sizeof(text), " PNG, %d bits a channel", plan.bits);
  out += text;
  if (plan.parts > 1) {
    std::snprintf(text, sizeof(text), ", joined from %d x %d views", plan.parts, plan.parts);
    out += text;
  }
  if (plan.samples > 1) {
    std::snprintf(text, sizeof(text), ", %d frames each%s", plan.samples, plan.lens ? " through a real lens" : "");
    out += text;
  }
  if (plan.supersample > 1.0f && plan.drawn_width && plan.drawn_height) {
    std::snprintf(text, sizeof(text), ", drawn at %u x %u", plan.drawn_width, plan.drawn_height);
    out += text;
  }
  if (!plan.layers.empty()) out += ", with " + plan.layers;
  return out + ": about " + StillTime(plan);
}

std::string StillTime(const StillPlan& plan) {
  const double seconds = std::max(1.0, std::round(plan.estimate));
  char text[32];
  if (seconds < 100) std::snprintf(text, sizeof(text), "%.0f s", seconds);
  else std::snprintf(text, sizeof(text), "%.0f min", std::ceil(seconds / 60));
  return text;
}

bool ApplyStillOption(std::string_view key, std::string_view value, StillSettings* settings, std::string* error) {
  const auto wrong = [&](const char* what) {
    *error = std::string(key) + "=" + std::string(value) + ": " + what;
    return false;
  };
  int number = 0;
  if (key == "preset") {
    if (value == "quick") ApplyStillPreset(StillPreset::Quick, settings);
    else if (value == "best") ApplyStillPreset(StillPreset::Best, settings);
    else return wrong("quick or best");
    return true;
  }
  if (key == "format") {
    if (value == "png") settings->format = StillFormat::Png;
    else if (value == "png16") settings->format = StillFormat::Png16;
    else return wrong("png or png16");
    return true;
  }
  if (key == "supersample") {
    if (!ParseSupersample(value, &settings->supersample)) return wrong("1, 1.5 or 2");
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
  if (key == "interface") {
    if (value == "hide") settings->hide_interface = true;
    else if (value == "show") settings->hide_interface = false;
    else return wrong("hide or show");
    return true;
  }
  if (key == "samples") {
    if (!ParseInt(value, &number) || number < 1 || number > kMostStillSamples) return wrong("1 to 64 frames of the game");
    settings->samples = number;
    return true;
  }
  if (key == "parts") {
    if (!ParseInt(value, &number) || number < 1 || number > kMostStillParts) return wrong("1, 2 or 3 views across");
    settings->parts = number;
    return true;
  }
  if (key == "lens") {
    if (!ParseGlassFrames(value, &settings->lens)) return wrong("off, or 32 to 256 frames through the glass");
    return true;
  }
  if (key == "layers") {
    if (!ParseLayers(value, &settings->layers)) return wrong("none, all, or some of depth,green,matte,clean,overlays");
    return true;
  }
  if (key == "depth-far") {
    double metres = 0;
    const auto [end, bad] = std::from_chars(value.data(), value.data() + value.size(), metres);
    if (value.empty() || bad != std::errc() || end != value.data() + value.size() || !(metres >= kLeastDepthFar && metres <= kMostDepthFar)) {
      return wrong("1 to 10000 metres");
    }
    settings->layers.far_metres = static_cast<float>(metres);
    return true;
  }
  if (key == "who") {
    if (!ParseLayerWho(value, &settings->layers)) return wrong("all, or people and vehicles by their numbers, as 3,7");
    return true;
  }
  *error = "no option " + std::string(key) +
           " (preset, format, supersample, height, interface, samples, parts, lens, layers, depth-far, who)";
  return false;
}

json::Value StillSettingsValue(const StillSettings& settings) {
  json::Value value = json::Value::Object();
  value.Set("format", json::Value::String(StillFormatName(settings.format)));
  value.Set("supersample", json::Value::Number(settings.supersample));
  value.Set("height", json::Value::Number(settings.height));
  value.Set("interface", json::Value::String(settings.hide_interface ? "hide" : "show"));
  value.Set("samples", json::Value::Number(settings.samples));
  value.Set("parts", json::Value::Number(settings.parts));
  value.Set("lens", json::Value::Number(settings.lens));
  value.Set("layers", json::Value::String(LayersText(settings.layers)));
  value.Set("overlay-layers", json::Value::Bool(settings.layers.overlays));
  value.Set("depth-far", json::Value::Number(settings.layers.far_metres));
  return value;
}

void ReadStillSettings(const json::Value& value, StillSettings* settings) {
  if (!value.is_object()) return;
  std::string ignored;
  for (const auto& [key, member] : value.members()) {
    if (key == "preset" || key == "who") continue;
    if (member.is_string()) {
      ApplyStillOption(key, member.as_string(), settings, &ignored);
    } else if (member.is_number()) {
      const double n = member.as_number();
      if (!std::isfinite(n) || std::fabs(n) > 1e6) continue;
      if (key == "height" && n == 0) {   // the picture's own
        settings->height = 0;
        continue;
      }
      char text[32];
      std::snprintf(text, sizeof(text), "%g", n);
      ApplyStillOption(key, text, settings, &ignored);
    }
  }
  // Written before an overlay could be a layer: with the others, where there are any.
  const json::Value* overlays = value.Find("overlay-layers");
  if (overlays && overlays->is_bool()) settings->layers.overlays = overlays->as_bool();
  else if (value.Find("layers")) settings->layers.overlays = settings->layers.Any();
}

}  // namespace gta6d
