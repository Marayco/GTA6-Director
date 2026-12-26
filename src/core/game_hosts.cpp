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
