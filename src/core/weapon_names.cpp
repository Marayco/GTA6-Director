#include "core/weapon_names.h"

#include <algorithm>
#include <cctype>

namespace gta6d {
namespace {

std::string Lower(const std::string& text) {
  std::string out = text;
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::vector<std::string> Split(const std::string& text, const char* at) {
  std::vector<std::string> parts;
  std::string part;
  for (char c : text) {
    if (std::string(at).find(c) != std::string::npos) {
      if (!part.empty()) parts.push_back(part);
      part.clear();
    } else {
      part.push_back(c);
    }
  }
  if (!part.empty()) parts.push_back(part);
  return parts;
}

bool EndsWith(const std::string& text, const std::string& tail) {
  return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

struct Folder {
  const char* folder;
  WeaponGroup group;
};

// The city's kinds: the game's own weapon groups.
bool GroupOfCityFolder(const std::string& folder, WeaponGroup* out) {
  static const Folder kFolders[] = {
      {"pistol", WeaponGroup::Pistols},  {"revolver", WeaponGroup::Revolvers}, {"smg", WeaponGroup::Smgs},
      {"rifle", WeaponGroup::AssaultRifles}, {"repeater", WeaponGroup::Rifles}, {"sniper", WeaponGroup::Snipers},
      {"mg", WeaponGroup::MachineGuns},  {"shotgun", WeaponGroup::Shotguns},   {"heavy", WeaponGroup::Heavy},
      {"thrown", WeaponGroup::Thrown},   {"melee", WeaponGroup::Melee},        {"other", WeaponGroup::Other},
  };
  for (const Folder& one : kFolders) {
    if (folder == one.folder) {
      *out = one.group;
      return true;
    }
  }
  return false;
}

bool GroupOfFolder(const std::string& folder, WeaponGroup* out) {
  static const Folder kFolders[] = {
      {"assaultrifle", WeaponGroup::AssaultRifles}, {"carbine", WeaponGroup::Carbines}, {"smg", WeaponGroup::Smgs},
      {"mg", WeaponGroup::MachineGuns},             {"dmr", WeaponGroup::Marksman},     {"boltaction", WeaponGroup::Snipers},
      {"shotgun", WeaponGroup::Shotguns},           {"secondary", WeaponGroup::Pistols}, {"melee", WeaponGroup::Melee},
  };
  const std::string lower = Lower(folder);
  for (const auto& one : kFolders) {
    if (lower == one.folder) {
      *out = one.group;
      return true;
    }
  }
  return false;
}

// "0x5875B5DC": a city weapon's last part.
bool HashOf(const std::string& text, uint32_t* out) {
  if (text.size() < 3 || text.size() > 10 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
  uint32_t value = 0;
  for (size_t i = 2; i < text.size(); ++i) {
    const char c = text[i];
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) return false;
    value = value * 16 + static_cast<uint32_t>(digit);
  }
  if (out) *out = value;
  return value != 0;
}

// "Weapons/<kind>/<title>/0x<hash>" and nothing before or after.
bool CityParts(const std::vector<std::string>& parts, uint32_t* hash) {
  return parts.size() == 4 && parts[0] == "Weapons" && !parts[2].empty() && HashOf(parts[3], hash);
}

}  // namespace

const char* WeaponGroupTitle(WeaponGroup group) {
  switch (group) {
    case WeaponGroup::AssaultRifles: return "Assault rifles";
    case WeaponGroup::Carbines: return "Carbines";
    case WeaponGroup::Smgs: return "Submachine guns";
    case WeaponGroup::MachineGuns: return "Machine guns";
    case WeaponGroup::Marksman: return "Marksman rifles";
    case WeaponGroup::Snipers: return "Sniper rifles";
    case WeaponGroup::Shotguns: return "Shotguns";
    case WeaponGroup::Pistols: return "Pistols";
    case WeaponGroup::Melee: return "Melee";
    case WeaponGroup::Other: return "Other";
    case WeaponGroup::Revolvers: return "Revolvers";
    case WeaponGroup::Rifles: return "Rifles";
    case WeaponGroup::Heavy: return "Heavy weapons";
    case WeaponGroup::Thrown: return "Thrown";
  }
  return "Other";
}

std::vector<std::string> ParseWeaponList(std::string_view text) {
  std::vector<std::string> paths;
  size_t from = 0;
  while (from < text.size()) {
    size_t end = text.find('\n', from);
    if (end == std::string_view::npos) end = text.size();
    std::string line(text.substr(from, end - from));
    from = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const size_t first = line.find('|');
    const size_t second = first == std::string::npos ? first : line.find('|', first + 1);
    if (second == std::string::npos || line.find('|', second + 1) != std::string::npos) continue;
    const std::string title = line.substr(second + 1);
    if (title.find('/') != std::string::npos) continue;
    const std::string path = "Weapons/" + line.substr(0, first) + "/" + title + "/" + line.substr(first + 1, second - first - 1);
    WeaponName name;
    uint32_t hash = 0;
    if (!CityWeapon(path, &hash) || !ParseWeapon(path, &name)) continue;
    const bool listed = std::any_of(paths.begin(), paths.end(), [&](const std::string& one) {
      uint32_t other = 0;
      return CityWeapon(one, &other) && other == hash;
    });
    if (!listed) paths.push_back(path);
  }
  return paths;
}

bool CityWeapon(const std::string& path, uint32_t* hash) {
  const std::vector<std::string> parts = Split(path, "/");
  WeaponGroup kind;
  return CityParts(parts, hash) && GroupOfCityFolder(parts[1], &kind);
}

bool ParseWeapon(const std::string& path, WeaponName* out) {
  const std::vector<std::string> parts = Split(path, "/");
  if (CityParts(parts, nullptr)) {
    WeaponName name;
    if (!GroupOfCityFolder(parts[1], &name.group)) return false;
    name.title = parts[2];   // the game's own name of it, as it is
    *out = name;
    return true;
  }
  size_t weapons = parts.size();
  for (size_t i = 0; i < parts.size(); ++i) {
    if (Lower(parts[i]) == "weapons") {
      weapons = i;
      break;
    }
  }
  // "Weapons/<kind>/<model>/<record>"
  if (weapons + 3 >= parts.size()) return false;
  WeaponName name;
  if (!GroupOfFolder(parts[weapons + 1], &name.group)) return false;
  std::string record = parts.back();
  for (const char* tail : {"_Ability_SP", "_Ability"}) {
    if (EndsWith(record, tail)) {
      record.resize(record.size() - std::string(tail).size());
      break;
    }
  }
  const std::string melee = "Ability_Melee_";
  if (record.compare(0, melee.size(), melee) == 0) record.erase(0, melee.size());
  if (record.empty()) return false;
  // "HK433_UBL_M320HE": what is fitted under the barrel follows the weapon; "MP7A2_Suppressor": another build.
  const std::string underbarrel = "_UBL_";
  const size_t fitted = record.find(underbarrel);
  if (fitted != std::string::npos && fitted > 0) {
    name.title = record.substr(0, fitted);
    name.variant = record.substr(fitted + underbarrel.size());
  } else if (const size_t build = record.find('_'); build != std::string::npos && build > 0 && name.group != WeaponGroup::Melee) {
    name.title = record.substr(0, build);
    name.variant = record.substr(build + 1);
  } else {
    name.title = record;
  }
  std::replace(name.variant.begin(), name.variant.end(), '_', ' ');
  *out = name;
  return true;
}

std::string WeaponLabel(const std::string& path) {
  WeaponName name;
  if (!ParseWeapon(path, &name)) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
  }
  return name.variant.empty() ? name.title : name.title + " + " + name.variant;
}

bool SameWeapon(const std::string& a, const std::string& b) { return Lower(a) == Lower(b); }

std::vector<std::string> WeaponsOf(const std::vector<std::string>& paths, WeaponGroup group, bool variants) {
  struct Row {
    std::string title;
    std::string variant;
    std::string path;
  };
  std::vector<Row> rows;
  for (const std::string& path : paths) {
    WeaponName name;
    if (!ParseWeapon(path, &name) || name.group != group) continue;
    if (!variants && !name.variant.empty()) continue;
    const bool listed = std::any_of(rows.begin(), rows.end(), [&](const Row& row) { return SameWeapon(row.path, path); });
    if (!listed) rows.push_back({Lower(name.title), Lower(name.variant), path});
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
    if (a.title != b.title) return a.title < b.title;
    return a.variant < b.variant;   // the plain one (no variant) first
  });
  std::vector<std::string> out;
  for (const Row& row : rows) out.push_back(row.path);
  return out;
}

int FindWeapon(const std::vector<std::string>& paths, const std::string& words) {
  if (words.empty()) return -1;
  for (size_t i = 0; i < paths.size(); ++i) {
    WeaponName name;
    if (SameWeapon(paths[i], words) && ParseWeapon(paths[i], &name)) return static_cast<int>(i);
  }
  const std::vector<std::string> wanted = Split(Lower(words), " :");
  if (wanted.empty()) return -1;
  int best = -1;
  int best_rank = 0;
  size_t best_length = 0;
  for (size_t i = 0; i < paths.size(); ++i) {
    WeaponName name;
    if (!ParseWeapon(paths[i], &name)) continue;
    const std::string label = Lower(name.title + " " + name.variant);
    bool all = true;
    for (const std::string& word : wanted) all = all && label.find(word) != std::string::npos;
    if (!all) continue;
    // Its title said exactly counts most, then the plain weapon, then the shortest label.
    int rank = 0;
    if (Lower(name.title) == wanted.front()) rank += 2;
    if (name.variant.empty()) rank += 1;
    if (best < 0 || rank > best_rank || (rank == best_rank && label.size() < best_length)) {
      best = static_cast<int>(i);
      best_rank = rank;
      best_length = label.size();
    }
  }
  return best;
}

bool IsWeaponChoice(const std::string& choice) {
  WeaponName name;
  return choice.empty() || choice == kUnarmed || ParseWeapon(choice, &name);
}

std::string WeaponChoiceLabel(const std::string& choice) {
  if (choice.empty()) return "Kit's own";
  if (choice == kUnarmed) return "Unarmed";
  return WeaponLabel(choice);
}

}  // namespace gta6d
