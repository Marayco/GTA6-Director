#include "core/game_performances.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <utility>

#include "core/performance.h"

namespace gta6d {
namespace {

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

std::vector<std::string_view> Parts(std::string_view line) {
  std::vector<std::string_view> parts;
  size_t at = 0;
  while (true) {
    const size_t bar = line.find('|', at);
    parts.push_back(Trimmed(line.substr(at, bar == std::string_view::npos ? std::string_view::npos : bar - at)));
    if (bar == std::string_view::npos) break;
    at = bar + 1;
  }
  return parts;
}

std::vector<std::string> Words(std::string_view text) {
  std::vector<std::string> words;
  std::string word;
  for (const char c : text) {
    if (c == ' ' || c == ',' || c == '\t') {
      if (!word.empty()) words.push_back(word);
      word.clear();
    } else {
      word.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
    }
  }
  if (!word.empty()) words.push_back(word);
  return words;
}

bool IsFirearm(const std::string& kind) {
  return kind == "pistol" || kind == "revolver" || kind == "smg" || kind == "rifle" || kind == "sniper" || kind == "shotgun" ||
         kind == "heavy";
}

double Wrapped(double phase, bool loops) {
  if (loops) {
    phase -= std::floor(phase);
    return phase;
  }
  return std::clamp(phase, 0.0, 1.0);
}

}  // namespace

std::vector<GamePerformance> ParsePerformances(std::string_view text) {
  std::vector<GamePerformance> list;
  std::set<std::string> seen;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = Trimmed(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line.front() == '#') continue;
    const std::vector<std::string_view> parts = Parts(line);
    if (parts.size() < 5) continue;
    GamePerformance one;
    one.folder = std::string(parts[0]);
    one.title = std::string(parts[1]);
    one.dict = std::string(parts[2]);
    one.clip = std::string(parts[3]);
    // The folder's own '/' are its folders; one in a title would be another.
    while (!one.folder.empty() && one.folder.back() == '/') one.folder.pop_back();
    while (!one.folder.empty() && one.folder.front() == '/') one.folder.erase(0, 1);
    for (char& c : one.title) {
      if (c == '/') c = '-';
    }
    const std::string seconds(parts[4]);
    char* after = nullptr;
    one.seconds = std::strtof(seconds.c_str(), &after);
    if (one.folder.empty() || one.title.empty() || one.dict.empty() || one.clip.empty() || after == seconds.c_str() ||
        !std::isfinite(one.seconds) || !(one.seconds > 0)) {
      continue;
    }
    if (parts.size() > 5) {
      for (const std::string& word : Words(parts[5])) {
        if (word == "loop") {
          one.loops = true;
        } else if (std::find(one.weapons.begin(), one.weapons.end(), word) == one.weapons.end()) {
          one.weapons.push_back(word);
        }
      }
    }
    one.path = std::string(kPerformanceRoot) + one.folder + "/" + one.title;
    if (!seen.insert(one.path).second) continue;
    list.push_back(std::move(one));
  }
  return list;
}

const GamePerformance* FindPerformance(const std::vector<GamePerformance>& list, const std::string& path) {
  for (const GamePerformance& one : list) {
    if (one.path == path) return &one;
  }
  return nullptr;
}

std::string WeaponKindOf(const std::string& weapon_path) {
  static const std::string kRoot = "Weapons/";
  if (weapon_path.compare(0, kRoot.size(), kRoot) != 0) return {};
  const size_t slash = weapon_path.find('/', kRoot.size());
  if (slash == std::string::npos) return {};
  std::string kind = weapon_path.substr(kRoot.size(), slash - kRoot.size());
  for (char& c : kind) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  return kind;
}

bool PerformanceSuits(const GamePerformance& performance, const std::string& kind) {
  if (performance.weapons.empty()) return true;
  if (kind.empty()) return false;
  for (const std::string& made_for : performance.weapons) {
    if (made_for == kind || (made_for == "gun" && IsFirearm(kind))) return true;
  }
  return false;
}

