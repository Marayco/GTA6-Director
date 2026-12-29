// What a routine's first bytes say of it: its own, hooked by another in one of the known ways, or something else.

#include "core/routine_start.h"

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// The game's skeleton pose, build 1.0.2.1.
constexpr uint8_t kOwn[kStartBytes] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x28,
                                       0x01, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x9C, 0x24, 0x10, 0x01, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x94,
                                       0x24, 0x00, 0x01, 0x00, 0x00, 0xC5, 0x78, 0x29, 0x8C, 0x24, 0xF0, 0x00, 0x00, 0x00, 0xC5, 0x78};
constexpr uintptr_t kAt = 0x7FF600001000, kRelay = 0x7FF5F0000000, kMod = 0x7FF800002000, kPlainMemory = 0x7FF900000000;

struct Memory {
  std::map<uintptr_t, std::vector<uint8_t>> blocks;
  Memory() {
    blocks[kAt] = std::vector<uint8_t>(kOwn, kOwn + kStartBytes);
    blocks[kRelay] = std::vector<uint8_t>(64, 0xCC);
    blocks[kMod] = std::vector<uint8_t>(64, 0x90);
    blocks[kPlainMemory] = std::vector<uint8_t>(64, 0);
  }
  void Put(uintptr_t block, size_t offset, const std::vector<uint8_t>& bytes) {
    std::copy(bytes.begin(), bytes.end(), blocks[block].begin() + static_cast<std::ptrdiff_t>(offset));
  }
  bool Read(uintptr_t at, void* out, size_t size) const {
    auto it = blocks.upper_bound(at);
    if (it == blocks.begin()) return false;
    --it;
    if (at - it->first + size > it->second.size()) return false;
    std::memcpy(out, it->second.data() + (at - it->first), size);
    return true;
  }
  StartLook Look() const {
    return LookAtStart(kAt, kOwn, [this](uintptr_t at, void* out, size_t size) { return Read(at, out, size); },
                       [this](uintptr_t at) { uint8_t one = 0; return at < kPlainMemory && Read(at, &one, 1); });
  }
};

template <typename T>
void Add(std::vector<uint8_t>* bytes, T value) {
  const auto* raw = reinterpret_cast<const uint8_t*>(&value);
  bytes->insert(bytes->end(), raw, raw + sizeof value);
}
std::vector<uint8_t> Near(uintptr_t from, uintptr_t to) {
  std::vector<uint8_t> out{0xE9};
  Add(&out, static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(from + 5)));
  return out;
}
std::vector<uint8_t> Far(uintptr_t to) {
  std::vector<uint8_t> out{0xFF, 0x25, 0, 0, 0, 0};
  Add(&out, to);
  return out;
}

std::string Place(uintptr_t at) { return at == kMod ? "mod.dll+0x2000" : "memory of no module"; }

void ItsOwn() {
  Memory memory;
  CHECK(memory.Look().is == StartIs::Own);
  // Somebody's hook further in is none at the start.
  memory.Put(kAt, 28, Near(kAt + 28, kMod));
  CHECK(memory.Look().is == StartIs::Own);
  memory.blocks.erase(kAt);
  CHECK(memory.Look().is == StartIs::Unread);
  CHECK(!SayStart(memory.Look(), Place).empty());
}

