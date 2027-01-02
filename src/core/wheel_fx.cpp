#include "core/wheel_fx.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/model_key.h"

namespace gta6d {
namespace {

bool SameOwner(const Shot& shot, int by) {
  if (by == 0) return false;
  return std::any_of(shot.items.begin(), shot.items.end(), [by](const Item& item) { return item.id == by; });
}

float Lerp(float a, float b, float t) { return a + (b - a) * t; }

bool InSet(uint32_t h, const uint32_t* list, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (list[i] == h) return true;
  }
  return false;
}

}  // namespace

WheelSurface ClassifySurfaceMaterial(uint32_t material_hash, bool wet_ground, bool in_water) {
  if (in_water) return WheelSurface::Wet;

  static const uint32_t kWater[] = {
      Joaat("water"), Joaat("puddle"), Joaat("water_shallow"), Joaat("water_deep"), Joaat("marsh"), Joaat("marsh_deep"),
  };
  if (InSet(material_hash, kWater, sizeof(kWater) / sizeof(kWater[0]))) return WheelSurface::Wet;

  static const uint32_t kSand[] = {
      Joaat("sand"),         Joaat("sand_loose"),   Joaat("sand_compact"), Joaat("sand_wet"),
      Joaat("sand_track"),   Joaat("sand_dry_deep"), Joaat("sand_wet_deep"), Joaat("beach_sand"),
      Joaat("sand_soft"),    Joaat("sand_hard"),
  };
  if (InSet(material_hash, kSand, sizeof(kSand) / sizeof(kSand[0]))) return WheelSurface::Sand;

  static const uint32_t kGrass[] = {
      Joaat("grass"),        Joaat("grass_short"),  Joaat("grass_long"),   Joaat("grass_dry"),
      Joaat("grass_wet"),    Joaat("leaves"),       Joaat("leaves_dry"),   Joaat("leaves_wet"),
      Joaat("foliage"),      Joaat("bushes"),       Joaat("hay"),          Joaat("twigs"),
  };
  if (InSet(material_hash, kGrass, sizeof(kGrass) / sizeof(kGrass[0]))) return WheelSurface::Grass;

  static const uint32_t kDirt[] = {
      Joaat("dirt"),         Joaat("dirt_track"),   Joaat("mud_hard"),     Joaat("mud_pothole"),
      Joaat("mud_soft"),     Joaat("mud_deep"),     Joaat("mud_underwater"), Joaat("soil"),
      Joaat("clay_hard"),    Joaat("clay_soft"),    Joaat("gravel_small"), Joaat("gravel_large"),
      Joaat("gravel_deep"),  Joaat("gravel_train_track"), Joaat("gravel"), Joaat("rock_mossy"),
  };
  if (InSet(material_hash, kDirt, sizeof(kDirt) / sizeof(kDirt[0]))) return WheelSurface::Dirt;

  // Known hard/asphalt surfaces or unrecognized hard road surfaces default to Asphalt (or Wet when rain-slicked).
  return wet_ground ? WheelSurface::Wet : WheelSurface::Asphalt;
}

const char* WheelSurfaceName(WheelSurface surface) {
  switch (surface) {
    case WheelSurface::Asphalt: return "asphalt";
    case WheelSurface::Dirt: return "dirt";
    case WheelSurface::Sand: return "sand";
    case WheelSurface::Grass: return "grass";
    case WheelSurface::Wet: return "wet";
  }
  return "asphalt";
}

bool ParseWheelSurface(const std::string& name, WheelSurface* out) {
  if (!out) return false;
  if (name == "asphalt") { *out = WheelSurface::Asphalt; return true; }
  if (name == "dirt") { *out = WheelSurface::Dirt; return true; }
  if (name == "sand") { *out = WheelSurface::Sand; return true; }
  if (name == "grass") { *out = WheelSurface::Grass; return true; }
  if (name == "wet") { *out = WheelSurface::Wet; return true; }
  return false;
}

