#include "core/wheel_fx.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/film_io.h"
#include "core/model_key.h"
#include "core/trim.h"

namespace {

int g_failed = 0;
int g_checked = 0;

void Check(bool ok, const char* what) {
  ++g_checked;
  if (!ok) {
    ++g_failed;
    std::fprintf(stderr, "FAIL: %s\n", what);
  }
}

bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

}  // namespace

int main() {
  using namespace gta6d;

  // 1. Surface material classification & GTA VI core PTFX mapping.
  {
    Check(ClassifySurfaceMaterial(Joaat("sand_loose"), false, false) == WheelSurface::Sand, "sand_loose -> Sand");
    Check(ClassifySurfaceMaterial(Joaat("dirt_track"), false, false) == WheelSurface::Dirt, "dirt_track -> Dirt");
    Check(ClassifySurfaceMaterial(Joaat("grass_short"), false, false) == WheelSurface::Grass, "grass_short -> Grass");
    Check(ClassifySurfaceMaterial(Joaat("tarmac"), false, false) == WheelSurface::Asphalt, "tarmac -> Asphalt");
    Check(ClassifySurfaceMaterial(Joaat("tarmac"), true, false) == WheelSurface::Wet, "wet tarmac -> Wet");
    Check(ClassifySurfaceMaterial(Joaat("sand"), false, true) == WheelSurface::Wet, "in_water -> Wet");

    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Asphalt, true, false), "wheel_burnout_hard") == 0,
          "asphalt burnout PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Dirt, false, false), "wheel_disp_dirt_dry") == 0,
          "dry dirt PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Dirt, false, true), "wheel_disp_mud_soft") == 0,
          "wet dirt/mud PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Sand, false, false), "wheel_disp_sand") == 0,
          "sand PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Grass, false, false), "wheel_disp_grass_dry") == 0,
          "dry grass PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Grass, false, true), "wheel_disp_grass_wet") == 0,
          "wet grass PTFX");
    Check(std::strcmp(WheelPtfxForSurface(WheelSurface::Wet, false, true), "wheel_disp_liquid_water_uw_puddle") == 0,
          "puddle wet PTFX");
  }

  // 2. Legacy recording fallback: DeriveWheelSlip from vehicle velocity, heading, wheel radius, and omega.
  {
    const float zero_vel[3] = {0.0f, 0.0f, 0.0f};
    const DerivedWheelSlip burn = DeriveWheelSlip(zero_vel, 0.0f, 0.35f, 45.0f, false, WheelSurface::Asphalt, false);
    Check(burn.active && burn.burnout && burn.longitudinal_slip > 0.7f && burn.skid_alpha > 0.5f,
          "stationary high-omega wheelspin detected as burnout with skid alpha");

    const float cruise_vel[3] = {0.0f, 0.0f, 14.0f};  // 14 m/s along +Z (heading=0), omega = 14 / 0.35 = 40 rad/s
    const DerivedWheelSlip cruise = DeriveWheelSlip(cruise_vel, 0.0f, 0.35f, 40.0f, false, WheelSurface::Asphalt, false);
    Check(!cruise.active && !cruise.burnout, "steady asphalt cruise produces no slip");

    // Same steady cruise on beach sand kicks up sand spray.
    const DerivedWheelSlip sand_cruise = DeriveWheelSlip(cruise_vel, 0.0f, 0.35f, 40.0f, false, WheelSurface::Sand, false);
    Check(sand_cruise.active && sand_cruise.combined_slip > 0.4f, "fast cruise on sand kicks up sand FX");

    // Sideways drift on asphalt (moving +X at 8 m/s while pointing +Z).
    const float drift_vel[3] = {8.0f, 0.0f, 6.0f};
    const DerivedWheelSlip drift = DeriveWheelSlip(drift_vel, 0.0f, 0.35f, 18.0f, false, WheelSurface::Asphalt, false);
    Check(drift.active && drift.lateral_slip > 0.8f && drift.skid_alpha > 0.6f, "drift detected with skid marks");
  }

  // 3. Backward-scrub decal lifecycle tracker.
  {
    DecalRewindTracker tracker;
    std::vector<int> rm_handles;
    std::vector<ClearZone> zones;
    Check(!tracker.Step(10.0, &rm_handles, &zones), "forward step needs no rewind");
    tracker.RecordStamp({10.0, 101, {1.0f, 0.0f, 1.0f}, 1.0f, 5001});
    tracker.RecordStamp({20.0, 102, {5.0f, 0.0f, 1.0f}, 1.0f, 5002});
    tracker.RecordStamp({25.0, 103, {5.5f, 0.0f, 1.2f}, 1.0f, 5003});
    Check(!tracker.Step(30.0, &rm_handles, &zones), "advancing to frame 30 keeps all 3 stamps");
    Check(tracker.active_count() == 3, "3 active stamps");

    // Scrub backwards to frame 15: stamps at 20 and 25 must be removed and merged into 1 clear zone!
    Check(tracker.Step(15.0, &rm_handles, &zones), "backward scrub detects stale decals");
    Check(rm_handles.size() == 2 && rm_handles[0] == 5002 && rm_handles[1] == 5003, "stale decal handles reported");
    Check(zones.size() == 1, "nearby stale decals merged into single clear zone");
    Check(tracker.active_count() == 1 && tracker.HasStamp(101) && !tracker.HasStamp(102),
          "only stamp at frame 10 remains active");
  }

  // 4. Ped stains & vehicle dirt interpolation + backward-scrub clear detection.
  {
    WorldPedStains ps;
    ps.item = 2;
    ps.keys.push_back({0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0});
    ps.keys.push_back({60, 0.8f, 1.2f, 0.6f, 0.9f, 0.5f, 0x7u});
    const PedStainKey mid = PedStainsAt(ps, 30.0);
    Check(Near(mid.wetness, 0.4f) && Near(mid.blood, 0.45f) && Near(mid.sweat, 0.3f), "ped stains interpolate smoothly");
    Check(PedStainsNeedClear(ps.keys[1], ps.keys[0]), "scrubbing from bloody/wet to clean triggers clear");
    Check(!PedStainsNeedClear(ps.keys[0], ps.keys[1]), "advancing from clean to bloody does not clear");

    WorldVehicleDirt vd;
    vd.item = 4;
    vd.keys.push_back({0, 1.0f, 0.0f, 0.0f});
    vd.keys.push_back({100, 11.0f, 0.8f, 0.4f});
    const VehicleDirtKey vmid = VehicleDirtAt(vd, 50.0);
    Check(Near(vmid.dirt, 6.0f) && Near(vmid.mud, 0.4f), "vehicle dirt/mud interpolates");
    Check(VehicleDirtNeedsWash(vd.keys[1], vd.keys[0]), "scrubbing from dirty/bloody to clean triggers wash");
  }

  // 5. Film JSON roundtrip, backward compatibility, and TrimWheelFxAndStains.
  {
    Film film = GameFilm();
    WorldWheelFx fx;
    fx.item = 3;
    WheelFxEvent e;
    e.frame = 20;
    e.wheel = 2;
    e.surface = WheelSurface::Sand;
    e.at[0] = -10.5f; e.at[1] = 1.2f; e.at[2] = 44.0f;
    e.heading = 1.25f;
    e.slip = 0.85f;
    e.scale = 1.1f;
    e.skid_width = 0.30f;
    e.skid_alpha = 0.72f;
    e.color[0] = 220; e.color[1] = 195; e.color[2] = 140;
    e.burnout = true;
    fx.events.push_back(e);
    film.shots[0].wheel_fx.push_back(fx);

    WorldPedStains ps;
    ps.item = 1;
    ps.keys.push_back({10, 0.5f, 0.9f, 0.4f, 0.6f, 0.2f, 0x3u});
    film.shots[0].ped_stains.push_back(ps);

    WorldVehicleDirt vd;
    vd.item = 3;
    vd.keys.push_back({15, 9.5f, 0.7f, 0.25f});
    film.shots[0].vehicle_dirt.push_back(vd);

    const std::string json = FilmToText(film);
    Check(json.find("\"world_wheel_fx\"") != std::string::npos, "JSON writes world_wheel_fx");
    Check(json.find("\"world_ped_stains\"") != std::string::npos, "JSON writes world_ped_stains");
    Check(json.find("\"world_vehicle_dirt\"") != std::string::npos, "JSON writes world_vehicle_dirt");

    Film loaded;
    std::string err;
    Check(FilmFromText(json, &loaded, &err), "JSON reads back cleanly");
    Check(SameFilm(film, loaded), "SameFilm matches roundtrip");
    Check(loaded.shots[0].wheel_fx.size() == 1 && loaded.shots[0].wheel_fx[0].events[0].surface == WheelSurface::Sand,
          "wheel_fx surface survives roundtrip");

    TrimWheelFxAndStains(&loaded.shots[0], 10, 30);
    Check(loaded.shots[0].wheel_fx.size() == 1 && loaded.shots[0].wheel_fx[0].events[0].frame == 10,
          "TrimWheelFxAndStains shifts wheel_fx frame");
    Check(loaded.shots[0].ped_stains.size() == 1 && loaded.shots[0].ped_stains[0].keys[0].frame == 0,
          "TrimWheelFxAndStains preserves ped_stains at trim start");

    Film legacy = GameFilm();
    const std::string legacy_json = FilmToText(legacy);
    Check(legacy_json.find("\"world_wheel_fx\"") == std::string::npos, "empty wheel_fx omitted");
    Film legacy_loaded;
    Check(FilmFromText(legacy_json, &legacy_loaded, &err), "legacy film loads cleanly");
  }

  std::printf("wheel_fx_tests: %d checks, %d failed\n", g_checked, g_failed);
  return g_failed ? 1 : 0;
}
