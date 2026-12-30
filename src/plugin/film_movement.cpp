#include "plugin/film_movement.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <set>
#include <utility>

#include "plugin/log.h"
#include "ui/files.h"

namespace gta6d::film_movement {
namespace {

constexpr int kKeptDays = 30;   // in the movement folder, once no film names it

// Never destroyed: a game that closes has ended the store's thread by then.
BodyStore& Store() {
  static BodyStore* const store = new BodyStore([](const std::string& line) { log::Line("%s", line.c_str()); });
  return *store;
}
bool g_ready = false, g_tidied = false;
uint64_t g_serial = 0, g_revision = 0;
std::string g_path;
std::vector<std::string> g_uses;
std::set<std::string> g_told;   // whose trouble was said
std::mutex g_said_lock;
std::vector<std::string> g_said;

std::filesystem::path MovementIn(const std::string& home) {
  return home.empty() ? std::filesystem::path() : std::filesystem::u8path(home) / "Movement";
}

void Ready() {
  if (std::exchange(g_ready, true)) return;
  Store().SetWorkFolder([] { return MovementIn(ui::HomeFolder()); }, [] { return MovementIn(ui::OtherHomeFolder()); });
  Store().SetRoom([] {
    MEMORYSTATUSEX memory{sizeof memory};
    if (!GlobalMemoryStatusEx(&memory)) return ~0ull;
    // GTA VI routinely keeps physical free RAM tight while gigabytes of standby/commit remain available;
    // checking ullAvailPhys/2 rejected 450 MB heist .g6move files even when plenty of memory was available.
    const uint64_t phys_budget = (memory.ullAvailPhys * 3) / 4;
    const uint64_t commit_budget = memory.ullAvailPageFile / 2;
    return std::max(phys_budget, commit_budget);
  });
}

// Once, and after the store knows what the open film uses.
void Tidy() {
  if (std::exchange(g_tidied, true)) return;
  std::vector<std::filesystem::path> homes;
  for (const std::string& home : {ui::HomeFolder(), ui::OtherHomeFolder()}) {
    if (!home.empty()) homes.push_back(std::filesystem::u8path(home));
  }
  if (!homes.empty()) Store().Tidy(homes, kKeptDays);
}

}  // namespace

std::string Keep(std::shared_ptr<const BodyFile> file) {
  Ready();
  const std::string id = Store().Keep(std::move(file));
  Tidy();
  return id;
}

void Follow(const Document& doc) {
  if (doc.serial() == g_serial && doc.revision() == g_revision && doc.file_path() == g_path) return;
  const bool elsewhere = doc.serial() != g_serial || doc.file_path() != g_path;
  g_serial = doc.serial();
  g_revision = doc.revision();
  g_path = doc.file_path();
  std::vector<std::string> uses = MovementFilesOf(doc.film());
  if (elsewhere) g_told.clear();
  if (uses == g_uses && !(elsewhere && !uses.empty())) return;
  g_uses = std::move(uses);
  Ready();
  Store().Want(g_uses, g_path);
  Tidy();
}

void Saved(const std::string& path, const Film& film) {
  Ready();
  Store().SaveBesideLater(path, MovementFilesOf(film), [](const std::string& error) {
    std::lock_guard<std::mutex> lock(g_said_lock);
    g_said.push_back("The film is saved, but " + error + ".");
  });
}

void Settle() { Store().WaitUntilDone(); }

std::vector<std::string> ToSay() {
  for (const std::string& id : g_uses) {
    std::string why;
    if (g_told.count(id) || Store().StateOf(id, &why) == BodyStore::State::Loading || why.empty()) continue;
    g_told.insert(id);
    std::lock_guard<std::mutex> lock(g_said_lock);
    g_said.push_back(Store().StateOf(id) == BodyStore::State::Missing
                         ? "The recorded body movement of a take is missing, and it is walked again: " + why + "."
                         : "The body movement of a recording is not on the disk yet: " + why + ". Save the film.");
  }
  std::lock_guard<std::mutex> lock(g_said_lock);
  return std::exchange(g_said, {});
}

std::shared_ptr<const BodyFile> Get(const std::string& id) { return Store().Get(id); }
BodyStore::State StateOf(const std::string& id, std::string* why) { return Store().StateOf(id, why); }

bool Loading() {
  return std::any_of(g_uses.begin(), g_uses.end(), [](const std::string& id) { return Store().StateOf(id) == BodyStore::State::Loading; });
}

uint64_t Came() { return Store().came(); }

const BodyTrack* Tracks::Of(const BodyUse& use) {
  auto at = std::find_if(files_.begin(), files_.end(), [&](const auto& one) { return one.first == use.file; });
  if (at == files_.end()) at = files_.insert(files_.end(), {use.file, Store().Get(use.file)});
  return at->second && use.track >= 0 && static_cast<size_t>(use.track) < at->second->tracks.size() ? &at->second->tracks[static_cast<size_t>(use.track)] : nullptr;
}

void Shutdown() { Store().Close(); }

}  // namespace gta6d::film_movement
