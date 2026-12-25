#include "core/prop_list.h"

#include <algorithm>
#include <cctype>
#include <set>

#include "core/places.h"

namespace gta6d {
namespace {

constexpr std::string_view kEvery = "prop_am_";
constexpr std::string_view kSome = "prop_";
constexpr size_t kLongestModel = 64;

std::string_view Trimmed(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

std::string Lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool Digit(char c) { return c >= '0' && c <= '9'; }

// Words the game's names write as one, or short.
struct Word {
  const char* one;
  const char* words;
};
constexpr Word kWords[] = {
    {"airport", "airport"},
    {"ceilinglight", "ceiling light"},
    {"coctel", "cocktail"},
    {"coolbox", "cool box"},
    {"electricbox", "electric box"},
    {"fairylight", "fairy light"},
    {"fencechainlink", "chain-link fence"},
    {"fencewire", "wire fence"},
    {"fencewood", "wooden fence"},
    {"festoonlight", "festoon light"},
    {"firehydrant", "fire hydrant"},
    {"flightcase", "flight case"},
    {"floodlight", "flood light"},
    {"floorlight", "floor light"},
    {"gaspump", "gas pump"},
    {"gazeebo", "gazebo"},
    {"greenscreen", "green screen"},
    {"haybale", "hay bale"},
    {"lighttower", "light tower"},
    {"paddlingpool", "paddling pool"},
    {"paperroll", "paper roll"},
    {"pathlight", "path light"},
    {"phonebox", "phone box"},
    {"ratan", "rattan"},
    {"roadcone", "traffic cone"},
    {"shoulderrig", "shoulder rig"},
    {"stepladder", "step ladder"},
    {"streetlight", "street light"},
    {"tabletop", "table top"},
    {"toiletroll", "toilet roll"},
    {"trafficbarricade", "traffic barricade"},
    {"trafficdrum", "traffic drum"},
    {"trafficlight", "traffic light"},
    {"tyre", "tire"},
    {"tyres", "tires"},
    {"tyrewall", "tire wall"},
    {"utilitypole", "utility pole"},
    {"walllight", "wall light"},
    {"woodpile", "wood pile"},
    {"worklight", "work light"},
};

// "02b" as "2b", "01a" as "1"; any other word as the game writes it, or as words of its own.
std::string WordOf(std::string_view word) {
  size_t digits = 0;
  while (digits < word.size() && Digit(word[digits])) ++digits;
  if (digits > 0 && word.size() - digits <= 1) {
    size_t zeros = 0;
    while (zeros + 1 < digits && word[zeros] == '0') ++zeros;
    std::string out(word.substr(zeros));
    if (out.back() == 'a') out.pop_back();
    return out;
  }
  for (const Word& known : kWords) {
    if (word == known.one) return known.words;
  }
  return std::string(word);
}

}  // namespace

PropList ReadPropList(std::string_view text) {
  PropList list;
  std::set<std::pair<int, std::string>> seen;
  while (!text.empty()) {
    const size_t end = text.find('\n');
    const std::string_view line = Trimmed(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    const size_t bar = line.find('|');
    if (line.empty() || line.front() == '#' || bar == std::string_view::npos) continue;
    const std::string category(Trimmed(line.substr(0, bar)));
    PropModel prop;
    if (category.empty() || !PropModelFromText(line.substr(bar + 1), &prop.model, nullptr)) continue;
    const auto found = std::find(list.categories.begin(), list.categories.end(), category);
    prop.category = static_cast<int>(found - list.categories.begin());
    if (found == list.categories.end()) list.categories.push_back(category);
    if (!seen.emplace(prop.category, prop.model).second) continue;
    prop.title = PropTitle(prop.model);
    list.props.push_back(std::move(prop));
  }
  return list;
}

std::string PropTitle(std::string_view model) {
  if (model.substr(0, 2) == "0x") return std::string(model);
  std::string_view rest = model;
  for (const std::string_view begins : {kEvery, kSome}) {
    if (rest.size() > begins.size() && rest.substr(0, begins.size()) == begins) {
      rest.remove_prefix(begins.size());
      break;
    }
  }
  std::string title;
  while (!rest.empty()) {
    const size_t end = rest.find('_');
    const std::string word = WordOf(rest.substr(0, end));
    rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    if (word.empty()) continue;
    if (!title.empty()) title += ' ';
    title += word;
  }
  if (title.empty()) return std::string(model);
  title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
  return title;
}

bool PropModelFromText(std::string_view typed, std::string* model, std::string* error) {
  const std::string name = Lowered(Trimmed(typed));
  const auto no = [&](const char* why) {
    if (error) *error = why;
    return false;
  };
  if (name.empty()) return no("type the name of a model");
  if (name.size() > kLongestModel) return no("no model has so long a name");
  for (const char c : name) {
    if (!Digit(c) && !(c >= 'a' && c <= 'z') && c != '_') return no("a model's name has only letters, digits and _");
  }
  if (name.substr(0, 2) == "0x") {
    const bool key = name.size() == 18 && std::all_of(name.begin() + 2, name.end(), [](char c) { return Digit(c) || (c >= 'a' && c <= 'f'); });
    if (!key) return no("a model's key is 0x and sixteen digits");
  }
  *model = name;
  return true;
}

std::vector<int> FindProps(const PropList& list, std::string_view search, int category) {
  const std::vector<std::string> words = SearchWordsOf(search);
  std::vector<int> found, by_category;
  std::set<std::string_view> seen;
  for (size_t i = 0; i < list.props.size(); ++i) {
    const PropModel& prop = list.props[i];
    if (category >= 0 && prop.category != category) continue;
    const auto has_all = [&](const std::string& hay) {
      return std::all_of(words.begin(), words.end(),
                         [&](const std::string& word) { return hay.find(word) != std::string::npos; });
    };
    const std::string own = words.empty() ? std::string() : Lowered(prop.title) + " " + prop.model;
    const bool named = has_all(own);
    if (!named && !has_all(own + " " + Lowered(list.categories[static_cast<size_t>(prop.category)]))) continue;
    if (category < 0 && !seen.insert(prop.model).second) continue;
    (named ? found : by_category).push_back(static_cast<int>(i));
  }
  found.insert(found.end(), by_category.begin(), by_category.end());
  return found;
}

}  // namespace gta6d
