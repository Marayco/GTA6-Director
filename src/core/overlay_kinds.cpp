#include "core/overlay_kinds.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gta6d {

namespace {

using K = OverlayKind;
using B = OverlayBlend;

// The values are in the shader's order (src/shaders/overlays.hlsli reads them by their place).
const OverlayKindInfo kInfo[kOverlayKinds] = {
    {K::FilmBurn, "film-burn", "Film burn", "Light that got onto the film: red at its edge, white in its core", B::Screen, 1.2f,
     {"Edge", "Core"}, {{0.86f, 0.16f, 0.04f}, {1.0f, 0.95f, 0.80f}}, 8,
     {{"size", "Size", "How much of the picture it takes at its fullest", 0, 100, 60, 0, "%"},
      {"heat", "Heat", "How far its core goes from red to white", 0, 100, 60, 0, "%"},
      {"soft", "Softness", "How soft its edge is", 0, 100, 60, 0, "%"},
      {"uneven", "Unevenness", "How ragged its shape is", 0, 100, 50, 0, "%"},
      {"side", "From", "The side it comes from: 0 the left, 90 the top, 180 the right, 270 the bottom", 0, 360, 0, 0, "\xC2\xB0"},
      {"travel", "Travel", "How far it moves on to the other side", 0, 100, 40, 0, "%"},
      {"flicker", "Flicker", "How much its brightness changes from one film picture to the next", 0, 100, 30, 0, "%"},
      {"jumps", "Jumps", "How much it jumps to another shape, as at the end of a roll", 0, 100, 0, 0, "%"}}},
    {K::LightLeak, "light-leak", "Light leak", "Blurred light that falls into the lens from the side", B::Screen, 5.0f,
     {"Colour", "Second colour"}, {{1.0f, 0.55f, 0.20f}, {0.95f, 0.25f, 0.18f}}, 8,
     {{"size", "Size", "How far the light reaches into the picture", 0, 100, 55, 0, "%"},
      {"strength", "Strength", "How bright its middle is", 0, 100, 60, 0, "%"},
      {"soft", "Softness", "How far out of focus it is", 0, 100, 75, 0, "%"},
      {"side", "From", "The side it comes from: 0 the left, 90 the top, 180 the right, 270 the bottom", 0, 360, 0, 0, "\xC2\xB0"},
      {"travel", "Travel", "How far it moves on to the other side", 0, 100, 40, 0, "%"},
      {"breath", "Breathing", "How much it swells and fades", 0, 100, 30, 0, "%"},
      {"glints", "Glints", "Thin streaks of light, as from the edge of a glass", 0, 100, 0, 0, "%"},
      {"haze", "Haze", "A thin veil of its light over the whole picture", 0, 100, 15, 0, "%"}}},
    {K::Dust, "dust", "Dust and scratches", "Specks, hairs and scratches on the film", B::Screen, 0.0f,
     {"Light marks", "Dark marks"}, {{0.96f, 0.94f, 0.88f}, {0.05f, 0.04f, 0.03f}}, 8,
     {{"specks", "Specks", "How many specks there are", 0, 100, 35, 0, "%"},
      {"hairs", "Hairs", "How many hairs there are", 0, 100, 25, 0, "%"},
      {"scratches", "Scratches", "How many lines run down the film", 0, 100, 15, 0, "%"},
      {"size", "Size", "How large the marks are", 50, 300, 100, 0, "%"},
      {"soft", "Softness", "How far out of focus the marks are", 0, 100, 30, 0, "%"},
      {"dark", "Dark marks", "How many of the marks are dark", 0, 100, 35, 0, "%"},
      {"flicker", "Flicker", "How much the picture's brightness trembles", 0, 100, 15, 0, "%"},
      {"weave", "Gate weave", "How much the marks tremble with the film", 0, 100, 30, 0, "%"}}},
    {K::Tape, "tape", "Video tape", "A worn VHS tape: bars, noise and colours that run", B::Cover, 0.0f,
     {nullptr, nullptr}, {{1, 1, 1}, {1, 1, 1}}, 8,
     {{"tracking", "Tracking bars", "Bars of noise that roll through the picture", 0, 100, 40, 0, "%"},
      {"often", "How often", "How often the tape has a bad moment", 0, 100, 40, 0, "%"},
      {"noise", "Noise", "Snow over the whole picture", 0, 100, 35, 0, "%"},
      {"smear", "Colour smear", "How far colours run to the right", 0, 100, 50, 0, "%"},
      {"wobble", "Wobble", "How much the lines sway sideways", 0, 100, 35, 0, "%"},
      {"dropouts", "Dropouts", "Short white dashes where the tape has lost its coat", 0, 100, 30, 0, "%"},
      {"worn", "Worn", "How soft and faded the picture is", 0, 100, 40, 0, "%"},
      {"lines", "Lines", "The lines of an old screen", 0, 100, 20, 0, "%"}}},
    {K::Glitch, "glitch", "Glitch", "A digital picture that breaks: torn bands, blocks and split colours", B::Cover, 1.0f,
     {"Streaks", "Second colour"}, {{0.20f, 0.55f, 1.0f}, {0.55f, 0.25f, 1.0f}}, 8,
     {{"tear", "Tearing", "How far bands of the picture jump sideways", 0, 100, 45, 0, "%"},
      {"blocks", "Blocks", "How many blocks of the picture are lost", 0, 100, 30, 0, "%"},
      {"split", "Colour split", "How far red and blue come apart", 0, 100, 35, 0, "%"},
      {"streaks", "Streaks", "Thin lines of light, as from a bad signal", 0, 100, 20, 0, "%"},
      {"broken", "Broken bands", "Bands of the picture that turn into lines of colour", 0, 100, 20, 0, "%"},
      {"height", "Band height", "How high the bands are", 0, 100, 45, 0, "%"},
      {"often", "How often", "How much of the time something breaks", 0, 100, 50, 0, "%"},
      {"rate", "Changes", "How many times a second it changes", 2, 30, 12, 0, "/s"}}},
    {K::Waves, "waves", "Waves", "Wavy lines of every colour", B::Screen, 4.0f,
     {"Colour", "Second colour"}, {{0.10f, 0.85f, 0.95f}, {0.95f, 0.25f, 0.65f}}, 8,
     {{"lines", "Lines", "How many lines there are", 6, 160, 54, 0, ""},
      {"bend", "Bend", "How far the lines bend", 0, 100, 55, 0, "%"},
      {"size", "Wave size", "How large the bends are", 0, 100, 50, 0, "%"},
      {"thick", "Thickness", "How thick the lines are", 5, 95, 50, 0, "%"},
      {"rainbow", "Rainbow", "0: only the two colours below, 100: every colour", 0, 100, 100, 0, "%"},
      {"turn", "Colour change", "How fast the colours change", 0, 100, 30, 0, "%"},
      {"angle", "Angle", "How the lines are turned", 0, 180, 0, 0, "\xC2\xB0"},
      {"follow", "Follow picture", "How much the lines bend with what is bright in the picture", 0, 100, 0, 0, "%"}}},
    {K::Ink, "ink", "Ink", "A blot of ink that grows over the picture or uncovers it", B::Cover, 3.0f,
     {"Ink", "Edge"}, {{0.02f, 0.02f, 0.03f}, {0.02f, 0.02f, 0.03f}}, 8,
     {{"uncover", "Uncover", "The ink covers everything at first and the blot opens it", 0, 1, 0, 0, ""},
      {"size", "Size", "How far it grows; 100 covers the whole picture", 0, 100, 70, 0, "%"},
      {"across", "Across", "Where it starts: 0 the left edge, 100 the right", 0, 100, 50, 0, "%"},
      {"down", "Down", "Where it starts: 0 the top edge, 100 the bottom", 0, 100, 50, 0, "%"},
      {"drops", "Drops", "How many drops fall", 1, 9, 1, 0, ""},
      {"fingers", "Fingers", "How far the ink creeps out in fingers", 0, 100, 60, 0, "%"},
      {"islands", "Islands", "Small spots ahead of the ink and gaps within it", 0, 100, 45, 0, "%"},
      {"soft", "Softness", "How soft its edge is", 0, 100, 30, 0, "%"}}},
    {K::Paper, "paper", "Paper", "Folded, torn or photocopied paper", B::Multiply, 0.0f,
     {"Paper", "Print"}, {{0.95f, 0.93f, 0.89f}, {0.06f, 0.06f, 0.06f}}, 8,
     {{"folds", "Folds", "How many times the sheet has been folded", 0, 6, 3, 0, ""},
      {"creases", "Creases", "How crumpled it is", 0, 100, 30, 0, "%"},
      {"light", "Light", "How much the folds and creases catch the light", 0, 100, 50, 0, "%"},
      {"wear", "Wear", "How far the print has come off along them", 0, 100, 40, 0, "%"},
      {"torn", "Torn edge", "How far a torn sheet reaches in over the picture", 0, 100, 0, 0, "%"},
      {"copy", "Photocopy", "Dirt, streaks and the hard greys of a bad copy", 0, 100, 0, 0, "%"},
      {"fibres", "Fibres", "The grain of the paper", 0, 100, 40, 0, "%"},
      {"change", "New sheet", "How many times a second another sheet lies there; 0 never", 0, 12, 0, 0, "/s"}}},
    {K::Scope, "scope", "Scope", "The view through a scope or binoculars, and the scene beside it out of focus", B::Cover, 0.0f,
     {"Tube", "Reticle"}, {{0.045f, 0.047f, 0.052f}, {1.0f, 0.27f, 0.08f}}, 8,
     {{"size", "Size", "How large the round view is", 20, 150, 76, 0, "%"},
      {"soft", "Softness", "How far out of focus the tube and the scene beside it are", 0, 100, 45, 0, "%"},
      {"two", "Two lenses", "Binoculars: two round views side by side", 0, 1, 0, 0, ""},
      {"reticle", "Reticle", "How large the lit marks in the middle are; 0 none", 0, 100, 40, 0, "%"},
      {"around", "Beside it", "How much of the scene is seen beside the tube; 0 none", 0, 100, 70, 0, "%"},
      {"sway", "Sway", "How much it sways, as in a hand", 0, 100, 20, 0, "%"},
      {"glass", "Glass", "How much the glass bends and darkens the picture at its rim", 0, 100, 40, 0, "%"},
      {"zoom", "Magnify", "How much nearer the picture looks through it", 1, 4, 1.5f, 1, "x"}}},
};

// The ready-made looks; a look names every value in the order of the table above.
const ReadyOverlay kFilmBurn[] = {
    {"warm-flash", "Warm flash", {K::FilmBurn, B::Screen, {85, 65, 90, 35, 270, 20, 25, 0}, {{0.86f, 0.16f, 0.04f}, {1.0f, 0.95f, 0.80f}}, 1}, 1.2f},
    {"from-the-left", "From the left", {K::FilmBurn, B::Screen, {62, 72, 55, 75, 0, 80, 25, 0}, {{0.80f, 0.22f, 0.05f}, {1.0f, 0.96f, 0.86f}}, 1}, 2.5f},
    {"end-of-the-roll", "End of the roll", {K::FilmBurn, B::Screen, {60, 75, 26, 45, 0, 30, 60, 100}, {{0.86f, 0.21f, 0.07f}, {1.0f, 0.94f, 0.82f}}, 1}, 1.0f},
    {"along-the-edge", "Along the edge", {K::FilmBurn, B::Screen, {28, 80, 32, 100, 90, 0, 55, 25}, {{0.85f, 0.10f, 0.05f}, {1.0f, 0.94f, 0.84f}}, 1}, 1.0f},
    {"through-the-gate", "Through the gate", {K::FilmBurn, B::Screen, {50, 50, 45, 70, 180, 60, 45, 30}, {{0.82f, 0.20f, 0.06f}, {1.0f, 0.93f, 0.78f}}, 1}, 1.6f},
};
const ReadyOverlay kLightLeak[] = {
    {"low-sun", "Low sun", {K::LightLeak, B::Screen, {48, 56, 75, 180, 22, 30, 0, 10}, {{1.0f, 0.62f, 0.26f}, {0.90f, 0.26f, 0.14f}}, 1}, 5.0f},
    {"blue-glass", "Blue glass", {K::LightLeak, B::Screen, {55, 38, 60, 0, 45, 30, 60, 4}, {{0.30f, 0.46f, 0.78f}, {0.52f, 0.46f, 0.54f}}, 1}, 6.0f},
    {"orange-sweep", "Orange sweep", {K::LightLeak, B::Screen, {75, 72, 75, 270, 100, 35, 0, 10}, {{1.0f, 0.68f, 0.28f}, {0.94f, 0.30f, 0.12f}}, 1}, 1.0f},
    {"violet-evening", "Violet evening", {K::LightLeak, B::Screen, {75, 32, 90, 30, 50, 35, 0, 18}, {{0.44f, 0.20f, 0.60f}, {0.20f, 0.22f, 0.66f}}, 1}, 8.0f},
    {"white-window", "White window", {K::LightLeak, B::Screen, {45, 60, 55, 200, 25, 25, 25, 8}, {{1.0f, 0.95f, 0.86f}, {0.80f, 0.62f, 0.46f}}, 1}, 5.0f},
};
const ReadyOverlay kDust[] = {
    {"clean-print", "Clean print", {K::Dust, B::Screen, {20, 8, 0, 90, 30, 30, 5, 20}, {{0.96f, 0.94f, 0.88f}, {0.05f, 0.04f, 0.03f}}, 1}, 0},
    {"old-reel", "Old reel", {K::Dust, B::Screen, {75, 45, 45, 110, 30, 45, 35, 50}, {{0.96f, 0.93f, 0.84f}, {0.05f, 0.04f, 0.03f}}, 1}, 0},
    {"hair-in-the-gate", "Hair in the gate", {K::Dust, B::Screen, {15, 80, 0, 140, 40, 85, 5, 40}, {{0.96f, 0.94f, 0.88f}, {0.05f, 0.04f, 0.03f}}, 1}, 0},
    {"scratched", "Scratched", {K::Dust, B::Screen, {25, 10, 100, 130, 15, 35, 20, 40}, {{0.94f, 0.96f, 0.92f}, {0.05f, 0.04f, 0.03f}}, 1}, 0},
    {"dark-specks", "Dark specks", {K::Dust, B::Screen, {45, 20, 0, 120, 45, 100, 8, 30}, {{0.96f, 0.94f, 0.88f}, {0.05f, 0.04f, 0.03f}}, 1}, 0},
};
const ReadyOverlay kTape[] = {
    {"home-video", "Home video", {K::Tape, B::Cover, {20, 25, 30, 50, 25, 20, 45, 15}, {{1, 1, 1}, {1, 1, 1}}, 1}, 0},
    {"bad-tracking", "Bad tracking", {K::Tape, B::Cover, {85, 75, 40, 60, 50, 45, 45, 15}, {{1, 1, 1}, {1, 1, 1}}, 1}, 0},
    {"third-copy", "Third copy", {K::Tape, B::Cover, {35, 40, 60, 90, 45, 40, 85, 25}, {{1, 1, 1}, {1, 1, 1}}, 1}, 0},
    {"rewound", "Rewound", {K::Tape, B::Cover, {100, 100, 50, 80, 85, 70, 60, 20}, {{1, 1, 1}, {1, 1, 1}}, 1}, 1.5f},
};
const ReadyOverlay kGlitch[] = {
    {"short-tear", "Short tear", {K::Glitch, B::Cover, {55, 0, 35, 0, 0, 50, 70, 14}, {{0.20f, 0.55f, 1.0f}, {0.55f, 0.25f, 1.0f}}, 1}, 0.8f},
    {"bad-signal", "Bad signal", {K::Glitch, B::Cover, {4, 0, 12, 90, 0, 40, 75, 12}, {{0.20f, 0.55f, 1.0f}, {0.45f, 0.25f, 0.95f}}, 1}, 4.0f},
    {"lost-blocks", "Lost blocks", {K::Glitch, B::Cover, {25, 65, 25, 0, 0, 40, 60, 10}, {{0.20f, 0.55f, 1.0f}, {0.55f, 0.25f, 1.0f}}, 1}, 1.0f},
    {"broken-file", "Broken file", {K::Glitch, B::Cover, {45, 30, 45, 15, 50, 50, 75, 12}, {{0.20f, 0.55f, 1.0f}, {0.55f, 0.25f, 1.0f}}, 1}, 1.0f},
};
const ReadyOverlay kWaves[] = {
    {"rainbow-lines", "Rainbow lines", {K::Waves, B::Screen, {54, 55, 50, 50, 100, 30, 0, 0}, {{0.10f, 0.85f, 0.95f}, {0.95f, 0.25f, 0.65f}}, 1}, 4.0f},
    {"slow-ripple", "Slow ripple", {K::Waves, B::Screen, {40, 30, 80, 35, 60, 15, 0, 0}, {{0.15f, 0.45f, 0.95f}, {0.60f, 0.25f, 0.85f}}, 0.5f}, 6.0f},
    {"along-the-picture", "Along the picture", {K::Waves, B::Screen, {70, 20, 60, 35, 100, 25, 0, 55}, {{0.10f, 0.85f, 0.95f}, {0.95f, 0.25f, 0.65f}}, 1}, 4.0f},
    {"white-lines", "White lines", {K::Waves, B::Screen, {70, 45, 65, 25, 0, 0, 0, 25}, {{0.95f, 0.95f, 0.92f}, {0.62f, 0.66f, 0.70f}}, 0.7f}, 5.0f},
};
const ReadyOverlay kInk[] = {
    {"one-drop", "One drop", {K::Ink, B::Cover, {0, 60, 50, 50, 1, 60, 40, 30}, {{0.02f, 0.02f, 0.03f}, {0.02f, 0.02f, 0.03f}}, 1}, 3.0f},
    {"to-black", "To black", {K::Ink, B::Cover, {0, 100, 78, 80, 1, 75, 60, 30}, {{0.01f, 0.01f, 0.01f}, {0.01f, 0.01f, 0.01f}}, 1}, 2.5f},
    {"out-of-white", "Out of white", {K::Ink, B::Cover, {1, 100, 50, 50, 1, 65, 45, 30}, {{0.95f, 0.94f, 0.91f}, {0.95f, 0.94f, 0.91f}}, 1}, 3.0f},
    {"splatter", "Splatter", {K::Ink, B::Cover, {0, 55, 50, 50, 8, 55, 70, 16}, {{0.02f, 0.02f, 0.03f}, {0.02f, 0.02f, 0.03f}}, 1}, 2.0f},
};
const ReadyOverlay kPaper[] = {
    {"folded-print", "Folded print", {K::Paper, B::Multiply, {3, 15, 55, 40, 0, 0, 40, 0}, {{0.95f, 0.93f, 0.89f}, {0.06f, 0.06f, 0.06f}}, 1}, 0},
    {"torn-edges", "Torn edges", {K::Paper, B::Multiply, {0, 35, 45, 15, 55, 0, 45, 0}, {{0.95f, 0.93f, 0.89f}, {0.06f, 0.06f, 0.06f}}, 1}, 0},
    {"photocopy", "Photocopy", {K::Paper, B::Multiply, {0, 10, 25, 15, 0, 60, 50, 0}, {{0.94f, 0.94f, 0.93f}, {0.06f, 0.06f, 0.06f}}, 1}, 0},
    {"crumpled", "Crumpled", {K::Paper, B::Multiply, {0, 85, 70, 45, 0, 0, 45, 0}, {{0.95f, 0.93f, 0.89f}, {0.06f, 0.06f, 0.06f}}, 1}, 0},
    {"new-sheets", "New sheets", {K::Paper, B::Multiply, {0, 70, 60, 35, 0, 18, 50, 8}, {{0.95f, 0.93f, 0.89f}, {0.06f, 0.06f, 0.06f}}, 1}, 0},
};
const ReadyOverlay kScope[] = {
    {"short-scope", "Short scope", {K::Scope, B::Cover, {76, 45, 0, 40, 70, 20, 40, 1.5f}, {{0.045f, 0.047f, 0.052f}, {1.0f, 0.27f, 0.08f}}, 1}, 0},
    {"long-range", "Long range", {K::Scope, B::Cover, {98, 65, 0, 50, 35, 12, 65, 3}, {{0.030f, 0.032f, 0.036f}, {0.45f, 1.0f, 0.35f}}, 1}, 0},
    {"binoculars", "Binoculars", {K::Scope, B::Cover, {84, 60, 1, 0, 0, 30, 35, 1.5f}, {{0.02f, 0.02f, 0.022f}, {1.0f, 0.27f, 0.08f}}, 1}, 0},
    {"spyglass", "Spyglass", {K::Scope, B::Cover, {66, 70, 0, 0, 45, 35, 85, 2}, {{0.16f, 0.10f, 0.045f}, {1.0f, 0.27f, 0.08f}}, 1}, 0},
};

template <int N>
constexpr ReadyOverlayList List(const ReadyOverlay (&looks)[N]) {
  return {looks, N};
}

const ReadyOverlayList kReady[kOverlayKinds] = {List(kFilmBurn), List(kLightLeak), List(kDust), List(kTape), List(kGlitch),
                                                List(kWaves),    List(kInk),       List(kPaper), List(kScope)};

const char* const kBlendId[kOverlayBlends] = {"add", "screen", "multiply", "cover"};
const char* const kBlendLabel[kOverlayBlends] = {"Add", "Screen", "Multiply", "Cover"};

int Index(OverlayKind kind) { return std::min<int>(static_cast<int>(kind), kOverlayKinds - 1); }

float Between(float value, float low, float high, float otherwise) {
  return std::isfinite(value) ? std::clamp(value, low, high) : otherwise;
}

}  // namespace

