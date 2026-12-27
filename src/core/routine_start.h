#pragma once

// How a routine of the game begins in memory, against how it begins in the known build.
//
// Its first bytes are the routine's own; or they are a jump, with the routine's own bytes after it: another mod has hooked
// it, and calls still end up in the routine. Then it can be called, and hooked once more on top (plugin/routines.h). Anything
// else is no routine to touch.
//
// The game's host puts a call of its own in place of a read of the thread's block, so those nine bytes are not compared.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gta6d {

inline constexpr size_t kStartBytes = 48;      // known of a routine
inline constexpr size_t kOwnStartBytes = 19;   // as many are looked at of one that nobody has hooked
inline constexpr size_t kSaidStartBytes = 24;  // as many are written into the log

enum class StartIs {
  Unread,    // the memory is not readable
  Own,
  Hooked,    // a known jump, and the routine's own bytes after it
  Changed    // neither
};

// One jump on the way from the routine's address to whoever hooked it.
struct StartJump {
  const char* form = "";   // "E9", "FF 25", "mov+jmp", "EB"
  size_t bytes = 0;        // how many it takes, with an address kept right after it
  uintptr_t to = 0;
  bool keeps_address = false;   // the address stands in those bytes: whoever puts the routine's own back takes it away
};

struct StartLook {
  StartIs is = StartIs::Unread;
  std::vector<uint8_t> now;       // kStartBytes of it
  size_t differs = 0;             // the first byte that is another and may not be; kStartBytes for none
  std::vector<StartJump> jumps;   // the first, then those of the relays it leads through
  const char* against = "";       // why one that begins with a jump is Changed all the same
};

// Both answer for any address.
using ReadCode = std::function<bool(uintptr_t at, void* out, size_t size)>;
using MayRun = std::function<bool(uintptr_t at)>;

// The jump that `bytes`, read at `at`, begin with. False for none.
bool JumpAt(uintptr_t at, const uint8_t* bytes, size_t size, const ReadCode& read, StartJump* out);

StartLook LookAtStart(uintptr_t at, const uint8_t (&own)[kStartBytes], const ReadCode& read, const MayRun& runs);

// What was seen, for the log. `place` says in words where an address is ("mod.dll+0x1234").
std::string SayStart(const StartLook& look, const std::function<std::string(uintptr_t)>& place);

}  // namespace gta6d
