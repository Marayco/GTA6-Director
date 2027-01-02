#include "plugin/mission_launcher.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include "core/film.h"
#include "core/mission_envelope.h"
#include "plugin/free_camera.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/looks.h"
#include "plugin/natives.h"
#include "plugin/picture.h"
#include "plugin/script_gate.h"
#include "plugin/script_tick.h"
#include "plugin/wardrobe.h"
#include "kinhook/core/memory.hpp"
#include "kinhook/hooks/hook_engine.hpp"

namespace gta6d::mission_launcher {
namespace {

// --- Build 1.0.2.1 Engine RVAs (verified live against game_scarlett_master.exe) ----------------
constexpr uintptr_t kMissionFlagRva = 0x098F84A8ull;
constexpr uintptr_t kCheckpointGlobalRva = 0x076D02ACull;
constexpr uintptr_t kActiveCpSlotARva = 0x07450D60ull;
constexpr size_t kActiveCpSceneOff = 0x0C;
constexpr size_t kActiveCpSceneMax = 0x74;

constexpr uintptr_t kThreadTableRva = 0x09DF7858ull;
constexpr uintptr_t kThreadCountRva = 0x09DF7860ull;
constexpr size_t kThreadHashOff = 0x2B8;
constexpr size_t kThreadStateOff = 0x344;
constexpr size_t kThreadIdOff = 0x348;
constexpr uint32_t kMaxThreads = 512;

constexpr uintptr_t kLaunchByHashPtrRva = 0x06C32278ull;
constexpr uintptr_t kExpectedLaunchFnRva = 0x029DE990ull;
constexpr uintptr_t kPreInitLaunchStubRva = 0x00004810ull;

constexpr uintptr_t kPinRva = 0x05171EC0ull;
constexpr uintptr_t kUnpinRva = 0x05171EF0ull;
constexpr uintptr_t kTempRootRemoveRva = 0x002A5C20ull;
constexpr uintptr_t kCopyRva = 0x014A2400ull;

constexpr uintptr_t kWrapperTypeRva = 0x07EFFE70ull;
constexpr uintptr_t kWrapperVtableRva = 0x063AE580ull;
constexpr uintptr_t kArrayTypeRva = 0x0ABC4750ull;
constexpr uintptr_t kByteTypeRva = 0x0ABC40F0ull;

constexpr uintptr_t kTemporaryRootsRva = 0x0ABC3B80ull;
constexpr uintptr_t kTemporaryRootsEndRva = 0x0ABC3CB0ull;
constexpr uintptr_t kTemporaryRootsStride = 0x30ull;
constexpr size_t kTemporaryRootsCapOff = 0x04;
constexpr size_t kTemporaryRootsSlotsOff = 0x08;

constexpr size_t kTlsStreamingFlagOff = 0x870;
constexpr size_t kTlsRootIndexOff = 0x1458;
constexpr size_t kTlsHeapOff = 0x1470;
constexpr size_t kTlsScriptCtxOff = 0x1478;
constexpr size_t kHeapCollectionsOff = 0x3978;

constexpr uintptr_t kStreamAssignRva = 0x04FEFC40ull;
constexpr uintptr_t kScriptStoreRva = 0x09DD7BC8ull;
constexpr size_t kStoreCategoryOff = 0x08;
constexpr size_t kStoreSlotsOff = 0x38;
constexpr size_t kStoreStrideOff = 0x40;
constexpr size_t kStoreBitmapOff = 0x60;
constexpr size_t kStoreRowsOff = 0x80;
constexpr size_t kStoreRowCapOff = 0x88;
constexpr size_t kStoreBucketsOff = 0x90;
constexpr size_t kStoreBucketCntOff = 0x98;
constexpr size_t kProgramHashOff = 0x10;
constexpr uint32_t kEmptyResourceRef = 0x0FFFFFFFu;
constexpr uint32_t kScriptIndexMask = 0x003FFFFFu;

// Story Flow VM constants (build 1.0.2.1).
constexpr uintptr_t kScriptCallRva = 0x03DE1F10ull;
constexpr uintptr_t kNewObjRva = 0x007CD470ull;
constexpr uintptr_t kYoungSpaceRva = 0x0ABCE178ull;
constexpr uintptr_t kOldSpaceRva = 0x0ABCE1E8ull;
constexpr uint64_t kYoungSpaceSize = 0x200000ull;
constexpr uint64_t kHeaderMask = 0x00FFFFFFFFFFFFFFull;

constexpr uint32_t kLibProgramHash = 0x08D17348u;
constexpr uint32_t kCollectionsHash = 0xB6CB0CEBu;
constexpr uint32_t kStory000Hash = 0x5B5EEFFEu;
constexpr uint32_t kDonorActivityHash = 0x8A6A62BFu;

constexpr uint32_t kRunnerTypeIdx = 15749u;
constexpr uint32_t kStateTypeIdx = 19552u;
constexpr uint32_t kProviderTypeIdx = 14843u;
constexpr uint32_t kControllerTypeIdx = 17881u;
constexpr uint32_t kApiTypeIdx = 3830u;
constexpr uint32_t kSetTypeIdx = 8699u;
constexpr uint64_t kSetTypeIdentityHash = 0xCA428A12394DDACCull;

constexpr uint32_t kStartFlowOff = 0x38B381u;
constexpr uint32_t kStopFlowOff = 0x38B3B8u;
constexpr uint32_t kIsRunningOff = 0x38B3EDu;
constexpr uint32_t kJumpOff = 0x7BC90Eu;
constexpr uint32_t kComparerOff = 0x3426Cu;
constexpr uint32_t kSetAddOff = 0x1EFC10u;

constexpr uint32_t kStoryProgramHash = 0x17CA1D94u;
constexpr uint32_t kStoryModesHash = 0x0E8E47D1u;
constexpr uint32_t kStoreTypeIdx = 3869u;

constexpr size_t kCtlApiOff = 8;
constexpr size_t kCtlRunnerOff = 16;
constexpr size_t kCtlStoreOff = 32;
constexpr size_t kCtlBusyOff = 56;
constexpr uint8_t kVmThreadDone = 2;

// Native hashes (build 1.0.2.1).
constexpr uint64_t kNativeTerminateThread = 0xBF15E5AD7812AD51ull;
constexpr uint64_t kNativeRequestThreadExit = 0xA8529B93821B9BCEull;
constexpr uint64_t kNativeGetIdOfThisThread = 0x9410969FAAADA3CBull;
constexpr uint64_t kNativeSubmitMissionOption = 0xE220C2324E227F3Cull;
constexpr uint64_t kNativeIsSaveBusy = 0xF5B05E48C919637Eull;
constexpr uint64_t kNativeEnableMission = 0x480014E54CD33903ull;
constexpr uint64_t kNativeClearMissionFlag = 0xC663AE0D5D968A80ull;
constexpr uint64_t kNativeGetLocationBlipCoords = 0x47BC079321F54746ull;
constexpr uint64_t kNativeDoAutoSave = 0x25B9A814D864F969ull;
constexpr uint32_t kMissionOptionEventTypeId = 0xD0BD8EBCu;
constexpr uint32_t kIntroCreditsHash = 0xF024C932u;

struct LaunchArgs {
  uint32_t kind = 0;
  uint32_t pad04 = 0;
  uint64_t context = 0;
  uintptr_t* payload = nullptr;
  uint64_t count = 0;
};

using LaunchByHashFn = uint32_t (*)(uint32_t script_hash, LaunchArgs* args);
using PinFn = int32_t (*)(uintptr_t obj);
using UnpinFn = void (*)(int32_t idx);
using TempRootRemoveFn = void (*)(uintptr_t table, int32_t idx);
using CopyFn = void (*)(uintptr_t dst, const uint8_t* src, size_t len);
using AssignRefFn = void (*)(uint32_t* ref, uint32_t resource, uint16_t flags);

struct VmFnRef {
  uint32_t offset = 0;
  uint32_t pad = 0;
  uint64_t program = 0;
};
using ScriptCallFn = void (*)(void* thread, VmFnRef* fn, uint32_t argc, const uint64_t* args,
                              uint64_t* ret, uint32_t retc);
using NewObjFn = void (*)(uint64_t* out, uint64_t type_rec);

struct PinRecord {
  int32_t idx = -1;
  uintptr_t table = 0;
  uintptr_t obj = 0;
};

struct OutfitSnapshot {
  bool valid = false;
  uint64_t model = 0;
  int look_index = -1;
  std::vector<DressPiece> pieces;
  bool applied_once = false;
  bool verified = false;
  uint64_t settle_since_ms = 0;
  uint64_t applied_at_ms = 0;
};

struct PendingLaunch {
  bool requested = false;
  MissionEntry entry;
  int checkpoint_index = 0;
  uint32_t checkpoint_hash = 0;
  bool keep_outfits = false;
  bool force_flow_jump = false;
};

// --- Guarded SEH POD memory helpers (never hold C++ unwindables inside __try) ------------------

// Never by VirtualQuery: it goes over the whole of a region to say how long it is, and the game's heaps are gigabytes long. Going
// through the game's script threads with it on every tick took a crowded place down to 2 frames a second (seen 2026-12-31).
bool MemReadable(uintptr_t addr, size_t size) {
  return addr >= 0x10000ull && size != 0 && kinhook::memory::IsReadableAddress(addr, size);
}

// With VirtualQuery, so for what is written once and not on every tick.
bool MemWritable(uintptr_t addr, size_t size) {
  if (addr < 0x10000ull || size == 0 || addr + size < addr) return false;
  MEMORY_BASIC_INFORMATION mbi{};
  for (uintptr_t p = addr & ~0xFFFull; p < addr + size;) {
    if (VirtualQuery(reinterpret_cast<const void*>(p), &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const DWORD prot = mbi.Protect & 0xFFu;
    if (prot != PAGE_READWRITE && prot != PAGE_WRITECOPY &&
        prot != PAGE_EXECUTE_READWRITE && prot != PAGE_EXECUTE_WRITECOPY) {
      return false;
    }
    const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (end <= p) return false;
    p = end;
  }
  return true;
}

bool SehRead(uintptr_t addr, void* out, size_t size) {
  return out && addr >= 0x10000ull && size != 0 && kinhook::memory::ReadSafe(addr, out, size);
}

bool SehWrite(uintptr_t addr, const void* src, size_t size) {
  if (!src || !MemWritable(addr, size)) return false;
  __try {
    std::memcpy(reinterpret_cast<void*>(addr), src, size);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

template <typename T>
T ReadAt(uintptr_t addr) {
  T v{};
  SehRead(addr, &v, sizeof(T));
  return v;
}

bool CodeMatches(uintptr_t addr, const uint8_t* sig, size_t len) {
  uint8_t buf[32]{};
  if (len > sizeof(buf) || !SehRead(addr, buf, len)) return false;
  return std::memcmp(buf, sig, len) == 0;
}

bool RewriteWrapperGuarded(uintptr_t base, uintptr_t wrapper, const uint8_t* bytes, size_t len) {
  __try {
    std::memset(reinterpret_cast<void*>(wrapper + 0x10), 0, 0x20);
    reinterpret_cast<CopyFn>(base + kCopyRva)(wrapper + 0x10, bytes, len);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool AssignScriptRefGuarded(uintptr_t base, uintptr_t tls, uint32_t* ref, uint32_t resource, uint16_t flags) {
  __try {
    auto* flag = reinterpret_cast<uint8_t*>(tls + kTlsStreamingFlagOff);
    const uint8_t prev = *flag;
    *flag = 1;
    reinterpret_cast<AssignRefFn>(base + kStreamAssignRva)(ref, resource, flags);
    *flag = prev;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

uint32_t VmCallGuarded(uintptr_t script_call_addr, uint64_t thread, VmFnRef* fn, uint32_t argc,
                       const uint64_t* args, uint64_t* ret, uint32_t retc, bool* vm_faulted) {
  uint64_t fallback[4] = {};
  volatile bool saved = false;
  volatile uint8_t prev_state = 0;
  __try {
    auto* state = reinterpret_cast<uint8_t*>(thread + 0x10);
    prev_state = *state;
    saved = true;
    *state = 1;
    reinterpret_cast<ScriptCallFn>(script_call_addr)(reinterpret_cast<void*>(thread), fn, argc, args,
                                                     ret ? ret : fallback, ret ? retc : 0);
    const uint8_t done = *state;
    *state = prev_state;
    if (done == kVmThreadDone) return 0;
    *vm_faulted = true;
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    const DWORD code = GetExceptionCode();
    if (saved) {
      uint8_t restore = prev_state;
      SehWrite(thread + 0x10, &restore, 1);
      *vm_faulted = true;
    }
    return code ? static_cast<uint32_t>(code) : 2u;
  }
}

uint64_t NewObjGuarded(uintptr_t newobj_addr, uint64_t type_rec, bool* vm_faulted) {
  uint64_t out = 0;
  __try {
    reinterpret_cast<NewObjFn>(newobj_addr)(&out, type_rec);
    return out;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    *vm_faulted = true;
    return 0;
  }
}

// --- Global state ------------------------------------------------------------------------------

std::mutex g_mutex;
PendingLaunch g_pending;
bool g_stop_requested = false;
bool g_autosave_requested = false;
bool g_skip_intro_requested = false;
uint32_t g_jump_cp_requested = 0;
State g_pub_state;

SRWLOCK g_hook_lock = SRWLOCK_INIT;
std::atomic<bool> g_leaving{false};
std::atomic<bool> g_launch_hook_on{false};
std::atomic<int> g_launch_in_flight{0};
uintptr_t g_base = 0;
LaunchByHashFn g_orig_launch = nullptr;

std::atomic<int> g_tls_slot{-1};
std::atomic<uint32_t> g_session_service_id{0};
std::atomic<uint32_t> g_last_hub_donor{0};
std::atomic<uint32_t> g_redirected_donor{0};
std::atomic<bool> g_vm_suspect{false};

// Armed checkpoint splice + donor hijack state (under g_hook_lock).
struct ArmedSplice {
  bool active = false;
  uint32_t script_hash = 0;
  uint32_t checkpoint_hash = 0;
};
struct DonorHijack {
  bool active = false;
  uint32_t from_hash = 0;
  uint32_t to_hash = 0;
  uint32_t tid = 0;
  bool done = false;
  bool rolled_back = false;
};
struct KillVeto {
  uint32_t tid = 0;
  uint32_t script = 0;
  uint32_t vetoed_terminate = 0;
  uint32_t vetoed_exit = 0;
  PinRecord pin;
};

ArmedSplice g_armed;
DonorHijack g_hijack;
KillVeto g_veto;

// Removable KinHook inline hooks for Kill Veto on TERMINATE_THREAD and _REQUEST_THREAD_EXIT.
kinhook::hooks::InlineHook g_term_hook;
kinhook::hooks::InlineHook g_exit_hook;
uintptr_t g_term_target = 0;
uintptr_t g_exit_target = 0;
natives::Handler g_this_thread_handler = nullptr;
std::atomic<bool> g_veto_on{false};
std::atomic<int> g_veto_inside{0};

// Script-thread-only active launch machine state.
struct ActiveCtx {
  Phase phase = Phase::Idle;
  MissionEntry entry;
  uint32_t checkpoint_hash = 0;
  bool keep_outfits = false;
  bool force_flow_jump = false;
  uint32_t stream_index = kScriptIndexMask;
  uint32_t stream_ref = kEmptyResourceRef;
  uint32_t launched_tid = 0;
  uint64_t phase_start_ms = 0;
  uint64_t gone_since_ms = 0;
  uint64_t flow_ctl = 0;
  uint64_t flow_prog = 0;
  uint64_t flow_ctx_before = 0;
  int trigger_step = 0;   // 0 = resolve blip & stage outside, 1 = wait 1.5s, 2 = step into trigger
  float live_trigger[4] = {};
  bool has_live_trigger = false;
  OutfitSnapshot outfit;
  std::string backup_dir;
  std::string detail;
};
struct FlowJumpAsync {
  bool pending = false;
  bool done = false;
  bool ok = false;
  uint64_t serial = 0;
  uint64_t ctl = 0;
  uint64_t prog = 0;
  uint64_t ctx_before = 0;
  std::string why;
};

std::mutex g_flow_vm_mutex;
FlowJumpAsync g_flow_vm;
uint64_t g_flow_vm_serial = 0;

ActiveCtx g_ctx;

const char* PhaseLabel(Phase p) {
  switch (p) {
    case Phase::Idle: return "idle";
    case Phase::Streaming: return "streaming";
    case Phase::Redirecting: return "redirecting";
    case Phase::FlowJumping: return "flow_jumping";
    case Phase::ApproachingTrigger: return "approaching_trigger";
    case Phase::RetryingCheckpoint: return "retrying_checkpoint";
    case Phase::Running: return "running";
    case Phase::Failed: return "failed";
  }
  return "idle";
}

// --- Game TLS & GC temporary-root helpers ------------------------------------------------------

uintptr_t TlsBlockAt(int slot) {
  const uintptr_t array = static_cast<uintptr_t>(__readgsqword(0x58));
  const uintptr_t entry = array + static_cast<uintptr_t>(slot) * sizeof(uintptr_t);
  return MemReadable(entry, sizeof(uintptr_t)) ? ReadAt<uintptr_t>(entry) : 0;
}

bool IsGameTlsBlock(uintptr_t base, uintptr_t blk) {
  constexpr int32_t kTableCount =
      static_cast<int32_t>((kTemporaryRootsEndRva - kTemporaryRootsRva) / kTemporaryRootsStride);
  if (!base || !blk || !MemReadable(blk + kTlsRootIndexOff, 0x28)) return false;
  const int32_t idx = ReadAt<int32_t>(blk + kTlsRootIndexOff);
  if (idx < 0 || idx >= kTableCount) return false;
  const uintptr_t ctx = ReadAt<uintptr_t>(blk + kTlsScriptCtxOff);
  if (!ctx || !MemReadable(ctx, sizeof(uintptr_t))) return false;
  const uintptr_t vt = ReadAt<uintptr_t>(ctx);
  if (vt <= base || vt - base >= kTemporaryRootsEndRva) return false;
  if (!MemReadable(vt + 0x20, sizeof(uintptr_t))) return false;
  const uintptr_t fn = ReadAt<uintptr_t>(vt + 0x20);
  return fn > base && fn - base < kTemporaryRootsEndRva;
}

uintptr_t GameTls(uintptr_t base) {
  int slot = g_tls_slot.load(std::memory_order_acquire);
  if (slot < 0) {
    for (int k = 0; k < 128 && slot < 0; ++k) {
      if (IsGameTlsBlock(base, TlsBlockAt(k))) slot = k;
    }
    if (slot < 0) return 0;
    g_tls_slot.store(slot, std::memory_order_release);
  }
  return TlsBlockAt(slot);
}

uintptr_t RootTable(uintptr_t base) {
  const uintptr_t tls = GameTls(base);
  if (!tls || !MemReadable(tls + kTlsRootIndexOff, sizeof(int32_t))) return 0;
  const int32_t idx = ReadAt<int32_t>(tls + kTlsRootIndexOff);
  constexpr int32_t kTableCount =
      static_cast<int32_t>((kTemporaryRootsEndRva - kTemporaryRootsRva) / kTemporaryRootsStride);
  if (idx < 0 || idx >= kTableCount) return 0;
  return base + kTemporaryRootsRva + static_cast<uintptr_t>(idx) * kTemporaryRootsStride;
}

uintptr_t PinnedObjectIn(uintptr_t table, int32_t pin_idx) {
  if (!table || pin_idx < 0) return 0;
  const int32_t cap = ReadAt<int32_t>(table + kTemporaryRootsCapOff);
  if (pin_idx >= cap) return 0;
  const uintptr_t slots = ReadAt<uintptr_t>(table + kTemporaryRootsSlotsOff);
  return slots ? ReadAt<uintptr_t>(slots + sizeof(uintptr_t) * static_cast<uintptr_t>(pin_idx)) : 0;
}

void ReleasePin(uintptr_t base, PinRecord* pin) {
  if (!pin || pin->idx < 0) return;
  if (base && pin->table && PinnedObjectIn(pin->table, pin->idx) == pin->obj) {
    static const uint8_t kSig[] = {0x41, 0x56, 0x56, 0x57};
    (void)kSig;
    if (MemReadable(base + kTempRootRemoveRva, 4)) {
      reinterpret_cast<TempRootRemoveFn>(base + kTempRootRemoveRva)(pin->table, pin->idx);
    }
  }
  *pin = PinRecord{};
}

// --- GC byte-array wrapper read / splice -------------------------------------------------------

bool ReadWrapperBytes(uintptr_t base, uintptr_t wrapper, std::vector<uint8_t>* out, uintptr_t* out_array = nullptr) {
  out->clear();
  if (!MemReadable(wrapper, 0x28)) return false;
  if (ReadAt<uintptr_t>(wrapper) != base + kWrapperTypeRva ||
      ReadAt<uintptr_t>(wrapper + 8) != base + kWrapperVtableRva) {
    return false;
  }
  const uintptr_t arr = ReadAt<uintptr_t>(wrapper + 0x20);
  if (!MemReadable(arr, 0x28)) return false;
  if (ReadAt<uintptr_t>(arr) != base + kArrayTypeRva || ReadAt<uintptr_t>(arr + 0x20) != base + kByteTypeRva) {
    return false;
  }
  const uint32_t count = ReadAt<uint32_t>(arr + 8);
  const uint32_t cap = ReadAt<uint32_t>(arr + 12);
  if (count > 16384u || count > cap) return false;
  if (count > 0 && !MemReadable(arr + 0x28, count)) return false;
  out->resize(count);
  if (count > 0 && !SehRead(arr + 0x28, out->data(), count)) {
    out->clear();
    return false;
  }
  if (out_array) *out_array = arr;
  return true;
}

bool InjectEnvelope(uintptr_t base, LaunchArgs* args, uintptr_t wrapper, uintptr_t arr,
                    const std::vector<uint8_t>& orig_bytes, const std::vector<uint8_t>& modified,
                    bool keep_pin, PinRecord* kept, std::string* why) {
  *kept = PinRecord{};
  std::vector<uint8_t> cur;
  uintptr_t cur_arr = 0;
  if (!args || !args->payload || !ReadWrapperBytes(base, wrapper, &cur, &cur_arr) || cur_arr != arr ||
      cur != orig_bytes) {
    if (why) *why = "wrapper changed before splice";
    return false;
  }

  // Same-length update: overwrite array payload directly in place.
  if (modified.size() == orig_bytes.size()) {
    PinRecord pin;
    if (keep_pin) {
      pin.table = RootTable(base);
      if (!pin.table) {
        if (why) *why = "no temporary-root table to pin args";
        return false;
      }
      pin.idx = reinterpret_cast<PinFn>(base + kPinRva)(wrapper);
      pin.obj = wrapper;
      if (pin.idx < 0) {
        if (why) *why = "failed to pin wrapper";
        return false;
      }
    }
    const uintptr_t data_addr = arr + 0x28;
    bool ok = SehWrite(data_addr, modified.data(), modified.size());
    std::vector<uint8_t> verify;
    ok = ok && ReadWrapperBytes(base, wrapper, &verify) && verify == modified;
    if (!ok) {
      SehWrite(data_addr, orig_bytes.data(), orig_bytes.size());
      if (pin.idx >= 0) reinterpret_cast<UnpinFn>(base + kUnpinRva)(pin.idx);
      if (why) *why = "in-place write verification failed";
      return false;
    }
    *kept = pin;
    return true;
  }

  // Different length: pin wrapper, ask engine copy routine to allocate new managed array.
  const uintptr_t table = RootTable(base);
  if (!table) {
    if (why) *why = "no temporary-root table on launch thread";
    return false;
  }
  const int32_t pin_idx = reinterpret_cast<PinFn>(base + kPinRva)(wrapper);
  if (pin_idx < 0) {
    if (why) *why = "pin call failed";
    return false;
  }
  bool ok = false;
  uintptr_t pinned = PinnedObjectIn(table, pin_idx);
  std::vector<uint8_t> check;
  if (!pinned || !ReadWrapperBytes(base, pinned, &check) || check != orig_bytes) {
    if (why) *why = "pinned wrapper mismatch";
  } else {
    RewriteWrapperGuarded(base, pinned, modified.data(), modified.size());
    pinned = PinnedObjectIn(table, pin_idx);
    ok = pinned != 0 && ReadWrapperBytes(base, pinned, &check) && check == modified;
    if (ok) {
      args->payload[0] = pinned;
    } else if (pinned) {
      RewriteWrapperGuarded(base, pinned, orig_bytes.data(), orig_bytes.size());
      if (why) *why = "resized wrapper verification failed (restored)";
    } else {
      if (why) *why = "pinned wrapper moved/lost";
    }
  }
  if (ok && keep_pin) {
    *kept = PinRecord{pin_idx, table, pinned};
  } else {
    reinterpret_cast<UnpinFn>(base + kUnpinRva)(pin_idx);
  }
  return ok;
}

// --- ScriptStore & scrThread inspection --------------------------------------------------------

// The game's script threads that are alive, in its own order.
struct LiveThread {
  uint32_t hash = 0;
  uint32_t id = 0;
};
std::vector<LiveThread> LiveThreads(uintptr_t base) {
  std::vector<LiveThread> live;
  if (!base) return live;
  const uintptr_t table = ReadAt<uintptr_t>(base + kThreadTableRva);
  const uint16_t count = ReadAt<uint16_t>(base + kThreadCountRva);
  if (!table || count == 0 || count > kMaxThreads) return live;
  std::vector<uintptr_t> threads(count);
  if (!SehRead(table, threads.data(), threads.size() * sizeof(uintptr_t))) return live;
  live.reserve(count);
  for (const uintptr_t th : threads) {
    if (!th) continue;
    LiveThread one;
    one.hash = ReadAt<uint32_t>(th + kThreadHashOff);
    if (one.hash == 0) continue;
    const uint8_t st = ReadAt<uint8_t>(th + kThreadStateOff);
    if (st >= 4 && st <= 7) continue;  // dead / terminated
    one.id = ReadAt<uint32_t>(th + kThreadIdOff);
    if (one.id != 0) live.push_back(one);
  }
  return live;
}

uint32_t ThreadOf(const std::vector<LiveThread>& live, uint32_t script_hash) {
  for (const LiveThread& one : live) {
    if (one.hash == script_hash) return one.id;
  }
  return 0;
}

uint32_t FindActiveThreadId(uintptr_t base, uint32_t script_hash) {
  return script_hash ? ThreadOf(LiveThreads(base), script_hash) : 0;
}

uint32_t ScriptResourceIndex(uintptr_t base, uint32_t script_hash) {
  if (!base || !script_hash) return kScriptIndexMask;
  const uintptr_t store = base + kScriptStoreRva;
  const uintptr_t rows = ReadAt<uintptr_t>(store + kStoreRowsOff);
  const uint32_t cap = ReadAt<uint32_t>(store + kStoreRowCapOff);
  const uintptr_t buckets = ReadAt<uintptr_t>(store + kStoreBucketsOff);
  const uint32_t bcnt = ReadAt<uint32_t>(store + kStoreBucketCntOff);
  if (!rows || !buckets || cap == 0 || bcnt == 0 || bcnt > 65536u) return kScriptIndexMask;
  uint32_t cur = ReadAt<uint32_t>(buckets + static_cast<uintptr_t>(script_hash % bcnt) * 4u);
  for (int guard = 0; cur < cap && guard < 128; ++guard) {
    uint32_t entry[3]{};
    if (!SehRead(rows + static_cast<uintptr_t>(cur) * 12u, entry, sizeof(entry))) break;
    if (entry[0] == script_hash) return entry[1] & kScriptIndexMask;
    if (entry[2] == 0xFFFFFFFFu || entry[2] == cur) break;
    cur = entry[2];
  }
  return kScriptIndexMask;
}

uintptr_t LoadedScriptProgram(uintptr_t base, uint32_t index, uint32_t expected_hash) {
  if (!base || index >= kScriptIndexMask) return 0;
  const uintptr_t store = base + kScriptStoreRva;
  const uintptr_t bitmap = ReadAt<uintptr_t>(store + kStoreBitmapOff);
  const uintptr_t slots = ReadAt<uintptr_t>(store + kStoreSlotsOff);
  const uint32_t stride = ReadAt<uint32_t>(store + kStoreStrideOff);
  if (!bitmap || !slots || stride < 8 || stride > 256) return 0;
  const uint8_t byte = ReadAt<uint8_t>(bitmap + (index >> 3));
  if ((byte & (1u << (index & 7u))) == 0) return 0;
  const uintptr_t prog = ReadAt<uintptr_t>(slots + static_cast<uintptr_t>(index) * stride);
  if (!prog) return 0;
  if (expected_hash && ReadAt<uint32_t>(prog + kProgramHashOff) != expected_hash) return 0;
  return prog;
}

bool AssignScriptRef(uintptr_t base, uint32_t* ref, uint32_t resource, uint16_t flags) {
  static const uint8_t kSig[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x89, 0xD6};
  const uintptr_t tls = GameTls(base);
  if (!tls || !MemWritable(tls + kTlsStreamingFlagOff, 1) || !CodeMatches(base + kStreamAssignRva, kSig, sizeof(kSig))) {
    return false;
  }
  return AssignScriptRefGuarded(base, tls, ref, resource, flags);
}

void ReleaseStreamRef(uintptr_t base) {
  if (g_ctx.stream_ref != kEmptyResourceRef && base) {
    AssignScriptRef(base, &g_ctx.stream_ref, kEmptyResourceRef, 0);
    g_ctx.stream_ref = kEmptyResourceRef;
  }
}

// --- Launch-by-hash atomic pointer hook --------------------------------------------------------

uint32_t OnLaunchByHash(uint32_t script_hash, LaunchArgs* args) {
  g_launch_in_flight.fetch_add(1, std::memory_order_acq_rel);
  const auto done_guard = []() { g_launch_in_flight.fetch_sub(1, std::memory_order_acq_rel); };
  struct Scope {
    decltype(done_guard) fn;
    ~Scope() { fn(); }
  } scope{done_guard};

  const uintptr_t base = g_base;
  if (g_leaving.load(std::memory_order_acquire) || !base) {
    return g_orig_launch ? g_orig_launch(script_hash, args) : 0;
  }

  std::vector<uint8_t> gc_bytes;
  uintptr_t wrapper = 0;
  uintptr_t arr = 0;
  if (args && args->count == 1 && args->payload && MemReadable(reinterpret_cast<uintptr_t>(args->payload), 8)) {
    wrapper = args->payload[0];
    ReadWrapperBytes(base, wrapper, &gc_bytes, &arr);
  }
  std::vector<uint8_t> work_bytes = gc_bytes;
  LaunchEnvelopeInfo env_orig;
  if (!gc_bytes.empty()) ParseLaunchEnvelope(gc_bytes.data(), gc_bytes.size(), &env_orig);
  LaunchEnvelopeInfo env = env_orig;
  if (env.valid && env.has_story_service && env.service_id != 0) {
    g_session_service_id.store(env.service_id, std::memory_order_relaxed);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%u", env.service_id);
    SetEnvironmentVariableA("GTA6D_STORY_SVC_ID", buf);
  }
  // Track relaunchable hub activity scripts (services 0x042879F4, 0x843A7830, 0x8A6A62BF) as fallback donors.
  if (CanCarryAMission(env) && script_hash != 0 && script_hash != kStory000Hash &&
      script_hash != kIntroCreditsHash) {
    g_last_hub_donor.store(script_hash, std::memory_order_relaxed);
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%u", script_hash);
    SetEnvironmentVariableA("GTA6D_HUB_DONOR", buf);
  }
  {
    static std::atomic<uint32_t> s_launch_logs{0};
    if (env.valid && s_launch_logs.fetch_add(1, std::memory_order_relaxed) < 40) {
      log::Line("mission_launcher: launch 0x%08X env(entries=%u rpc=%d trig=%d svc=0x%08X/%u cp=0x%08X)",
                script_hash, env.entry_count, env.has_parent_rpc ? 1 : 0, env.has_trigger_area ? 1 : 0,
                env.service_hash, env.service_id, env.existing_checkpoint);
    }
  }

  // Donor hub activity redirect (0x8A6A62BF -> target mission).
  bool hijacked = false;
  const uint32_t orig_hash = script_hash;
  const uint64_t orig_context = args ? args->context : 0;
  if (env.valid) {
    AcquireSRWLockExclusive(&g_hook_lock);
    if (g_hijack.active && script_hash == g_hijack.from_hash) {
      g_hijack.active = false;
      if (g_armed.active && g_armed.script_hash == g_hijack.to_hash) {
        log::Line("mission_launcher: redirecting hub launch 0x%08X -> 0x%08X", script_hash, g_hijack.to_hash);
        script_hash = g_hijack.to_hash;
        args->context = 0;
        const uint32_t svc_id = g_session_service_id.load(std::memory_order_relaxed);
        if (svc_id != 0) PatchEnvelopeServiceId(&work_bytes, svc_id, kStoryActorServiceHash);
        hijacked = true;
      } else {
        g_hijack.done = true;
      }
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
    if (hijacked) ParseLaunchEnvelope(work_bytes.data(), work_bytes.size(), &env);
  }

  ArmedSplice armed;
  AcquireSRWLockShared(&g_hook_lock);
  armed = g_armed;
  ReleaseSRWLockShared(&g_hook_lock);

  const bool should_splice = armed.active && armed.checkpoint_hash != 0 && env.valid &&
                             armed.script_hash != 0 && script_hash == armed.script_hash;

  PinRecord kept_pin;
  bool injected = false;
  if (should_splice) {
    std::vector<uint8_t> modified;
    std::string mode;
    if (SpliceCheckpointEnvelope(work_bytes.data(), work_bytes.size(), armed.checkpoint_hash, &modified, &mode)) {
      std::string why;
      injected = InjectEnvelope(base, args, wrapper, arr, gc_bytes, modified, hijacked, &kept_pin, &why);
      log::Line("mission_launcher: checkpoint splice (%s) script=0x%08X cp=0x%08X (%zu -> %zu B) ok=%d%s%s",
                mode.c_str(), script_hash, armed.checkpoint_hash, work_bytes.size(), modified.size(),
                injected ? 1 : 0, why.empty() ? "" : ": ", why.c_str());
    } else {
      log::Line("mission_launcher: checkpoint splice refused (%s) script=0x%08X cp=0x%08X",
                mode.c_str(), script_hash, armed.checkpoint_hash);
    }
  }

  // Never launch a redirected mission without a verified checkpoint splice: roll back cleanly to donor.
  if (hijacked && !injected) {
    log::Line("mission_launcher: redirect rollback 0x%08X -> 0x%08X", script_hash, orig_hash);
    script_hash = orig_hash;
    args->context = orig_context;
    hijacked = false;
    AcquireSRWLockExclusive(&g_hook_lock);
    g_hijack.tid = 0;
    g_hijack.done = true;
    g_hijack.rolled_back = true;
    ReleaseSRWLockExclusive(&g_hook_lock);
  }

  const uint32_t tid = g_orig_launch ? g_orig_launch(script_hash, args) : 0;

  if (hijacked) {
    PinRecord stale_pin;
    AcquireSRWLockExclusive(&g_hook_lock);
    g_hijack.tid = tid;
    g_hijack.done = true;
    stale_pin = g_veto.pin;
    g_veto = KillVeto{};
    if (tid != 0 && g_veto_on.load(std::memory_order_acquire)) {
      g_veto.tid = tid;
      g_veto.script = script_hash;
      g_veto.pin = kept_pin;
      kept_pin = PinRecord{};
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
    ReleasePin(base, &stale_pin);
    if (kept_pin.idx >= 0) ReleasePin(base, &kept_pin);
    log::Line("mission_launcher: redirected 0x%08X started tid=%u (spliced=%d)", script_hash, tid, injected ? 1 : 0);
    if (tid != 0 && orig_hash != 0) {
      g_redirected_donor.store(orig_hash, std::memory_order_relaxed);
      char buf[32]{};
      std::snprintf(buf, sizeof(buf), "%u", orig_hash);
      SetEnvironmentVariableA("GTA6D_REDIRECTED_DONOR", buf);
    }
  }

  if (injected && tid != 0) {
    AcquireSRWLockExclusive(&g_hook_lock);
    if (g_armed.active && g_armed.script_hash == armed.script_hash &&
        g_armed.checkpoint_hash == armed.checkpoint_hash) {
      g_armed.active = false;
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
  }

  return tid;
}

bool EnsureLaunchHook(uintptr_t base) {
  if (g_launch_hook_on.load(std::memory_order_acquire)) return true;
  if (!base || g_leaving.load(std::memory_order_acquire)) return false;
  const uintptr_t slot_addr = base + kLaunchByHashPtrRva;
  if (!MemWritable(slot_addr, sizeof(uintptr_t))) return false;
  const uintptr_t current = ReadAt<uintptr_t>(slot_addr);
  if (current == reinterpret_cast<uintptr_t>(&OnLaunchByHash)) {
    g_launch_hook_on.store(true, std::memory_order_release);
    return true;
  }
  if (current == 0 || current == base + kPreInitLaunchStubRva) return false;
  if (current != base + kExpectedLaunchFnRva) {
    static bool logged = false;
    if (!logged) {
      logged = true;
      log::Line("mission_launcher: launch slot 0x%llX holds 0x%llX (expected 0x%llX)",
                static_cast<unsigned long long>(kLaunchByHashPtrRva),
                static_cast<unsigned long long>(current),
                static_cast<unsigned long long>(base + kExpectedLaunchFnRva));
    }
    return false;
  }
  g_base = base;
  g_orig_launch = reinterpret_cast<LaunchByHashFn>(current);
  const LONG64 prev = InterlockedCompareExchange64(
      reinterpret_cast<volatile LONG64*>(slot_addr),
      static_cast<LONG64>(reinterpret_cast<uintptr_t>(&OnLaunchByHash)),
      static_cast<LONG64>(current));
  if (prev != static_cast<LONG64>(current)) return false;
  g_launch_hook_on.store(true, std::memory_order_release);
  log::Line("mission_launcher: launch-by-hash interceptor armed at game+0x%llX",
            static_cast<unsigned long long>(kLaunchByHashPtrRva));
  return true;
}

// --- Removable KinHook Kill Veto hooks ---------------------------------------------------------

int32_t CallerThreadId() {
  if (!g_this_thread_handler) return 0;
  uint64_t ret[4] = {};
  natives::Context ctx{nullptr, ret, 0, 1};
  g_this_thread_handler(&ctx);
  return static_cast<int32_t>(ret[0]);
}

bool ShouldVetoThreadKill(uint32_t victim_tid, bool is_exit_request) {
  if (!victim_tid || g_leaving.load(std::memory_order_acquire)) return false;
  bool match = false;
  AcquireSRWLockShared(&g_hook_lock);
  match = (g_veto.tid != 0 && g_veto.tid == victim_tid);
  ReleaseSRWLockShared(&g_hook_lock);
  if (!match) return false;
  const uint32_t caller = static_cast<uint32_t>(CallerThreadId());
  if (caller == victim_tid) return false;  // allow mission to stop itself
  AcquireSRWLockExclusive(&g_hook_lock);
  if (g_veto.tid == victim_tid) {
    if (is_exit_request) ++g_veto.vetoed_exit;
    else ++g_veto.vetoed_terminate;
  }
  ReleaseSRWLockExclusive(&g_hook_lock);
  return true;
}

void OnTerminateThread(natives::Context* ctx) {
  g_veto_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_term_hook.Rundown().TryEnter();
  if (!admitted) {
    g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
    reinterpret_cast<natives::Handler>(g_term_target)(ctx);
    return;
  }
  const auto orig = g_term_hook.Original<natives::Handler>();
  if (ctx && ctx->argc >= 1 && ctx->args) {
    const uint32_t victim = static_cast<uint32_t>(ctx->args[0]);
    if (ShouldVetoThreadKill(victim, false)) {
      g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
      return;
    }
  }
  orig(ctx);
  g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
}

void OnRequestThreadExit(natives::Context* ctx) {
  g_veto_inside.fetch_add(1, std::memory_order_acq_rel);
  const auto admitted = g_exit_hook.Rundown().TryEnter();
  if (!admitted) {
    g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
    reinterpret_cast<natives::Handler>(g_exit_target)(ctx);
    return;
  }
  const auto orig = g_exit_hook.Original<natives::Handler>();
  if (ctx && ctx->argc >= 1 && ctx->args) {
    const uint32_t victim = static_cast<uint32_t>(ctx->args[0]);
    if (ShouldVetoThreadKill(victim, true)) {
      g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
      return;
    }
  }
  orig(ctx);
  g_veto_inside.fetch_sub(1, std::memory_order_acq_rel);
}

bool EnsureKillVeto() {
  if (g_veto_on.load(std::memory_order_acquire)) return true;
  if (g_leaving.load(std::memory_order_acquire)) return false;
  const uintptr_t term = natives::HandlerOf(kNativeTerminateThread);
  const uintptr_t exit = natives::HandlerOf(kNativeRequestThreadExit);
  const uintptr_t self_tid = natives::HandlerOf(kNativeGetIdOfThisThread);
  if (!term || !exit || !self_tid) return false;
  g_this_thread_handler = reinterpret_cast<natives::Handler>(self_tid);
  g_term_target = term;
  g_exit_target = exit;

  kinhook::hooks::InlineHookConfig tc;
  tc.name = "TERMINATE_THREAD";
  tc.target = term;
  tc.detour = reinterpret_cast<uintptr_t>(&OnTerminateThread);
  tc.preimages.push_back({"TERMINATE_THREAD prologue", term, "56 57 48 83 EC 28 83 79 10 00 48 89 CE"});
  if (!g_term_hook.Install(tc)) return false;
  natives::Rebind(kNativeTerminateThread, g_term_hook.trampoline());

  kinhook::hooks::InlineHookConfig ec;
  ec.name = "_REQUEST_THREAD_EXIT";
  ec.target = exit;
  ec.detour = reinterpret_cast<uintptr_t>(&OnRequestThreadExit);
  ec.preimages.push_back({"_REQUEST_THREAD_EXIT prologue", exit, "56 57 48 83 EC 28 83 79 10 00 48 89 CE"});
  if (!g_exit_hook.Install(ec)) {
    natives::Rebind(kNativeTerminateThread, g_term_target);
    g_term_hook.Remove(2000);
    return false;
  }
  natives::Rebind(kNativeRequestThreadExit, g_exit_hook.trampoline());
  g_veto_on.store(true, std::memory_order_release);
  log::Line("mission_launcher: kill veto armed on TERMINATE_THREAD and _REQUEST_THREAD_EXIT");
  return true;
}

// --- Native mission option submit (1=Retry Checkpoint, 2=Restart, 3=Quit, 4=Skip) --------------

bool SubmitMissionOption(int option_num) {
  alignas(16) static uint64_t s_record[0x88 / 8]{};
  alignas(16) static uint64_t s_type[4]{};
  const uint32_t ev_id = kMissionOptionEventTypeId;
  const uint16_t ev_size = 4;
  std::memcpy(reinterpret_cast<char*>(s_record) + 0x18, &ev_id, sizeof(ev_id));
  std::memcpy(reinterpret_cast<char*>(s_record) + 0x70, &ev_size, sizeof(ev_size));
  s_type[2] = reinterpret_cast<uintptr_t>(s_record);
  alignas(16) uint64_t opt_buf[2] = {static_cast<uint64_t>(option_num), 0};
  alignas(16) uint64_t players[2] = {1, 0};
  const natives::Result r = natives::Call(
      kNativeSubmitMissionOption,
      natives::Args()
          .U(reinterpret_cast<uintptr_t>(opt_buf))
          .U(reinterpret_cast<uintptr_t>(s_type))
          .U(reinterpret_cast<uintptr_t>(players)));
  return r.ok;
}

// --- Save folder automatic safety backup -------------------------------------------------------

std::string BackupSaveFolder() {
  namespace fs = std::filesystem;
  std::vector<fs::path> candidates;
  wchar_t env[MAX_PATH * 2]{};
  if (GetEnvironmentVariableW(L"LARP_DATA_DIR", env, static_cast<DWORD>(std::size(env)))) {
    candidates.push_back(fs::path(env));
  }
  if (GetEnvironmentVariableW(L"LOCALAPPDATA", env, static_cast<DWORD>(std::size(env)))) {
    candidates.push_back(fs::path(env));
  }
  if (GetEnvironmentVariableW(L"APPDATA", env, static_cast<DWORD>(std::size(env)))) {
    candidates.push_back(fs::path(env));
  }
  wchar_t exe[MAX_PATH * 2]{};
  if (GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)))) {
    candidates.push_back(fs::path(exe).parent_path());
  }

  fs::path best_saves;
  fs::file_time_type best_time{};
  std::error_code ec;
  for (const fs::path& root : candidates) {
    // Check direct `<root>\7952987A\saves`, `<root>\data\7952987A\saves`, and one-level subdirs (`<root>\*\data\7952987A\saves`).
    std::vector<fs::path> to_check = {
        root / L"7952987A" / L"saves",
        root / L"data" / L"7952987A" / L"saves",
    };
    for (const auto& entry : fs::directory_iterator(root, ec)) {
      if (entry.is_directory(ec)) {
        to_check.push_back(entry.path() / L"data" / L"7952987A" / L"saves");
        to_check.push_back(entry.path() / L"7952987A" / L"saves");
      }
    }
    ec.clear();
    for (const fs::path& cand : to_check) {
      if (!fs::is_directory(cand, ec)) continue;
      for (const auto& f : fs::recursive_directory_iterator(cand, ec)) {
        if (!f.is_regular_file(ec)) continue;
        // Match either direct SARC* files or files inside Vodka's SARC0015~.../vNNNN/ folders.
        const std::wstring full = f.path().wstring();
        if (full.find(L"SARC") == std::wstring::npos && full.find(L"sarc") == std::wstring::npos) continue;
        const auto t = f.last_write_time(ec);
        if (!ec && (best_saves.empty() || t > best_time)) {
          best_saves = cand;
          best_time = t;
        }
      }
      ec.clear();
    }
  }
  if (best_saves.empty()) return {};

  wchar_t profile[MAX_PATH * 2]{};
  if (!GetEnvironmentVariableW(L"USERPROFILE", profile, static_cast<DWORD>(std::size(profile)))) return {};
  SYSTEMTIME st{};
  GetLocalTime(&st);
  wchar_t stamp[64]{};
  swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  const fs::path dst = fs::path(profile) / L"Documents" / L"GTA6 Director" / L"Save Backups" / stamp;
  fs::create_directories(dst, ec);
  if (ec) return {};
  int copied = 0;
  for (const auto& f : fs::recursive_directory_iterator(best_saves, ec)) {
    if (!f.is_regular_file(ec)) continue;
    const fs::path rel = fs::relative(f.path(), best_saves, ec);
    const fs::path target = ec ? (dst / f.path().filename()) : (dst / rel);
    ec.clear();
    fs::create_directories(target.parent_path(), ec);
    ec.clear();
    fs::copy_file(f.path(), target, fs::copy_options::overwrite_existing, ec);
    if (!ec) ++copied;
    ec.clear();
  }
  if (copied == 0) return {};
  log::Line("mission_launcher: backed up %d save file(s) to %s", copied, dst.u8string().c_str());
  return dst.u8string();
}

// --- Story Flow Jump (FlowController::StopFlow + Jump via VM script_call) ----------------------

uint64_t TypeRecordOf(uintptr_t prog, uint32_t type_idx) {
  if (!prog) return 0;
  const uint64_t types = ReadAt<uint64_t>(prog + 0x30);
  return types ? types + 0x88ull * type_idx : 0;
}

bool ObjIsType(uint64_t obj, uint64_t rec) {
  return obj != 0 && rec != 0 && (ReadAt<uint64_t>(obj) & kHeaderMask) == rec;
}

struct FlowObjects {
  uint64_t vm_thread = 0;
  uint64_t tls = 0;
  uintptr_t lib_prog = 0;
  uintptr_t coll_prog = 0;
  uint64_t runner = 0;
  uint64_t controller = 0;
};

uint32_t FindStoryServiceIdInHeap(uintptr_t base) {
  uint32_t best = g_session_service_id.load(std::memory_order_relaxed);
  if (best != 0) return best;
  std::vector<uint8_t> buf;
  void* walked_alloc = nullptr;
  const uintptr_t space_rvas[2] = {kOldSpaceRva, kYoungSpaceRva};
  uint64_t budget = 1ull << 29;  // 512 MB cap
  constexpr size_t kChunk = 1u << 20;
  for (uintptr_t rva : space_rvas) {
    const uint64_t space = ReadAt<uint64_t>(base + rva);
    MEMORY_BASIC_INFORMATION mbi{};
    if (!space || VirtualQuery(reinterpret_cast<const void*>(space), &mbi, sizeof(mbi)) != sizeof(mbi)) continue;
    if (mbi.AllocationBase == walked_alloc) continue;
    void* alloc = walked_alloc = mbi.AllocationBase;
    for (uintptr_t q = reinterpret_cast<uintptr_t>(alloc);
         budget > 0 && VirtualQuery(reinterpret_cast<const void*>(q), &mbi, sizeof(mbi)) == sizeof(mbi) &&
         mbi.AllocationBase == alloc;
         q += mbi.RegionSize) {
      if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) continue;
      const DWORD prot = mbi.Protect & 0xFFu;
      if (prot != PAGE_READWRITE && prot != PAGE_EXECUTE_READWRITE) continue;
      size_t remain = static_cast<size_t>(std::min<uint64_t>(mbi.RegionSize, budget));
      budget -= remain;
      uintptr_t cur = q;
      while (remain > 0) {
        const size_t step = std::min(remain, kChunk);
        buf.resize(step);
        if (SehRead(cur, buf.data(), step)) {
          best = StoryServiceIn(buf.data(), step, best);
        }
        cur += step;
        remain -= step;
      }
    }
  }
  if (best != 0) {
    g_session_service_id.store(best, std::memory_order_relaxed);
    char sbuf[32]{};
    std::snprintf(sbuf, sizeof(sbuf), "%u", best);
    SetEnvironmentVariableA("GTA6D_STORY_SVC_ID", sbuf);
    log::Line("mission_launcher: recovered story service id %u from script heap", best);
  }
  return best;
}

bool LocateStoryFlow(uintptr_t base, FlowObjects* out, std::string* why) {
  *out = FlowObjects{};
  const uintptr_t tls = GameTls(base);
  if (!tls) {
    if (why) *why = "game TLS block not found";
    return false;
  }
  const uint64_t vm_thread = ReadAt<uint64_t>(tls + kTlsScriptCtxOff);
  if (!vm_thread || !MemReadable(vm_thread + 0x20, 8)) {
    if (why) *why = "script VM thread unavailable";
    return false;
  }
  const uint32_t lib_idx = ScriptResourceIndex(base, kLibProgramHash);
  const uint32_t coll_idx = ScriptResourceIndex(base, kCollectionsHash);
  const uintptr_t lib_prog = LoadedScriptProgram(base, lib_idx, kLibProgramHash);
  const uintptr_t coll_prog = LoadedScriptProgram(base, coll_idx, kCollectionsHash);
  if (!lib_prog || !coll_prog) {
    if (why) *why = "story runtime programs not resident";
    return false;
  }

  const uint64_t rec_runner = TypeRecordOf(lib_prog, kRunnerTypeIdx);
  const uint64_t rec_state = TypeRecordOf(lib_prog, kStateTypeIdx);
  const uint64_t rec_prov = TypeRecordOf(lib_prog, kProviderTypeIdx);
  const uint64_t rec_ctl = TypeRecordOf(lib_prog, kControllerTypeIdx);
  const uint64_t rec_api = TypeRecordOf(lib_prog, kApiTypeIdx);
  if (!rec_runner || !rec_state || !rec_prov || !rec_ctl || !rec_api) {
    if (why) *why = "flow type records missing";
    return false;
  }

  std::vector<uint64_t> runners;
  std::vector<uint64_t> ctls;
  std::vector<uint64_t> buf;
  void* walked_alloc = nullptr;
  const uintptr_t space_rvas[2] = {kOldSpaceRva, kYoungSpaceRva};
  uint64_t budget = 1ull << 29;  // 512 MB cap

  for (uintptr_t rva : space_rvas) {
    const uint64_t space = ReadAt<uint64_t>(base + rva);
    MEMORY_BASIC_INFORMATION mbi{};
    if (!space || VirtualQuery(reinterpret_cast<const void*>(space), &mbi, sizeof(mbi)) != sizeof(mbi)) continue;
    if (mbi.AllocationBase == walked_alloc) continue;
    void* alloc = walked_alloc = mbi.AllocationBase;
    for (uintptr_t q = reinterpret_cast<uintptr_t>(alloc);
         budget > 0 && VirtualQuery(reinterpret_cast<const void*>(q), &mbi, sizeof(mbi)) == sizeof(mbi) &&
         mbi.AllocationBase == alloc;
         q += mbi.RegionSize) {
      if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) continue;
      const DWORD prot = mbi.Protect & 0xFFu;
      if (prot != PAGE_READWRITE && prot != PAGE_EXECUTE_READWRITE) continue;
      const size_t bytes = static_cast<size_t>(std::min<uint64_t>(mbi.RegionSize, budget));
      budget -= bytes;
      buf.resize(bytes / 8u);
      if (!SehRead(q, buf.data(), buf.size() * 8u)) continue;
      for (size_t i = 0; i < buf.size(); ++i) {
        const uint64_t h = buf[i] & kHeaderMask;
        if (h == rec_runner) {
          const uint64_t obj = q + i * 8u;
          const uint64_t st = ReadAt<uint64_t>(obj + 8);
          if (ObjIsType(st, rec_state) && ObjIsType(ReadAt<uint64_t>(st + 0x10), rec_prov)) {
            runners.push_back(obj);
          }
        } else if (h == rec_ctl) {
          ctls.push_back(q + i * 8u);
        }
      }
    }
  }

  // Pair controller with runner (verify ctl->api == FlowApi, ctl->runner == runner, and ctl->store == 17CA1D94:T3869).
  for (uint64_t ctl : ctls) {
    const uint64_t api = ReadAt<uint64_t>(ctl + kCtlApiOff);
    const uint64_t run = ReadAt<uint64_t>(ctl + kCtlRunnerOff);
    const uint64_t store = ReadAt<uint64_t>(ctl + kCtlStoreOff);
    if (!ObjIsType(api, rec_api)) continue;
    if (std::find(runners.begin(), runners.end(), run) == runners.end()) continue;
    const uint64_t srec = store ? (ReadAt<uint64_t>(store) & kHeaderMask) : 0;
    const uintptr_t sprog = srec ? static_cast<uintptr_t>(ReadAt<uint64_t>(srec + 0x50)) : 0;
    if (!sprog || ReadAt<uint32_t>(sprog + kProgramHashOff) != kStoryProgramHash ||
        srec != TypeRecordOf(sprog, kStoreTypeIdx)) {
      continue;
    }
    out->vm_thread = vm_thread;
    out->tls = tls;
    out->lib_prog = lib_prog;
    out->coll_prog = coll_prog;
    out->runner = run;
    out->controller = ctl;
    return true;
  }
  if (why) *why = "story FlowController not found in script heap";
  return false;
}

bool IsFlowNodeActive(const FlowObjects& f, uint32_t node_id) {
  if (!f.runner || !node_id) return false;
  const uint64_t ctx = ReadAt<uint64_t>(f.runner + 8);
  if (!ctx) return false;
  const uint64_t dict = ReadAt<uint64_t>(ctx + 0x18);  // FlowContext::active
  if (!dict) return false;
  const uint64_t arr = ReadAt<uint64_t>(dict + 0x10);
  const int32_t count = ReadAt<int32_t>(dict + 0x18);
  if (!arr || count <= 0 || count > 100000) return false;
  const uint32_t esz = ReadAt<uint32_t>(arr + 0x10);
  if (esz < 16 || esz > 64) return false;
  std::vector<uint8_t> raw(static_cast<size_t>(count) * esz);
  if (!SehRead(arr + 0x28, raw.data(), raw.size())) return false;
  for (int32_t i = 0; i < count; ++i) {
    int32_t hash_code = -1;
    uint32_t key = 0;
    std::memcpy(&hash_code, raw.data() + static_cast<size_t>(i) * esz, 4);
    if (hash_code < 0) continue;
    std::memcpy(&key, raw.data() + static_cast<size_t>(i) * esz + 8, 4);
    if (key == node_id) return true;
  }
  return false;
}

bool QueryMissionBlipCoords(uint32_t mission_hash, float out_game_xyz[3]) {
  if (!mission_hash) return false;
  const natives::Result r = natives::Call(kNativeGetLocationBlipCoords, natives::Args().U(mission_hash).I(0));
  if (!r.ok) return false;
  const natives::Vec3 v = r.Vector();
  if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
  if (std::fabs(v.x) < 0.01f && std::fabs(v.y) < 0.01f && std::fabs(v.z) < 0.01f) return false;
  out_game_xyz[0] = v.x;
  out_game_xyz[1] = v.y;
  out_game_xyz[2] = v.z;
  return true;
}

bool TriggerStoryFlowJump(uintptr_t base, uint32_t flow_node, uint64_t* ctl_out, uint64_t* prog_out,
                          uint64_t* ctx_before_out, std::string* why) {
  if (g_vm_suspect.load(std::memory_order_acquire)) {
    if (why) *why = "script VM marked suspect after an earlier fault";
    return false;
  }
  // Verify build 1.0.2.1 script_call and newobj prologues before calling.
  static const uint8_t kScriptCallSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                           0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x41, 0x08, 0x48, 0x89, 0xCE};
  static const uint8_t kNewObjSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x5C, 0x24, 0x28};
  const uintptr_t script_call_addr = base + kScriptCallRva;
  const uintptr_t newobj_addr = base + kNewObjRva;
  if (!CodeMatches(script_call_addr, kScriptCallSig, sizeof(kScriptCallSig)) ||
      !CodeMatches(newobj_addr, kNewObjSig, sizeof(kNewObjSig))) {
    if (why) *why = "script VM call / allocator signature mismatch";
    return false;
  }

  FlowObjects f;
  if (!LocateStoryFlow(base, &f, why)) return false;
  if (ReadAt<uint8_t>(f.controller + kCtlBusyOff) != 0) {
    if (why) *why = "story FlowController is already busy";
    return false;
  }

  const uint64_t vm_heap = ReadAt<uint64_t>(f.tls + kTlsHeapOff);
  if (!vm_heap || !MemReadable(vm_heap + kHeapCollectionsOff, 8)) {
    if (why) *why = "VM heap collection counter unavailable";
    return false;
  }
  const uint64_t set_rec = TypeRecordOf(f.coll_prog, kSetTypeIdx);
  if (!set_rec || ReadAt<uint64_t>(set_rec + 0x10) != kSetTypeIdentityHash) {
    if (why) *why = "HashSet<int> type record mismatch";
    return false;
  }

  const auto vm_call = [&](uintptr_t prog, uint32_t offset, const std::vector<uint64_t>& args,
                           uint64_t* ret, uint32_t retc) -> bool {
    VmFnRef fn{offset, 0, prog};
    bool faulted = false;
    const uint32_t rc = VmCallGuarded(script_call_addr, f.vm_thread, &fn, static_cast<uint32_t>(args.size()),
                                      args.empty() ? nullptr : args.data(), ret, retc, &faulted);
    if (faulted) g_vm_suspect.store(true, std::memory_order_release);
    return rc == 0;
  };

  const auto restore_flow = [&](const char* reason) {
    if (why) *why = reason;
    if (!g_vm_suspect.load(std::memory_order_acquire)) {
      vm_call(f.lib_prog, kStartFlowOff, {f.controller}, nullptr, 0);
    }
    return false;
  };

  // Verify current VM thread's root program imports the story modules (required for story statics).
  const uint64_t root_prog = ReadAt<uint64_t>(f.vm_thread + 0x20);
  const uint32_t root_hash = root_prog ? ReadAt<uint32_t>(root_prog + kProgramHashOff) : 0;
  log::Line("mission_launcher: flow jump prep root=0x%08X ctl=0x%llX runner=0x%llX",
            root_hash, static_cast<unsigned long long>(f.controller), static_cast<unsigned long long>(f.runner));

  if (ctx_before_out) *ctx_before_out = ReadAt<uint64_t>(f.runner + 8);

  // 1. StopFlow.
  if (!vm_call(f.lib_prog, kStopFlowOff, {f.controller}, nullptr, 0)) {
    if (why) *why = "FlowController::StopFlow failed";
    return false;
  }
  uint64_t running_flag = 0;
  if (!vm_call(f.lib_prog, kIsRunningOff, {f.controller}, &running_flag, 1) ||
      static_cast<uint8_t>(running_flag) != 0) {
    log::Line("mission_launcher: IsRunning after StopFlow returned 0x%llX (low8=%u)",
              static_cast<unsigned long long>(running_flag), static_cast<unsigned>(running_flag & 0xFFu));
    return restore_flow("flow remained running after StopFlow");
  }

  // 2. Allocate EqualityComparer<int> and HashSet<int> in young space (monitoring GC counter).
  uint64_t cmp = 0;
  if (!vm_call(f.coll_prog, kComparerOff, {}, &cmp, 1) || !cmp) {
    return restore_flow("failed to create EqualityComparer<int>");
  }
  const uint64_t gc0 = ReadAt<uint64_t>(vm_heap + kHeapCollectionsOff);
  const uint64_t cmp_hdr = ReadAt<uint64_t>(cmp) & kHeaderMask;
  const uint64_t young = ReadAt<uint64_t>(base + kYoungSpaceRva);

  bool faulted = false;
  const uint64_t set_obj = NewObjGuarded(newobj_addr, set_rec, &faulted);
  if (faulted) g_vm_suspect.store(true, std::memory_order_release);
  if (!ObjIsType(set_obj, set_rec) || set_obj < young || set_obj - young >= kYoungSpaceSize) {
    return restore_flow("failed to allocate young HashSet<int>");
  }
  if (ReadAt<uint64_t>(vm_heap + kHeapCollectionsOff) != gc0) {
    return restore_flow("GC ran while building jump target set");
  }

  // Initialize HashSet<int> fields matching engine constructor layout.
  const int32_t zero = 0;
  const int32_t minus1 = -1;
  if (!SehWrite(set_obj + 24, &cmp, 8) || !SehWrite(set_obj + 12, &zero, 4) ||
      !SehWrite(set_obj + 8, &zero, 4) || !SehWrite(set_obj + 16, &minus1, 4) ||
      !SehWrite(set_obj + 20, &zero, 4)) {
    return restore_flow("failed to initialize HashSet<int> fields");
  }

  uint64_t added = 0;
  if (!vm_call(f.coll_prog, kSetAddOff, {set_obj, static_cast<uint64_t>(flow_node)}, &added, 1)) {
    return restore_flow("HashSet<int>::Add failed");
  }
  if (ReadAt<uint64_t>(vm_heap + kHeapCollectionsOff) != gc0 || !ObjIsType(set_obj, set_rec) ||
      ReadAt<uint64_t>(set_obj + 24) != cmp || (ReadAt<uint64_t>(cmp) & kHeaderMask) != cmp_hdr) {
    return restore_flow("GC moved target set before Jump");
  }

  // 3. Call FlowController::Jump(ctl, set, flags=30, token=0, restart=1).
  uint64_t task = 0;
  if (!vm_call(f.lib_prog, kJumpOff, {f.controller, set_obj, 30ull, 0ull, 1ull}, &task, 1)) {
    return restore_flow("FlowController::Jump call failed");
  }

  if (ctl_out) *ctl_out = f.controller;
  if (prog_out) *prog_out = f.lib_prog;
  log::Line("mission_launcher: FlowController::Jump(node=0x%08X) started (task=0x%llX, busy=%u)",
            flow_node, static_cast<unsigned long long>(task), ReadAt<uint8_t>(f.controller + kCtlBusyOff));
  return true;
}

// --- Outfit Continuity (snapshot & restore) ----------------------------------------------------

void SnapshotPlayerOutfit(OutfitSnapshot* out) {
  *out = OutfitSnapshot{};
  const natives::Entity player = game::Player();
  if (!player.valid()) return;
  out->model = game::ModelOf(player);
  LookSeen seen;
  out->look_index = looks::Shown(player, &seen);
  std::vector<wardrobe::Worn> worn;
  std::string why;
  if (wardrobe::Read(player, &worn, &why)) {
    out->pieces.reserve(worn.size());
    for (const wardrobe::Worn& w : worn) {
      if (!w.item) continue;
      DressPiece p;
      p.item = w.item;
      p.pack = w.keyed ? static_cast<uint32_t>(w.key_lo >> 32) : kDefaultPack;
      out->pieces.push_back(p);
    }
  }
  out->valid = out->model != 0 && (out->look_index >= 0 || !out->pieces.empty());
  if (out->valid) {
    log::Line("mission_launcher: outfit snapshot captured (model=0x%llX, look=%d, pieces=%zu)",
              static_cast<unsigned long long>(out->model), out->look_index, out->pieces.size());
  }
}

void ApplyOutfitSnapshot(const OutfitSnapshot& snap) {
  const natives::Entity player = game::Player();
  if (!player.valid() || !snap.valid) return;
  if (game::ModelOf(player) != snap.model) return;  // mission switched lead character; don't mismatch models
  std::string err;
  bool changed = false;
  if (snap.look_index >= 0) {
    LookSeen cur_seen;
    const int cur_look = looks::Shown(player, &cur_seen);
    if (cur_look != snap.look_index) {
      looks::Wear(player, snap.look_index, 0, &err);
      changed = true;
    }
  }
  size_t applied = 0;
  if (!snap.pieces.empty()) {
    std::unordered_set<uint32_t> already_items;
    std::vector<wardrobe::Worn> current;
    if (wardrobe::Read(player, &current, &err)) {
      already_items.reserve(current.size());
      for (const wardrobe::Worn& w : current) {
        if (w.item) already_items.insert(w.item);
      }
    }
    for (const DressPiece& piece : snap.pieces) {
      if (already_items.count(piece.item) != 0) continue;
      wardrobe::PieceAsk ask;
      ask.piece = piece;
      ask.catalog = false;
      ask.stacks = ask.raw = true;
      ask.body = true;
      wardrobe::Wear(player, ask, &err);
      ++applied;
      changed = true;
    }
    if (applied > 0) wardrobe::Bake(player, &err);
  }
  log::Line("mission_launcher: outfit check %s (%zu/%zu pieces applied, look=%d)",
            changed ? "updated" : "already matched", applied, snap.pieces.size(), snap.look_index);
}

void TickOutfitRestore(uint64_t now_ms, bool mission_running) {
  if (!g_ctx.keep_outfits || !g_ctx.outfit.valid || g_ctx.outfit.verified) return;
  if (!mission_running) return;
  const picture::Fade fade = picture::Look();
  if (fade.known && (fade.out || fade.loading)) {
    g_ctx.outfit.settle_since_ms = 0;
    return;
  }
  if (g_ctx.outfit.settle_since_ms == 0) {
    g_ctx.outfit.settle_since_ms = now_ms;
    return;
  }
  if (!g_ctx.outfit.applied_once && now_ms - g_ctx.outfit.settle_since_ms >= 1500) {
    ApplyOutfitSnapshot(g_ctx.outfit);
    g_ctx.outfit.applied_once = true;
    g_ctx.outfit.applied_at_ms = now_ms;
  } else if (g_ctx.outfit.applied_once && now_ms - g_ctx.outfit.applied_at_ms >= 2500) {
    // Re-apply once more in case the mission's post-fade setup overwrote clothes.
    ApplyOutfitSnapshot(g_ctx.outfit);
    g_ctx.outfit.verified = true;
  }
}

// --- Active telemetry publishing ---------------------------------------------------------------

std::string ReadActiveSceneString(uintptr_t base) {
  char buf[kActiveCpSceneMax + 1]{};
  if (!base || !SehRead(base + kActiveCpSlotARva + kActiveCpSceneOff, buf, kActiveCpSceneMax)) return {};
  buf[kActiveCpSceneMax] = '\0';
  for (size_t i = 0; i < kActiveCpSceneMax && buf[i]; ++i) {
    const unsigned char c = static_cast<unsigned char>(buf[i]);
    if (c < 0x20 || c > 0x7E) {
      buf[i] = '\0';
      break;
    }
  }
  return std::string(buf);
}

bool IsCoreFreeroamScript(uint32_t h) {
  return h == 0 || h == kStory000Hash || h == kIntroCreditsHash ||
         h == 0x4F929213u || h == 0x074C5C69u || h == 0xC66560E7u;
}

// Finds a safe auto-relaunching freeroam hub activity script to host a Direct Checkpoint Launch.
// Prefers verified hub helpers (0x8A6A62BF, 0xA60D819B, 0x9055121A), then the live hub activity
// observed from service 0x042879F4 in this session (e.g. 0x84386A09, 0xAB797626, 0x9513BB24).
// Never touches core freeroam/world/ambient scripts.
bool FindDonorActivity(uintptr_t base, uint32_t exclude_hash, uint32_t* out_hash, uint32_t* out_tid) {
  if (!base) return false;
  const uint32_t last_hub = g_last_hub_donor.load(std::memory_order_relaxed);
  const uint32_t kDonors[] = {
      kDonorActivityHash, 0xA60D819Bu, 0x9055121Au, last_hub,
      0x84386A09u,        0xAB797626u, 0x9513BB24u,
      0xF13CB4B8u,        0x52C3C328u,
  };
  const std::vector<LiveThread> live = LiveThreads(base);
  for (uint32_t h : kDonors) {
    if (h == 0 || IsCoreFreeroamScript(h) || h == exclude_hash) continue;
    const uint32_t tid = ThreadOf(live, h);
    if (tid != 0) {
      if (out_hash) *out_hash = h;
      if (out_tid) *out_tid = tid;
      return true;
    }
  }
  return false;
}

void PublishState(uintptr_t base) {
  State s;
  s.hook_installed = g_launch_hook_on.load(std::memory_order_acquire);
  s.veto_installed = g_veto_on.load(std::memory_order_acquire);
  uint32_t donor_h = 0;
  s.donor_ready = FindDonorActivity(base, 0, &donor_h, nullptr);
  s.hub_donor = donor_h;
  s.service_id = g_session_service_id.load(std::memory_order_relaxed);
  s.mission_flag = base ? (ReadAt<uint8_t>(base + kMissionFlagRva) != 0) : false;
  s.live_checkpoint = base ? ReadAt<uint32_t>(base + kCheckpointGlobalRva) : 0;
  s.live_scene = ReadActiveSceneString(base);
  s.phase = g_ctx.phase;
  s.phase_name = PhaseLabel(g_ctx.phase);
  s.mission_id = g_ctx.entry.id;
  s.mission_name = g_ctx.entry.name;
  s.target_script = g_ctx.entry.script_hash;
  s.target_checkpoint = g_ctx.checkpoint_hash;
  s.keep_outfits = g_ctx.keep_outfits;
  s.outfit_restored = g_ctx.outfit.applied_once;
  s.backup_dir = g_ctx.backup_dir;
  s.detail = g_ctx.detail;
  if (g_ctx.entry.script_hash && base) {
    const uint32_t tid = FindActiveThreadId(base, g_ctx.entry.script_hash);
    if (tid) {
      s.active_script = g_ctx.entry.script_hash;
      s.active_tid = tid;
    }
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_pub_state = std::move(s);
}

void ArmSplice(uint32_t script_hash, uint32_t checkpoint_hash) {
  AcquireSRWLockExclusive(&g_hook_lock);
  g_armed.active = (script_hash != 0 && checkpoint_hash != 0);
  g_armed.script_hash = script_hash;
  g_armed.checkpoint_hash = checkpoint_hash;
  ReleaseSRWLockExclusive(&g_hook_lock);
}

void DisarmAll(uintptr_t base) {
  PinRecord stale_pin;
  AcquireSRWLockExclusive(&g_hook_lock);
  g_armed = ArmedSplice{};
  g_hijack = DonorHijack{};
  stale_pin = g_veto.pin;
  g_veto = KillVeto{};
  ReleaseSRWLockExclusive(&g_hook_lock);
  ReleasePin(base, &stale_pin);
  ReleaseStreamRef(base);
}

void BeginDirectLaunch(uintptr_t base, uint64_t now_ms) {
  const uint32_t script_hash = g_ctx.entry.script_hash;
  g_ctx.stream_index = ScriptResourceIndex(base, script_hash);
  const uint32_t cat = ReadAt<uint32_t>(base + kScriptStoreRva + kStoreCategoryOff);
  if (g_ctx.stream_index == kScriptIndexMask ||
      static_cast<uint64_t>(cat) + g_ctx.stream_index >= kEmptyResourceRef) {
    g_ctx.phase = Phase::Failed;
    g_ctx.detail = "mission script not found in this game build's script store";
    return;
  }
  if (!LoadedScriptProgram(base, g_ctx.stream_index, script_hash) &&
      !AssignScriptRef(base, &g_ctx.stream_ref, cat + g_ctx.stream_index, 0x28)) {
    g_ctx.phase = Phase::Failed;
    g_ctx.detail = "could not stream mission script program";
    return;
  }
  ArmSplice(script_hash, g_ctx.checkpoint_hash);
  g_ctx.phase = Phase::Streaming;
  g_ctx.phase_start_ms = now_ms;
  g_ctx.detail = "streaming mission script";
  log::Line("mission_launcher: streaming 0x%08X (idx=%u) for checkpoint 0x%08X",
            script_hash, g_ctx.stream_index, g_ctx.checkpoint_hash);
}

// --- Per-frame script tick step ----------------------------------------------------------------

void Step(float) {
  if (g_leaving.load(std::memory_order_acquire)) return;
  const uintptr_t base = game_image::Get().base;
  if (!base) return;
  EnsureLaunchHook(base);

  const uint64_t now_ms = GetTickCount64();

  // Pull external requests (Start / JumpCheckpoint / Stop / AutoSave / SkipIntro) under g_mutex.
  PendingLaunch req;
  bool stop_req = false;
  bool autosave_req = false;
  bool skip_intro_req = false;
  uint32_t jump_cp = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_autosave_requested) {
      autosave_req = true;
      g_autosave_requested = false;
    }
    if (g_skip_intro_requested) {
      skip_intro_req = true;
      g_skip_intro_requested = false;
    }
    if (g_stop_requested) {
      stop_req = true;
      g_stop_requested = false;
      g_pending = PendingLaunch{};
      g_jump_cp_requested = 0;
    } else if (g_pending.requested) {
      if (!free_camera::Get().on) {
        req = g_pending;
        g_pending = PendingLaunch{};
      }
    } else if (g_jump_cp_requested != 0) {
      jump_cp = g_jump_cp_requested;
      g_jump_cp_requested = 0;
    }
  }

  if (skip_intro_req) {
    const uint32_t intro_tid = FindActiveThreadId(base, kIntroCreditsHash);
    if (intro_tid != 0) {
      natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(intro_tid)));
      log::Line("mission_launcher: terminated introcredits tid=%u", intro_tid);
    } else {
      log::Line("mission_launcher: skip_intro requested, introcredits not running");
    }
  }

  if (autosave_req) {
    const natives::Result r = natives::Call(kNativeDoAutoSave, natives::Args().I(0));
    log::Line("mission_launcher: DO_AUTO_SAVE(0) ok=%d ret=%llu",
              r.ok ? 1 : 0, static_cast<unsigned long long>(r.cells[0]));
  }

    // Consume completed VM-thread story flow jump result if one was scheduled.
    {
      FlowJumpAsync res;
      bool consume = false;
      {
        std::lock_guard<std::mutex> lock(g_flow_vm_mutex);
        if (g_flow_vm.done && g_flow_vm.serial == g_flow_vm_serial && g_ctx.phase == Phase::FlowJumping &&
            g_ctx.flow_ctl == 0) {
          res = g_flow_vm;
          g_flow_vm = FlowJumpAsync{};
          consume = true;
        }
      }
      if (consume) {
        if (res.ok) {
          g_ctx.flow_ctl = res.ctl;
          g_ctx.flow_prog = res.prog;
          g_ctx.flow_ctx_before = res.ctx_before;
          g_ctx.phase_start_ms = now_ms;
          g_ctx.detail = "jumping story flow to mission";
        } else {
          g_ctx.phase = Phase::Failed;
          g_ctx.detail = "story flow jump failed: " + res.why;
          log::Line("mission_launcher: %s", g_ctx.detail.c_str());
        }
      }
    }

    if (stop_req) {
    const uint32_t running_tid = g_ctx.entry.script_hash ? FindActiveThreadId(base, g_ctx.entry.script_hash) : 0;
    const bool mflag = ReadAt<uint8_t>(base + kMissionFlagRva) != 0;
    DisarmAll(base);
    if (mflag) {
      SubmitMissionOption(3);  // Quit mission
    } else if (running_tid != 0) {
      // Direct-launched mission runs without mission_flag: terminate its thread directly so its donor slot recovers.
      natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(running_tid)));
      log::Line("mission_launcher: terminated direct-launched mission tid=%u", running_tid);
    }
    g_ctx = ActiveCtx{};
    g_ctx.detail = "stopped";
    PublishState(base);
    return;
  }