const char* WheelPtfxForSurface(WheelSurface surface, bool burnout, bool wet) {
  switch (surface) {
    case WheelSurface::Asphalt:
      if (wet && !burnout) return "wheel_disp_generic_hard_wet";
      return "wheel_burnout_hard";
    case WheelSurface::Dirt:
      return wet ? "wheel_disp_mud_soft" : "wheel_disp_dirt_dry";
    case WheelSurface::Sand:
      return "wheel_disp_sand";
    case WheelSurface::Grass:
      return wet ? "wheel_disp_grass_wet" : "wheel_disp_grass_dry";
    case WheelSurface::Wet:
      return burnout ? "wheel_disp_generic_hard_wet" : "wheel_disp_liquid_water_uw_puddle";
  }
  return "wheel_burnout_hard";
}

void DefaultWheelColor(WheelSurface surface, bool wet, uint8_t out_rgb[3]) {
  if (!out_rgb) return;
  switch (surface) {
    case WheelSurface::Asphalt:
      out_rgb[0] = 230; out_rgb[1] = 230; out_rgb[2] = 235;
      break;
    case WheelSurface::Dirt:
      out_rgb[0] = wet ? 92 : 155;
      out_rgb[1] = wet ? 72 : 126;
      out_rgb[2] = wet ? 52 : 92;
      break;
    case WheelSurface::Sand:
      out_rgb[0] = wet ? 176 : 226;
      out_rgb[1] = wet ? 158 : 208;
      out_rgb[2] = wet ? 124 : 168;
      break;
    case WheelSurface::Grass:
      out_rgb[0] = 112; out_rgb[1] = 148; out_rgb[2] = 84;
      break;
    case WheelSurface::Wet:
      out_rgb[0] = 210; out_rgb[1] = 225; out_rgb[2] = 240;
      break;
  }
}

DerivedWheelSlip DeriveWheelSlip(const float velocity_xyz[3], float heading_rad, float wheel_radius, float wheel_omega,
                                 bool recorded_burnout, WheelSurface surface, bool wet) {
  DerivedWheelSlip out;
  const float vx = velocity_xyz ? velocity_xyz[0] : 0.0f;
  const float vz = velocity_xyz ? velocity_xyz[2] : 0.0f;
  const float r = std::clamp(wheel_radius > 0.05f ? wheel_radius : 0.35f, 0.1f, 1.5f);
  const float omega = std::isfinite(wheel_omega) ? wheel_omega : 0.0f;

  // Director axes: heading 0 = +Z forward, +X right (matches drive_plan/vehicles conventions).
  const float fwd_x = -std::sin(heading_rad);
  const float fwd_z = std::cos(heading_rad);
  const float right_x = std::cos(heading_rad);
  const float right_z = std::sin(heading_rad);

  out.forward_speed = vx * fwd_x + vz * fwd_z;
  out.lateral_speed = std::fabs(vx * right_x + vz * right_z);
  const float speed = std::hypot(vx, vz);
  const float tread_speed = std::fabs(omega) * r;

  // Longitudinal slip from wheel rotational speed vs ground forward speed (works for stationary burnouts too!).
  const float speed_diff = std::fabs(tread_speed - std::fabs(out.forward_speed));
  if (recorded_burnout) {
    out.burnout = true;
    out.longitudinal_slip = 1.0f;
  } else if (tread_speed > 4.0f && speed_diff > 2.2f) {
    const float denom = std::max(3.5f, std::max(tread_speed, std::fabs(out.forward_speed)));
    out.longitudinal_slip = std::clamp((speed_diff - 1.5f) / denom, 0.0f, 1.0f);
    if (speed < 3.0f && tread_speed > 5.0f) out.burnout = true;
  }

  // Lateral slip from drift / hard cornering.
  const float lat_thresh = std::max(1.8f, 0.14f * speed);
  if (out.lateral_speed > lat_thresh) {
    out.lateral_slip = std::clamp((out.lateral_speed - lat_thresh) / 4.5f, 0.0f, 1.0f);
  }

  // Loose/wet surfaces also kick up dust/sand/grass/water spray while rolling quickly even without full burnout.
  float surface_kick = 0.0f;
  if (surface == WheelSurface::Dirt || surface == WheelSurface::Sand || surface == WheelSurface::Grass ||
      surface == WheelSurface::Wet || wet) {
    if (speed > 4.5f) {
      surface_kick = std::clamp((speed - 4.5f) / 18.0f, 0.0f, 0.75f);
    }
  }

  out.combined_slip = std::clamp(std::max({out.longitudinal_slip, out.lateral_slip, surface_kick}), 0.0f, 1.0f);
  out.active = out.combined_slip >= 0.12f;
  if (out.active) {
    out.ptfx_scale = 0.45f + 0.85f * out.combined_slip;
    // Skid marks on asphalt/dirt/sand/grass whenever longitudinal or lateral slip is significant.
    const float mark_slip = std::max(out.longitudinal_slip, out.lateral_slip);
    out.skid_alpha = mark_slip >= 0.18f ? std::clamp(mark_slip * (wet ? 0.65f : 0.95f), 0.0f, 1.0f) : 0.0f;
  }
  return out;
}

