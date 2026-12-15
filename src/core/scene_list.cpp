#include "core/scene_list.h"

#include <set>

namespace gta6d {
namespace {

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

// "0x663E823F" as a number. False for anything else.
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
  return true;
}

}  // namespace

std::vector<Scene> ParseScenes(std::string_view text) {
  std::vector<Scene> scenes;
  std::set<std::string> seen;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = Trimmed(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line.front() == '#') continue;
    const size_t first = line.find('|');
    const size_t second = first == std::string_view::npos ? first : line.find('|', first + 1);
    if (second == std::string_view::npos) continue;
    Scene scene;
    scene.group = std::string(Trimmed(line.substr(0, first)));
    scene.name = std::string(Trimmed(line.substr(second + 1)));
    // A '/' would be another folder of the path.
    for (char& c : scene.name) {
      if (c == '/') c = '-';
    }
    for (char& c : scene.group) {
      if (c == '/') c = '-';
    }
    if (scene.group.empty() || scene.name.empty() || !ParseHash(Trimmed(line.substr(first + 1, second - first - 1)), &scene.hash)) {
      continue;
    }
    scene.path = "Scenes/" + scene.group + "/" + scene.name;
    if (!seen.insert(scene.path).second) continue;
    scenes.push_back(std::move(scene));
  }
  return scenes;
}

const Scene* FindScene(const std::vector<Scene>& scenes, const std::string& path) {
  for (const Scene& scene : scenes) {
    if (scene.path == path) return &scene;
  }
  return nullptr;
}

}  // namespace gta6d
