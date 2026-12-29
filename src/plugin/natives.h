#pragma once

// The game's script natives, bound by their own 64-bit ids.
//
// GTA VI's scripts call the engine through "natives": functions taking one context (argument
// cells, result cells, counts). Every handler opens with `cmp dword [rcx+10h], 0` and a `js` to a
// cold block that, for a negative argument count, loads the handler's own id with `mov r64, imm64`.
// Reading that id back binds each native to its handler with no address table: the method is
// ViceHook's (github.com/0x000NULL/vicehook, MIT; 6,820 of the 6,829 handlers of Xbox Series
// 1.0.2.1 bind this way), and the ids are the NativeDB's that Kerosene and ViceHook use.
//
// A native may only be called on the game's script thread, inside a script's own native call:
// plugin/script_tick.h is where the plugin gets there. Every argument and result is made of
// 8-byte cells; an entity reference and a vector take two.

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace gta6d::natives {

struct Context {
  uint64_t* args;
  uint64_t* ret;
  int32_t argc;
  int32_t retc;
};
using Handler = void (*)(Context*);

// A script entity reference (ped, vehicle, object). Opaque; all zero is none.
struct Entity {
  uint64_t a = 0, b = 0;
  bool valid() const { return a != 0 || b != 0; }
  bool operator==(const Entity& o) const { return a == o.a && b == o.b; }
  bool operator!=(const Entity& o) const { return !(*this == o); }
};

// The script VM's vector: x and y share a cell, z has the next.
struct Vec3 {
  float x = 0, y = 0, z = 0, w = 0;
};

// The argument cells of one call.
class Args {
 public:
  Args& U(uint64_t cell) {
    if (count_ < kMost) cells_[count_++] = cell;
    return *this;
  }
  Args& I(int32_t value) { return U(static_cast<uint64_t>(static_cast<uint32_t>(value))); }
  Args& B(bool value) { return U(value ? 1u : 0u); }
  Args& F(float value) {
    uint64_t cell = 0;
    std::memcpy(&cell, &value, sizeof(value));
    return U(cell);
  }
  Args& V(const Vec3& value) {
    uint64_t cells[2] = {};
    std::memcpy(cells, &value, sizeof(value));
    return U(cells[0]).U(cells[1]);
  }
  Args& E(const Entity& value) { return U(value.a).U(value.b); }
  const uint64_t* cells() const { return cells_; }
  uint64_t* cells() { return cells_; }
  int count() const { return count_; }

 private:
  static constexpr int kMost = 32;
  uint64_t cells_[kMost] = {};
  int count_ = 0;
};

// The result cells of one call.
struct Result {
  uint64_t cells[16] = {};
  bool ok = false;        // the native exists and did not fault
  uint32_t fault = 0;     // the exception code when it faulted
  bool left_out = false;  // not called: the game has too few references left for it (core/reference_room.h)
  int32_t Int() const { return static_cast<int32_t>(cells[0]); }
  bool Bool() const { return (cells[0] & 0xFF) != 0; }
  float Float() const {
    float value = 0;
    std::memcpy(&value, cells, sizeof(value));
    return value;
  }
  Vec3 Vector() const {
    Vec3 value;
    std::memcpy(&value, cells, sizeof(value));
    return value;
  }
  Entity Ent() const { return Entity{cells[0], cells[1]}; }
};

// Finds every handler in the game's image (plugin/game_image.h must have found it). Returns how
// many natives were bound.
size_t Scan();
size_t Count();
// The handler bound to `id`, 0 for none.
uintptr_t HandlerOf(uint64_t id);
// The natives whose handlers lie nearest to that of `id`, `most` on either side, with their handlers, in the image's order:
// those of one part of the game lie together, so an unknown one is looked for beside those that are known.
std::vector<std::pair<uint64_t, uintptr_t>> Near(uint64_t id, size_t most);
// The plugin's own calls of `id` go to `handler` from now on (the tick's detour sits on one
// handler: the plugin calls its original).
void Rebind(uint64_t id, uintptr_t handler);
// How many calls faulted, since the plugin came, and the id of the last that did.
uint32_t Faults();
uint64_t LastFaulted();

// The game's store of the references scripts have (plugin/pools.h), read where it lies. For any thread.
struct ReferenceStore {
  uint32_t used = 0, room = 0;   // both 0 where it is not known
};
ReferenceStore References();
// On the script thread. Whether some natives are not called now, as few references are left (core/reference_room.h). And whether the game
// may be asked for a line through the world, which says nothing while it may not, or to make somebody or something: that gets its
// reference in a task of the game's own, where nothing would keep it from ending.
bool FewReferences();
bool RoomToMake();
// About how many the game made for what the plugin asked of it, since that came: those a pool made too (CountMade).
uint32_t ReferencesMade();
void CountMade(uint32_t references);

// For as long as it is there this thread is inside a script's own native call, where natives may be called: script_tick's
// Tick has one, and that runs once at a time.
class InScriptCall {
 public:
  InScriptCall();
  ~InScriptCall();
  InScriptCall(const InScriptCall&) = delete;
  InScriptCall& operator=(const InScriptCall&) = delete;
};

// Calls the native. On the game's script thread only (script_tick). A native that is not in this
// build, or that faults, gives a result that is not ok, with every cell 0. One called on another thread is called all the
// same, and the log says so of the first: that is a mistake of the plugin's own.
Result Call(uint64_t id, const Args& args = Args());
// The same on another thread, on purpose: where the scripts stand and one is needed to let them go on (plugin/studio_lights.cpp).
Result CallFromOutside(uint64_t id, const Args& args = Args());

}  // namespace gta6d::natives
