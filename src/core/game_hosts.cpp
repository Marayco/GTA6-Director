#include "core/game_hosts.h"

#include <algorithm>
#include <iterator>

namespace gta6d {
namespace {

HostChoice One(const HostSeen& seen) {
  HostChoice choice;
  choice.pid = seen.pid;
  choice.name = HostName(seen.exe);
  choice.readable = seen.readable;
  choice.game = seen.game;
  choice.itself = seen.itself && !seen.game;
  return choice;
}

HostChoice Of(const std::vector<HostSeen>& seen) {
  if (seen.empty()) return {};
  HostChoice choice = One(seen.front());
  if (seen.size() == 1) return choice;
  choice.pid = 0;
  choice.several = true;
  for (const HostSeen& other : seen) {
    if (HostName(other.exe) != choice.name) choice.name.clear();
    choice.game = choice.game && other.game;
    choice.itself = choice.itself && other.itself;
  }
  return choice;
}

}  // namespace

std::string HostName(const std::string& exe) {
  std::string small = exe;
  for (char& c : small) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  for (const GameHost& host : kGameHosts) {
    if (small == host.exe) return host.name;
  }
  return std::string();
}

HostLayout LayoutFor(const std::string& exe, uintptr_t process_base, uintptr_t game_base) {
  if (!process_base || !game_base || HostName(exe) != "Tequila") return HostLayout::Default;
  return process_base == game_base ? HostLayout::TequilaNative : HostLayout::TequilaClassic;
}

std::string NewestInChangelog(const std::string& text) {
  const auto digit = [](char c) { return c >= '0' && c <= '9'; };
  for (size_t begin = 0; begin < text.size();) {
    const size_t end = std::min(text.find('\n', begin), text.size());
    const std::string line = text.substr(begin, end - begin);
    begin = end + 1;
    size_t at = 0;
    while (at < line.size() && line[at] == '#') ++at;
    if (at == 0) continue;
    while (at < line.size() && (line[at] == ' ' || line[at] == '[')) ++at;
    for (const char* word : {"Version ", "version "}) {
      if (line.compare(at, 8, word) == 0) at += 8;
    }
    if (at < line.size() && (line[at] == 'v' || line[at] == 'V')) ++at;
    size_t last = at;
    while (last < line.size() && (digit(line[last]) || (line[last] == '.' && last > at && last + 1 < line.size() && digit(line[last + 1])))) ++last;
    const std::string found = line.substr(at, last - at);
    if (found.find('.') != std::string::npos && found.size() <= 16) return found;
  }
  return std::string();
}

HostChoice ChooseHost(const std::vector<HostSeen>& seen) {
  const auto those = [&](auto&& which) {
    std::vector<HostSeen> out;
    std::copy_if(seen.begin(), seen.end(), std::back_inserter(out), which);
    return out;
  };
  const auto with_game = those([](const HostSeen& s) { return s.game; });
  if (!with_game.empty()) return Of(with_game);
  const auto made_of_it = those([](const HostSeen& s) { return s.itself; });
  if (!made_of_it.empty()) return Of(made_of_it);
  if (seen.size() < 2) return Of(seen);
  // One that cannot be seen into may be the one, and it is the one a person can do something about.
  const auto closed = those([](const HostSeen& s) { return !s.readable; });
  HostChoice choice = Of(closed.empty() ? seen : closed);
  choice.pid = 0;
  choice.several = true;
  return choice;
}

AttachLook LookAt(const HostChoice& choice) {
  AttachLook look;
  look.running = choice.pid != 0;
  look.several = choice.several;
  look.readable = choice.readable;
  look.image = choice.game;
  look.itself = choice.itself;
  look.host = choice.name;
  return look;
}

}  // namespace gta6d
