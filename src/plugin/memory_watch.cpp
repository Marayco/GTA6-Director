#include "plugin/memory_watch.h"

#include <windows.h>
#include <psapi.h>

#include <dxgi1_4.h>

#include <atomic>
#include <thread>

#include "core/guarded_call.h"
#include "core/guarded_work.h"
#include "plugin/log.h"
#include "plugin/pools.h"

namespace gta6d::memory_watch {
namespace {

constexpr DWORD kFirstLookMs = 10 * 1000;   // the first one soon, for a game that does not get old
constexpr DWORD kLookEveryMs = 60 * 1000;
constexpr DWORD kEndMs = 5000;
constexpr UINT kMostAdapters = 4;

HANDLE g_stop = nullptr;
std::thread* g_thread = nullptr;   // never destroyed by itself: a game that closes has ended it by then
std::atomic<uint64_t> g_private{0};
std::atomic<uint64_t> g_graphics{0};
std::atomic<uint64_t> g_budget{0};
std::atomic<uint32_t> g_handles{0};

void CountReferences(MemoryNow* now) {
  const pools::References are = pools::Count();
  now->references = are.used;
  now->most_references = are.most;
  now->room_for_references = are.room;
  now->made_references = natives::ReferencesMade();
  if (!pools::HowMany(&now->vehicles, &now->people, &now->things)) now->people = 0;
}

uint64_t PrivateBytes() {
  PROCESS_MEMORY_COUNTERS_EX counters{};
  counters.cb = sizeof(counters);
  if (!GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) return 0;
  return counters.PrivateUsage;
}

// Of the PC's graphics cards, as Windows counts this process on each.
struct Adapters {
  IDXGIAdapter3* all[kMostAdapters] = {};
  UINT count = 0;
  bool asked = false;

  void Find() {
    asked = true;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
    IDXGIAdapter1* one = nullptr;
    for (UINT i = 0; count < kMostAdapters && factory->EnumAdapters1(i, &one) == S_OK; ++i) {
      if (SUCCEEDED(one->QueryInterface(IID_PPV_ARGS(&all[count])))) ++count;
      one->Release();
    }
    factory->Release();
  }
  void LetGo() {
    while (count > 0) all[--count]->Release();
  }
  // The card the game draws on is the one it uses the most of.
  void Read(MemoryNow* now) const {
    for (UINT i = 0; i < count; ++i) {
      DXGI_QUERY_VIDEO_MEMORY_INFO info{};
      if (FAILED(all[i]->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)) || info.CurrentUsage <= now->graphics_bytes) continue;
      now->graphics_bytes = info.CurrentUsage;
      now->graphics_budget = info.Budget;
    }
  }
};

void Look(Adapters* adapters) {
  if (!adapters->asked) adapters->Find();
  MemoryNow now;
  now.private_bytes = PrivateBytes();
  adapters->Read(&now);
  DWORD handles = 0;
  if (GetProcessHandleCount(GetCurrentProcess(), &handles)) now.handles = handles;
  CountReferences(&now);
  g_handles.store(now.handles);
  g_private.store(now.private_bytes);
  g_graphics.store(now.graphics_bytes);
  g_budget.store(now.graphics_budget);
  log::Line("memory: %s", MemorySaid(now).c_str());
}

void Watch() {
  Adapters adapters;
  for (DWORD wait = kFirstLookMs; WaitForSingleObject(g_stop, wait) == WAIT_TIMEOUT; wait = kLookEveryMs) {
    if (const uint32_t fault = Guarded([&] { RunWork([&] { Look(&adapters); }); })) {
      log::Line("memory: the watch faulted (0x%08X) and is off", fault);
      return;   // what the cards' driver holds is left as it is
    }
  }
  adapters.LetGo();
}

}  // namespace

void Init() {
  if (g_thread) return;
  g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!g_stop) return;
  RunWork([] { g_thread = new std::thread(Watch); });
}

MemoryNow Last() {
  MemoryNow now;
  now.private_bytes = g_private.load();
  now.graphics_bytes = g_graphics.load();
  now.graphics_budget = g_budget.load();
  now.handles = g_handles.load();
  CountReferences(&now);
  return now;
}

bool Shutdown() {
  if (g_thread) {
    SetEvent(g_stop);
    if (WaitForSingleObject(g_thread->native_handle(), kEndMs) != WAIT_OBJECT_0) {
      log::Line("memory: the watch did not end in time");
      return false;   // it still waits on g_stop
    }
    g_thread->join();
    delete g_thread;
    g_thread = nullptr;
  }
  if (g_stop) {
    CloseHandle(g_stop);
    g_stop = nullptr;
  }
  return true;
}

}  // namespace gta6d::memory_watch
