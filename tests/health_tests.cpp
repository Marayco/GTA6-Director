#include "check.h"

#include <cstring>
#include <map>

#include "core/health.h"

using namespace gta6d::health;

namespace {

// Memory with a few pieces in it: "game.dll" from 0x10000 on, "mod.dll" from 0x900000, "own.dll" from 0xA00000.
struct Pieces {
  std::map<uintptr_t, std::vector<uint8_t>> at;
  Memory As() const {
    Memory memory;
    memory.read = [this](uintptr_t from, void* out, size_t size) {
      for (const auto& [begin, bytes] : at) {
        if (from >= begin && from + size <= begin + bytes.size()) {
          std::memcpy(out, bytes.data() + (from - begin), size);
          return true;
        }
      }
      return false;
    };
    memory.module = [](uintptr_t a) -> std::string {
      if (a >= 0x10000 && a < 0x20000) return "game.dll";
      if (a >= 0x900000 && a < 0x910000) return "mod.dll";
      if (a >= 0xA00000 && a < 0xA10000) return "own.dll";
      return {};
    };
    memory.own = "own.dll";
    memory.game = "game.dll";
    return memory;
  }
};

std::vector<uint8_t> Near(uintptr_t from, uintptr_t to) {
  std::vector<uint8_t> code(32, 0x90);
  const int32_t away = static_cast<int32_t>(to - (from + 5));
  code[0] = 0xE9;
  std::memcpy(&code[1], &away, 4);
  return code;
}

const uint8_t kStarts[] = {0x41, 0x57, 0x41, 0x56};

void TestARoutineWithItsOwnBytesIsTheSame() {
  Pieces pieces;
  pieces.at[0x10100] = std::vector<uint8_t>(32, 0xCC);
  std::memcpy(pieces.at[0x10100].data(), kStarts, 4);
  const Seen seen = LookAt({"pose", 0x100, kStarts, 4}, 0x10000, false, pieces.As());
  CHECK(seen.same && seen.bytes.empty() && seen.leads_to.empty());
}

void TestAnotherHookIsNamedThroughItsRelay() {
  Pieces pieces;
  pieces.at[0x10100] = Near(0x10100, 0x30000);
  std::vector<uint8_t> relay(32, 0);   // jmp [rip+0], and the address after it
  relay[0] = 0xFF;
  relay[1] = 0x25;
  const uint64_t to = 0x900040;
  std::memcpy(&relay[6], &to, 8);
  pieces.at[0x30000] = relay;
  const Seen seen = LookAt({"pose", 0x100, kStarts, 4}, 0x10000, false, pieces.As());
  CHECK(!seen.same);
  CHECK(seen.leads_to == "mod.dll");
  CHECK(seen.bytes.size() == 24 * 3 - 1 && seen.bytes.rfind("E9 FB FE 01 00 90", 0) == 0);
}

void TestTheOtherFormsOfAJump() {
  Pieces pieces;
  std::vector<uint8_t> low(32, 0x90), high(32, 0x90);
  const uint64_t to = 0x900040;
  low[0] = 0x48; low[1] = 0xB8; low[10] = 0xFF; low[11] = 0xE0;                  // mov rax; jmp rax
  high[0] = 0x49; high[1] = 0xBB; high[10] = 0x41; high[11] = 0xFF; high[12] = 0xE3;   // mov r11; jmp r11
  std::memcpy(&low[2], &to, 8);
  std::memcpy(&high[2], &to, 8);
  pieces.at[0x10100] = low;
  pieces.at[0x10200] = high;
  CHECK(LeadsTo(0x10100, pieces.As()) == to);
  CHECK(LeadsTo(0x10200, pieces.As()) == to);
  CHECK(LeadsTo(0x900040, pieces.As()) == 0);   // nothing to read there
}

void TestJumpsInACircleEnd() {
  Pieces pieces;
  pieces.at[0x30000] = Near(0x30000, 0x30100);
  pieces.at[0x30100] = Near(0x30100, 0x30000);
  CHECK(LeadsTo(0x30000, pieces.As()) != 0);
}

void TestThePluginsOwnHookIsNoDifference() {
  Pieces pieces;
  pieces.at[0x10100] = Near(0x10100, 0xA00010);
  CHECK(LookAt({"pose", 0x100, kStarts, 4}, 0x10000, false, pieces.As()).same);
}

void TestAJumpIntoNoModule() {
  Pieces pieces;
  pieces.at[0x10100] = Near(0x10100, 0x50000);
  CHECK(LookAt({"pose", 0x100, kStarts, 4}, 0x10000, false, pieces.As()).leads_to == "no module");
}

void TestOneWhoseBytesAreNotKnown() {
  Pieces pieces;
  pieces.at[0x10100] = Near(0x10100, 0x10200);   // the game's own thunk
  pieces.at[0x10300] = Near(0x10300, 0x900000);
  CHECK(LookAt({"pin", 0x100}, 0x10000, false, pieces.As()).same);
  CHECK(!LookAt({"pin", 0x100}, 0x10000, true, pieces.As()).same);
  CHECK(!LookAt({"pin", 0x300}, 0x10000, false, pieces.As()).same);
}

void TestMemoryThatCannotBeRead() {
  const Seen seen = LookAt({"pose", 0x100, kStarts, 4}, 0x10000, false, Pieces().As());
  CHECK(!seen.same && seen.bytes.empty());
}

void TestAPartAsJson() {
  Pieces pieces;
  pieces.at[0x10100] = Near(0x10100, 0x900000);
  pieces.at[0x10200] = std::vector<uint8_t>(32, 0);
  std::memcpy(pieces.at[0x10200].data(), kStarts, 4);
  Part part{"skeleton pose", Is::Off, "a \"reason\"", {{"pose", 0x100, kStarts, 4}, {"rebuild", 0x200, kStarts, 4}}};
  const std::string json = PartJson(part, 0x10000, pieces.As());
  CHECK(json.rfind("{\"part\":\"skeleton pose\",\"state\":\"off\",\"why\":\"a \\\"reason\\\"\",\"routines\":[{\"name\":\"pose\",\"at\":\"game+0x100\",\"bytes\":\"E9 ", 0) == 0);
  CHECK(json.find("\"leads_to\":\"mod.dll\"}]}") != std::string::npos);
  CHECK(json.find("rebuild") == std::string::npos);
  CHECK(PartJson({"faces"}, 0, pieces.As()) == "{\"part\":\"faces\",\"state\":\"not tried yet\"}");   // no game: no routines
  CHECK(PartJson({"faces", Checked(1)}, 0x10000, pieces.As()) == "{\"part\":\"faces\",\"state\":\"works\"}");
}

void TestAVerdictKeepsWhatWasFoundLast() {
  Verdict found;
  CHECK(found.is() == Is::NotTried && found.why().empty());
  CHECK(!found.Say(false, "another mod is in the way"));
  CHECK(found.is() == Is::Off && found.why() == "another mod is in the way");
  CHECK(found.Say(true, "left over"));
  CHECK(found.is() == Is::Works && found.why().empty());
  CHECK(!found.Say(false, "gone again"));
  CHECK(found.is() == Is::Off && found.why() == "gone again");
}

}  // namespace

int main() {
  TestAVerdictKeepsWhatWasFoundLast();
  TestARoutineWithItsOwnBytesIsTheSame();
  TestAnotherHookIsNamedThroughItsRelay();
  TestTheOtherFormsOfAJump();
  TestJumpsInACircleEnd();
  TestThePluginsOwnHookIsNoDifference();
  TestAJumpIntoNoModule();
  TestOneWhoseBytesAreNotKnown();
  TestMemoryThatCannotBeRead();
  TestAPartAsJson();
  return test::Finish("health_tests");
}