void WheelFxLog::Add(int vehicle_key, const RecordedWheelFxEvent& ev) {
  if (!std::isfinite(ev.seconds) || ev.wheel >= 4 || ev.slip < 0.10f) return;
  Track* tr = nullptr;
  for (Track& t : tracks_) {
    if (t.vehicle_key == vehicle_key) {
      tr = &t;
      break;
    }
  }
  if (!tr) {
    tracks_.push_back({vehicle_key});
    tr = &tracks_.back();
  }
  if (tr->events.size() >= kMostEvents) return;
  if (tr->last_s[ev.wheel] >= 0.0 && ev.seconds - tr->last_s[ev.wheel] < kMinInterval) return;
  tr->last_s[ev.wheel] = ev.seconds;
  tr->events.push_back(ev);
}

void WheelFxLog::PruneBefore(double cutoff_s) {
  for (Track& t : tracks_) {
    t.events.erase(std::remove_if(t.events.begin(), t.events.end(),
                                  [cutoff_s](const RecordedWheelFxEvent& e) { return e.seconds < cutoff_s; }),
                   t.events.end());
  }
  tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(), [](const Track& t) { return t.events.empty(); }),
                tracks_.end());
}

std::vector<RecordedWheelFx> WheelFxLog::Kept() const {
  std::vector<RecordedWheelFx> out;
  for (const Track& t : tracks_) {
    if (t.events.empty()) continue;
    out.push_back({t.vehicle_key, t.events});
  }
  return out;
}

size_t WheelFxLog::count() const {
  size_t n = 0;
  for (const Track& t : tracks_) n += t.events.size();
  return n;
}

void PedStainLog::Look(int ped_key, const RecordedPedStainSample& s) {
  if (!std::isfinite(s.seconds)) return;
  RecordedPedStains* tr = nullptr;
  for (RecordedPedStains& t : tracks_) {
    if (t.ped_key == ped_key) {
      tr = &t;
      break;
    }
  }
  if (!tr) {
    tracks_.push_back({ped_key});
    tr = &tracks_.back();
  }
  if (tr->samples.size() >= kMostSamples) return;
  if (!tr->samples.empty()) {
    const RecordedPedStainSample& prev = tr->samples.back();
    if (s.seconds - prev.seconds < kMinInterval) return;
    const bool changed = std::fabs(s.wetness - prev.wetness) > 0.03f ||
                         std::fabs(s.wet_height - prev.wet_height) > 0.04f ||
                         std::fabs(s.sweat - prev.sweat) > 0.04f ||
                         std::fabs(s.blood - prev.blood) > 0.03f ||
                         std::fabs(s.dirt - prev.dirt) > 0.03f ||
                         s.zone_mask != prev.zone_mask;
    if (!changed) return;
  }
  tr->samples.push_back(s);
}

void PedStainLog::PruneBefore(double cutoff_s) {
  for (RecordedPedStains& t : tracks_) {
    int carry = -1;
    for (size_t i = 0; i < t.samples.size(); ++i) {
      if (t.samples[i].seconds <= cutoff_s) carry = static_cast<int>(i);
    }
    std::vector<RecordedPedStainSample> kept;
    if (carry >= 0) {
      RecordedPedStainSample c = t.samples[static_cast<size_t>(carry)];
      c.seconds = cutoff_s;
      kept.push_back(c);
    }
    for (const RecordedPedStainSample& s : t.samples) {
      if (s.seconds > cutoff_s) kept.push_back(s);
    }
    t.samples = std::move(kept);
  }
}

