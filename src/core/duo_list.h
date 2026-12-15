#pragma once

// The game's scenes for two (GTA VI): pairs of its scenario animations that are two halves of one
// picture, each played by one of two people beside or opposite each other (two on a sofa turned to
// each other, a couple lying on a blanket, two at a bar). The list is data/duos.txt, one pair a line:
//
//     <group>|<name>|0x<left scene>|0x<right scene>|<apart>|side or face
//
// The left scene is the one for the person on the left as the pair is seen from behind (DuoSpots),
// and `apart` the metres between the two. A scene is its scenario's hash (core/scene_list.h); a pair
// with a scene the list of scenes does not have is left out (ResolveDuos).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/scene_list.h"

namespace gta6d {

// How the two stand: beside each other, both facing the pair's way, or opposite, facing each other.
enum class DuoStand { Side, Face };

struct Duo {
  std::string group;        // "Sofa"
  std::string name;         // "Talking"
  uint32_t left = 0;        // the scenario of the person on the left
  uint32_t right = 0;
  float apart = 0.7f;       // metres between the two
  DuoStand stand = DuoStand::Side;
  std::string left_path;    // the scenes' paths ("Scenes/Sit/..."), once resolved
  std::string right_path;
};

// Reads the list. A line that is empty, begins with '#' or cannot be read is left out, and so is a
// pair whose group and name the list already has.
std::vector<Duo> ParseDuos(std::string_view text);
// The pairs whose two scenes `scenes` has, with their paths.
std::vector<Duo> ResolveDuos(std::vector<Duo> duos, const std::vector<Scene>& scenes);
// The groups in the list's order, each once.
std::vector<std::string> DuoGroups(const std::vector<Duo>& duos);

// Where one of the two stands and which way it faces (degrees, as Item::heading).
struct DuoSpot {
  float position[3] = {};
  float degrees = 0;
};
// The two spots of a pair around `middle`, the pair facing `degrees` (an actor's facing: at 0 it
// looks along -z, and its right is +x). Side: the left one stands half of `apart` to the left of the
// middle and the right one as far to the right, both facing the pair's way. Face: the same two
// places, each turned to the other.
void DuoSpots(const Duo& duo, const float middle[3], float degrees, DuoSpot* left, DuoSpot* right);
// The way a pair faces for two people at `first` and `second`: square to the line through the two,
// to the side `camera` is on (they stay on their line, and whoever looks at them sees their fronts).
// Two at one place face `otherwise`. Degrees, as DuoSpots takes them.
float DuoFacing(const float first[3], const float second[3], const float camera[3], float otherwise);
// Of two people at `first` and `second`, whether the first is the one further left for a pair facing
// `degrees`. Two on one line (neither further left) keep their order: the first is left.
bool FirstStandsLeft(const float first[3], const float second[3], float degrees);

}  // namespace gta6d