std::string PerformanceFolderFor(const std::vector<GamePerformance>& list, const std::string& kind) {
  if (kind.empty()) return {};
  // A folder is counted by its first two levels ("Guns/Pistol" for "Guns/Pistol/Inspect"), so the one opened holds all of
  // that weapon's kinds of performance.
  const auto top = [](const std::string& folder) {
    const size_t first = folder.find('/');
    const size_t second = first == std::string::npos ? std::string::npos : folder.find('/', first + 1);
    return second == std::string::npos ? folder : folder.substr(0, second);
  };
  // The folder most of its own performances are in: those made for exactly that kind first, then for any gun.
  for (const bool exact : {true, false}) {
    std::vector<std::pair<std::string, int>> counts;
    for (const GamePerformance& one : list) {
      const bool fits = exact ? std::find(one.weapons.begin(), one.weapons.end(), kind) != one.weapons.end()
                              : PerformanceSuits(one, kind) && !one.weapons.empty();
      if (!fits) continue;
      const std::string folder = top(one.folder);
      auto found = std::find_if(counts.begin(), counts.end(), [&](const auto& c) { return c.first == folder; });
      if (found == counts.end()) {
        counts.emplace_back(folder, 1);
      } else {
        ++found->second;
      }
    }
    if (counts.empty()) continue;
    const auto most = std::max_element(counts.begin(), counts.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return most->first;
  }
  return {};
}

int WeaponPick(const GamePerformance& one, const std::string& kind) {
  if (one.weapons.empty() || !PerformanceSuits(one, kind)) return 0;
  if (one.folder == "Guns/Carry") return one.weapons.size() == 1 && one.weapons[0] == kind ? 1 : 2;
  if (kind == "melee") return 3;
  if (one.folder == "Guns/Pistol/Inspect") {
    if (one.clip.find("attachhelper") != std::string::npos) return 0;
    const bool revolver = one.dict.find("@revolver@") != std::string::npos;
    return (kind == "revolver") == revolver ? 3 : 4;
  }
  if (one.folder.find("Gang stances") != std::string::npos && one.seconds >= 1.0f) return 5;
  if (one.folder.find("/Aim and gesture") != std::string::npos) {
    // Head-only overlays and near-duplicate aim variations remain in the full browser.
    if (one.clip.find("gunrotation") != std::string::npos || one.clip.find("gunside") != std::string::npos ||
        one.clip.find("gunup") != std::string::npos) return 6;
  }
  return 0;
}

InspectionTime InspectionTurn(double seconds, double first, double other) {
  if (!(first > 0 && other > 0)) return {};
  const double at = std::fmod(std::max(0.0, seconds), first + other);
  return at < first ? InspectionTime{false, at / first} : InspectionTime{true, (at - first) / other};
}

bool RepeatPerformance(const GamePerformance& one, const Clip& clip, int fps) {
  if (one.loops) return true;
  if (clip.hold || one.folder != "Guns/Pistol/Inspect") return false;
  const double end = clip.reverse ? clip.start : static_cast<double>(clip.start) + clip.length;
  return ClipMoment(clip, end, fps) > one.seconds * 60.0 + 0.5;
}

double PerformancePhase(const Clip& clip, double frame, int fps, float seconds, bool loops) {
  if (!(seconds > 0)) return 0;
  const double into = ClipMoment(clip, frame, fps) / 60.0 / static_cast<double>(seconds);
  // A moment exactly at the end of a clip that loops is its start again; one that does not stays a hair before its end,
  // where its last pose is still the clip's.
  if (!loops) return std::clamp(into, 0.0, 0.999);
  return Wrapped(into, true);
}

bool PerformanceOver(const Clip& clip, double frame, int fps, float seconds, bool loops) {
  if (loops || !(seconds > 0) || clip.hold) return false;
  const double into = ClipMoment(clip, frame, fps) / 60.0 / static_cast<double>(seconds);
  return clip.reverse ? into <= 0.0 : into >= 0.999;
}

double TellPhaseAt(const PerformanceTell& told, double frame, int fps, float seconds, float speed, bool loops) {
  if (told.rate == 0 || !(seconds > 0)) return told.phase;
  const double gone = (frame - told.frame) / static_cast<double>(std::max(1, fps)) * static_cast<double>(speed);
  return Wrapped(told.phase + gone / static_cast<double>(seconds), loops);
}

bool TellAgain(const PerformanceTell& told, const PerformanceTell& wanted, int fps, float seconds, float speed, bool loops,
               float tolerance) {
  if (told.path.empty() || told.path != wanted.path || told.clip_start != wanted.clip_start) return true;
  if ((told.rate == 0) != (wanted.rate == 0)) return true;
  if (told.rate != 0 && std::fabs(told.rate - wanted.rate) > 0.01f * std::max(std::fabs(told.rate), std::fabs(wanted.rate))) return true;
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(told.place[i] - wanted.place[i]) > 0.005f) return true;
  }
  if (std::fabs(told.heading - wanted.heading) > 0.002f) return true;
  if (!(seconds > 0)) return false;
  double off = std::fabs(TellPhaseAt(told, wanted.frame, fps, seconds, speed, loops) - wanted.phase);
  if (loops) off = std::min(off, 1.0 - off);   // 0.99 and 0.01 of a loop are near
  return off * static_cast<double>(seconds) >= static_cast<double>(tolerance);
}

}  // namespace gta6d