std::vector<RecordedPedStains> PedStainLog::Kept() const {
  std::vector<RecordedPedStains> out;
  for (const RecordedPedStains& t : tracks_) {
    if (t.samples.empty()) continue;
    // Omit completely clean, unchanging peds (all zero across the whole recording).
    const bool any_nonzero = std::any_of(t.samples.begin(), t.samples.end(), [](const RecordedPedStainSample& s) {
      return s.wetness > 0.01f || s.sweat > 0.01f || s.blood > 0.01f || s.dirt > 0.01f || s.zone_mask != 0;
    });
    if (any_nonzero) out.push_back(t);
  }
  return out;
}

void VehicleDirtLog::Look(int vehicle_key, const RecordedVehicleDirtSample& s) {
  if (!std::isfinite(s.seconds)) return;
  RecordedVehicleDirt* tr = nullptr;
  for (RecordedVehicleDirt& t : tracks_) {
    if (t.vehicle_key == vehicle_key) {
      tr = &t;
      break;
    }
  }
  if (!tr) {
    tracks_.push_back({vehicle_key});
    tr = &tracks_.back();
  }
  if (tr->samples.size() >= kMostSamples) return;
  if (!tr->samples.empty()) {
    const RecordedVehicleDirtSample& prev = tr->samples.back();
    if (s.seconds - prev.seconds < kMinInterval) return;
    const bool changed = std::fabs(s.dirt - prev.dirt) > 0.20f ||
                         std::fabs(s.mud - prev.mud) > 0.03f ||
                         std::fabs(s.blood - prev.blood) > 0.03f;
    if (!changed) return;
  }
  tr->samples.push_back(s);
}

void VehicleDirtLog::PruneBefore(double cutoff_s) {
  for (RecordedVehicleDirt& t : tracks_) {
    int carry = -1;
    for (size_t i = 0; i < t.samples.size(); ++i) {
      if (t.samples[i].seconds <= cutoff_s) carry = static_cast<int>(i);
    }
    std::vector<RecordedVehicleDirtSample> kept;
    if (carry >= 0) {
      RecordedVehicleDirtSample c = t.samples[static_cast<size_t>(carry)];
      c.seconds = cutoff_s;
      kept.push_back(c);
    }
    for (const RecordedVehicleDirtSample& s : t.samples) {
      if (s.seconds > cutoff_s) kept.push_back(s);
    }
    t.samples = std::move(kept);
  }
}

std::vector<RecordedVehicleDirt> VehicleDirtLog::Kept() const {
  std::vector<RecordedVehicleDirt> out;
  for (const RecordedVehicleDirt& t : tracks_) {
    if (t.samples.empty()) continue;
    const bool any_nonzero = std::any_of(t.samples.begin(), t.samples.end(), [](const RecordedVehicleDirtSample& s) {
      return s.dirt > 0.05f || s.mud > 0.01f || s.blood > 0.01f;
    });
    if (any_nonzero) out.push_back(t);
  }
  return out;
}

void StartLater(std::vector<RecordedWheelFx>* fx, double seconds) {
  if (!fx) return;
  for (RecordedWheelFx& t : *fx) {
    for (RecordedWheelFxEvent& e : t.events) e.seconds += seconds;
  }
}

void StartLater(std::vector<RecordedPedStains>* stains, double seconds) {
  if (!stains) return;
  for (RecordedPedStains& t : *stains) {
    for (RecordedPedStainSample& s : t.samples) s.seconds += seconds;
  }
}

void StartLater(std::vector<RecordedVehicleDirt>* dirt, double seconds) {
  if (!dirt) return;
  for (RecordedVehicleDirt& t : *dirt) {
    for (RecordedVehicleDirtSample& s : t.samples) s.seconds += seconds;
  }
}

