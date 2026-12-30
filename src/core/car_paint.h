#pragma once

// The colours of a film's cars, so that a car comes back in the colours it had. The game gives every car it makes a
// factory paint and an interior of its own pick and never says which: both slots read back empty. The factory paint
// is a coat under the others (measured on build 1.0.2.1): it sets the first, second and third paint, which do read
// back, and it shines through whatever goes on over it - a green first paint over a red coat is bronze, over a white
// one a pale grey, and over a black one the green of its swatch. So a car whose look says its first paint gets a
// black coat under it, and a new one gets a paint of ours, which the film keeps with the rest of its look. Nothing
// here knows the game.

#include <cstdint>
#include <string>
#include <vector>

#include "core/vehicle_parts.h"

namespace gta6d {

constexpr uint32_t kFactoryPaintSlot = 0x45080836u;
constexpr uint32_t kInteriorSlot = 0x7E462AECu;
constexpr uint32_t kFirstPaintSlot = 0xFDB508CBu;
constexpr uint32_t kBlackCoat = 0x44B6C2AFu;       // Onyx: a first paint over it is the colour of its swatch
constexpr uint32_t kPlainInterior = 0x642DBB9Eu;   // Phantom, black: for a look that says no interior

// The slots a factory paint sets when it goes on: the first, the second and the third paint.
bool SetByCoat(uint32_t slot);
// Whether the change is one of these paints for a slot that has none. A police car or a taxi made in its version has these
// slots shut: such a paint never goes on, however often it is asked for.
bool PaintOnNone(const PartChange& change);

// The factory paint to go on before the rest of `look`: the black coat under a first paint, or the look's own where it
// says no first paint. `plain`: one whose colours are its paints' alone (ColoursAreItsPaints); the others are left as
// the game made them, but for a factory paint chosen for them. 0: none.
uint32_t CoatOf(const std::vector<VehiclePart>& look, bool plain);

// For a version-spawned vehicle (such as a police car) whose preset left the first/second/third paint slots shut while
// the recorded look specifies paints (PaintOnNone): returns kBlackCoat once to open those paint slots without touching
// the interior or presets whose roof ads change pictures. 0 when no coat should be tried.
uint32_t CoatToOpenPaint(uint32_t preset, bool changes_pictures, const std::vector<VehiclePart>& look,
                         const std::vector<PartChange>& changes, uint32_t coat_tried);

// The look with `item` in `slot` as somebody chose it (0: none): WithPart, but a factory paint takes the place of the
// paints it sets, and a first paint that of the factory paint.
std::vector<VehiclePart> WithChosenPart(const std::vector<VehiclePart>& look, uint32_t slot, uint32_t item);

// Whether a new vehicle of this kit is given a paint: a car, a pickup or a motorcycle as the model comes. A version
// of one (a police car, a taxi, a wrapped one) has colours of its own, and so has what works for a living, flies,
// floats or is towed: those stay the game's.
bool TakesFirstPaint(const std::string& kit);
// Whether the colours of the film's vehicle of this kit are its paints' alone: one that takes a first paint, and a plain one that
// was a taxi of the street (core/worn_version.h), as its number says: without the black coat under it a van is orange once and
// beige the next time.
bool ColoursAreItsPaints(const std::string& kit, const std::vector<VehiclePart>& look);

// The first paint and the interior for a new vehicle of this kit; `roll` says which, any number. Empty for a kit
// that takes none.
std::vector<VehiclePart> FirstPaint(const std::string& kit, uint32_t roll);

// How many paints there are to roll.
size_t FirstPaints();

}  // namespace gta6d
