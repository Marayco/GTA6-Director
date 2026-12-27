#include "core/scene_props.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/model_key.h"

namespace gta6d {
namespace {

constexpr float kDegree = 3.14159265358979f / 180.0f;
constexpr char kUntitled[] = "Prop";   // the name of one whose model has none

// A point of the box from the prop's origin, turned as the game turns an entity: about its length, about its side, then
// to its heading (the game's axes).
void Turned(const float point[3], float heading, const float tilt[2], float out[3]) {
  const float cp = std::cos(tilt[0] * kDegree), sp = std::sin(tilt[0] * kDegree);
  const float cr = std::cos(tilt[1] * kDegree), sr = std::sin(tilt[1] * kDegree);
  const float ch = std::cos(heading * kDegree), sh = std::sin(heading * kDegree);
  const float x = point[0] * cr + point[2] * sr;
  const float up = point[2] * cr - point[0] * sr;
  const float y = point[1] * cp - up * sp;
  out[0] = x * ch - y * sh;
  out[1] = x * sh + y * ch;
  out[2] = point[1] * sp + up * cp;
}

void Corner(const PropBox& box, int index, float out[3]) {
  constexpr bool kAcross[4] = {false, true, true, false};
  constexpr bool kAlong[4] = {false, false, true, true};
  out[0] = kAcross[index % 4] ? box.high[0] : box.low[0];
  out[1] = kAlong[index % 4] ? box.high[1] : box.low[1];
  out[2] = index >= 4 ? box.high[2] : box.low[2];
}

}  // namespace

int PropsIn(const Shot& shot) {
  return static_cast<int>(
      std::count_if(shot.items.begin(), shot.items.end(), [](const Item& item) { return item.kind == ItemKind::Prop; }));
}

bool UsableBox(const PropBox& box) {
  float most = 0;
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(box.low[i]) || !std::isfinite(box.high[i])) return false;
    const float size = box.high[i] - box.low[i];
    if (size < 0 || size > 500.0f || std::fabs(box.low[i]) > 500.0f) return false;
    most = std::max(most, size);
  }
  return most > 0.001f;
}

float FootBelowOrigin(const PropBox& box, const float tilt[2]) {
  float lowest = 0;
  for (int i = 0; i < 8; ++i) {
    float corner[3], at[3];
    Corner(box, i, corner);
    Turned(corner, 0, tilt, at);
    lowest = i == 0 ? at[2] : std::min(lowest, at[2]);
  }
  return -lowest;
}

void PropCorners(const PropBox& box, const float position[3], float heading, const float tilt[2], float corners[8][3]) {
  const float foot = FootBelowOrigin(box, tilt);
  for (int i = 0; i < 8; ++i) {
    float corner[3], at[3];
    Corner(box, i, corner);
    Turned(corner, heading, tilt, at);
    // The game's x, y (north) and z (up) are the director's x, -z and y.
    corners[i][0] = position[0] + at[0];
    corners[i][1] = position[1] + foot + at[2];
    corners[i][2] = position[2] - at[1];
  }
}

float PropHit(const PropBox& box, const float position[3], float heading, const float tilt[2], const float from[3],
              const float along[3], float grown) {
  // The line in the prop's own axes: its three axes are where one step along each of them comes to.
  float axes[3][3];
  for (int i = 0; i < 3; ++i) {
    const float unit[3] = {i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f};
    Turned(unit, heading, tilt, axes[i]);
  }
  const float start[3] = {from[0] - position[0], position[2] - from[2],
                          from[1] - position[1] - FootBelowOrigin(box, tilt)};
  const float way[3] = {along[0], -along[2], along[1]};
  float enters = 0, leaves = 1e9f;
  for (int i = 0; i < 3; ++i) {
    const float s = start[0] * axes[i][0] + start[1] * axes[i][1] + start[2] * axes[i][2];
    const float w = way[0] * axes[i][0] + way[1] * axes[i][1] + way[2] * axes[i][2];
    const float low = box.low[i] - grown, high = box.high[i] + grown;
    if (std::fabs(w) < 1e-6f) {
      if (s < low || s > high) return -1;
      continue;
    }
    const float a = (low - s) / w, b = (high - s) / w;
    enters = std::max(enters, std::min(a, b));
    leaves = std::min(leaves, std::max(a, b));
  }
  return enters <= leaves ? enters : -1;
}

bool VehicleBeforeProp(VehicleSize size, const float position[3], float heading, const float origin[3],
                       const float direction[3], float vehicle, float prop) {
  if (vehicle < 0 || vehicle >= prop) return false;
  const PropBox body{{-size.width / 2, -size.length / 2, 0}, {size.width / 2, size.length / 2, kVehicleUpright}};
  constexpr float kUpright[2] = {0, 0};
  const float meets = PropHit(body, position, heading / kDegree, kUpright, origin, direction, 0);
  return meets >= 0 && meets < prop;
}

float ClampTilt(float degrees) { return std::isfinite(degrees) ? std::clamp(degrees, -180.0f, 180.0f) : 0.0f; }