std::vector<WorldWheelFx> WheelFxOfTake(const std::vector<RecordedWheelFx>& fx, int fps, int by, int default_item) {
  std::vector<WorldWheelFx> out;
  if (fx.empty() || fps <= 0) return out;
  for (const RecordedWheelFx& src : fx) {
    if (src.empty()) continue;
    WorldWheelFx dst;
    dst.item = src.vehicle_key > 0 ? src.vehicle_key : default_item;
    dst.by = by;
    dst.take = by != 0;
    dst.events.reserve(src.events.size());
    for (const RecordedWheelFxEvent& e : src.events) {
      WheelFxEvent we;
      we.frame = std::max(0, static_cast<int>(std::llround(e.seconds * static_cast<double>(fps))));
      we.wheel = e.wheel;
      we.surface = e.surface;
      std::memcpy(we.at, e.at, sizeof we.at);
      we.heading = e.heading;
      we.slip = e.slip;
      we.scale = e.scale;
      we.skid_width = e.skid_width;
      we.skid_alpha = e.skid_alpha;
      std::memcpy(we.color, e.color, sizeof we.color);
      we.burnout = e.burnout;
      we.wet = e.wet;
      dst.events.push_back(we);
    }
    if (!dst.events.empty()) out.push_back(std::move(dst));
  }
  return out;
}

std::vector<WorldPedStains> PedStainsOfTake(const std::vector<RecordedPedStains>& stains, int fps, int by, int default_item) {
  std::vector<WorldPedStains> out;
  if (stains.empty() || fps <= 0) return out;
  for (const RecordedPedStains& src : stains) {
    if (src.empty()) continue;
    WorldPedStains dst;
    dst.item = src.ped_key > 0 ? src.ped_key : default_item;
    dst.by = by;
    dst.take = by != 0;
    for (const RecordedPedStainSample& s : src.samples) {
      const int frame = std::max(0, static_cast<int>(std::llround(s.seconds * static_cast<double>(fps))));
      PedStainKey k{frame, s.wetness, s.wet_height, s.sweat, s.blood, s.dirt, s.zone_mask};
      if (!dst.keys.empty() && dst.keys.back().frame == frame) dst.keys.back() = k;
      else dst.keys.push_back(k);
    }
    if (!dst.keys.empty()) out.push_back(std::move(dst));
  }
  return out;
}

std::vector<WorldVehicleDirt> VehicleDirtOfTake(const std::vector<RecordedVehicleDirt>& dirt, int fps, int by, int default_item) {
  std::vector<WorldVehicleDirt> out;
  if (dirt.empty() || fps <= 0) return out;
  for (const RecordedVehicleDirt& src : dirt) {
    if (src.empty()) continue;
    WorldVehicleDirt dst;
    dst.item = src.vehicle_key > 0 ? src.vehicle_key : default_item;
    dst.by = by;
    dst.take = by != 0;
    for (const RecordedVehicleDirtSample& s : src.samples) {
      const int frame = std::max(0, static_cast<int>(std::llround(s.seconds * static_cast<double>(fps))));
      VehicleDirtKey k{frame, s.dirt, s.mud, s.blood};
      if (!dst.keys.empty() && dst.keys.back().frame == frame) dst.keys.back() = k;
      else dst.keys.push_back(k);
    }
    if (!dst.keys.empty()) out.push_back(std::move(dst));
  }
  return out;
}

bool HasWheelFx(const Shot& shot, const WorldWheelFx& fx) {
  if (fx.events.empty()) return false;
  if (fx.take && fx.by != 0 && !SameOwner(shot, fx.by)) return false;
  return true;
}

bool HasPedStains(const Shot& shot, const WorldPedStains& stains) {
  if (stains.keys.empty()) return false;
  if (stains.take && stains.by != 0 && !SameOwner(shot, stains.by)) return false;
  return true;
}

bool HasVehicleDirt(const Shot& shot, const WorldVehicleDirt& dirt) {
  if (dirt.keys.empty()) return false;
  if (dirt.take && dirt.by != 0 && !SameOwner(shot, dirt.by)) return false;
  return true;
}

