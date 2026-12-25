#pragma once

// The six lights the game's own photo mode offers, as the film has them: their names and values there, in its order, and
// its measures (a share of the intensity and of the range, two beam angles, one size, hue and saturation) for what a light
// of the film keeps. The values are the ones the photo mode begins with; nothing here touches the game, so the editor can
// show a light as the photo mode does before the game was ever asked for it.

#include <cstdint>
#include <string_view>

#include "core/cast.h"
#include "core/film.h"

namespace gta6d {

inline constexpr int kLightPresets = 6;
inline constexpr float kPresetConeMost = 90.0f;   // degrees: as far as the photo mode opens a beam
inline constexpr float kInnerLeast = 1.0f;

struct LightPresetInfo {
  LightPreset preset;
  const char* word;    // in films and commands
  const char* name;
  const char* says;    // one line for the lists
  uint32_t title;      // the hash the game has for its name
  LightShape shape;
  float inner, outer;  // degrees; those without a beam have the first one's, for when they are made one with a beam
  float hue, saturation;   // degrees, 0 to 1
};
// In the photo mode's order, which is the order of the game's own list too.
const LightPresetInfo& LightPresetAt(int index);
const LightPresetInfo* LightPresetOf(LightPreset preset);   // null for None
bool LightPresetFromWord(std::string_view word, LightPreset* out);
// The next one (or, with -1, the one before) in the order, round at the ends. None begins with the first.
LightPreset NextLightPreset(LightPreset from, int by);

inline constexpr float kPresetBright = 0.5f;    // all of them begin with
inline constexpr float kPresetRange = 0.24f;
inline constexpr float kPresetSize = 0.75f;

// What a light of the film is called where its kind is shown: its preset's name, or for one without a preset (made before
// there were any) what it is.
const char* LightKindTitle(const Item& light);
const char* LightKindSays(const Item& light);
bool HasBeam(const Item& light);       // it has the two angles
bool HasSheet(const Item& light);      // it has a size and can be rotated
bool HasDirection(const Item& light);

// The light becomes the preset, its place and its direction as they were. What was changed on it stays; what is still as it
// began becomes what the new one begins with.
void TakePreset(Item* light, LightPreset preset);
// Every value of a new light of its preset. Its place, its direction, what it goes with and its keys stay; one whose
// intensity, range or colour is keyed has it at `frame`, as a key there.
void RestorePreset(Item* light, int frame);
// An older kind of light, which is none of the presets.
void TakeShape(Item* light, LightShape shape);

// The beam: the angle it is full in and the one it ends at, degrees. The outer one takes the inner one along.
float InnerAngle(const Item& light);
void SetInnerAngle(Item* light, float degrees);
void SetOuterAngle(Item* light, float degrees);
// As far as its outer angle goes on the page: the photo mode's most, and further for a light that is wider already.
float OuterAngleMost(const Item& light);

// The size of a sheet is its longer side; the other one keeps its share of it.
float SheetSize(const Item& light);
void SetSheetSize(Item* light, float metres);

// The range as a share of the light's own farthest, and back in metres.
float RangeMost(const Item& light);
float RangeShare(const Item& light, float metres);
float RangeMetres(const Item& light, float share);

// Hue (0 to 360 degrees), saturation and value (0 to 1) of a colour 0xRRGGBB. A grey has the hue 0.
struct HueSat {
  float hue = 0;
  float saturation = 0;
  float value = 1;
};
HueSat HueSatOf(uint32_t rgb);
uint32_t ColourOf(const HueSat& colour);
// The same for a light that has the colour `rgb` now: the hue and saturation chosen on it as long as they still make that
// colour, so that neither moves by itself, and a white keeps its hue.
HueSat LightHueSat(const Item& light, uint32_t rgb);
// The colour that `hue` and `saturation` make with the brightness `rgb` has, remembered on the light.
uint32_t ChooseHueSat(Item* light, uint32_t rgb, float hue, float saturation);

// Where a new light of a preset goes: to the left above the picture's middle, inside the picture whatever the lens, and
// shining at what is in the middle.
void NewPresetPlace(const CameraView& view, float position[3], float* yaw, float* pitch);

}  // namespace gta6d
