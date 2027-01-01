#pragma once

// The programs that run the game on a PC. Each maps the game's own executable into its process, so the process with that
// image in it is the one to go into, whatever its name: a launcher of the same name has none.

#include <cstdint>
#include <string>
#include <vector>

#include "core/attach_look.h"

namespace gta6d {

enum class HostLayout { Default, TequilaClassic, TequilaNative };

// Both editions run as tequila.exe. The game image, not a directory name, identifies Native.
HostLayout LayoutFor(const std::string& exe, uintptr_t process_base, uintptr_t game_base);

struct GameHost {
  const char* exe;    // the file's name, in small letters
  const char* name;   // what its people call it
};

inline constexpr GameHost kGameHosts[] = {
    {"vodka.exe", "Vodka"},
    {"vodka-continued.exe", "Vodka Continued"},
    {"tequila.exe", "Tequila"},
    {"larp.exe", "LARP"},
    {"larp-znver5.exe", "LARP"},
    {"clancy.exe", "Clancy"},
    {"victory-suspect.exe", "Suspect"},
    {"revive-runtime.exe", "Revive"},
    {"darner.exe", "Darner"},
};

// Empty for any other program.
std::string HostName(const std::string& exe);

// The newest version a host's change log names: the first heading that begins with one ("## 0.8.1 - ..."). Empty for none.
std::string NewestInChangelog(const std::string& text);

// One of them as it is seen from outside.
struct HostSeen {
  uint32_t pid = 0;
  std::string exe;
  bool readable = true;   // Windows lets us see what is loaded in it
  bool game = false;      // the game is in it, as the director knows it
  bool itself = false;    // its own file was made out of the game: there is no image of the game to go into
};

struct HostChoice {
  uint32_t pid = 0;        // 0: none is open, or it is not plain which is meant
  std::string name;        // empty when several kinds could be meant
  bool several = false;
  bool readable = true;
  bool game = false;
  bool itself = false;
};

HostChoice ChooseHost(const std::vector<HostSeen>& seen);

// What there is to say about it (attach_look.h). Whether the build is a known one is for the caller to add.
AttachLook LookAt(const HostChoice& choice);

}  // namespace gta6d
