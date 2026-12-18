#include "core/left_behind.h"

#include <cstdio>

#include "core/protocol.h"

namespace gta6d {

std::string LeftBehindName(uint32_t pid) { return "left-behind-" + std::to_string(pid) + ".txt"; }

std::string LeftText(const std::vector<LeftEntity>& left) {
  std::string out;
  char line[96];
  for (const LeftEntity& one : left) {
    std::snprintf(line, sizeof(line), "%s 0x%llX 0x%llX 0x%llX\n", one.object ? "object" : one.vehicle ? "vehicle" : "person",
                  static_cast<unsigned long long>(one.a), static_cast<unsigned long long>(one.b),
                  static_cast<unsigned long long>(one.model));
    out += line;
  }
  return out;
}

std::vector<LeftEntity> ReadLeftText(std::string_view text) {
  std::vector<LeftEntity> out;
  while (!text.empty()) {
    const size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    std::vector<std::string> words;
    std::string error;
    if (!protocol::Tokenize(line, &words, &error) || words.size() != 4) continue;
    LeftEntity one;
    if (words[0] == "vehicle") one.vehicle = true;
    else if (words[0] == "object") one.object = true;
    else if (words[0] != "person") continue;
    if (!protocol::ParseU64(words[1], &one.a) || !protocol::ParseU64(words[2], &one.b) || !protocol::ParseU64(words[3], &one.model)) continue;
    if ((one.a == 0 && one.b == 0) || one.model == 0) continue;
    out.push_back(one);
  }
  return out;
}

}  // namespace gta6d
