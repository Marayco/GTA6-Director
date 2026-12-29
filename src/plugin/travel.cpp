#include "plugin/travel.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

#include "core/games_car.h"
#include "plugin/fly.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/population.h"

namespace gta6d::travel {
namespace {

// How long the ground's answer must stand still (more of a hill or a roof can still stream in), and how long
// the ground may take in all before the trip is given up: counted in the game's ticks, since a far trip has the
// game load the place first, its scripts standing the while (52 s to the coast guard in Vice-Dale, 2026-12-16).
constexpr ULONGLONG kSettleMs = 400;
constexpr ULONGLONG kGiveUpMs = 30000;
constexpr ULONGLONG kLongestTickMs = 100;   // a tick after a stand counts as this long
// A trip that has had no tick for this long is over, and another may set off: longer than the game's longest load seen.
constexpr ULONGLONG kStaleMs = 120000;
// A change of the ground's answer bigger than this is more of it come in.
constexpr float kSameGround = 0.3f;
// While the ground settles the camera goes no higher than this over the place's given height.
constexpr float kSettlingCameraMost = 30.0f;
// A vehicle is put this far over what it lands on, and drops onto its wheels.
constexpr float kVehicleDrop = 0.5f;

struct Trip {
  bool going = false;
  Place place;
  int stage = 0;               // 0: set off, 1: the ground streams in
  ULONGLONG started = 0;
  ULONGLONG last_tick = 0;
  ULONGLONG ran = 0;           // ms of ticks since it set off
  float yaw = 0;               // the camera's, looking at the place
  float back[3] = {};          // where the camera was, and how it looked, to go back to
  float back_angles[3] = {};
  bool have = false;           // a ground was found
  float ground = 0;
  ULONGLONG same_since = 0;
};

std::mutex g_mutex;
Trip g_trip;
State g_state;

std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PLACES", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

void PlaceCamera(const Place& place, float ground, float yaw) {
  const PlaceView view = ViewOfPlace(place, ground, yaw);
  const float angles[3] = {view.yaw, view.pitch, 0.0f};
  fly::Place(view.position, angles, 0.0f, true);
}

// The camera where it sees a person standing at the place (core/places.h ViewTries): the first view with nothing
// between, or the place's own when none is clear. The yaw taken.
float PlaceCameraInSight(const Place& place, float ground, float yaw, const natives::Entity& standing) {
  const float target[3] = {place.x, ground + 1.2f, place.z};
  for (const ViewTry& one : ViewTries(yaw)) {
    const PlaceView view = ViewOfPlace(place, ground, one.yaw, one.back);
    float hit[3] = {};
    if (game::Probe(target, view.position, hit, standing, game::kProbeAll)) continue;
    const float angles[3] = {view.yaw, view.pitch, 0.0f};
    fly::Place(view.position, angles, 0.0f, true);
    return view.yaw;
  }
  PlaceCamera(place, ground, yaw);
  return yaw;
}

// The trip is over: told, and another may set off. With g_mutex held.
void End(bool ok, const std::string& said, bool water, float ground, ULONGLONG now) {
  g_trip.going = false;
  g_state.going = false;
  g_state.ok = ok;
  g_state.water = water;
  g_state.ground = ground;
  g_state.ms = static_cast<int>(now - g_trip.started);
  g_state.said = said;
  ++g_state.ended;
  log::Line("travel: %s (%.1f, %.1f): %s ground %.2f%s, %d ms", g_trip.place.name.c_str(), g_trip.place.x, g_trip.place.z,
            ok ? "there," : "not there:", ground, water ? " (water)" : "", g_state.ms);
}

}  // namespace

const std::vector<Place>& Places() {
  static const std::vector<Place> kPlaces = [] {
    int skipped = 0;
    std::vector<Place> places = ParsePlaces(PackedList(), &skipped);
    log::Line("travel: %zu places (%d lines passed over)", places.size(), skipped);
    return places;
  }();
  return kPlaces;
}

bool Go(const Place& place, std::string* error) {
  if (!std::isfinite(place.x) || !std::isfinite(place.z) || std::fabs(place.x) > 20000 || std::fabs(place.z) > 20000) {
    *error = "That place is off the map";
    return false;
  }
  const fly::State flight = fly::Get();
  if (!flight.flying) {
    *error = "Turn the free camera on first: the place streams in around it";
    return false;
  }
  float yaw = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const ULONGLONG now = GetTickCount64();
    if (g_trip.going && now - g_trip.last_tick < kStaleMs) {
      *error = "Still on the way to " + g_trip.place.name;
      return false;
    }
    g_trip = Trip{};
    g_trip.going = true;
    g_trip.place = place;
    g_trip.started = g_trip.last_tick = now;
    // A preset says how the camera looks at it; any other place is looked at the way the camera looks now.
    g_trip.yaw = place.has_look ? place.look : flight.yaw;
    yaw = g_trip.yaw;
    for (int i = 0; i < 3; ++i) g_trip.back[i] = flight.position[i];
    g_trip.back_angles[0] = flight.yaw;
    g_trip.back_angles[1] = flight.pitch;
    g_trip.back_angles[2] = flight.roll;
    g_state.going = true;
    g_state.to = place.name;
  }
  // Move the free camera toward the destination right away so the very next flight step jumps there
  // instead of waiting for a later script tick.
  PlaceCamera(place, place.height, yaw);
  log::Line("travel: setting off for %s (%.1f, %.1f)", place.name.c_str(), place.x, place.z);
  return true;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_state;
}

