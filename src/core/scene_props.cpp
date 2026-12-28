#include "core/scene_props.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <utility>

#include "core/model_key.h"

namespace gta6d {
namespace {

constexpr float kDegree = 3.14159265358979f / 180.0f;
constexpr char kUntitled[] = "Prop";   // the name of one whose model has none
constexpr size_t kLongestScreenFile = 200;   // bytes of a video file's name

// A name Windows takes for a file in a folder: not one of its devices ("nul.bk2"), nor one with a character no name has.
bool IsPlainFileName(std::string_view name) {
  for (const char c : name) {
    if (static_cast<unsigned char>(c) < 32 || std::string_view("\"<>|?*/\\:").find(c) != std::string_view::npos) return false;
  }
  std::string stem(name.substr(0, name.find('.')));
  if (stem.empty() || stem.back() == ' ') return false;
  for (char& c : stem) c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
  if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return false;
  const bool numbered = stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0);
  return !(numbered && stem[3] >= '0' && stem[3] <= '9');
}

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

float ScreenLight(float model, float brightness) {
  return (std::isfinite(model) ? std::max(model, kScreenLight) : kScreenLight) * ClampScreenBrightness(brightness);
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

bool VideoPace::Runs(uint32_t frame, uint32_t frames, float rate, double seconds) {
  if (!begun_ || seconds < seen_ - 1e-6) {
    begun_ = true;
    last_ = frame;
    from_ = seconds;
    gone_ = 0;
  }
  seen_ = seconds;
  if (frames < 2 || !(rate > 0)) return false;
  const uint32_t on = (frame + frames - last_ % frames) % frames;   // over its end as well
  last_ = frame;
  if (on <= frames / 2) gone_ += on;
  return gone_ < std::floor((seconds - from_) * rate + 1e-3);
}

PropStand PropStandOf(std::string_view model) {
  // LED walls the game's maps turn themselves. Six lie on their back, their picture to the sky: tilted up at their front they
  // stand, with the picture behind them, so they are turned round too. Upside down in the game, one wants {-90, 0, 0} instead.
  // Three stand with the picture away from their front.
  constexpr PropStand kLies{90, 0, 180}, kTurned{0, 0, 180};
  static const std::pair<std::string_view, PropStand> kStands[] = {
      {"le_screen_b_club_large_b_01", kLies},
      {"le_screen_b_club_nine1nine_16x9_01", kLies},
      {"le_z_dn02b_clb_1_screen_01", kLies},
      {"le_screen_diodes_large_01a", kLies},
      {"le_screen_b_megamundo_02a", kLies},
      {"le_screen_b_ocean_view_hotel_04a", kLies},
      {"le_screen_b_sb_13_bld2_structure1a", kTurned},
      {"le_screen_b_sb_40_tower2_01", kTurned},
      {"le_z_sb01_screen_vip_01", kTurned},
  };
  for (const auto& [name, stand] : kStands) {
    if (name == model) return stand;
  }
  return {};
}

void StandNewProp(Item* item) {
  const PropStand stand = PropStandOf(item->kit);
  item->tilt[0] = stand.tilt;
  item->tilt[1] = stand.lean;
  if (stand.turn == 0) return;
  const float heading = std::fmod(item->heading + stand.turn, 360.0f);
  item->heading = heading < 0 ? heading + 360.0f : heading;
}

bool IsLedScreenModel(std::string_view model) {
  constexpr std::string_view kKnown[] = {
      "le_screen_b_club_large_a_01",
      "le_screen_b_club_large_b_01",
      "le_screen_b_club_small_a_01",
      "le_z_dn02b_clb_1_screen_01",
      "le_z_sb01_screen_vip_01",
      "le_screen_diodes_large_01a",
      "le_screen_b_megamundo_02a",
      "le_screen_b_ocean_view_hotel_04a",
      "le_screen_b_sb_13_bld2_structure1a",
      "le_screen_b_sb_40_tower2_01",
  };
  return std::find(std::begin(kKnown), std::end(kKnown), model) != std::end(kKnown);
}

bool ShowsVideo(std::string_view model) {
  constexpr std::string_view kSeen[] = {
      "prop_am_tv_01a",
      "prop_am_tv_01b",
      "prop_am_tv_02a",
      "prop_am_tv_02b",
      "prop_am_tv_02c",
      "prop_am_tv_03a",
      "prop_am_tv_03b",
      "prop_am_tv_04b",
      "prop_am_tv_06a",
      "prop_am_tv_06b",
      "prop_am_tv_08b",
      "prop_am_ld_tv_sn42_01a",
      "prop_am_monitor_lcd_01g",
      "prop_am_cctv_wall_01a",
      "prop_am_arcade_game_hunting_01a",
      "prop_am_atm_03a",
      "prop_am_atm_05a",
      "prop_am_atm_bankofliberty_01a",
      "prop_am_atm_bluecourt_01a",
      "prop_am_atm_conv_01a",
      "prop_am_atm_fircroft_01a",
      "prop_am_atm_fleeca_01a",
      "prop_am_atm_fleeca_02a",
      "prop_am_atm_generic_01a",
      "prop_am_atm_generic_02a",
      "prop_am_atm_heath_01a",
      "prop_am_atm_hobbsmilford_01a",
      "prop_am_atm_leonida_01a",
      "prop_am_atm_lombank_01a",
      "prop_am_atm_mazebank_01a",
      "prop_am_atm_shorefront_01a",
      "prop_am_smartphone_01a",
      "prop_am_smartphone_01a_case_01a",
      "prop_am_smartphone_01a_prologue",
      "prop_am_smartphone_02a",
      "prop_am_smartphone_03a",
      "prop_am_smartphone_04a",
      "prop_am_smartphone_05a",
  };
  return IsLedScreenModel(model) || std::find(std::begin(kSeen), std::end(kSeen), model) != std::end(kSeen);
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
  constexpr char kWhatToGive[] = "Give the game's name of a video, or the name of a .bk2 file in the Screens folder.";
  constexpr char kOnlyItsName[] = "Put the video into the Screens folder and give only its file name.";
  if (start == end) return fail(kWhatToGive);
  const auto ascii_lower = [](char c) -> char {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
  };
  std::string typed(text.substr(start, end - start));
  for (char& c : typed) {
    if (c == '\\') c = '/';
  }
  std::string s = typed;
  for (char& c : s) c = ascii_lower(c);
  const auto ends_with = [&s](std::string_view tail) {
    return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
  };

  // A video of the person's own is only the name of a file in the Screens folder. A film is passed on: a path in it could
  // have the game ask another computer for the file, and would tell the folders of whoever made the film.
  if (s.find("//") != std::string::npos || (s.size() >= 2 && s[1] == ':')) return fail(kOnlyItsName);
  const bool has_file_prefix = s.compare(0, 5, "file:") == 0;
  if (has_file_prefix || (s.find_first_of("/:") == std::string::npos && (ends_with(".bk2") || ends_with(".bik")))) {
    std::string name = has_file_prefix ? typed.substr(5) : typed;
    while (!name.empty() && static_cast<unsigned char>(name.front()) <= ' ') name.erase(name.begin());
    if (name.find_first_of("/:") != std::string::npos) return fail(kOnlyItsName);
    if (!ends_with(".bk2")) return fail("A video of your own has to be a Bink 2 file (.bk2).");
    if (name.size() > kLongestScreenFile) return fail("The file name is too long.");
    if (!IsPlainFileName(name)) return fail("That is not a file name.");
    if (out) *out = "file:" + name;
    return true;
  }

  // One of the game's: without the mount and folder before it and the .bk2 after it, as CDataFileMgr registers BINK_FILE
  // entries.
  const size_t colon = s.find(':');
  if (colon != std::string::npos) {
    if (colon + 1 >= s.size() || s[colon + 1] != '/') return fail(kWhatToGive);
    s = s.substr(colon + 2);
  }
  if (s.compare(0, 10, "$(common)/") == 0) s.erase(0, 10);
  if (s.compare(0, 7, "movies/") == 0) s.erase(0, 7);
  if (!s.empty() && s.front() == '/') s.erase(s.begin());
  if (ends_with(".bk2")) s.erase(s.size() - 4);
  if (s.empty() || s.size() > 128) return fail(kWhatToGive);
  if (s.compare(0, 2, "0x") == 0) {
    if (s.size() != 10) return fail("A video hash is 0x followed by 8 hex digits.");
    for (size_t i = 2; i < 10; ++i) {
      const char c = s[i];
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return fail("A video hash is 0x followed by 8 hex digits.");
    }
    if (out) *out = std::move(s);
    return true;
  }
  for (const char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '/' || c == '-';
    if (!ok) return fail(kWhatToGive);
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
    return CustomScreenMovieFile(normalized);
  }
  for (const ScreenMoviePreset& preset : ScreenMoviePresets()) {
    if (normalized == preset.key) return preset.title;
  }
  const size_t slash = normalized.rfind('/');
  return std::string(slash == std::string_view::npos ? normalized : normalized.substr(slash + 1));
}

}  // namespace gta6d
