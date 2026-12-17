#pragma once

// What the person starred in one of the editor's long lists: Select your actor's people (by their model's kit)
// and Go to a place's places (by name). The starred come first, each part in the list's own order. Kept with
// the settings (core/settings_io.h), so they are the person's, whatever film is open.

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

inline bool IsStarred(const std::vector<std::string>& stars, std::string_view key) {
  return !key.empty() && std::find(stars.begin(), stars.end(), key) != stars.end();
}

// Stars `key`, or takes its star away when it has one. Whether it is starred now; no text is never starred.
inline bool ToggleStar(std::vector<std::string>* stars, std::string_view key) {
  if (key.empty()) return false;
  const auto found = std::find(stars->begin(), stars->end(), key);
  if (found != stars->end()) {
    stars->erase(found);
    return false;
  }
  stars->emplace_back(key);
  return true;
}

// `rows` (places in a list) with the starred first; `starred(row)` says whether one is.
template <typename Starred>
std::vector<int> StarredFirst(const std::vector<int>& rows, Starred starred) {
  std::vector<int> out;
  out.reserve(rows.size());
  for (const int row : rows) {
    if (starred(row)) out.push_back(row);
  }
  for (const int row : rows) {
    if (!starred(row)) out.push_back(row);
  }
  return out;
}

// The people starred until the person stars or takes the star of anyone (Settings::cast_stars_set): the
// group of the city's soldiers in data/peds.txt.
inline constexpr char kStarredCastGroup[] = "Military & Coast Guard";
// A list's filter for its starred rows only, in place of a group's name (no group is called so).
inline constexpr char kStarredGroup[] = "*starred";

}  // namespace gta6d
