#include "plugin/place_state.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

#include <kinhook/core/memory.hpp>

#include "core/leads.h"
#include "plugin/game_image.h"
#include "plugin/insides.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"

namespace gta6d::place_state {
namespace {

using kinhook::memory::ReadSafe;
using Clock = std::chrono::steady_clock;

constexpr double kTickMs = 0.05;       // of a look in each tick, but for its last part
constexpr double kLookEvery = 0.25;    // seconds of a recording: the groups, the picture's inside and the leads' take turns
constexpr uint32_t kPieceBits = 0x3FFFFF, kMostPieces = 0x4000;

double MsSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

struct Code {
  uint32_t rva;
  uint8_t is[12];
};
// One of the game's tables: whether it may be read.
class Table {
 public:
  template <size_t kCount>
  Table(const char* what, const Code (&code)[kCount]) : what_(what), code_(code), count_(kCount) {}
  bool Known() {
    if (!looked_) {
      looked_ = true;
      for (size_t i = 0; i < count_; ++i) {
        uint8_t is[sizeof code_->is] = {};
        fits_ = fits_ && ReadSafe(game_image::Get().base + code_[i].rva, is, sizeof is) && std::memcmp(is, code_[i].is, sizeof is) == 0;
      }
      if (!fits_) log::Line("insides: %s: not read, the game's code is another there", what_);
    }
    return fits_ && wrong_ < kMostWrong;
  }
  // What was read of it can be, or cannot. Gives that back.
  bool Was(bool sound) {
    wrong_ = sound ? 0 : wrong_ + 1;
    if (wrong_ == kMostWrong) log::Line("insides: %s: not read any more, what is there cannot be", what_);
    return sound;
  }