const OverlayKindInfo& OverlayInfo(OverlayKind kind) { return kInfo[Index(kind)]; }

bool OverlayKindFromId(const char* id, OverlayKind& kind) {
  for (const OverlayKindInfo& info : kInfo) {
    if (id && std::strcmp(id, info.id) == 0) {
      kind = info.kind;
      return true;
    }
  }
  return false;
}

const char* OverlayBlendId(OverlayBlend blend) { return kBlendId[std::min<int>(static_cast<int>(blend), kOverlayBlends - 1)]; }
const char* OverlayBlendLabel(OverlayBlend blend) { return kBlendLabel[std::min<int>(static_cast<int>(blend), kOverlayBlends - 1)]; }

bool OverlayBlendFromId(const char* id, OverlayBlend& blend) {
  for (int i = 0; i < kOverlayBlends; ++i) {
    if (id && std::strcmp(id, kBlendId[i]) == 0) {
      blend = static_cast<OverlayBlend>(i);
      return true;
    }
  }
  return false;
}

OverlayLook StartOverlayLook(OverlayKind kind) {
  const OverlayKindInfo& info = OverlayInfo(kind);
  OverlayLook look{};
  look.kind = info.kind;
  look.blend = info.blend;
  look.speed = 1.0f;
  for (int i = 0; i < info.values; ++i) look.value[i] = info.value[i].start;
  std::memcpy(look.colour, info.colour, sizeof(look.colour));
  return look;
}

void ClampOverlayLook(OverlayLook& look) {
  const OverlayKindInfo& info = OverlayInfo(look.kind);
  look.kind = info.kind;
  if (static_cast<int>(look.blend) >= kOverlayBlends) look.blend = info.blend;
  look.speed = Between(look.speed, kOverlaySpeedLow, kOverlaySpeedHigh, 1.0f);
  for (int i = 0; i < kOverlayValues; ++i) {
    const OverlayValue& value = info.value[i];
    if (i >= info.values) {
      look.value[i] = 0.0f;
      continue;
    }
    look.value[i] = Between(look.value[i], value.low, value.high, value.start);
    if (value.decimals == 0) look.value[i] = std::round(look.value[i]);
  }
  for (int c = 0; c < 2; ++c) {
    for (int i = 0; i < 3; ++i) look.colour[c][i] = Between(look.colour[c][i], 0.0f, 1.0f, info.colour[c][i]);
  }
}

ReadyOverlayList ReadyOverlays(OverlayKind kind) { return kReady[Index(kind)]; }

}  // namespace gta6d
