#include "core/grade.h"

#include <cmath>

#include "check.h"

// The picture's grade: the Look page's
// exposure, brightness, fade, sharpness, vignette and grain as a pass of the editor's own over the
// game's finished frame. These are the pass's numbers and its arithmetic; the pass itself is checked
// in the game (The grade).

using namespace gta6d;

namespace {

bool Near(float a, float b, float slack = 0.0005f) { return std::fabs(a - b) <= slack; }

void Constants(const Grade& grade, float k[kGradeFloats], unsigned width = 1920, unsigned height = 1080, unsigned frame = 0) {
  GradeConstants(grade, width, height, frame, k);
}

void Pixel(const Grade& grade, float value, float around, float u, float v, float out[3]) {
  float k[kGradeFloats];
  Constants(grade, k);
  const float colour[3] = {value, value, value};
  const float mean[3] = {around, around, around};
  GradedPixel(k, colour, mean, u, v, out);
}

// A grade as the page starts with it changes nothing and is not done at all; switches that are on
// with nothing to add are not either.
void AGradeThatChangesNothingCostsNothing() {
  Grade grade;
  CHECK(!GradeActive(grade));
  grade.vignette_amount = 2.0f;   // the switch is off
  grade.grain_amount = 12.0f;
  CHECK(!GradeActive(grade));
  grade.vignette = true;
  grade.vignette_amount = 0.0f;
  grade.grain = true;
  grade.grain_amount = 0.0f;
  CHECK(!GradeActive(grade));
  float out[3];
  for (const float value : {0.0f, 0.18f, 0.5f, 1.0f}) {
    Pixel(Grade(), value, value * 0.5f, 0.02f, 0.97f, out);
    CHECK(Near(out[0], value) && Near(out[1], value) && Near(out[2], value));
  }
  for (int which = 0; which < 6; ++which) {
    Grade one;
    if (which == 0) one.exposure = 0.3f;
    if (which == 1) one.brightness = -0.2f;
    if (which == 2) one.fade = 0.01f;
    if (which == 3) one.sharpness = 1.4f;
    if (which == 4) one.vignette = true;
    if (which == 5) one.grain = true;
    CHECK(GradeActive(one));
  }
}

// One EV more is twice the light: the frame's values are display-coded, so its light is their power
// of 2.2.
void AnEvIsTwiceTheLight() {
  float out[3];
  Grade up;
  up.exposure = 1.0f;
  Pixel(up, 0.3f, 0.3f, 0.5f, 0.5f, out);
  CHECK(Near(std::pow(out[0], 2.2f) / std::pow(0.3f, 2.2f), 2.0f, 0.002f));
  Grade down;
  down.exposure = -2.0f;
  Pixel(down, 0.6f, 0.6f, 0.5f, 0.5f, out);
  CHECK(Near(std::pow(out[0], 2.2f) / std::pow(0.6f, 2.2f), 0.25f, 0.002f));
  // Light that goes over the top is white, not a wrapped colour.
  Pixel(up, 0.95f, 0.95f, 0.5f, 0.5f, out);
  CHECK(out[0] == 1.0f);
  // More than the page offers is held to what it offers.
  float k[kGradeFloats], most[kGradeFloats];
  Grade wild;
  wild.exposure = 40.0f;
  Constants(wild, k);
  wild.exposure = kGradeExposureMost;
  Constants(wild, most);
  CHECK(k[0] == most[0]);
}

// Brightness moves the middle tones and leaves black black and white white.
void BrightnessKeepsBlackAndWhite() {
  float out[3], darker[3];
  Grade bright;
  bright.brightness = 0.5f;
  Grade dark;
  dark.brightness = -0.5f;
  Pixel(bright, 0.5f, 0.5f, 0.5f, 0.5f, out);
  Pixel(dark, 0.5f, 0.5f, 0.5f, 0.5f, darker);
  CHECK(out[0] > 0.55f && darker[0] < 0.45f);
  Pixel(bright, 0.0f, 0.0f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 0.0f));
  Pixel(bright, 1.0f, 1.0f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 1.0f));
  Pixel(dark, 1.0f, 1.0f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 1.0f));
}

// The fade takes the whole picture to black evenly, whatever else the grade does.
void TheFadeEndsInBlack() {
  float out[3];
  Grade grade;
  grade.fade = 0.5f;
  Pixel(grade, 0.8f, 0.8f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 0.4f));
  grade.fade = 1.0f;
  grade.exposure = 3.0f;
  grade.brightness = 1.0f;
  for (const float value : {0.0f, 0.3f, 1.0f}) {
    Pixel(grade, value, value, 0.3f, 0.7f, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f && out[2] == 0.0f);
  }
  grade.fade = 7.0f;   // a key's value gone wild
  float k[kGradeFloats];
  Constants(grade, k);
  CHECK(k[3] == 0.0f);
}