float ClampScreenBrightness(float brightness) {
  return std::isfinite(brightness) ? std::clamp(brightness, 0.0f, 100.0f) : 1.0f;
}

std::string FreePropName(const Shot& shot, const std::string& title) {
  const std::string base = title.empty() ? std::string(kUntitled) : title;
  const auto used = [&](const std::string& name) {
    return std::any_of(shot.items.begin(), shot.items.end(),
                       [&](const Item& item) { return item.kind == ItemKind::Prop && item.name == name; });
  };
  if (!used(base)) return base;
  for (int number = 2;; ++number) {
    const std::string name = base + " (" + std::to_string(number) + ")";
    if (!used(name)) return name;
  }
}

bool IsGivenPropName(const std::string& name, const std::string& title) {
  const std::string base = title.empty() ? std::string(kUntitled) : title;
  if (name == base) return true;
  const std::string open = base + " (";
  if (name.size() < open.size() + 2 || name.compare(0, open.size(), open) != 0 || name.back() != ')') return false;
  return std::all_of(name.begin() + static_cast<std::ptrdiff_t>(open.size()), name.end() - 1, [](char c) { return c >= '0' && c <= '9'; });
}

std::string PropSizeText(const PropBox& box) {
  const auto metres = [](float size) {
    char text[32];
    std::snprintf(text, sizeof(text), size < 0.1f ? "%.2f" : size < 99.0f ? "%.2g" : "%.0f", static_cast<double>(size));
    return std::string(text);
  };
  return metres(box.high[0] - box.low[0]) + " x " + metres(box.high[1] - box.low[1]) + " m, " + metres(box.high[2] - box.low[2]) + " m high";
}

Item CopyOfProp(const Item& prop, const float offset[3]) {
  Item copy = prop;
  copy.hidden = false;
  copy.locked = false;
  for (int i = 0; i < 3; ++i) copy.position[i] = prop.position[i] + offset[i];
  return copy;
}

const std::vector<ScreenMoviePreset>& ScreenMoviePresets() {
  static const std::vector<ScreenMoviePreset> kPresets = {
      {"set_dressing/dn02b_clb_1_loop", "Nine1Nine club loop", "Club LED"},
      {"set_dressing/dn02b_clb_1_play", "Nine1Nine club play", "Club LED"},
      {"set_dressing/dn03b_clb_1_main", "The Vault main screen", "Club LED"},
      {"set_dressing/dn03b_clb_1_dj", "The Vault DJ booth", "Club DJ"},
      {"set_dressing/dn03b_clb_1_small", "The Vault side screen", "Club LED"},
      {"set_dressing/dn03b_clb_1_outside", "The Vault outside", "Club LED"},
      {"set_dressing/sb13_bar_1_dj", "South Beach DJ screen", "Club DJ"},
      {"set_dressing/discofji_wndw", "Disco window visuals", "Club FX"},
      {"set_dressing/nm19_clb_1_tv_01", "Club screen 1", "Nine1Nine"},
      {"set_dressing/nm19_clb_1_tv_02", "Club screen 2", "Nine1Nine"},
      {"set_dressing/nm19_clb_1_tv_03", "Club screen 3", "Nine1Nine"},
      {"set_dressing/bk04_lobby", "Video wall lobby", "LED wall"},
      {"set_dressing/sb40_04_ext_nght", "Tower LED (night)", "Exterior"},
      {"set_dressing/sb40_04_ext_day", "Tower LED (day)", "Exterior"},
      {"set_dressing/bill_spr_1024", "Billboard wide (1024)", "Billboard"},
      {"set_dressing/bill_spr_0512", "Billboard medium (512)", "Billboard"},
      {"set_dressing/eris_atri", "Eris atrium display", "Display"},
      {"set_dressing/fleeca_digi", "Fleeca digital display", "Display"},
      {"ffx/ffx_directionalaudio_wave", "Audio wave pulse", "FX"},
      {"ffx/ffx_equipment_screennoiseloop01", "Static / signal noise", "FX"},
      {"arcadegames/bfyb_idle_screen_bink", "Arcade idle loop", "Arcade"},
      {"arcadegames/tj_menu_bink_1440", "Arcade menu (1440p)", "Arcade"},
      {"tv/brnd_vl_idnt_nght", "Vice Life Night ident", "TV"},
      {"tv/brnd_vl_idnt_beac", "Vice Life Beach ident", "TV"},
      {"tv/brnd_vl_idnt_cltr", "Vice Life Culture ident", "TV"},
  };
  return kPresets;
}

bool IsCustomScreenMovie(std::string_view normalized) {
  return normalized.size() > 5 && normalized.compare(0, 5, "file:") == 0;
}

std::string CustomScreenMovieFile(std::string_view normalized) {
  return IsCustomScreenMovie(normalized) ? std::string(normalized.substr(5)) : std::string();
}