// The game's clip lock as its host leaves it: the read of the thread's block, nine bytes from byte 18 on, is a call.
void ChangedByTheHost() {
  constexpr uint8_t own[kStartBytes] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48,
                                        0x8B, 0x19, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00, 0x48, 0x89, 0xCE, 0x48, 0x8B,
                                        0x00, 0x8B, 0xB8, 0x54, 0x14, 0x00, 0x00, 0x83, 0xFF, 0xFF, 0x0F, 0x84, 0x83, 0x00, 0x00, 0x00};
  Memory memory;
  const auto look = [&] {
    return LookAtStart(kAt, own, [&](uintptr_t at, void* out, size_t size) { return memory.Read(at, out, size); },
                       [&](uintptr_t at) { uint8_t one = 0; return at < kPlainMemory && memory.Read(at, &one, 1); });
  };
  const auto put = [&] {
    memory.Put(kAt, 0, std::vector<uint8_t>(own, own + kStartBytes));
    memory.Put(kAt, 18, {0xE8, 0xA9, 0xB4, 0xFE, 0xFF, 0x0F, 0x1F, 0x40, 0x00});
  };
  put();
  CHECK(look().is == StartIs::Own);
  CHECK(look().differs == kStartBytes);
  memory.Put(kAt, 17, {0x1A});   // one byte before it
  CHECK(look().is == StartIs::Changed);
  CHECK(look().differs == 17);
  put();
  memory.Put(kAt, 0, Near(kAt, kRelay));   // hooked by a mod too, with nothing filled up after the jump
  CHECK(look().is == StartIs::Hooked);
  memory.Put(kAt, 5, {0x90});
  CHECK(look().is == StartIs::Hooked);
  memory.Put(kAt, 27, {0x49});   // one byte after it
  CHECK(look().is == StartIs::Changed);
  put();
  memory.Put(kAt, 0, Far(kMod));   // a long jump, up to byte 14
  CHECK(look().is == StartIs::Hooked);
  memory.Put(kAt, 16, {0x8C});
  CHECK(look().is == StartIs::Changed);
}

// The routine the game asks whether its physics run (plugin/physics_rest.cpp), short enough to end within what is known of it. Fails if
// it is hooked where it is another, or left alone where it is not.
void ThePhysicsSwitch() {
  constexpr uint8_t own[kStartBytes] = {0x48, 0x83, 0xEC, 0x28, 0x80, 0x3D, 0xC5, 0xFB, 0x3E, 0x0A, 0x00, 0x75, 0x1C, 0xE8, 0x7E, 0xCF,
                                        0x7A, 0x04, 0x84, 0xC0, 0x75, 0x13, 0x8A, 0x05, 0xB5, 0xFB, 0x3E, 0x0A, 0x34, 0x01, 0x22, 0x05,
                                        0x9C, 0x6B, 0x28, 0x0A, 0x48, 0x83, 0xC4, 0x28, 0xC3, 0x31, 0xC0, 0xEB, 0xF7, 0xCC, 0xCC, 0xCC};
  Memory memory;
  const auto look = [&] {
    return LookAtStart(kAt, own, [&](uintptr_t at, void* out, size_t size) { return memory.Read(at, out, size); },
                       [&](uintptr_t at) { uint8_t one = 0; return at < kPlainMemory && memory.Read(at, &one, 1); });
  };
  const std::vector<uint8_t> whole(own, own + kStartBytes);
  memory.Put(kAt, 0, whole);
  CHECK(look().is == StartIs::Own);
  memory.Put(kAt, 0, Near(kAt, kRelay));
  CHECK(look().is == StartIs::Hooked);
  for (size_t i = 0; i < kOwnStartBytes; ++i) {
    memory.Put(kAt, 0, whole);
    memory.Put(kAt, i, {static_cast<uint8_t>(own[i] ^ 0x10)});
    CHECK(look().is == StartIs::Changed);
  }
}