// Sharpness: 1 leaves the picture, 0 is the mean of the neighbours, 3 adds the difference twice.
void SharpnessIsTheDifferenceToTheNeighbours() {
  float out[3];
  Grade grade;
  grade.sharpness = 0.0f;
  Pixel(grade, 0.6f, 0.4f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 0.4f));
  grade.sharpness = 3.0f;
  Pixel(grade, 0.6f, 0.4f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 1.0f));
  grade.sharpness = 2.0f;
  Pixel(grade, 0.5f, 0.45f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 0.55f));
  Pixel(grade, 0.5f, 0.5f, 0.5f, 0.5f, out);   // a flat place stays as it is
  CHECK(Near(out[0], 0.5f));
}

// The vignette leaves the middle, darkens toward the corners, and at its most has them black.
void TheVignetteDarkensTheCorners() {
  CHECK(VignetteShade(0.5f, 0.5f) == 0.0f);
  CHECK(VignetteShade(0.5f, 0.3f) == 0.0f);
  CHECK(Near(VignetteShade(0.0f, 0.0f), 1.0f));
  CHECK(Near(VignetteShade(1.0f, 1.0f), 1.0f));
  CHECK(VignetteShade(0.0f, 0.5f) > 0.3f && VignetteShade(0.0f, 0.5f) < 0.7f);
  float last = 0.0f;
  for (float u = 0.5f; u <= 1.0f; u += 0.05f) {
    const float shade = VignetteShade(u, u);
    CHECK(shade >= last);
    last = shade;
  }
  float out[3];
  Grade grade;
  grade.vignette = true;
  grade.vignette_amount = 1.0f;
  Pixel(grade, 0.8f, 0.8f, 0.5f, 0.5f, out);
  CHECK(Near(out[0], 0.8f));
  Pixel(grade, 0.8f, 0.8f, 0.0f, 1.0f, out);
  CHECK(Near(out[0], 0.4f));
  grade.vignette_amount = 2.0f;
  Pixel(grade, 0.8f, 0.8f, 1.0f, 0.0f, out);
  CHECK(Near(out[0], 0.0f));
  grade.vignette = false;
  Pixel(grade, 0.8f, 0.8f, 1.0f, 0.0f, out);
  CHECK(Near(out[0], 0.8f));
}

// The grain: none with its switch off, as strong as its amount, a speck as large on a small picture
// as on a large one, a new pattern each frame only while it moves, and no stronger for its colour.
void TheGrainsNumbers() {
  float k[kGradeFloats];
  Grade grade;
  grade.grain_amount = 6.0f;
  Constants(grade, k);
  CHECK(k[5] == 0.0f);
  grade.grain = true;
  Constants(grade, k);
  CHECK(Near(k[5], 6.0f * kGrainStrength));
  grade.grain_amount = 99.0f;
  Constants(grade, k);
  CHECK(Near(k[5], 12.0f * kGrainStrength));
  CHECK(12.0f * kGrainStrength <= 0.08f);   // rough, and still a picture

  grade.grain_size = 2.0f;
  Constants(grade, k, 1920, 1080);
  CHECK(Near(k[6], 2.0f));
  Constants(grade, k, 3840, 2160);
  CHECK(Near(k[6], 4.0f));
  Constants(grade, k, 960, 540);
  CHECK(Near(k[6], 1.0f));
  grade.grain_size = 0.5f;
  Constants(grade, k, 960, 540);
  CHECK(k[6] == 1.0f);   // never under a pixel

  float a[kGradeFloats], b[kGradeFloats];
  Constants(grade, a, 1920, 1080, 10);
  Constants(grade, b, 1920, 1080, 11);
  CHECK(a[7] != b[7]);
  grade.grain_moving = false;
  Constants(grade, a, 1920, 1080, 10);
  Constants(grade, b, 1920, 1080, 11);
  CHECK(a[7] == 0.0f && b[7] == 0.0f);

  grade.grain_saturation = 0.0f;
  Constants(grade, k);
  CHECK(k[8] == 1.0f && k[9] == 1.0f && k[10] == 1.0f);
  grade.grain_saturation = 100.0f;
  for (const float hue : {0.0f, 30.0f, 120.0f, 200.0f, 300.0f, 360.0f, -45.0f, 725.0f}) {
    grade.grain_hue = hue;
    Constants(grade, k);
    CHECK(Near(k[8] + k[9] + k[10], 3.0f, 0.001f));
    CHECK(k[8] >= 0.0f && k[9] >= 0.0f && k[10] >= 0.0f);
  }
  grade.grain_hue = 0.0f;   // red
  Constants(grade, k);
  CHECK(k[8] > 2.9f && k[9] < 0.01f && k[10] < 0.01f);
  CHECK(k[11] == 1.0f);
  grade.grain_soft = false;
  Constants(grade, k);
  CHECK(k[11] == 0.0f);
}