std::vector<WheelFxEvent> WheelFxActiveAt(const WorldWheelFx& fx, double frame, double window_frames) {
  std::vector<WheelFxEvent> out;
  if (fx.events.empty()) return out;
  // Keep latest active event per wheel within [frame - window_frames, frame + 0.5].
  bool has[4] = {};
  WheelFxEvent best[4];
  const double min_frame = frame - window_frames;
  const double max_frame = frame + 0.5;
  auto it = std::lower_bound(fx.events.begin(), fx.events.end(), min_frame,
                             [](const WheelFxEvent& e, double lo) { return static_cast<double>(e.frame) < lo; });
  for (; it != fx.events.end(); ++it) {
    const WheelFxEvent& e = *it;
    if (static_cast<double>(e.frame) > max_frame) break;
    if (e.wheel >= 4) continue;
    best[e.wheel] = e;
    has[e.wheel] = true;
  }
  for (int w = 0; w < 4; ++w) {
    if (has[w]) out.push_back(best[w]);
  }
  return out;
}

PedStainKey PedStainsAt(const WorldPedStains& stains, double frame) {
  if (stains.keys.empty()) return {};
  if (frame <= static_cast<double>(stains.keys.front().frame)) return stains.keys.front();
  if (frame >= static_cast<double>(stains.keys.back().frame)) return stains.keys.back();
  auto hi = std::upper_bound(stains.keys.begin(), stains.keys.end(), frame,
                             [](double f, const PedStainKey& k) { return f < static_cast<double>(k.frame); });
  const PedStainKey& a = *(hi - 1);
  const PedStainKey& b = *hi;
  const double span = static_cast<double>(b.frame - a.frame);
  const float t = span > 1e-6 ? static_cast<float>(std::clamp((frame - static_cast<double>(a.frame)) / span, 0.0, 1.0)) : 0.0f;
  PedStainKey out;
  out.frame = static_cast<int>(std::llround(frame));
  out.wetness = Lerp(a.wetness, b.wetness, t);
  out.wet_height = Lerp(a.wet_height, b.wet_height, t);
  out.sweat = Lerp(a.sweat, b.sweat, t);
  out.blood = Lerp(a.blood, b.blood, t);
  out.dirt = Lerp(a.dirt, b.dirt, t);
  out.zone_mask = t < 0.5f ? a.zone_mask : b.zone_mask;
  return out;
}

VehicleDirtKey VehicleDirtAt(const WorldVehicleDirt& dirt, double frame) {
  if (dirt.keys.empty()) return {};
  if (frame <= static_cast<double>(dirt.keys.front().frame)) return dirt.keys.front();
  if (frame >= static_cast<double>(dirt.keys.back().frame)) return dirt.keys.back();
  auto hi = std::upper_bound(dirt.keys.begin(), dirt.keys.end(), frame,
                             [](double f, const VehicleDirtKey& k) { return f < static_cast<double>(k.frame); });
  const VehicleDirtKey& a = *(hi - 1);
  const VehicleDirtKey& b = *hi;
  const double span = static_cast<double>(b.frame - a.frame);
  const float t = span > 1e-6 ? static_cast<float>(std::clamp((frame - static_cast<double>(a.frame)) / span, 0.0, 1.0)) : 0.0f;
  VehicleDirtKey out;
  out.frame = static_cast<int>(std::llround(frame));
  out.dirt = Lerp(a.dirt, b.dirt, t);
  out.mud = Lerp(a.mud, b.mud, t);
  out.blood = Lerp(a.blood, b.blood, t);
  return out;
}

bool PedStainsNeedClear(const PedStainKey& prev, const PedStainKey& want) {
  if (prev.blood > want.blood + 0.05f) return true;
  if (prev.dirt > want.dirt + 0.05f) return true;
  if (prev.wetness > want.wetness + 0.08f && want.wetness < 0.05f) return true;
  if ((prev.zone_mask & ~want.zone_mask) != 0) return true;
  return false;
}

bool VehicleDirtNeedsWash(const VehicleDirtKey& prev, const VehicleDirtKey& want) {
  return prev.blood > want.blood + 0.05f || prev.dirt > want.dirt + 1.0f;
}

bool DecalRewindTracker::HasStamp(uint64_t key) const {
  return stamp_keys_.find(key) != stamp_keys_.end();
}

