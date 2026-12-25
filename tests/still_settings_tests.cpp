#include "core/still_settings.h"

#include <cmath>
#include <string>

#include "check.h"

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, e) CHECK(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (e))

using namespace gta6d;

namespace {

bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A
// still starts at its best: every shade the game drew (16 bits a channel), drawn at twice the size, joined from
// 2 x 2 views of sixteen frames each.
void AStillStartsAtItsBest() {
  const StillSettings settings;
  CHECK(settings.format == StillFormat::Png16);
  CHECK_NEAR(settings.supersample, 2.0, 1e-9);
  CHECK_EQ(settings.samples, 16);
  CHECK_EQ(settings.parts, 2);
  CHECK(Sampled(settings));
  CHECK_EQ(settings.height, 0);
  CHECK(settings.hide_interface);
  StillPreset preset = StillPreset::Quick;
  CHECK(StillPresetOf(settings, &preset) && preset == StillPreset::Best);
}

void PresetsSetTheFileAndTheDetail() {
  StillSettings settings;
  settings.height = 720;
  ApplyStillPreset(StillPreset::Quick, &settings);
  CHECK(settings.format == StillFormat::Png);
  CHECK_NEAR(settings.supersample, 1.0, 1e-9);
  CHECK_EQ(settings.height, 720);   // the size stays the person's
  StillPreset seen = StillPreset::Best;
  CHECK(StillPresetOf(settings, &seen) && seen == StillPreset::Quick);
  ApplyStillPreset(StillPreset::Best, &settings);
  CHECK(StillPresetOf(settings, &seen) && seen == StillPreset::Best);
  settings.supersample = 1.5f;   // one's own
  CHECK(!StillPresetOf(settings, &seen));
}

// The plan: the file's size, what the game draws it at, the bits and about how long.
void ThePlanSaysWhatIsMade() {
  StillSettings settings;
  settings.samples = settings.parts = 1;
  StillPlan plan = PlanStill(settings, 1920, 1030);
  CHECK(plan.width == 1920 && plan.height == 1030);
  CHECK(plan.drawn_width == 3840 && plan.drawn_height == 2060);
  CHECK_EQ(plan.bits, 16);
  CHECK(plan.estimate > 1.0 && plan.estimate < 15.0);
  std::string summary = StillSummary(plan);
  CHECK(Has(summary, "1920 x 1030") && Has(summary, "16 bits") && Has(summary, "3840 x 2060") && Has(summary, "about"));

  // Joined from views: as many times as wide and high, each view of its frames, and longer to take.
  settings.parts = 2;
  settings.samples = 16;
  plan = PlanStill(settings, 1680, 1050);
  CHECK(plan.width == 3360 && plan.height == 2100);
  CHECK(plan.parts == 2 && plan.samples == 16);
  CHECK(plan.estimate > 10.0 && plan.estimate < 60.0);
  summary = StillSummary(plan);
  CHECK(Has(summary, "3360 x 2100") && Has(summary, "2 x 2 views") && Has(summary, "16 frames each"));
  settings.parts = 1;
  const double one_view = PlanStill(settings, 1680, 1050).estimate;
  CHECK(one_view < plan.estimate / 3);
  settings.parts = 2;
  settings.height = 1080;   // made smaller from the joined size
  plan = PlanStill(settings, 1680, 1050);
  CHECK(plan.width == 1728 && plan.height == 1080);
  settings.parts = 3;
  plan = PlanStill(settings, 1680, 1050);
  CHECK(plan.height == 1080);
  settings.height = 0;
  plan = PlanStill(settings, 1680, 1050);
  CHECK(plan.width == 5040 && plan.height == 3150);

  ApplyStillPreset(StillPreset::Quick, &settings);
  plan = PlanStill(settings, 1920, 1030);
  CHECK(plan.drawn_width == 1920 && plan.drawn_height == 1030 && plan.bits == 8);
  CHECK(plan.estimate < 2.0);
  summary = StillSummary(plan);
  CHECK(Has(summary, "8 bits") && !Has(summary, "drawn at"));

  // Smaller: the width kept in proportion; never larger than the picture.
  settings.height = 720;
  plan = PlanStill(settings, 1920, 1080);
  CHECK(plan.width == 1280 && plan.height == 720);
  settings.height = 2160;
  plan = PlanStill(settings, 1920, 1080);
  CHECK(plan.width == 1920 && plan.height == 1080);
  // A picture not known yet: no size, still a plan.
  plan = PlanStill(StillSettings{}, 0, 0);
  CHECK(plan.width == 0 && Has(StillSummary(plan), "picture"));
}

void OptionsByCommand() {
  StillSettings settings;
  std::string error;
  CHECK(ApplyStillOption("preset", "quick", &settings, &error) && settings.format == StillFormat::Png);
  CHECK(ApplyStillOption("format", "png16", &settings, &error) && settings.format == StillFormat::Png16);
  CHECK(ApplyStillOption("supersample", "1.5", &settings, &error));
  CHECK_NEAR(settings.supersample, 1.5, 1e-9);
  CHECK(ApplyStillOption("supersample", "2x", &settings, &error));
  CHECK_NEAR(settings.supersample, 2.0, 1e-9);
  CHECK(ApplyStillOption("height", "1080", &settings, &error) && settings.height == 1080);
  CHECK(ApplyStillOption("height", "picture", &settings, &error) && settings.height == 0);
  CHECK(ApplyStillOption("interface", "show", &settings, &error) && !settings.hide_interface);
  CHECK(!ApplyStillOption("supersample", "3", &settings, &error) && Has(error, "1, 1.5 or 2"));
  CHECK_NEAR(settings.supersample, 2.0, 1e-9);   // a wrong value leaves it as it was
  CHECK(!ApplyStillOption("format", "jpeg", &settings, &error));
  CHECK(!ApplyStillOption("colour", "red", &settings, &error) && Has(error, "colour"));
  CHECK(ApplyStillOption("samples", "32", &settings, &error) && settings.samples == 32);
  CHECK(ApplyStillOption("parts", "3", &settings, &error) && settings.parts == 3);
  CHECK(!ApplyStillOption("parts", "4", &settings, &error) && settings.parts == 3);
  CHECK(!ApplyStillOption("samples", "0", &settings, &error) && settings.samples == 32);
  CHECK(ApplyStillOption("preset", "quick", &settings, &error) && settings.samples == 1 && settings.parts == 1 && !Sampled(settings));
  CHECK(ApplyStillOption("preset", "best", &settings, &error) && settings.samples == 16 && settings.parts == 2);
}

void KeptInTheSettingsFile() {
  StillSettings settings;
  settings.format = StillFormat::Png;
  settings.supersample = 1.5f;
  settings.height = 1080;
  settings.hide_interface = false;
  settings.samples = 8;
  settings.parts = 3;
  StillSettings back;
  ReadStillSettings(StillSettingsValue(settings), &back);
  CHECK(back == settings);
  json::Value wrong = json::Value::Object();
  wrong.Set("supersample", json::Value::Number(7));
  wrong.Set("format", json::Value::String("tiff"));
  wrong.Set("height", json::Value::Number(-4));
  StillSettings kept = settings;
  ReadStillSettings(wrong, &kept);
  CHECK(kept == settings);
}

// The layers beside a still: options, what is said of them, and what they do to the plan.
void LayersBesideTheStill() {
  StillSettings settings;
  std::string error;
  CHECK(!settings.layers.Any());
  CHECK(ApplyStillOption("layers", "depth,matte", &settings, &error) && settings.layers.depth && settings.layers.matte);
  CHECK(ApplyStillOption("depth-far", "120.5", &settings, &error));
  CHECK_NEAR(settings.layers.far_metres, 120.5, 1e-4);
  for (const char* wrong : {"0", "20000", "near", "", "10m"}) CHECK(!ApplyStillOption("depth-far", wrong, &settings, &error));
  CHECK(!ApplyStillOption("layers", "shadow", &settings, &error) && Has(error, "depth,green,matte,clean"));
  CHECK(ApplyStillOption("who", "3,7", &settings, &error) && settings.layers.who.size() == 2);
  CHECK(!ApplyStillOption("who", "him", &settings, &error) && settings.layers.who.size() == 2);
  // A preset leaves them, and they leave the preset what it is.
  ApplyStillPreset(StillPreset::Quick, &settings);
  StillPreset seen = StillPreset::Best;
  CHECK(settings.layers.matte && StillPresetOf(settings, &seen) && seen == StillPreset::Quick);
  // One frame's edge is a staircase: with a layer the picture is made of eight, as it is.
  CHECK(Sampled(settings) && StillSamples(settings) == kLeastLayerSamples);
  const StillPlan with = PlanStill(settings, 3840, 2160);
  CHECK(with.samples == kLeastLayerSamples && with.width == 3840);
  CHECK(Has(StillSummary(with), "with depth and matte"));
  const auto seconds = [&](const char* layers, int parts, int samples) {
    StillSettings one = settings;
    std::string ignored;
    ApplyStillOption("layers", layers, &one, &ignored);
    one.parts = parts;
    one.samples = samples;
    return PlanStill(one, 3840, 2160).estimate;
  };
  CHECK(seconds("none", 2, 16) < seconds("depth", 2, 16));
  CHECK(seconds("depth", 2, 16) < seconds("matte", 2, 16));
  CHECK(seconds("matte", 2, 16) < seconds("green", 2, 16));
  CHECK(seconds("all", 2, 16) < 120 && seconds("matte", 1, 8) < 15);
  // Kept for the next still, but whom they cut out is this film's.
  StillSettings back;
  ReadStillSettings(StillSettingsValue(settings), &back);
  CHECK(back.layers.depth && back.layers.matte && !back.layers.green && back.layers.who.empty());
  CHECK_NEAR(back.layers.far_metres, 120.5, 1e-3);
  CHECK(!back.layers.overlays);
  // Kept from before an overlay could be a layer: with the others, where there were any.
  for (const char* layers : {"depth", "none"}) {
    json::Value kept = json::Value::Object();
    kept.Set("layers", json::Value::String(layers));
    StillSettings since;
    ReadStillSettings(kept, &since);
    CHECK(since.layers.overlays == since.layers.depth && since.layers.depth == (std::string(layers) == "depth"));
  }
  json::Value theirs = StillSettingsValue(settings);
  theirs.Set("who", json::Value::String("3,7"));
  ReadStillSettings(theirs, &back);
  CHECK(back.layers.who.empty());
}

// Through a real lens: its frames stand in for the smoothing, no preset is lit, and the time is that of its frames, longer
// where the game is slower at this moment.
void ThroughARealLens() {
  StillSettings settings;
  std::string error;
  CHECK(settings.lens == 0);
  CHECK(ApplyStillOption("lens", "64", &settings, &error) && settings.lens == 64);
  CHECK(StillSamples(settings) == 64 && Sampled(settings));
  StillPreset preset;
  CHECK(!StillPresetOf(settings, &preset));
  CHECK(!ApplyStillOption("lens", "20", &settings, &error) && Has(error, "32 to 256") && settings.lens == 64);
  StillSettings back;
  ReadStillSettings(StillSettingsValue(settings), &back);
  CHECK(back.lens == 64 && back == settings);
  settings.parts = 1;
  const StillPlan one = PlanStill(settings, 2560, 1440);
  CHECK(one.lens && one.samples == 64 && Has(StillSummary(one), "64 frames each through a real lens"));
  CHECK(one.estimate > 8 && one.estimate < 20);
  const double slow = PlanStill(settings, 2560, 1440, false, 12.0).estimate;
  CHECK(slow > one.estimate * 2 && slow < one.estimate * 3.5);
  CHECK(PlanStill(settings, 2560, 1440, false, 240.0).estimate == one.estimate);
  settings.parts = 3;
  settings.lens = 256;
  CHECK(Has(StillSummary(PlanStill(settings, 2560, 1440)), " min"));
  ApplyStillPreset(StillPreset::Best, &settings);
  CHECK(settings.lens == 0);
}

}  // namespace

int main() {
  ThroughARealLens();
  StillSettings single;
  single.parts = 1;
  const auto portrait = PlanStill(single, 1920, 1080, true);
  CHECK(portrait.width == 603 && portrait.height == 1072);
  CHECK(PlanStill(single, 1920, 1080).width == 1920);
  AStillStartsAtItsBest();
  PresetsSetTheFileAndTheDetail();
  ThePlanSaysWhatIsMade();
  OptionsByCommand();
  KeptInTheSettingsFile();
  LayersBesideTheStill();
  return test::Finish("still_settings_tests");
}