void HookedInTheKnownWays() {
  {
    Memory memory;   // five bytes, the sixth is what is left of the instruction they cut
    memory.Put(kRelay, 0, Far(kMod));
    memory.Put(kAt, 0, Near(kAt, kRelay));
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Hooked);
    CHECK(look.jumps.size() == 2 && look.jumps[0].to == kRelay && look.jumps[1].to == kMod);
    CHECK(look.differs == 0);
    const std::string said = SayStart(look, Place);
    CHECK(said.find("E9 FB EF FF EF 55 41 54 56 57 55 53 48 81 EC 28 01 00 00 C5 78 29 9C 24: ") == 0);
    CHECK(said.find("(E9) to memory of no module, then (FF 25) to mod.dll+0x2000") != std::string::npos);
  }
  for (const uint8_t fill : {uint8_t{0x90}, uint8_t{0xCC}}) {
    Memory memory;   // the cut instruction filled up
    memory.Put(kAt, 0, Near(kAt, kRelay));
    memory.Put(kAt, 5, {fill});
    CHECK(memory.Look().is == StartIs::Hooked);
  }
  {
    Memory memory;   // 14 bytes, and five more of the instruction they cut
    memory.Put(kAt, 0, Far(kMod));
    memory.Put(kAt, 14, {0x90, 0x90, 0x90, 0x90, 0x90});
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Hooked);
    CHECK(look.jumps.size() == 1 && look.jumps[0].bytes == 14 && look.jumps[0].to == kMod && look.jumps[0].keeps_address);
  }
  {
    Memory memory;   // the address elsewhere: six bytes of the routine are taken
    std::vector<uint8_t> slot;
    Add(&slot, kMod);
    memory.Put(kRelay, 32, slot);
    std::vector<uint8_t> jump{0xFF, 0x25};
    Add(&jump, static_cast<int32_t>(static_cast<int64_t>(kRelay + 32) - static_cast<int64_t>(kAt + 6)));
    memory.Put(kAt, 0, jump);
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Hooked);
    CHECK(look.jumps.size() == 1 && look.jumps[0].bytes == 6 && look.jumps[0].to == kMod && !look.jumps[0].keeps_address);
  }
  {
    Memory memory;   // mov rax, address; jmp rax
    std::vector<uint8_t> jump{0x48, 0xB8};
    Add(&jump, kMod);
    jump.insert(jump.end(), {0xFF, 0xE0});
    memory.Put(kAt, 0, jump);
    CHECK(memory.Look().is == StartIs::Hooked);
    memory.Put(kAt, 11, {0xE1});   // the jump goes by another register
    CHECK(memory.Look().is == StartIs::Changed);
  }
  {
    Memory memory;   // mov r11, address; jmp r11
    std::vector<uint8_t> jump{0x49, 0xBB};
    Add(&jump, kMod);
    jump.insert(jump.end(), {0x41, 0xFF, 0xE3});
    memory.Put(kAt, 0, jump);
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Hooked);
    CHECK(look.jumps.size() == 1 && look.jumps[0].bytes == 13 && look.jumps[0].to == kMod && look.jumps[0].keeps_address);
  }
}

void NothingToTouch() {
  {
    Memory memory;   // other code
    memory.Put(kAt, 2, {0x90});
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Changed);
    CHECK(look.jumps.empty() && look.differs == 2);
    CHECK(SayStart(look, Place).find("not its own from byte 2 on, and no jump") != std::string::npos);
  }
  {
    Memory memory;   // a jump, but another routine stands here
    memory.Put(kAt, 0, Near(kAt, kMod));
    memory.Put(kAt, 30, {0x00});
    const StartLook look = memory.Look();
    CHECK(look.is == StartIs::Changed);
    CHECK(look.jumps.size() == 1);
  }
  {
    Memory memory;   // to memory that does not run
    memory.Put(kAt, 0, Far(kPlainMemory));
    CHECK(memory.Look().is == StartIs::Changed);
    memory.Put(kAt, 0, Far(0x1234));
    CHECK(memory.Look().is == StartIs::Changed);
    memory.Put(kAt, 0, Near(kAt, kRelay));   // a relay whose own jump goes there
    memory.Put(kRelay, 0, Far(kPlainMemory));
    CHECK(memory.Look().is == StartIs::Changed);
  }
  {
    Memory memory;   // a jump of two bytes: whoever put it goes on at the third, which a hook on top would overwrite
    memory.Put(kAt, 0, {0xEB, 0x10});
    CHECK(memory.Look().is == StartIs::Changed);
  }
  {
    Memory memory;   // round in a circle
    memory.Put(kRelay, 0, Near(kRelay, kAt));
    memory.Put(kAt, 0, Near(kAt, kRelay));
    CHECK(memory.Look().is == StartIs::Changed);
  }
}

}  // namespace

int main() {
  ItsOwn();
  ChangedByTheHost();
  ThePhysicsSwitch();
  HookedInTheKnownWays();
  NothingToTouch();
  return test::Finish("routine_start_tests");
}
