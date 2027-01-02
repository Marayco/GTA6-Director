#include "core/places.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "core/stars.h"

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265358979f;

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

std::string Unquoted(std::string_view text) {
  text = Trimmed(text);
  if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
  return std::string(Trimmed(text));
}

bool Number(std::string_view text, float* value) {
  const std::string copy(Trimmed(text));
  if (copy.empty()) return false;
  char* end = nullptr;
  const float read = std::strtof(copy.c_str(), &end);
  if (end != copy.c_str() + copy.size() || !std::isfinite(read)) return false;
  *value = read;
  return true;
}

std::string Lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// The angle brought into (-pi, pi].
float Wrapped(float angle) {
  while (angle > kPi) angle -= 2.0f * kPi;
  while (angle <= -kPi) angle += 2.0f * kPi;
  return angle;
}

}  // namespace

std::vector<Place> ParsePlaces(std::string_view text, int* skipped) {
  std::vector<Place> places;
  int passed = 0;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = Trimmed(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line.front() == '#') continue;
    std::vector<std::string_view> fields;
    size_t from = 0;
    for (;;) {
      const size_t bar = line.find('|', from);
      fields.push_back(line.substr(from, bar == std::string_view::npos ? std::string_view::npos : bar - from));
      if (bar == std::string_view::npos) break;
      from = bar + 1;
    }
    Place place;
    float game_x = 0, game_y = 0, up = 0;
    if (fields.size() < 10 || fields.size() > 11 || !Number(fields[1], &game_x) || !Number(fields[2], &game_y) ||
        !Number(fields[3], &up)) {
      ++passed;
      continue;
    }
    place.id = Unquoted(fields[0]);
    place.region = Unquoted(fields[4]);
    place.category = Unquoted(fields[6]);
    place.flags = Unquoted(fields[7]);
    place.name = Unquoted(fields[8]);
    place.area = Unquoted(fields[9]);
    if (place.area.empty()) place.area = Unquoted(fields[5]);
    if (place.id.empty() || place.name.empty()) {
      ++passed;
      continue;
    }
    place.x = game_x;
    place.z = -game_y;
    place.height = up;
    place.preset = place.id[0] == 'P';
    if (fields.size() == 11) {
      float degrees = 0;
      if (!Number(fields[10], &degrees)) {
        ++passed;
        continue;
      }
      place.has_look = true;
      place.look = Wrapped(degrees * kPi / 180.0f);
    }
    places.push_back(std::move(place));
  }
  if (skipped) *skipped = passed;
  return places;
}

std::vector<std::string> SearchWordsOf(std::string_view typed) {
  std::vector<std::string> words;
  const std::string lowered = Lowered(typed);
  size_t at = 0;
  while (at < lowered.size()) {
    size_t end = lowered.find(' ', at);
    if (end == std::string::npos) end = lowered.size();
    if (end > at) words.push_back(lowered.substr(at, end - at));
    at = end + 1;
  }
  return words;
}

namespace {

bool ContainsLower(std::string_view hay, std::string_view needle) {
  if (needle.empty()) return true;
  if (needle.size() > hay.size()) return false;
  const size_t limit = hay.size() - needle.size();
  for (size_t i = 0; i <= limit; ++i) {
    size_t j = 0;
    while (j < needle.size()) {
      const unsigned char c = static_cast<unsigned char>(hay[i + j]);
      const unsigned char n = static_cast<unsigned char>(needle[j]);
      const char lo = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
      const char nlo = (n >= 'A' && n <= 'Z') ? static_cast<char>(n - 'A' + 'a') : static_cast<char>(n);
      if (lo != nlo) break;
      ++j;
    }
    if (j == needle.size()) return true;
  }
  return false;
}

}  // namespace

bool PlaceMatches(const Place& place, const std::vector<std::string>& words) {
  if (words.empty()) return true;
  for (const std::string& word : words) {
    if (!ContainsLower(place.name, word) && !ContainsLower(place.area, word) &&
        !ContainsLower(place.region, word) && !ContainsLower(place.category, word)) {
      return false;
    }
  }
  return true;
}

std::vector<int> PlaceOrder(const std::vector<Place>& places, const std::vector<int>& listed,
                            const std::vector<std::string>& stars) {
  const auto at = [&](int index) -> const Place& { return places[static_cast<size_t>(index)]; };
  std::vector<int> presets;
  std::vector<int> rest;
  for (const int index : listed) {
    if (index < 0 || index >= static_cast<int>(places.size())) continue;
    (at(index).preset ? presets : rest).push_back(index);
  }
  std::vector<int> order = StarredFirst(presets, [&](int index) { return IsStarred(stars, at(index).name); });
  const std::vector<int> others = StarredFirst(rest, [&](int index) { return IsStarred(stars, at(index).name); });
  order.insert(order.end(), others.begin(), others.end());
  return order;
}

PlaceView ViewOfPlace(const Place& place, float ground, float yaw, float back) {
  PlaceView view;
  // A camera with yaw y looks along (-sin y, -cos y): it stands back the other way. Nearer, it is lower, so
  // it looks down at the place as steeply.
  const float up = kPlaceViewUp * back / kPlaceViewBack;
  view.position[0] = place.x + back * std::sin(yaw);
  view.position[1] = ground + std::max(up, 2.5f);
  view.position[2] = place.z + back * std::cos(yaw);
  view.yaw = Wrapped(yaw);
  // Down at the middle of a person standing there, a metre over the ground.
  view.pitch = -std::atan2(view.position[1] - ground - 1.0f, back);
  return view;
}

std::vector<ViewTry> ViewTries(float yaw) {
  std::vector<ViewTry> tries;
  for (const float share : {1.0f, 0.5f, 0.25f}) {
    for (const int eighths : {0, 1, -1, 2, -2, 3, -3, 4}) {
      ViewTry one;
      one.yaw = Wrapped(yaw + static_cast<float>(eighths) * kPi / 4.0f);
      one.back = kPlaceViewBack * share;
      tries.push_back(one);
    }
  }
  return tries;
}

float FacingTheCamera(float yaw) { return Wrapped(yaw + kPi); }

std::vector<GroundAround> GroundRing() {
  std::vector<GroundAround> ring;
  for (const float radius : {15.0f, 30.0f, 45.0f}) {
    for (int k = 0; k < 8; ++k) {
      GroundAround spot;
      const float angle = static_cast<float>(k) * kPi / 4.0f;
      spot.dx = radius * std::sin(angle);
      spot.dz = radius * std::cos(angle);
      ring.push_back(spot);
    }
  }
  return ring;
}

int StreetBeside(float centre, const std::vector<GroundAround>& around) {
  bool any = false;
  float lowest = 0;
  for (const GroundAround& spot : around) {
    if (!spot.found || spot.water) continue;
    if (!any || spot.height < lowest) lowest = spot.height;
    any = true;
  }
  if (!any || centre <= lowest + kTowerRise) return -1;
  int best = -1;
  float nearest = 0;
  for (size_t i = 0; i < around.size(); ++i) {
    const GroundAround& spot = around[i];
    if (!spot.found || spot.water || spot.height > lowest + kStreetRise) continue;
    const float distance = std::sqrt(spot.dx * spot.dx + spot.dz * spot.dz);
    if (best < 0 || distance < nearest - 1e-3f) {
      best = static_cast<int>(i);
      nearest = distance;
    }
  }
  return best;
}

}  // namespace gta6d