 private:
  static constexpr int kMostWrong = 3;
  const char* what_;
  const Code* code_;
  size_t count_;
  bool looked_ = false, fits_ = true;
  int wrong_ = 0;
};

// The groups: mov edx, [kGroupBlocks]; mov rdx, [kGroupTable]; imul r11, r8, 0x210; a key against [r11+rdi], 0x20 apart; the state,
// mov al, [r10+rdx+0x28]; and where its pieces are gone through, mov esi, [r14+r15+0x1C]; ... mov r13, [r14+r15+0x20].
constexpr uint32_t kGroupBlocks = 0x9DF7928, kGroupTable = 0x9DF7930;
constexpr Code kGroupCode[] = {{0x13D6392, {0x8B, 0x15, 0x90, 0x15, 0xA2, 0x08, 0x85, 0xD2, 0x0F, 0x84, 0x97, 0x00}},
                               {0x23D7417, {0x48, 0x8B, 0x15, 0x12, 0x05, 0xA2, 0x07, 0x41, 0x89, 0xC8, 0x41, 0xFF}},
                               {0x23D7439, {0x4D, 0x69, 0xD8, 0x10, 0x02, 0x00, 0x00, 0xC4, 0xA1, 0x79, 0x6F, 0x0C}},
                               {0x23D74A9, {0x48, 0x01, 0xC2, 0x41, 0x8A, 0x44, 0x12, 0x28, 0x5F, 0x5E, 0xC3, 0xCC}},
                               {0x23D643C, {0x43, 0x8B, 0x74, 0x3E, 0x1C, 0x48, 0x85, 0xF6, 0x0F, 0x84, 0xF0, 0x00}},
                               {0x23D644A, {0x4F, 0x8B, 0x6C, 0x3E, 0x20, 0x48, 0xC1, 0xE6, 0x02, 0x45, 0x31, 0xF6}}};
Table g_groups("the groups of map pieces", kGroupCode);

// The table of the groups as it is now, whole. False where it is not to be had: the game may just be making another.
bool CopyGroups(std::vector<uint8_t>* out, uint32_t* blocks) {
  if (!g_groups.Known()) return false;
  const uintptr_t base = game_image::Get().base;
  uint32_t again = 0;
  uintptr_t at = 0, still = 0;
  const auto look = [&](uint32_t* count, uintptr_t* where) {
    return ReadSafe(base + kGroupBlocks, count, sizeof *count) && ReadSafe(base + kGroupTable, where, sizeof *where);
  };
  if (!look(blocks, &at) || at == 0) return false;   // none yet
  if (!g_groups.Was(CanBeGroupBlocks(*blocks))) return false;
  out->resize(*blocks * kGroupBlockBytes);
  const bool read = ReadSafe(at, out->data(), out->size());
  if (!look(&again, &still) || again != *blocks || still != at) return false;
  return g_groups.Was(read);
}

// --- a recording ------------------------------------------------------------------------------------------------------------------------

std::mutex g_mutex;   // over the three
bool g_on = false;
PlaceLog g_log;
struct Cost {
  size_t looks = 0;
  double all = 0, longest = 0;   // milliseconds
} g_cost;
std::atomic<bool> g_new{false};   // the first tick of it is still to come

// --- a look for the log -----------------------------------------------------------------------------------------------------------------

struct Asked {
  std::vector<WorldPlace> places;
  Look look;
};
std::deque<Asked> g_asked;   // under g_mutex, but for the first, which is the script thread's once it was begun

void SayAsked(const Asked& asked) {
  const Look& look = asked.look;
  const bool says = std::any_of(asked.places.begin(), asked.places.end(), [](const WorldPlace& place) { return !place.kept->on.empty(); });
  if (look.groups.empty()) {
    log::Line("insides: the film is open: the groups of map pieces are not read");
  } else if (!says) {
    log::Line("insides: the film is open: %zu groups of map pieces are on and %zu off; the film does not say which were as it was recorded", look.on(), look.off());
  } else {
    log::Line("insides: the film is open: %s", GroupsApartText(GroupsApartFrom(asked.places, look.groups), look.holders).c_str());
  }
}

void Step(float) {
  Asked* asked = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_asked.empty()) return;
    asked = &g_asked.front();   // stays where it is while others come behind it
  }
  if (!asked->look.done()) {   // what it saw is put together and said in a tick of its own
    asked->look.Step(kTickMs);
    return;
  }
  SayAsked(*asked);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_asked.pop_front();
}

}  // namespace

// --- a look -----------------------------------------------------------------------------------------------------------------------------

size_t Look::on() const {
  return static_cast<size_t>(std::count_if(groups.begin(), groups.end(), [](const MapGroup& group) { return group.on(); }));
}
size_t Look::off() const {
  return static_cast<size_t>(std::count_if(groups.begin(), groups.end(), [](const MapGroup& group) { return group.key != 0 && !group.on(); }));
}

bool Look::Step(double ms) {
  const Clock::time_point start = Clock::now();
  double spent = 0, longest = 0;
  while (part_ != Part::Done && spent + longest <= ms) {
    switch (part_) {
      case Part::Table: ReadTheTable(); break;
      case Part::Pieces: ReadPieces(); break;
      case Part::Done: break;
    }
    const double now = MsSince(start);
    longest = std::max(longest, now - spent);
    spent = now;
  }
  longest_ms = std::max(longest_ms, spent);
  return part_ == Part::Done;
}

void Look::Next() {
  part_ = static_cast<Part>(static_cast<int>(part_) + 1);
  at_ = 0;
}

void Look::ReadTheTable() {
  uint32_t blocks = 0;
  if (!CopyGroups(&table_, &blocks) || !g_groups.Was(MapGroupsOf(table_.data(), blocks, &groups))) groups.clear();
  Next();
}

