#pragma once

// The ped models a film's actors can be made of: the names that came inside the plugin's own file
// (data/peds.txt, the resource PEDS; the list is Kerosene's, see THIRD_PARTY_NOTICES.md), each asked
// of the game once (IS_MODEL_A_PED), so only the ones this build can make are offered.

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d::cast_list {

struct Kind {
  uint64_t id = 0;            // its place in the list, from 1: the same for as long as the plugin is loaded
  std::string model;          // "cs_abel"
  std::string name;           // "Abel"
  std::string category;       // "Story Characters"
  bool asked = false;         // the game has been asked about it
  bool known = false;         // ... and says it is a ped it can make
};

// Reads the list and adds the asking to the script tick. Before script_tick::Install.
void Init();
// Every model of the list.
std::vector<Kind> All();
// The ones the catalog shows: the people the game knows, every group of them (the animals are left
// out). Before the game has been asked (the first seconds after the plugin came), all of those listed.
std::vector<Kind> Offered();
bool Find(uint64_t id, Kind* out);
// By its model's name, any case. False for a name the list does not have: `out` then carries the
// name as given, for a model asked for by hand.
bool FindModel(const std::string& model, Kind* out);
// A model's name as the editor shows it: the list's name for it ("Jason (Player Model)"), or one made
// of the model's own for a model the list does not have ("cs_bailey_moore" is "Bailey Moore").
std::string ShownName(const std::string& model);

struct State {
  size_t listed = 0;
  size_t asked = 0;
  size_t known = 0;
  std::string problem;        // why there is no list, when there is none
};
State Get();

}  // namespace gta6d::cast_list
