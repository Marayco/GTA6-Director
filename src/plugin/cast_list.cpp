#include "plugin/cast_list.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <mutex>
#include <string_view>
#include <unordered_map>

#include "core/model_key.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/script_tick.h"

namespace gta6d::cast_list {
namespace {

constexpr uint64_t kIsModelAPed = 0x292E82253C0F6216ull;
// How many models the game is asked about in one frame: the whole list takes a few seconds and no
// frame is held up for it.
constexpr size_t kAskedAFrame = 64;

std::mutex g_mutex;
std::vector<Kind> g_kinds;
std::unordered_map<std::string, size_t> g_by_model;   // a model's name in small letters, to its place in g_kinds
size_t g_next = 0;          // the next one to ask the game about
size_t g_known = 0;
std::string g_problem;

// People, every group of them. The animals are left out until one has been tried as an actor: a
// ped is put on its mark by its feet, a height measured on a person (plugin/actors.h).
bool OfferedCategory(const std::string& category) { return category.rfind("Animals", 0) != 0; }

std::string Lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

// A name made of a model's: "cs_bailey_moore" is "Bailey Moore".
std::string Prettied(const std::string& model) {
  std::string_view name = model;
  for (const std::string_view prefix : {std::string_view("cs_"), std::string_view("ig_"), std::string_view("a_")}) {
    if (name.size() > prefix.size() && name.substr(0, prefix.size()) == prefix) {
      name.remove_prefix(prefix.size());
      break;
    }
  }
  std::string shown;
  bool start = true;
  for (const char c : name) {
    if (c == '_') {
      shown += ' ';
      start = true;
      continue;
    }
    shown += start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
    start = false;
  }
  return shown;
}

// The list as it came inside the plugin's file.
std::string_view PackedList() {
  HMODULE own = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&PackedList), &own)) {
    return {};
  }
  const HRSRC found = FindResourceW(own, L"PEDS", MAKEINTRESOURCEW(10));   // RT_RCDATA
  const HGLOBAL loaded = found ? LoadResource(own, found) : nullptr;
  const void* bytes = loaded ? LockResource(loaded) : nullptr;
  if (!bytes) return {};
  return std::string_view(static_cast<const char*>(bytes), SizeofResource(own, found));
}

void Parse(std::string_view text) {
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(at, end - at);
    at = end + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
    if (line.empty() || line.front() == '#') continue;
    const size_t bar = line.find('|');
    if (bar == std::string_view::npos) continue;
    std::string_view rest = line.substr(bar + 1);
    const size_t next = rest.find('|');
    Kind kind;
    kind.category = std::string(line.substr(0, bar));
    kind.model = std::string(rest.substr(0, next));
    if (kind.model.empty()) continue;
    const size_t named = rest.find("name=");
    kind.name = named != std::string_view::npos ? std::string(rest.substr(named + 5)) : Prettied(kind.model);
    kind.id = g_kinds.size() + 1;
    g_by_model.emplace(Lower(kind.model), g_kinds.size());
    g_kinds.push_back(std::move(kind));
  }
}

// On the script thread: a few of the list asked about, every frame until all are.
void Step(float) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_next >= g_kinds.size()) return;
  const size_t end = std::min(g_kinds.size(), g_next + kAskedAFrame);
  for (; g_next < end; ++g_next) {
    Kind& kind = g_kinds[g_next];
    const natives::Result result = natives::Call(kIsModelAPed, natives::Args().U(ModelKey(kind.model)));
    if (!result.ok) {
      // The native is not in this build, or faulted: nothing is known, and nothing is asked again.
      g_problem = "the game does not say which models are peds";
      g_next = g_kinds.size();
      log::Line("cast list: %s", g_problem.c_str());
      return;
    }
    kind.asked = true;
    kind.known = result.Bool();
    g_known += kind.known ? 1u : 0u;
  }
  if (g_next >= g_kinds.size()) {
    log::Line("cast list: the game knows %zu of the %zu ped models listed", g_known, g_kinds.size());
  }
}

}  // namespace

std::string ShownName(const std::string& model) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_by_model.find(Lower(model));
    if (found != g_by_model.end()) return g_kinds[found->second].name;
  }
  return Prettied(model);
}

void Init() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string_view text = PackedList();
    if (text.empty()) {
      g_problem = "the plugin was built without its list of ped models (data/peds.txt)";
    } else {
      Parse(text);
    }
    log::Line("cast list: %zu ped models listed%s%s", g_kinds.size(), g_problem.empty() ? "" : ": ", g_problem.c_str());
  }
  script_tick::AddFrame(&Step, "cast list");
}

std::vector<Kind> All() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_kinds;
}

std::vector<Kind> Offered() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Kind> out;
  for (const Kind& kind : g_kinds) {
    if (OfferedCategory(kind.category) && (!kind.asked || kind.known)) out.push_back(kind);
  }
  return out;
}

bool Find(uint64_t id, Kind* out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (id == 0 || id > g_kinds.size()) return false;
  *out = g_kinds[static_cast<size_t>(id - 1)];
  return true;
}

bool FindModel(const std::string& model, Kind* out) {
  const std::string wanted = Lower(model);
  std::lock_guard<std::mutex> lock(g_mutex);
  for (const Kind& kind : g_kinds) {
    if (kind.model == wanted) {
      *out = kind;
      return true;
    }
  }
  *out = Kind{};
  out->model = wanted;
  out->name = Prettied(wanted);
  return false;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  State state;
  state.listed = g_kinds.size();
  state.asked = g_next;
  state.known = g_known;
  state.problem = g_problem;
  return state;
}

}  // namespace gta6d::cast_list
