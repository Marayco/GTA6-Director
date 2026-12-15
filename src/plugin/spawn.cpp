#include "plugin/spawn.h"

#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <cstring>
#include <mutex>

#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::spawn {
namespace {

constexpr uint32_t kBuild = 1794606036u;           // Xbox Series 1.0.2.1
constexpr uintptr_t kPinRva = 0x381A110;           // (holder[4], task): holds the task
constexpr uintptr_t kUnpinRva = 0x205D410;         // (holder, 0): lets it go; only once it is done
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull;
constexpr uint64_t kCreatePed = 0x84FAC91ED5FE7B56ull;   // VI_CREATE_PED_ASYNC
constexpr int kMaxFrames = 600;

int g_slot = -1;
std::mutex g_mutex;      // the facts and the ticket are read from other threads
Facts g_facts;

struct Pending {
  uint32_t number = 0;
  uint64_t holder[4] = {};
  uint32_t handle = 0;
  Ticket ticket;
};
Pending g_pending;
uint32_t g_numbers = 0;

bool Readable(uint64_t address, size_t size) {
  if (address < 0x10000 || address + size < address) return false;
  MEMORY_BASIC_INFORMATION info;
  for (uint64_t page = address & ~0xFFFull; page < address + size; page += 0x1000) {
    if (!VirtualQuery(reinterpret_cast<void*>(page), &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(info.Protect & 0xEE)) {
      return false;
    }
  }
  return true;
}
uint64_t Read64(uint64_t address) { return Readable(address, 8) ? *reinterpret_cast<uint64_t*>(address) : 0; }
uint32_t Read32(uint64_t address) { return Readable(address, 4) ? *reinterpret_cast<uint32_t*>(address) : 0; }

// The game's block for this thread, through one of the thread's TLS slots.
uint64_t BlockAt(int slot) { return Read64(__readgsqword(0x58) + static_cast<uint64_t>(slot) * 8); }

uint64_t CallProgram(uint64_t function, uint64_t context) {
  __try {
    return reinterpret_cast<uint64_t (*)(uint64_t)>(function)(context);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
}

// The script program a task would be made in, through this slot; 0 when the slot is not the game's.
uint64_t ProgramVia(int slot) {
  const uint64_t block = BlockAt(slot);
  const uint64_t context = block ? Read64(block + 0x1478) : 0;
  const uint64_t table = context ? Read64(context) : 0;
  const uint64_t function = table && game_image::Contains(static_cast<uintptr_t>(table)) ? Read64(table + 0x20) : 0;
  if (!function || !game_image::Contains(static_cast<uintptr_t>(function))) return 0;
  const uint64_t program = CallProgram(function, context);
  const uint32_t count = program ? Read32(program + 0x144) : 0;
  return count > 0 && count <= 64 && Readable(Read64(program + 0x148), 24) ? program : 0;
}

uint64_t CurrentProgram() {
  if (g_slot >= 0) {
    if (const uint64_t program = ProgramVia(g_slot)) return program;
  }
  for (int slot = 0; slot < 128; ++slot) {
    if (const uint64_t program = ProgramVia(slot)) {
      if (slot != g_slot) log::Line("spawn: the game's thread block is TLS slot %d", slot);
      g_slot = slot;
      return program;
    }
  }
  return 0;
}

// The number of the task type with this hash in the program's own ranges of types.
uint32_t TokenFor(uint64_t program, uint64_t type) {
  const uint64_t table = Read64(program + 0x148);
  const uint32_t count = Read32(program + 0x144);
  for (uint32_t i = 0; i < count && i < 64; ++i) {
    const uint64_t entry = table + i * 24ull;
    if (!Readable(entry, 24)) break;
    const uint64_t records = Read64(Read64(entry) + 0x30);
    const uint32_t base = Read32(entry + 0x10);
    const uint32_t end = Read32(entry + 0x14);
    if (!records || end <= base || end - base > 200000) continue;
    for (uint32_t first = base; first < end; first += 1024) {
      const uint32_t n = std::min<uint32_t>(1024, end - first);
      const uint64_t block = records + static_cast<uint64_t>(first - base) * 136;
      if (!Readable(block, static_cast<size_t>(n) * 136)) break;
      for (uint32_t t = 0; t < n; ++t) {
        if (*reinterpret_cast<uint64_t*>(block + static_cast<uint64_t>(t) * 136 + 0x10) == type) return first + t;
      }
    }
  }
  return 0;
}

// Where a held object is now (the game's collector moves them).
uint64_t Resolve(uint32_t handle) {
  const uint64_t block = BlockAt(g_slot);
  const uint64_t heap = block ? Read64(block + 0x1470) : 0;
  if (!heap) return 0;
  const uint64_t slots = Read64(heap + 0x1610);
  const uint32_t stride = Read32(heap + 0x161C);
  if (!slots || !stride) return 0;
  return Read64(slots + static_cast<uint64_t>((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}

uint32_t Guarded2(uintptr_t function, void* a, void* b) {
  __try {
    reinterpret_cast<void (*)(void*, void*)>(function)(a, b);
    return 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return GetExceptionCode();
  }
}

void Finish(Stage stage, const std::string& error) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_pending.ticket.stage = stage;
  g_pending.ticket.error = error;
  if (stage == Stage::kDone) ++g_facts.made;
  else ++g_facts.failed;
}

}  // namespace

uint32_t AskPed(uint64_t model, const natives::Vec3& place, float heading, std::string* error) {
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) {
    *error = "peds can only be made on Xbox Series 1.0.2.1";
    return 0;
  }
  if (g_pending.ticket.stage == Stage::kRunning) {
    *error = "another ped is still being made";
    return 0;
  }
  const uint64_t program = CurrentProgram();
  if (!program) {
    *error = "no script program found on any TLS slot of the script thread";
    return 0;
  }
  const uint32_t token = TokenFor(program, kPedTask);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_facts.tls_slot = g_slot;
    g_facts.program = program;
    g_facts.ped_token = token;
    ++g_facts.asked;
  }
  if (!token) {
    *error = "this script program has no ped task type";
    return 0;
  }
  // The game's own calls: model, position, heading, true, false, true, (unread), a per-call value
  // (0 works), -15793149, true, two cells (0 work), the type's token.
  natives::Args args;
  uint64_t cells[14] = {model, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
  std::memcpy(&cells[1], &place, 16);
  std::memcpy(&cells[3], &heading, 4);
  for (const uint64_t cell : cells) args.U(cell);
  const natives::Result result = natives::Call(kCreatePed, args);
  if (!result.ok) {
    *error = "VI_CREATE_PED_ASYNC is not in this build, or faulted";
    return 0;
  }
  const uint64_t task = result.cells[0];
  if (!Readable(task, 0x40)) {
    *error = "the create native returned no task";
    return 0;
  }
  Pending pending;
  const uint32_t fault = Guarded2(image.base + kPinRva, pending.holder, reinterpret_cast<void*>(task));
  if (fault) {
    *error = "holding the task faulted";
    log::Line("spawn: the pin faulted with 0x%08X", fault);
    return 0;
  }
  pending.handle = static_cast<uint32_t>(pending.holder[0]);
  if (!pending.handle) {
    *error = "could not hold the task (the pin gave no handle)";
    return 0;
  }
  pending.number = ++g_numbers;
  pending.ticket.stage = Stage::kRunning;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending = pending;
  }
  log::Line("spawn: asked for a ped, model 0x%016llX, token %u, task 0x%llX, handle 0x%X",
            static_cast<unsigned long long>(model), token, static_cast<unsigned long long>(task), pending.handle);
  return pending.number;
}

void Step() {
  if (g_pending.ticket.stage != Stage::kRunning) return;
  ++g_pending.ticket.frames;
  const uint64_t at = Resolve(g_pending.handle);
  if (at && Readable(at, 0x40)) {
    const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
    if (((q[2] >> 16) & 0xFF) == 5) {
      const uint64_t refused = q[4];
      const natives::Entity ped{q[5], q[6]};
      // Only now: letting go of a task that still runs corrupted the heap in ViceHook's tests.
      Guarded2(game_image::Get().base + kUnpinRva, g_pending.holder, nullptr);
      if (refused) {
        log::Line("spawn: the game refused the ped (0x%llX) after %d frames", static_cast<unsigned long long>(refused),
                  g_pending.ticket.frames);
        Finish(Stage::kFailed, "the game refused it (is the model's name right?)");
      } else if (!ped.valid()) {
        Finish(Stage::kFailed, "the task finished with no ped");
      } else {
        {
          std::lock_guard<std::mutex> lock(g_mutex);
          g_pending.ticket.ped = ped;
        }
        log::Line("spawn: the ped is there after %d frames (%llX:%llX)", g_pending.ticket.frames,
                  static_cast<unsigned long long>(ped.a), static_cast<unsigned long long>(ped.b));
        Finish(Stage::kDone, "");
      }
      return;
    }
  }
  if (g_pending.ticket.frames >= kMaxFrames) {
    log::Line("spawn: the task still runs after %d frames: left held", kMaxFrames);
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      ++g_facts.left_pinned;
    }
    Finish(Stage::kFailed, "the game did not finish making it");
  }
}

Ticket Look(uint32_t ticket, bool take) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!ticket || ticket != g_pending.number) return Ticket{};
  Ticket out = g_pending.ticket;
  if (take && out.stage != Stage::kRunning) {
    g_pending.number = 0;
    g_pending.ticket = Ticket{};
  }
  return out;
}

Facts Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_facts;
}

}  // namespace gta6d::spawn
