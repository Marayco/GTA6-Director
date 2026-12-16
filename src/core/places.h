#pragma once

// Places to go to (World > Go to a place): the director's own presets, first in the list, and the city's named
// places as Kerosene lists
// them (data/places.txt). A line is `id | x | y | z | region | district | category | flags | name | area`, in the
// game's axes (x, y on the map, z up; z 0: the ground found there), names in quotes or not; a preset's id begins
// with P and it may have an eleventh field, the way the camera looks at it in degrees (0 looks north, toward the
// game's +y).

#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct Place {
  std::string id;          // "P1", "L354"
  std::string name;        // "Military Base", "Mile Zero Air Station"
  std::string area;        // "Mile Zero Air Station, Goose Key"
  std::string region;      // "Keys & Islands"
  std::string category;    // "Emergency & Government"
  std::string flags;       // "enterable", "unconfirmed"...
  float x = 0;             // the director's axes: x is the game's x,
  float z = 0;             // z is the game's -y,
  float height = 0;        // y is up; 0: the ground found there
  bool preset = false;     // the director's own: first in the list
  bool has_look = false;   // a way the camera looks at it, `look` (a camera's yaw, radians)
  float look = 0;
};

// The places in `text`, in its order; lines that are not places (a remark, a broken line) are passed over and
// counted in `*skipped` when it is given.
std::vector<Place> ParsePlaces(std::string_view text, int* skipped = nullptr);

// The words of a search, lowered, for PlaceMatches.
std::vector<std::string> SearchWordsOf(std::string_view typed);
// Every word is in the place's name, area, region or category.
bool PlaceMatches(const Place& place, const std::vector<std::string>& words);

// The places of `listed` (indices into `places`) in the order Go to a place shows them: the presets, the starred
// (by name, `stars`), then the rest, each part in the list's order.
std::vector<int> PlaceOrder(const std::vector<Place>& places, const std::vector<int>& listed,
                            const std::vector<std::string>& stars);

// How the camera looks at a place on the ground `ground` high: back along its look (`yaw`, the camera's) and up,
// looking down at a person standing there.
inline constexpr float kPlaceViewBack = 20.0f;
inline constexpr float kPlaceViewUp = 7.0f;
struct PlaceView {
  float position[3] = {};
  float yaw = 0;
  float pitch = 0;
};
PlaceView ViewOfPlace(const Place& place, float ground, float yaw, float back = kPlaceViewBack);

// The views to try, in order, for a camera that sees the place (the first is the place's own look): around it
// by eighths of a turn from `yaw`, nearest first, kPlaceViewBack back, then half and a quarter of that. The first
// with nothing between it and a person standing there is taken (seen 2026-12-16: on a downtown street the camera
// 20 m back was inside the building across it).
struct ViewTry {
  float yaw = 0;
  float back = kPlaceViewBack;
};
std::vector<ViewTry> ViewTries(float yaw);

// The way a person put there faces: toward the camera that looks at it with `yaw` (a ped's heading, radians).
float FacingTheCamera(float yaw);

// A place on a tall building is landed beside it, on the street (seen 2026-12-16: Leonida Point, downtown, put the
// character on a helipad 145 m up; the list's positions are approximate, and the ground the game gives is the
// highest surface there). The ground is asked around the place too, at the offsets of GroundRing (x, z): where
// the place stands more than kTowerRise over the lowest dry ground found around it, the nearest spot around it
// within kStreetRise of that ground is taken instead. A lower roof, a hill's slope and the water stay as they are.
inline constexpr float kTowerRise = 10.0f;
inline constexpr float kStreetRise = 3.0f;
struct GroundAround {
  float dx = 0;
  float dz = 0;
  bool found = false;   // the game gave a ground there
  float height = 0;
  bool water = false;   // there is water over it
};
std::vector<GroundAround> GroundRing();
// The index in `around` of the spot to land on, or -1 for the place itself (`centre` high).
int StreetBeside(float centre, const std::vector<GroundAround>& around);

}  // namespace gta6d
