#include "core/switched_off.h"

#include <algorithm>

namespace gta6d {
namespace {

constexpr std::array<const char*, kSwitchedParts> kNames = {"hud",            "studio-lights", "body-capture",
                                                            "body-playback",  "body-cloth",    "pad-hold",
                                                            "scene-pictures", "overlays",      "marks-depth",
                                                            "light-flight",   "reshade",       "physics-rest"};
constexpr size_t kLongestUnknown = 40;   // characters of one, for the log

}  // namespace

const char* SwitchedPartName(SwitchedPart part) { return kNames[static_cast<size_t>(part)]; }

bool SwitchedOff::any() const {
  return std::any_of(off.begin(), off.end(), [](bool one) { return one; });
}

SwitchedOff ReadSwitchedOff(std::string_view text) {
  SwitchedOff read;
  std::string name;
  bool comment = false;
  const auto line_ends = [&] {
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (!name.empty()) {
      const auto at = std::find(kNames.begin(), kNames.end(), name);
      if (at != kNames.end()) {
        read.off[static_cast<size_t>(at - kNames.begin())] = true;
      } else {
        read.unknown.push_back(name.substr(0, kLongestUnknown));
      }
    }
    name.clear();
    comment = false;
  };
  for (const char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);
    if (byte == '\n' || byte == '\r') {
      line_ends();
    } else if (byte == '#') {
      comment = true;
    } else if (comment || byte == 0 || byte >= 0x80) {
      // A comment, the other half of a UTF-16 letter, or the mark a file begins with: no name has any of them.
    } else if (byte == ' ' || byte == '\t') {
      if (!name.empty()) name.push_back(' ');
    } else {
      name.push_back(static_cast<char>(byte >= 'A' && byte <= 'Z' ? byte - 'A' + 'a' : byte));
    }
  }
  line_ends();
  return read;
}

std::string SwitchedOffNames(const SwitchedOff& read) {
  std::string out;
  for (size_t i = 0; i < kNames.size(); ++i) {
    if (read.off[i]) out += (out.empty() ? "" : ", ") + std::string(kNames[i]);
  }
  return out;
}

}  // namespace gta6d