// The pass is told the picture's size: a neighbour is one pixel away.
void ThePicturesSizeIsTold() {
  float k[kGradeFloats];
  Constants(Grade(), k, 1680, 1050);
  CHECK(Near(k[12], 1.0f / 1680.0f, 1e-7f) && Near(k[13], 1.0f / 1050.0f, 1e-7f));
  CHECK(Near(k[14], 1.6f));
  Constants(Grade(), k, 0, 0);   // no picture yet: nothing divides by nothing
  CHECK(k[12] == 0.0f && k[13] == 0.0f && k[14] == 1.0f);
}

void OpticalExtrasActivateAndPackCleanly() {
  Grade g;
  float opt[4] = {};
  GradeOptics(g, opt);
  CHECK(opt[0] == 0.0f && opt[1] == 0.0f && opt[2] == 0.0f && Near(opt[3], 1.0f));
  g.halation = 0.6f;
  CHECK(GradeActive(g));
  GradeOptics(g, opt);
  CHECK(Near(opt[0], 0.6f));
  g = Grade();
  g.chromatic = 0.4f;
  CHECK(GradeActive(g));
  g = Grade();
  g.af_blur = 0.3f;
  g.ae_ev = -0.35f;
  CHECK(GradeActive(g));
  GradeOptics(g, opt);
  CHECK(Near(opt[2], 0.3f) && opt[3] < 0.95f && opt[3] > 0.8f);
}

void TheFlaresAmountsShareANumber() {
  Grade g;
  CHECK(FlarePacked(g) == 0.0f);
  g.streak = 1.0f;
  CHECK(GradeActive(g) && std::floor(FlarePacked(g)) == 0.0f && Near(FlarePacked(g), 0.99f));
  g.flare = 0.5f;
  CHECK(GradeActive(g) && std::floor(FlarePacked(g)) == 128.0f);
  g.flare = 1.0f;
  g.streak = 0.0f;
  CHECK(FlarePacked(g) == 255.0f);
}

void FisheyeBarrelDistortion() {
  Grade g;
  g.fisheye = 0.7f;
  CHECK(GradeActive(g));
  float u = 0, v = 0;
  // Off: identity everywhere.
  FisheyeWarp(0.2f, 0.8f, 0.0f, 16.0f / 9.0f, &u, &v);
  CHECK(Near(u, 0.2f) && Near(v, 0.8f));
  // Center stays centered.
  FisheyeWarp(0.5f, 0.5f, 1.0f, 16.0f / 9.0f, &u, &v);
  CHECK(Near(u, 0.5f) && Near(v, 0.5f));
  // Corners remain pinned to [0, 1] so no black borders creep in (both landscape and portrait).
  for (float aspect : {16.0f / 9.0f, 9.0f / 16.0f}) {
    for (float cu : {0.0f, 1.0f}) {
      for (float cv : {0.0f, 1.0f}) {
        FisheyeWarp(cu, cv, 1.0f, aspect, &u, &v);
        CHECK(Near(u, cu) && Near(v, cv));
      }
    }
  }
  // Mid-edge samples pull closer to center than corners -> barrel bulge outward.
  FisheyeWarp(0.5f, 0.25f, 1.0f, 16.0f / 9.0f, &u, &v);
  CHECK(Near(u, 0.5f) && v > 0.25f && v < 0.5f);
}

}  // namespace

int main() {
  AGradeThatChangesNothingCostsNothing();
  AnEvIsTwiceTheLight();
  BrightnessKeepsBlackAndWhite();
  TheFadeEndsInBlack();
  SharpnessIsTheDifferenceToTheNeighbours();
  TheVignetteDarkensTheCorners();
  TheGrainsNumbers();
  ThePicturesSizeIsTold();
  OpticalExtrasActivateAndPackCleanly();
  TheFlaresAmountsShareANumber();
  FisheyeBarrelDistortion();
  return test::Finish("grade_tests");
}
