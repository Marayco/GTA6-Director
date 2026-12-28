#include "core/script_binding.h"

#include <algorithm>
#include <iterator>

#include "check.h"
#include "core/guarded_call.h"

using namespace gta6d;

namespace {

constexpr uintptr_t kOwn = 0x3900, kElected = 0x2000, kSmall = 0x5000;

// As the game binds its machine: the thread, and what goes with it.
void Bind(uintptr_t* machine, uintptr_t thread) {
  machine[ScriptBinding::kThread] = thread;
  machine[ScriptBinding::kVariables] = thread + 0x300;
  machine[ScriptBinding::kProgram] = thread + 0x700;
}
// A script of the game's own runs in between: the machine is bound to that, then anew to the thread it had.
void RunASmallOne(uintptr_t* machine) {
  const uintptr_t had = machine[ScriptBinding::kThread];
  Bind(machine, kSmall);
  Bind(machine, had);
}

struct Machine {
  uintptr_t cells[8] = {11, 0, 12, 0, 0, 13, 14, 15};
  uintptr_t before[8] = {};
  Machine() {
    Bind(cells, kOwn);
    cells[ScriptBinding::kProgram] = 0x7777;   // inside a program it shares: not its thread's own
    std::copy(std::begin(cells), std::end(cells), before);
  }
  bool AsBefore() const { return std::equal(std::begin(cells), std::end(cells), before); }
};

void TestATickThatStoodIn() {
  Machine machine;
  {
    ScriptBinding own(machine.cells);
    own.Lend();
    Bind(machine.cells, kElected);
    RunASmallOne(machine.cells);
    CHECK(!machine.AsBefore());
  }
  CHECK(machine.AsBefore());
}

void TestTheThreadAloneIsNotEnough() {
  Machine machine;
  machine.cells[ScriptBinding::kThread] = kElected;
  RunASmallOne(machine.cells);
  machine.cells[ScriptBinding::kThread] = kOwn;
  CHECK(!machine.AsBefore());
}

void TestOneThatCouldNotStandIn() {
  Machine machine;
  {
    ScriptBinding own(machine.cells);
    own.Lend();
    machine.cells[ScriptBinding::kThread] = kElected;   // it has ended: nothing more is done
  }
  CHECK(machine.AsBefore());
}

void TestATickThatFaulted() {
  Machine machine;
  uint32_t fault = 0;
  {
    ScriptBinding own(machine.cells);
    own.Lend();
    fault = Guarded([&] {
      Bind(machine.cells, kElected);
      RunASmallOne(machine.cells);
      *reinterpret_cast<volatile int*>(8) = 1;
    });
  }
  CHECK(fault != 0);
  CHECK(machine.AsBefore());
}

// As the plugin has it: what puts it back is inside the guarded call, and goes out of scope by the fault itself.
void TestATickThatFaultedWithItInside() {
  Machine machine;
  const uint32_t fault = Guarded([&] {
    ScriptBinding own(machine.cells);
    own.Lend();
    Bind(machine.cells, kElected);
    RunASmallOne(machine.cells);
    *reinterpret_cast<volatile int*>(8) = 1;
  });
  CHECK(fault != 0);
  CHECK(machine.AsBefore());
}

void TestWhatElseTheMachineKeepsIsLeft() {
  Machine machine;
  {
    ScriptBinding own(machine.cells);
    own.Lend();
    machine.cells[0] = machine.cells[2] = machine.cells[5] = 77;
  }
  CHECK(machine.cells[0] == 77 && machine.cells[2] == 77 && machine.cells[5] == 77);
}

// The elected thread's own call: what the game does to it meanwhile stays.
void TestOneThatWasNotLent() {
  Machine machine;
  {
    const ScriptBinding own(machine.cells);
    machine.cells[ScriptBinding::kVariables] = 0x9999;
  }
  CHECK(machine.cells[ScriptBinding::kVariables] == 0x9999 && machine.cells[ScriptBinding::kThread] == kOwn);
}

void TestNoMachine() {
  ScriptBinding own(nullptr);
  own.Lend();
}

}  // namespace

int main() {
  TestATickThatStoodIn();
  TestTheThreadAloneIsNotEnough();
  TestOneThatCouldNotStandIn();
  TestATickThatFaulted();
  TestATickThatFaultedWithItInside();
  TestWhatElseTheMachineKeepsIsLeft();
  TestOneThatWasNotLent();
  TestNoMachine();
  return test::Finish("script_binding_tests");
}