  auto BeginDirectRelaunchFromTid = [&](uint32_t old_tid, uint32_t target_script, uint32_t cp_hash) -> bool {
    uint32_t donor_hash = 0, donor_tid = 0;
    const bool live_donor = FindDonorActivity(base, target_script, &donor_hash, &donor_tid);
    if (!live_donor) {
      donor_hash = g_redirected_donor.load(std::memory_order_relaxed);
      if (donor_hash == 0) donor_hash = 0xA60D819Bu;
    }
    if (g_session_service_id.load(std::memory_order_relaxed) == 0 || donor_hash == 0) return false;
    g_ctx.stream_index = ScriptResourceIndex(base, target_script);
    const uint32_t cat = ReadAt<uint32_t>(base + kScriptStoreRva + kStoreCategoryOff);
    if (g_ctx.stream_index == kScriptIndexMask ||
        static_cast<uint64_t>(cat) + g_ctx.stream_index >= kEmptyResourceRef) {
      return false;
    }
    if (!LoadedScriptProgram(base, g_ctx.stream_index, target_script) &&
        !AssignScriptRef(base, &g_ctx.stream_ref, cat + g_ctx.stream_index, 0x28)) {
      return false;
    }
    DisarmAll(base);
    EnsureKillVeto();
    ArmSplice(target_script, cp_hash);
    if (live_donor) {
      if (old_tid != 0 && old_tid != donor_tid) {
        natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(old_tid)));
      }
      g_ctx.phase = Phase::Streaming;
      g_ctx.phase_start_ms = now_ms;
      g_ctx.detail = "re-launching mission at new checkpoint";
      return true;
    }
    // Our previous direct-launched thread occupies donor_hash's hub slot: terminating it triggers the hub
    // manager to relaunch donor_hash immediately, which OnLaunchByHash redirects straight into cp_hash!
    AcquireSRWLockExclusive(&g_hook_lock);
    g_hijack = DonorHijack{true, donor_hash, target_script, 0, false, false};
    ReleaseSRWLockExclusive(&g_hook_lock);
    if (old_tid != 0) {
      natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(old_tid)));
    }
    g_ctx.phase = Phase::Redirecting;
    g_ctx.phase_start_ms = now_ms;
    g_ctx.detail = "re-launching mission at requested checkpoint";
    log::Line("mission_launcher: terminated active tid=%u to relaunch 0x%08X via donor 0x%08X at cp 0x%08X",
              old_tid, target_script, donor_hash, cp_hash);
    return true;
  };

  if (jump_cp != 0) {
    const uint32_t active_tid = g_ctx.entry.script_hash ? FindActiveThreadId(base, g_ctx.entry.script_hash) : 0;
    if (g_ctx.entry.script_hash != 0 && active_tid != 0) {
      g_ctx.checkpoint_hash = jump_cp;
      const bool mflag = ReadAt<uint8_t>(base + kMissionFlagRva) != 0;
      if (mflag) {
        ArmSplice(g_ctx.entry.script_hash, jump_cp);
        SubmitMissionOption(1);  // Retry Checkpoint
        g_ctx.phase = Phase::RetryingCheckpoint;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.detail = "switching to requested checkpoint";
        log::Line("mission_launcher: Retry Checkpoint -> 0x%08X", jump_cp);
      } else if (!BeginDirectRelaunchFromTid(active_tid, g_ctx.entry.script_hash, jump_cp)) {
        ArmSplice(g_ctx.entry.script_hash, jump_cp);
        SubmitMissionOption(1);
        g_ctx.phase = Phase::RetryingCheckpoint;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.detail = "switching to requested checkpoint";
      }
    }
  }

  if (req.requested) {
    // Prepare game state: disable hold_mission so Director does not immediately terminate our mission.
    Settings s = keys::Get();
    if (s.hold_mission) {
      s.hold_mission = false;
      std::string err;
      keys::Set(s, &err);
    }
    script_gate::Hold(req.entry.script_hash, false);
    // Terminate introcredits if currently running, but never script_gate::Hold it (story000 waits on it).
    if (req.entry.script_hash != kIntroCreditsHash) {
      script_gate::Hold(kIntroCreditsHash, false);
      const uint32_t intro_tid = FindActiveThreadId(base, kIntroCreditsHash);
      if (intro_tid != 0) {
        natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(intro_tid)));
      }
    }

    const uint32_t prev_script = g_ctx.entry.script_hash;
    const uint32_t prev_tid = prev_script ? FindActiveThreadId(base, prev_script) : 0;

    DisarmAll(base);
    g_ctx = ActiveCtx{};
    g_ctx.entry = req.entry;
    g_ctx.checkpoint_hash = req.checkpoint_hash;
    g_ctx.keep_outfits = req.keep_outfits;
    g_ctx.force_flow_jump = req.force_flow_jump;
    g_ctx.phase_start_ms = now_ms;

    if (g_ctx.keep_outfits) SnapshotPlayerOutfit(&g_ctx.outfit);

    if (!g_ctx.force_flow_jump && g_ctx.checkpoint_hash != 0 &&
        g_session_service_id.load(std::memory_order_relaxed) == 0) {
      FindStoryServiceIdInHeap(base);
    }

    const uint32_t already_tid = FindActiveThreadId(base, g_ctx.entry.script_hash);
    const bool mflag = ReadAt<uint8_t>(base + kMissionFlagRva) != 0;
    if (already_tid != 0 && g_ctx.checkpoint_hash != 0 && mflag) {
      // Path 3: normal mission is already running with mission_flag=1 -> Retry Checkpoint!
      ArmSplice(g_ctx.entry.script_hash, g_ctx.checkpoint_hash);
      SubmitMissionOption(1);
      g_ctx.launched_tid = already_tid;
      g_ctx.phase = Phase::RetryingCheckpoint;
      g_ctx.detail = "jumping active mission to checkpoint";
      log::Line("mission_launcher: mission 0x%08X already running (tid=%u), retrying at cp 0x%08X",
                g_ctx.entry.script_hash, already_tid, g_ctx.checkpoint_hash);
    } else if (!g_ctx.force_flow_jump && g_ctx.checkpoint_hash != 0 &&
               (already_tid != 0 || (prev_tid != 0 && !mflag)) &&
               BeginDirectRelaunchFromTid(already_tid ? already_tid : prev_tid, g_ctx.entry.script_hash,
                                          g_ctx.checkpoint_hash)) {
      // Path 1b: direct-launched mission already occupying donor slot -> terminate & immediately redirect!
    } else if (!g_ctx.force_flow_jump && g_ctx.checkpoint_hash != 0 &&
               g_session_service_id.load(std::memory_order_relaxed) != 0 &&
               FindDonorActivity(base, g_ctx.entry.script_hash, nullptr, nullptr)) {
      // Path 1: Instant Direct Checkpoint Launch (zero save changes!).
      BeginDirectLaunch(base, now_ms);
    } else if (g_ctx.entry.flow_node != 0) {
      // Check if the mission's flow node is ALREADY active right now — if so, skip the story jump!
      FlowObjects cur_flow;
      std::string flow_err;
      const bool already_active =
          !g_ctx.force_flow_jump && LocateStoryFlow(base, &cur_flow, &flow_err) &&
          IsFlowNodeActive(cur_flow, g_ctx.entry.flow_node);
      if (g_ctx.checkpoint_hash != 0) ArmSplice(g_ctx.entry.script_hash, g_ctx.checkpoint_hash);
      if (already_active) {
        g_ctx.phase = Phase::ApproachingTrigger;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.trigger_step = 0;
        g_ctx.has_live_trigger = g_ctx.entry.has_trigger;
        for (int i = 0; i < 4; ++i) g_ctx.live_trigger[i] = g_ctx.entry.trigger[i];
        g_ctx.detail = "mission already active in story flow, moving to trigger";
        log::Line("mission_launcher: flow node 0x%08X already active -> approaching trigger directly",
                  g_ctx.entry.flow_node);
      } else {
        // Path 2: Story Flow Jump + armed 0x2AF7 checkpoint splicer (runs inside genuine VM thread via PostVm).
        g_ctx.backup_dir = BackupSaveFolder();
        g_ctx.phase = Phase::FlowJumping;
        g_ctx.flow_ctl = 0;
        g_ctx.flow_prog = 0;
        g_ctx.flow_ctx_before = 0;
        g_ctx.detail = "scheduling story flow jump on script VM thread";
        const uint32_t target_node = g_ctx.entry.flow_node;
        uint64_t serial = 0;
        {
          std::lock_guard<std::mutex> lock(g_flow_vm_mutex);
          serial = ++g_flow_vm_serial;
          g_flow_vm = FlowJumpAsync{};
          g_flow_vm.pending = true;
          g_flow_vm.serial = serial;
        }
        script_tick::PostVm([base, target_node, serial] {
          uint64_t ctl = 0, prog = 0, ctx_before = 0;
          std::string why;
          const bool ok = TriggerStoryFlowJump(base, target_node, &ctl, &prog, &ctx_before, &why);
          std::lock_guard<std::mutex> lock(g_flow_vm_mutex);
          if (g_flow_vm.serial == serial) {
            g_flow_vm.pending = false;
            g_flow_vm.done = true;
            g_flow_vm.ok = ok;
            g_flow_vm.ctl = ctl;
            g_flow_vm.prog = prog;
            g_flow_vm.ctx_before = ctx_before;
            g_flow_vm.why = std::move(why);
          }
        });
      }
    } else {
      g_ctx.phase = Phase::Failed;
      g_ctx.detail = "freeroam donor script not active and mission has no story flow node";
    }
  }

  // Advance active launch state machine.
  switch (g_ctx.phase) {
    case Phase::Streaming: {
      if (!LoadedScriptProgram(base, g_ctx.stream_index, g_ctx.entry.script_hash)) {
        if (now_ms - g_ctx.phase_start_ms > 20000) {
          ReleaseStreamRef(base);
          g_ctx.phase = Phase::Failed;
          g_ctx.detail = "timed out streaming mission script";
        }
        break;
      }
      uint32_t donor_hash = 0;
      uint32_t donor_tid = 0;
      if (!FindDonorActivity(base, g_ctx.entry.script_hash, &donor_hash, &donor_tid)) {
        ReleaseStreamRef(base);
        g_ctx.phase = Phase::Failed;
        g_ctx.detail = "freeroam hub donor thread stopped before launch";
        break;
      }
      EnsureKillVeto();
      AcquireSRWLockExclusive(&g_hook_lock);
      g_hijack = DonorHijack{true, donor_hash, g_ctx.entry.script_hash, 0, false, false};
      ReleaseSRWLockExclusive(&g_hook_lock);
      natives::Call(kNativeTerminateThread, natives::Args().I(static_cast<int32_t>(donor_tid)));
      g_ctx.phase = Phase::Redirecting;
      g_ctx.phase_start_ms = now_ms;
      g_ctx.detail = "redirecting hub relaunch to mission checkpoint";
      log::Line("mission_launcher: terminated donor 0x%08X (tid=%u), awaiting relaunch -> 0x%08X",
                donor_hash, donor_tid, g_ctx.entry.script_hash);
      break;
    }

    case Phase::Redirecting: {
      bool done = false, rolled_back = false;
      uint32_t tid = 0;
      const bool timed_out = (now_ms - g_ctx.phase_start_ms > 25000);
      AcquireSRWLockExclusive(&g_hook_lock);
      done = g_hijack.done;
      tid = g_hijack.tid;
      rolled_back = g_hijack.rolled_back;
      if (done || timed_out) g_hijack = DonorHijack{};
      ReleaseSRWLockExclusive(&g_hook_lock);

      if (done && tid != 0) {
        g_ctx.launched_tid = tid;
        g_ctx.phase = Phase::Running;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.detail = "mission running at checkpoint";
      } else if (done || timed_out) {
        ReleaseStreamRef(base);
        g_ctx.phase = Phase::Failed;
        g_ctx.detail = rolled_back ? "checkpoint splice rolled back cleanly"
                       : timed_out ? "timed out waiting for hub relaunch"
                                   : "redirected mission launch returned 0";
      }
      break;
    }

    case Phase::FlowJumping: {
      // Check if mission self-started during the flow jump.
      const uint32_t running_tid = FindActiveThreadId(base, g_ctx.entry.script_hash);
      if (running_tid != 0) {
        g_ctx.launched_tid = running_tid;
        g_ctx.phase = Phase::Running;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.detail = "mission started from story flow jump";
        log::Line("mission_launcher: mission 0x%08X started during flow jump (tid=%u)",
                  g_ctx.entry.script_hash, running_tid);
        break;
      }
      const uint8_t busy = g_ctx.flow_ctl ? ReadAt<uint8_t>(g_ctx.flow_ctl + kCtlBusyOff) : 1;
      if (busy != 0) {
        if (now_ms - g_ctx.phase_start_ms > 180000) {
          g_ctx.phase = Phase::Failed;
          g_ctx.detail = "story flow jump timed out";
        }
        break;
      }
      // Wait 2.5s after FlowController busy clears for freeroam/mission threads to settle.
      if (now_ms - g_ctx.phase_start_ms < 2500) break;

      // Once flow jump lands in freeroam, retry story service ID recovery if it wasn't known before the jump,
      // then prefer Direct Checkpoint Launch so interior missions start cleanly without walking through a door.
      if (g_ctx.checkpoint_hash != 0 &&
          g_session_service_id.load(std::memory_order_relaxed) == 0) {
        FindStoryServiceIdInHeap(base);
      }
      if (g_ctx.checkpoint_hash != 0 &&
          g_session_service_id.load(std::memory_order_relaxed) != 0 &&
          FindDonorActivity(base, g_ctx.entry.script_hash, nullptr, nullptr)) {
        log::Line("mission_launcher: flow jump settled with donor alive -> direct checkpoint launch");
        BeginDirectLaunch(base, now_ms);
        break;
      }
      // Otherwise move player to the mission's live marker / verified trigger point with checkpoint splicer armed.
      g_ctx.phase = Phase::ApproachingTrigger;
      g_ctx.phase_start_ms = now_ms;
      g_ctx.trigger_step = 0;
      g_ctx.has_live_trigger = g_ctx.entry.has_trigger;
      for (int i = 0; i < 4; ++i) g_ctx.live_trigger[i] = g_ctx.entry.trigger[i];
      g_ctx.detail = "moving to mission trigger";
      break;
    }

    case Phase::ApproachingTrigger: {
      const uint32_t running_tid = FindActiveThreadId(base, g_ctx.entry.script_hash);
      if (running_tid != 0) {
        g_ctx.launched_tid = running_tid;
        g_ctx.phase = Phase::Running;
        g_ctx.phase_start_ms = now_ms;
        g_ctx.detail = "mission triggered and running";
        break;
      }
      // If donor becomes active while waiting at trigger, recover service ID if needed and jump straight to checkpoint!
      if (g_ctx.checkpoint_hash != 0 && now_ms - g_ctx.phase_start_ms > 1500 &&
          FindDonorActivity(base, g_ctx.entry.script_hash, nullptr, nullptr)) {
        if (g_session_service_id.load(std::memory_order_relaxed) == 0) {
          static uint64_t s_last_svc_scan_ms = 0;
          if (now_ms - s_last_svc_scan_ms >= 3000) {
            s_last_svc_scan_ms = now_ms;
            FindStoryServiceIdInHeap(base);
          }
        }
        if (g_session_service_id.load(std::memory_order_relaxed) != 0) {
          log::Line("mission_launcher: donor appeared during ApproachingTrigger -> upgrading to direct checkpoint launch");
          BeginDirectLaunch(base, now_ms);
          break;
        }
      }
      // Query live mission blip coordinates directly from the engine when available.
      float blip_xyz[3]{};
      if (g_ctx.entry.mission_hash != 0 && QueryMissionBlipCoords(g_ctx.entry.mission_hash, blip_xyz)) {
        if (!g_ctx.has_live_trigger ||
            std::fabs(blip_xyz[0] - g_ctx.live_trigger[0]) > 2.0f ||
            std::fabs(blip_xyz[1] - g_ctx.live_trigger[1]) > 2.0f) {
          g_ctx.live_trigger[0] = blip_xyz[0];
          g_ctx.live_trigger[1] = blip_xyz[1];
          g_ctx.live_trigger[2] = blip_xyz[2];
          g_ctx.live_trigger[3] = 0.0f;
          g_ctx.has_live_trigger = true;
          log::Line("mission_launcher: live mission blip at (%.1f, %.1f, %.1f)",
                    blip_xyz[0], blip_xyz[1], blip_xyz[2]);
        }
      }
      const natives::Entity player = game::Player();
      if (player.valid() && g_ctx.has_live_trigger) {
        if (g_ctx.trigger_step == 0) {
          // Stage 22 m outside trigger first so the game clears any "leave the area" trigger lock.
          const float stage_dir[3] = {g_ctx.live_trigger[0] + 22.0f, g_ctx.live_trigger[2] + 0.5f,
                                      -g_ctx.live_trigger[1]};
          game::LoadCollisionAt(stage_dir);
          game::Put(player, stage_dir, g_ctx.live_trigger[3]);
          g_ctx.trigger_step = 1;
          g_ctx.phase_start_ms = now_ms;
          log::Line("mission_launcher: staged outside trigger (%.1f, %.1f, %.1f)",
                    g_ctx.live_trigger[0] + 22.0f, g_ctx.live_trigger[1], g_ctx.live_trigger[2]);
        } else if (g_ctx.trigger_step == 1 && now_ms - g_ctx.phase_start_ms >= 2000) {
          const float trig_dir[3] = {g_ctx.live_trigger[0], g_ctx.live_trigger[2] + 0.5f, -g_ctx.live_trigger[1]};
          game::LoadCollisionAt(trig_dir);
          game::Put(player, trig_dir, g_ctx.live_trigger[3]);
          g_ctx.trigger_step = 2;
          g_ctx.phase_start_ms = now_ms;
          log::Line("mission_launcher: moved onto trigger (%.1f, %.1f, %.1f)",
                    g_ctx.live_trigger[0], g_ctx.live_trigger[1], g_ctx.live_trigger[2]);
        }
      }
      if (g_ctx.trigger_step >= 2 && now_ms - g_ctx.phase_start_ms > 12000) {
        log::Line("mission_launcher: mission script 0x%08X did not start after moving onto trigger (donor=%d, svc=%u)",
                  g_ctx.entry.script_hash, FindDonorActivity(base, g_ctx.entry.script_hash, nullptr, nullptr) ? 1 : 0,
                  g_session_service_id.load(std::memory_order_relaxed));
        g_ctx.phase = Phase::Failed;
        g_ctx.detail = "mission script did not start at trigger (exterior door or map marker may require entering on foot)";
      } else if (!g_ctx.has_live_trigger && now_ms - g_ctx.phase_start_ms > 12000) {
        g_ctx.phase = Phase::Failed;
        g_ctx.detail = "story jumped to mission, but no live trigger blip or donor activity was active";
      }
      break;
    }

    case Phase::RetryingCheckpoint: {
      const uint32_t live_cp = ReadAt<uint32_t>(base + kCheckpointGlobalRva);
      if (live_cp == g_ctx.checkpoint_hash && now_ms - g_ctx.phase_start_ms > 1000) {
        g_ctx.phase = Phase::Running;
        g_ctx.detail = "checkpoint active";
      } else if (now_ms - g_ctx.phase_start_ms > 15000) {
        g_ctx.phase = Phase::Running;
        g_ctx.detail = "mission running";
      }
      break;
    }

    case Phase::Running: {
      const uint32_t tid = FindActiveThreadId(base, g_ctx.entry.script_hash);
      const bool mflag = ReadAt<uint8_t>(base + kMissionFlagRva) != 0;
      TickOutfitRestore(now_ms, tid != 0 || mflag);
      if (tid != 0) {
        g_ctx.launched_tid = tid;
        g_ctx.gone_since_ms = 0;
      } else if (g_ctx.launched_tid != 0) {
        if (g_ctx.gone_since_ms == 0) g_ctx.gone_since_ms = now_ms;
        if (now_ms - g_ctx.gone_since_ms > 30000) {
          // Mission ended cleanly -> release streaming ref and kill veto pin.
          DisarmAll(base);
          g_ctx.phase = Phase::Idle;
          g_ctx.detail = "mission completed";
        }
      }
      break;
    }

    case Phase::Idle:
    case Phase::Failed:
      break;
  }

  // While nothing is being launched, what is said of the game's scripts need not be newer than this.
  constexpr uint64_t kIdlePublishMs = 200;
  static uint64_t published_ms = 0;
  static Phase published = Phase::Idle;
  if (g_ctx.phase == Phase::Idle && published == Phase::Idle && published_ms != 0 && now_ms - published_ms < kIdlePublishMs) return;
  published_ms = now_ms;
  published = g_ctx.phase;
  PublishState(base);
}

}  // namespace

