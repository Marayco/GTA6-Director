#pragma once

// The game's objects the Props picker offers (data/props.txt, made by tools/gen_props.py), and the names they go by.
// Nothing here touches the game.

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

struct PropModel {
  std::string model;     // the game's name of it: "prop_am_chair_wood_02a"
  std::string title;     // as the editor shows it: "Chair wood 2" (PropTitle)
  int category = 0;      // an index into PropList::categories
};
struct PropList {
  std::vector<std::string> categories;   // in the file's order
  std::vector<PropModel> props;
};
using PropListPtr = std::shared_ptr<const PropList>;

// One a line, "<category>|<model>"; lines that are empty, begin with '#' or cannot be read are left out, and a model
// listed twice in a category.
PropList ReadPropList(std::string_view text);

// A model's name as words: without what every object's begins with, its numbers without the zeros in front, and the
// first of a kind without its letter. "prop_am_streetlight_02b" is "Street light 2b".
std::string PropTitle(std::string_view model);

// What was typed as a model's name, as the film keeps it: lower case, without the space around it. False, and why, for
// what can be no model's name. "0x" and sixteen digits is a model known by its key alone (core/model_key.h).
bool PropModelFromText(std::string_view typed, std::string* model, std::string* error);

// The objects every word of `search` is in the title, the model's name or the category of, as indices into the list, in
// its order, those whose own name has them all first; `category` below 0: of all of them, each model once.
std::vector<int> FindProps(const PropList& list, std::string_view search, int category);

}  // namespace gta6d
