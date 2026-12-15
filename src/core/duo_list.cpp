#include "core/duo_list.h"

#include <cmath>
#include <cstdlib>
#include <set>

namespace gta6d {
namespace {

constexpr float kPi = 3.14159265358979f;

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

bool ParseHash(std::string_view text, uint32_t* out) {
  if (text.size() < 3 || text.size() > 10 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
  uint32_t value = 0;
  for (const char c : text.substr(2)) {
    uint32_t digit = 0;
    if (c >= '0' && c <= '9') {
      digit = static_cast<uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<uint32_t>(c - 'a') + 10;
    } else if (c >= 'A' && c <= 'F') {
      digit = static_cast<uint32_t>(c - 'A') + 10;
    } else {
      return false;
    }
    value = value * 16 + digit;
  }
  *out = value;
  return value != 0;
}

// "0.7": metres, more than nothing and less than ten.
bool ParseApart(std::string_view text, float* out) {
  if (text.empty() || text.size() > 12) return false;
  for (const char c : text) {
    if ((c < '0' || c > '9') && c != '.') return false;
  }
  const std::string copy(text);
  const float value = std::strtof(copy.c_str(), nullptr);
  if (!(value > 0.0f) || value >= 10.0f) return false;
  *out = value;
  return true;
}

std::vector<std::string_view> Parts(std::string_view line) {
  std::vector<std::string_view> parts;
  size_t at = 0;
  while (true) {
    const size_t bar = line.find('|', at);
    parts.push_back(Trimmed(line.substr(at, bar == std::string_view::npos ? bar : bar - at)));
    if (bar == std::string_view::npos) break;
    at = bar + 1;
  }
  return parts;
}

}  // namespace

std::vector<Duo> ParseDuos(std::string_view text) {
  std::vector<Duo> duos;
  std::set<std::string> seen;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = Trimmed(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line.front() == '#') continue;
    const std::vector<std::string_view> parts = Parts(line);
    if (parts.size() != 6) continue;
    Duo duo;
    duo.group = std::string(parts[0]);
    duo.name = std::string(parts[1]);
    if (duo.group.empty() || duo.name.empty()) continue;
    if (!ParseHash(parts[2], &duo.left) || !ParseHash(parts[3], &duo.right) || !ParseApart(parts[4], &duo.apart)) continue;
    if (parts[5] == "side") {
      duo.stand = DuoStand::Side;
    } else if (parts[5] == "face") {
      duo.stand = DuoStand::Face;
    } else {
      continue;
    }
    if (!seen.insert(duo.group + "|" + duo.name).second) continue;
    duos.push_back(std::move(duo));
  }
  return duos;
}

std::vector<Duo> ResolveDuos(std::vector<Duo> duos, const std::vector<Scene>& scenes) {
  std::vector<Duo> known;
  for (Duo& duo : duos) {
    for (const Scene& scene : scenes) {
      if (scene.hash == duo.left && duo.left_path.empty()) duo.left_path = scene.path;
      if (scene.hash == duo.right && duo.right_path.empty()) duo.right_path = scene.path;
    }
    if (!duo.left_path.empty() && !duo.right_path.empty()) known.push_back(std::move(duo));
  }
  return known;
}

std::vector<std::string> DuoGroups(const std::vector<Duo>& duos) {
  std::vector<std::string> groups;
  for (const Duo& duo : duos) {
    bool listed = false;
    for (const std::string& group : groups) listed = listed || group == duo.group;
    if (!listed) groups.push_back(duo.group);
  }
  return groups;
}

void DuoSpots(const Duo& duo, const float middle[3], float degrees, DuoSpot* left, DuoSpot* right) {
  const float radians = degrees * kPi / 180.0f;
  // Facing `degrees` one looks along (-sin, 0, -cos); one's right is (cos, 0, -sin).
  const float right_x = std::cos(radians);
  const float right_z = -std::sin(radians);
  const float half = duo.apart * 0.5f;
  left->position[0] = middle[0] - right_x * half;
  left->position[1] = middle[1];
  left->position[2] = middle[2] - right_z * half;
  right->position[0] = middle[0] + right_x * half;
  right->position[1] = middle[1];
  right->position[2] = middle[2] + right_z * half;
  auto turned = [](float value) {
    value = std::fmod(value, 360.0f);
    return value < 0 ? value + 360.0f : value;
  };
  if (duo.stand == DuoStand::Face) {
    // The left one looks to the pair's right, the right one to its left.
    left->degrees = turned(degrees - 90.0f);
    right->degrees = turned(degrees + 90.0f);
  } else {
    left->degrees = turned(degrees);
    right->degrees = turned(degrees);
  }
}

float DuoFacing(const float first[3], const float second[3], const float camera[3], float otherwise) {
  const float line_x = second[0] - first[0];
  const float line_z = second[2] - first[2];
  if (line_x * line_x + line_z * line_z < 0.05f * 0.05f) return otherwise;
  // One of the two ways square to the line: the one the camera is on the side of.
  float ahead_x = -line_z;
  float ahead_z = line_x;
  const float to_camera_x = camera[0] - (first[0] + second[0]) * 0.5f;
  const float to_camera_z = camera[2] - (first[2] + second[2]) * 0.5f;
  if (ahead_x * to_camera_x + ahead_z * to_camera_z < 0.0f) {
    ahead_x = -ahead_x;
    ahead_z = -ahead_z;
  }
  // Facing h one looks along (-sin h, 0, -cos h).
  const float degrees = std::atan2(-ahead_x, -ahead_z) * 180.0f / kPi;
  return degrees < 0 ? degrees + 360.0f : degrees;
}

bool FirstStandsLeft(const float first[3], const float second[3], float degrees) {
  const float radians = degrees * kPi / 180.0f;
  const float right_x = std::cos(radians);
  const float right_z = -std::sin(radians);
  const float along = (second[0] - first[0]) * right_x + (second[2] - first[2]) * right_z;
  return along >= 0.0f;
}

}  // namespace gta6d