void Init() {
  char buf[32]{};
  if (GetEnvironmentVariableA("GTA6D_STORY_SVC_ID", buf, static_cast<DWORD>(sizeof(buf))) > 0) {
    const uint32_t cached = static_cast<uint32_t>(std::strtoul(buf, nullptr, 10));
    if (cached != 0) {
      g_session_service_id.store(cached, std::memory_order_relaxed);
      log::Line("mission_launcher: restored cached story service id %u", cached);
    }
  }
  if (GetEnvironmentVariableA("GTA6D_HUB_DONOR", buf, static_cast<DWORD>(sizeof(buf))) > 0) {
    const uint32_t cached = static_cast<uint32_t>(std::strtoul(buf, nullptr, 10));
    if (cached != 0) g_last_hub_donor.store(cached, std::memory_order_relaxed);
  }
  if (GetEnvironmentVariableA("GTA6D_REDIRECTED_DONOR", buf, static_cast<DWORD>(sizeof(buf))) > 0) {
    const uint32_t cached = static_cast<uint32_t>(std::strtoul(buf, nullptr, 10));
    if (cached != 0) g_redirected_donor.store(cached, std::memory_order_relaxed);
  }
  script_tick::AddFrame(&Step, "mission_launcher");
}

bool Shutdown() {
  g_leaving.store(true, std::memory_order_release);
  const uintptr_t base = g_base ? g_base : game_image::Get().base;
  DisarmAll(base);

  bool clean = true;

  // 1. Restore launch-by-hash pointer slot atomically and drain any in-flight calls.
  if (g_launch_hook_on.exchange(false, std::memory_order_acq_rel) && base && g_orig_launch) {
    const uintptr_t slot_addr = base + kLaunchByHashPtrRva;
    if (MemWritable(slot_addr, sizeof(uintptr_t))) {
      InterlockedCompareExchange64(
          reinterpret_cast<volatile LONG64*>(slot_addr),
          static_cast<LONG64>(reinterpret_cast<uintptr_t>(g_orig_launch)),
          static_cast<LONG64>(reinterpret_cast<uintptr_t>(&OnLaunchByHash)));
    }
    const ULONGLONG deadline = GetTickCount64() + 3000;
    while (g_launch_in_flight.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
    if (g_launch_in_flight.load(std::memory_order_acquire) != 0) clean = false;
    else log::Line("mission_launcher: launch-by-hash interceptor restored");
  }

  // 2. Remove KinHook Kill Veto inline hooks cleanly.
  if (g_veto_on.exchange(false, std::memory_order_acq_rel)) {
    natives::Rebind(kNativeTerminateThread, g_term_target);
    natives::Rebind(kNativeRequestThreadExit, g_exit_target);
    if (!g_term_hook.Remove(3000)) clean = false;
    if (!g_exit_hook.Remove(3000)) clean = false;
    const ULONGLONG deadline = GetTickCount64() + 3000;
    while (g_veto_inside.load(std::memory_order_acquire) != 0 && GetTickCount64() < deadline) Sleep(5);
    if (g_veto_inside.load(std::memory_order_acquire) != 0) clean = false;
    else log::Line("mission_launcher: kill veto hooks removed");
  }

  return clean;
}

bool Start(const MissionEntry& entry, int checkpoint_index, bool keep_outfits, std::string* error,
           uint32_t checkpoint_hash_override, bool force_flow_jump) {
  if (g_leaving.load(std::memory_order_acquire)) {
    if (error) *error = "Director is unloading";
    return false;
  }
  if (entry.script_hash == 0 && entry.flow_node == 0) {
    if (error) *error = "This mission does not yet have a verified build 1.0.2.1 script hash.";
    return false;
  }
  uint32_t cp_hash = checkpoint_hash_override;
  if (cp_hash == 0 && checkpoint_index >= 0 &&
      static_cast<size_t>(checkpoint_index) < entry.checkpoints.size()) {
    cp_hash = entry.checkpoints[static_cast<size_t>(checkpoint_index)].hash;
  }
  if (cp_hash == 0 && !entry.checkpoints.empty()) cp_hash = entry.checkpoints[0].hash;

  // Leave Director free-camera / editor cleanly on the watcher thread (never block UI/script threads).
  if (free_camera::Get().on) free_camera::RequestLeave();

  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending.requested = true;
    g_pending.entry = entry;
    g_pending.checkpoint_index = checkpoint_index;
    g_pending.checkpoint_hash = cp_hash;
    g_pending.keep_outfits = keep_outfits;
    g_pending.force_flow_jump = force_flow_jump;
    g_stop_requested = false;
    g_pub_state.phase = Phase::Idle;
    g_pub_state.phase_name = "idle";
    g_pub_state.detail = "queued";
  }
  log::Line("mission_launcher: queued '%s' (script=0x%08X, flow=0x%08X, cp=0x%08X, keep_outfits=%d)",
            entry.name.c_str(), entry.script_hash, entry.flow_node, cp_hash, keep_outfits ? 1 : 0);
  return true;
}