void Cancel() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_trip.going) End(false, "The camera went off on the way to " + g_trip.place.name + ".", false, 0.0f, GetTickCount64());
}

void Step() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_trip.going) return;
  const ULONGLONG now = GetTickCount64();
  g_trip.ran += std::min(now - g_trip.last_tick, kLongestTickMs);
  g_trip.last_tick = now;
  Trip& trip = g_trip;
  const float spot[3] = {trip.place.x, trip.place.height, trip.place.z};
  if (trip.stage == 0) {
    // The camera first, a little way up over the height the place gives (or the sea's), with focus and
    // collision requested there so the world streams in around the destination immediately.
    PlaceCamera(trip.place, trip.place.height, trip.yaw);
    game::Focus(spot);
    game::LoadCollisionAt(spot);
    trip.stage = 1;
    return;
  }
  if (!trip.have) {
    game::Focus(spot);
    game::LoadCollisionAt(spot);
  }
  float found = 0;
  if (game::Ground(spot, &found)) {
    if (!trip.have || std::fabs(found - trip.ground) > kSameGround) {
      trip.ground = found;
      trip.same_since = now;
      // Over the ground now, not in it; but not up on a tower's roof (core/places.h StreetBeside), and never far
      // up over the city (a camera flown 130 m up over it came before a crash, 2026-12-16).
      if (!trip.have) PlaceCamera(trip.place, std::min(found, trip.place.height + kSettlingCameraMost), trip.yaw);
    }
    trip.have = true;
  }
  const bool settled = trip.have && now - trip.same_since >= kSettleMs;
  const bool late = trip.ran >= kGiveUpMs;
  if (!settled && !late) return;

  // A place on a tower lands on the street beside it (core/places.h StreetBeside).
  std::string beside;
  if (trip.have) {
    std::vector<GroundAround> around = GroundRing();
    for (GroundAround& other : around) {
      const float at[3] = {trip.place.x + other.dx, trip.place.height, trip.place.z + other.dz};
      other.found = game::Ground(at, &other.height);
      float over = 0;
      other.water = other.found && game::Water(at, other.height, &over);
    }
    const int street = StreetBeside(trip.ground, around);
    if (street >= 0) {
      const GroundAround& chosen = around[static_cast<size_t>(street)];
      log::Line("travel: %s stands %.1f m high: landing on the street %.0f m beside it, at %.1f", trip.place.name.c_str(),
                trip.ground, std::sqrt(chosen.dx * chosen.dx + chosen.dz * chosen.dz), chosen.height);
      trip.place.x += chosen.dx;
      trip.place.z += chosen.dz;
      trip.ground = chosen.height;
      beside = ", on the street beside it";
    }
  }
  const float landing[3] = {trip.place.x, trip.place.height, trip.place.z};

  // What it lands on: the ground, or the water over it; with no ground at all only the open sea.
  float surface = trip.ground;
  bool water = false;
  float height = 0;
  if (trip.have && game::Water(landing, trip.ground, &height)) {
    surface = height;
    water = true;
  } else if (trip.have && trip.ground < -0.5f) {
    surface = 0.0f;   // the sea bed, under the sea's surface
    water = true;
  } else if (!trip.have && game::Water(landing, -30.0f, &height)) {
    surface = height;
    water = true;
  } else if (!trip.have) {
    fly::Place(trip.back, trip.back_angles, 0.0f, true);
    End(false, "The ground at " + trip.place.name + " did not come in: the camera is back where it was.", false, 0.0f, now);
    return;
  }
  const natives::Entity player = game::Player();
  const natives::Entity vehicle = game::VehicleOf(player);
  const bool sits_in = vehicle.valid() && game::Exists(vehicle);
  const bool driving = GoesOnTheTrip(sits_in, sits_in && population::HiddenNow(vehicle));
  trip.yaw = PlaceCameraInSight(trip.place, surface, trip.yaw, driving ? vehicle : player);
  const float facing = FacingTheCamera(trip.yaw);
  if (driving) {
    const float at[3] = {trip.place.x, surface + kVehicleDrop, trip.place.z};
    game::Put(vehicle, at, facing);
  } else if (player.valid()) {
    // The game stands a ped put somewhere with its feet there (`game go`).
    const float feet[3] = {trip.place.x, surface + 0.02f, trip.place.z};
    if (sits_in) {
      game::LetGoFromSeat(player, false);
      log::Line("travel: the vehicle they sat in is out of the picture and stays where it is");
    }
    game::Put(player, feet, facing);
  }
  End(true, "At " + trip.place.name + beside + (water ? ", on the water." : "."), water, surface, now);
}

}  // namespace gta6d::travel