// The pieces of the groups, one of them that has any at a time.
void Look::ReadPieces() {
  if (pieces_.empty()) at_ = groups.size();
  GroupPieces its;
  while (at_ < groups.size() && its.count == 0) its = PiecesOfGroup(table_.data(), at_++);
  if (its.count != 0) {
    static std::vector<uint32_t> numbers;
    numbers.resize(std::min(its.count, kMostPieces));
    const auto wanted = [&](uint32_t number) { return std::binary_search(pieces_.begin(), pieces_.end(), number & kPieceBits); };
    if (ReadSafe(its.at, numbers.data(), numbers.size() * sizeof(uint32_t)) && std::any_of(numbers.begin(), numbers.end(), wanted)) {
      holders.push_back(groups[at_ - 1].key);
    }
  }
  if (at_ < groups.size()) return;
  std::sort(holders.begin(), holders.end());
  Next();
}

// ---------------------------------------------------------------------------------------------------------------------------------------

void Init() { script_tick::AddFrame(&Step, "insides"); }

void Begin() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_log.Clear();
  g_cost = {};
  g_new = true;
  g_on = true;
}

std::shared_ptr<const PlaceRecord> End(double now) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!std::exchange(g_on, false)) return nullptr;
  auto kept = std::make_shared<PlaceRecord>(g_log.Kept(now));
  log::Line("record: %zu groups of map pieces were on as it began, %zu changes since, %zu insides of the picture and the leads; %zu looks, %.3f ms on average, %.3f ms at the longest%s",
            kept->on.size(), kept->changes.size(), kept->insides.size(), g_cost.looks, g_cost.all / std::max<size_t>(1, g_cost.looks), g_cost.longest,
            g_log.saw_groups() ? "" : "; the groups were not read");
  if (g_log.left_out() > 0) log::Line("record: %zu more changes of them are not in it: it has room for %zu", g_log.left_out(), PlaceLog::kMostChanges);
  g_log.Clear();
  if (kept->on.empty() && kept->changes.empty() && kept->insides.empty()) return nullptr;
  return kept;
}

void WhileRecording(double now, const float* picture, const std::vector<body_capture::Seen>& people) {
  static double looked = 0;
  static int turn = 0;
  static std::vector<uint8_t> table, before;
  const bool begins = g_new.exchange(false);
  if (begins) {
    turn = 0;
    before.clear();
  } else if (now >= looked && now - looked < kLookEvery) {
    return;
  }
  looked = now;
  const Clock::time_point start = Clock::now();
  const auto cost = [&] {   // under g_mutex
    const double ms = MsSince(start);
    ++g_cost.looks;
    g_cost.all += ms;
    g_cost.longest = std::max(g_cost.longest, ms);
  };
  const int its = turn++ % 4;
  if (its == 0) {
    uint32_t blocks = 0;
    std::vector<MapGroup> groups;
    const bool read = CopyGroups(&table, &blocks);
    if (read && table != before) {
      if (!g_groups.Was(MapGroupsOf(table.data(), blocks, &groups))) groups.clear();
      else std::swap(table, before);
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    if (!groups.empty()) g_log.Groups(now, std::move(groups));
    cost();
    return;
  }
  if (!insides::Readable()) return;
  const auto look = [&](const float place[3], const std::string& who) {
    InsideSeen inside;
    insides::See(insides::At(place).number, &inside);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_on) return;
    g_log.Inside(now, who, inside);
    cost();
  };
  if (its == 1) {
    if (picture) look(picture, "camera");
    return;
  }
  // The person's character, and the lead who is with them.
  const auto who = std::find_if(people.begin(), people.end(), [&](const body_capture::Seen& one) { return its == 2 ? one.own : one.close && !one.own; });
  if (who == people.end()) return;
  const std::string name = LeadName(who->model);
  look(who->place, name.empty() ? "person" : name);
}

void FilmIsOpen(std::vector<WorldPlace> places) {
  std::vector<uint32_t> pieces = PiecesIn(places);
  std::lock_guard<std::mutex> lock(g_mutex);
  g_asked.push_back({std::move(places), Look(std::move(pieces))});
}

}  // namespace gta6d::place_state