bool JumpCheckpoint(uint32_t checkpoint_hash, std::string* error) {
  if (!checkpoint_hash) {
    if (error) *error = "checkpoint hash must be non-zero";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_jump_cp_requested = checkpoint_hash;
  return true;
}

bool Stop(std::string* error) {
  (void)error;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_stop_requested = true;
  return true;
}

bool AutoSave(std::string* error) {
  if (g_leaving.load(std::memory_order_acquire)) {
    if (error) *error = "Director is unloading";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_autosave_requested = true;
  return true;
}

bool SkipIntro(std::string* error) {
  if (g_leaving.load(std::memory_order_acquire)) {
    if (error) *error = "Director is unloading";
    return false;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_skip_intro_requested = true;
  return true;
}

bool FlowActiveNodes(std::vector<uint32_t>* out, std::string* error) {
  if (!out) return false;
  out->clear();
  std::string why;
  bool ok = false;
  if (!script_tick::Run(
          [&] {
            const uintptr_t base = game_image::Get().base;
            FlowObjects f;
            if (!base || !LocateStoryFlow(base, &f, &why)) return;
            const uint64_t ctx = ReadAt<uint64_t>(f.runner + 8);
            const uint64_t dict = ctx ? ReadAt<uint64_t>(ctx + 0x18) : 0;
            const uint64_t arr = dict ? ReadAt<uint64_t>(dict + 0x10) : 0;
            const int32_t count = dict ? ReadAt<int32_t>(dict + 0x18) : 0;
            if (!arr || count <= 0 || count > 100000) {
              why = "FlowContext::active empty or unreadable";
              return;
            }
            const uint32_t esz = ReadAt<uint32_t>(arr + 0x10);
            if (esz < 16 || esz > 64) {
              why = "unexpected active dictionary entry size";
              return;
            }
            std::vector<uint8_t> raw(static_cast<size_t>(count) * esz);
            if (!SehRead(arr + 0x28, raw.data(), raw.size())) {
              why = "failed reading active dictionary";
              return;
            }
            for (int32_t i = 0; i < count; ++i) {
              int32_t hash_code = -1;
              uint32_t key = 0;
              std::memcpy(&hash_code, raw.data() + static_cast<size_t>(i) * esz, 4);
              if (hash_code < 0) continue;
              std::memcpy(&key, raw.data() + static_cast<size_t>(i) * esz + 8, 4);
              if (key != 0) out->push_back(key);
            }
            ok = true;
          },
          3000, &why)) {
    if (error) *error = why;
    return false;
  }
  if (!ok && error) *error = why;
  return ok;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_pub_state;
}

}  // namespace gta6d::mission_launcher