void DecalRewindTracker::RecordStamp(const DecalStamp& stamp) {
  if (!stamp_keys_.insert(stamp.key).second) return;
  if (stamps_.size() >= 4096) {
    stamp_keys_.erase(stamps_.front().key);
    stamps_.pop_front();
  }
  stamps_.push_back(stamp);
}

bool DecalRewindTracker::Step(double frame, std::vector<int>* removed_handles, std::vector<ClearZone>* clear_zones) {
  if (removed_handles) removed_handles->clear();
  if (clear_zones) clear_zones->clear();
  const bool rewound = has_last_ && frame < last_frame_ - 1e-4;
  has_last_ = true;
  last_frame_ = frame;
  if (!rewound) return false;

  std::deque<DecalStamp> kept;
  for (const DecalStamp& s : stamps_) {
    if (s.frame > frame + 1e-4) {
      stamp_keys_.erase(s.key);
      if (removed_handles && s.handle > 0) removed_handles->push_back(s.handle);
      if (clear_zones) {
        // Deduplicate clear zones within 1.2 m so we issue minimal REMOVE_DECALS_IN_RANGE calls.
        bool merged = false;
        for (ClearZone& z : *clear_zones) {
          const float d = std::hypot(z.at[0] - s.at[0], z.at[1] - s.at[1], z.at[2] - s.at[2]);
          if (d <= 1.2f) {
            z.radius = std::max(z.radius, s.radius + d);
            merged = true;
            break;
          }
        }
        if (!merged) {
          ClearZone z;
          std::memcpy(z.at, s.at, sizeof z.at);
          z.radius = std::max(1.25f, s.radius);
          clear_zones->push_back(z);
        }
      }
    } else {
      kept.push_back(s);
    }
  }
  const bool had_stale = kept.size() != stamps_.size();
  stamps_.swap(kept);
  return had_stale;
}

void TrimWheelFxAndStains(Shot* shot, int first, int end) {
  if (!shot || first >= end) return;
  {
    std::vector<WorldWheelFx> kept;
    for (WorldWheelFx& fx : shot->wheel_fx) {
      std::vector<WheelFxEvent> evs;
      for (WheelFxEvent& e : fx.events) {
        if (e.frame >= first && e.frame < end) {
          e.frame -= first;
          evs.push_back(e);
        }
      }
      if (!evs.empty()) {
        fx.events = std::move(evs);
        kept.push_back(std::move(fx));
      }
    }
    shot->wheel_fx = std::move(kept);
  }
  {
    std::vector<WorldPedStains> kept;
    for (WorldPedStains& st : shot->ped_stains) {
      std::vector<PedStainKey> keys;
      const PedStainKey at_first = PedStainsAt(st, static_cast<double>(first));
      if (!st.keys.empty()) {
        PedStainKey k0 = at_first;
        k0.frame = 0;
        keys.push_back(k0);
      }
      for (const PedStainKey& k : st.keys) {
        if (k.frame > first && k.frame < end) {
          PedStainKey shifted = k;
          shifted.frame -= first;
          keys.push_back(shifted);
        }
      }
      if (!keys.empty()) {
        st.keys = std::move(keys);
        kept.push_back(std::move(st));
      }
    }
    shot->ped_stains = std::move(kept);
  }
  {
    std::vector<WorldVehicleDirt> kept;
    for (WorldVehicleDirt& vd : shot->vehicle_dirt) {
      std::vector<VehicleDirtKey> keys;
      if (!vd.keys.empty()) {
        VehicleDirtKey k0 = VehicleDirtAt(vd, static_cast<double>(first));
        k0.frame = 0;
        keys.push_back(k0);
      }
      for (const VehicleDirtKey& k : vd.keys) {
        if (k.frame > first && k.frame < end) {
          VehicleDirtKey shifted = k;
          shifted.frame -= first;
          keys.push_back(shifted);
        }
      }
      if (!keys.empty()) {
        vd.keys = std::move(keys);
        kept.push_back(std::move(vd));
      }
    }
    shot->vehicle_dirt = std::move(kept);
  }
}

}  // namespace gta6d