bool ScreenMovieFromText(std::string_view text, std::string* out, std::string* error) {
  auto fail = [&](const char* why) {
    if (error) *error = why;
    return false;
  };
  size_t start = 0, end = text.size();
  while (start < end && static_cast<unsigned char>(text[start]) <= ' ') ++start;
  while (end > start && static_cast<unsigned char>(text[end - 1]) <= ' ') --end;
  // Strip optional surrounding quotes (e.g. from Explorer "Copy as path").
  if (end - start >= 2 && text[start] == '"' && text[end - 1] == '"') {
    ++start;
    --end;
  }
  if (start == end) return fail("Give a video path, 0x hash, or .bk2 file path.");
  const std::string_view raw = text.substr(start, end - start);
  const auto ascii_lower = [](char c) -> char {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
  };
  const bool has_file_prefix =
      raw.size() >= 5 && ascii_lower(raw[0]) == 'f' && ascii_lower(raw[1]) == 'i' && ascii_lower(raw[2]) == 'l' &&
      ascii_lower(raw[3]) == 'e' && raw[4] == ':';
  const bool has_drive_prefix =
      raw.size() >= 3 && ((raw[0] >= 'A' && raw[0] <= 'Z') || (raw[0] >= 'a' && raw[0] <= 'z')) && raw[1] == ':' &&
      (raw[2] == '\\' || raw[2] == '/');
  if (has_file_prefix || has_drive_prefix) {
    std::string path(has_file_prefix ? raw.substr(5) : raw);
    while (!path.empty() && static_cast<unsigned char>(path.front()) <= ' ') path.erase(path.begin());
    while (!path.empty() && static_cast<unsigned char>(path.back()) <= ' ') path.pop_back();
    if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
    for (char& c : path) {
      if (c == '\\') c = '/';
    }
    if (path.empty() || path.size() > 260) return fail("Custom video path must be 1 to 260 characters.");
    if (path.find("..") != std::string::npos) return fail("Custom video path cannot contain '..'.");
    for (const char c : path) {
      if (static_cast<unsigned char>(c) < 32) return fail("Custom video path contains invalid characters.");
    }
    std::string ext = path.size() >= 4 ? path.substr(path.size() - 4) : std::string();
    for (char& c : ext) c = ascii_lower(c);
    if (ext != ".bk2" && ext != ".bik") {
      return fail("Custom screen videos must be Bink (.bk2) files (convert MP4 with RAD Video Tools).");
    }
    if (out) *out = "file:" + path;
    return true;
  }

  std::string s(raw);
  for (char& c : s) {
    if (c == '\\') c = '/';
    else c = ascii_lower(c);
  }
  // Strip optional mount/folder prefix and .bk2 suffix the same way CDataFileMgr registers BINK_FILE entries.
  const size_t colon = s.find(':');
  if (colon != std::string::npos) {
    s = s.substr(colon + 1);
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
  }
  if (s.compare(0, 10, "$(common)/") == 0) s.erase(0, 10);
  if (s.compare(0, 7, "movies/") == 0) s.erase(0, 7);
  while (!s.empty() && s.front() == '/') s.erase(s.begin());
  if (s.size() > 4 && s.compare(s.size() - 4, 4, ".bk2") == 0) s.erase(s.size() - 4);
  if (s.empty() || s.size() > 128) return fail("Video path must be 1 to 128 characters.");
  if (s.find("..") != std::string::npos) return fail("Video path cannot contain '..'.");
  if (s.compare(0, 2, "0x") == 0) {
    if (s.size() != 10) return fail("A video hash is 0x followed by 8 hex digits.");
    for (size_t i = 2; i < 10; ++i) {
      const char c = s[i];
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return fail("A video hash must be hex digits.");
    }
    if (out) *out = std::move(s);
    return true;
  }
  for (const char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '/' || c == '-';
    if (!ok) return fail("Use letters, digits, '_', '-' and '/', or file:name.bk2 for custom videos.");
  }
  if (out) *out = std::move(s);
  return true;
}

uint32_t ScreenMovieHash(std::string_view normalized) {
  std::string clean;
  if (!ScreenMovieFromText(normalized, &clean)) return 0;
  if (IsCustomScreenMovie(clean)) {
    const uint32_t h = Joaat(clean);
    return h ? h : 1u;
  }
  if (clean.size() == 10 && clean[0] == '0' && clean[1] == 'x') {
    uint32_t hash = 0;
    for (size_t i = 2; i < 10; ++i) {
      const char c = clean[i];
      const uint32_t d = static_cast<uint32_t>(c <= '9' ? c - '0' : c - 'a' + 10);
      hash = (hash << 4) | d;
    }
    return hash;
  }
  return Joaat(clean);
}

std::string ScreenMovieTitle(std::string_view normalized) {
  if (normalized.empty()) return "Off";
  if (IsCustomScreenMovie(normalized)) {
    const std::string_view path = normalized.substr(5);
    const size_t slash = path.rfind('/');
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
  }
  for (const ScreenMoviePreset& preset : ScreenMoviePresets()) {
    if (normalized == preset.key) return preset.title;
  }
  const size_t slash = normalized.rfind('/');
  return std::string(slash == std::string_view::npos ? normalized : normalized.substr(slash + 1));
}

}  // namespace gta6d
