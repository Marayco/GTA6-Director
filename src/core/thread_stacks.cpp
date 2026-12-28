#include "core/thread_stacks.h"

#include <windows.h>

#include <psapi.h>
#include <winternl.h>

#include <algorithm>

#include "core/guarded_call.h"

namespace gta6d {
namespace {

using QueryFn = LONG(NTAPI*)(ULONG what, void* out, ULONG size, ULONG* needed);
constexpr ULONG kProcessesAndThreads = 5;
constexpr LONG kTooSmall = static_cast<LONG>(0xC0000004);
constexpr SIZE_T kFirstRoom = 1u << 20;
constexpr SIZE_T kMostRoom = 16u << 20;

// The numbers of the threads come right behind their process, as Windows' header has both.
static_assert(sizeof(SYSTEM_PROCESS_INFORMATION) == 0x100 && sizeof(SYSTEM_THREAD_INFORMATION) == 0x50);

QueryFn g_query = nullptr;

// What is copied of a stack, from its top: 24 frames are seldom more than a few KB.
constexpr size_t kMostStack = 256 * 1024;
alignas(16) uint8_t g_stack[kMostStack + 16];
CONTEXT g_context;
uint64_t g_from = 0;     // where the copy was in the thread
uint64_t g_copied = 0;   // its size; 0 when only the registers were read

// The copy lies as the stack does to 16 bytes, which some of what is read from it needs.
uint64_t CopyBegins() { return reinterpret_cast<uint64_t>(g_stack) + g_from % 16; }

// Between the two calls the other thread may hold any lock there is: nothing but calls into the kernel.
bool CopySuspended(HANDLE thread) {
  g_copied = 0;
  g_context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
  if (SuspendThread(thread) == static_cast<DWORD>(-1)) return false;
  bool read = false;
  __try {
    read = GetThreadContext(thread, &g_context) != 0;
    MEMORY_BASIC_INFORMATION stack;
    g_from = g_context.Rsp;
    if (read && g_from % 8 == 0 && VirtualQuery(reinterpret_cast<const void*>(g_from), &stack, sizeof(stack)) && stack.State == MEM_COMMIT) {
      const uint64_t left = reinterpret_cast<uint64_t>(stack.BaseAddress) + stack.RegionSize - g_from;
      SIZE_T got = 0;
      if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(g_from), reinterpret_cast<void*>(CopyBegins()),
                            left < kMostStack ? left : kMostStack, &got)) {
        g_copied = got;
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    read = false;
  }
  ResumeThread(thread);
  return read;
}

// One function up, as the image it is in says how. False where nothing says it.
bool OneUp(const HangModule* modules, int count, bool first) {
  DWORD64 image = 0;
  if (RUNTIME_FUNCTION* const function = RtlLookupFunctionEntry(g_context.Rip, &image, nullptr)) {
    void* handler = nullptr;
    DWORD64 frame = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, g_context.Rip, function, &g_context, &handler, &frame, nullptr);
    return true;
  }
  // One that has no entry calls nothing and keeps nothing on the stack: its caller is on top.
  if (!first || !HangModuleOf(modules, count, g_context.Rip)) return false;
  g_context.Rip = *reinterpret_cast<const uint64_t*>(g_context.Rsp);
  g_context.Rsp += 8;
  return HangModuleOf(modules, count, g_context.Rip) != nullptr;
}

// Code made while the game runs says nothing of its stack. The next value on it that lies inside a function, not at its
// beginning, is taken for the caller: most often it is one.
bool GuessOneUp(const HangModule* modules, int count, uint64_t end) {
  for (uint64_t at = g_context.Rsp; at + 8 <= end; at += 8) {
    const uint64_t value = *reinterpret_cast<const uint64_t*>(at);
    if (!HangModuleOf(modules, count, value)) continue;
    DWORD64 image = 0;
    const RUNTIME_FUNCTION* const function = RtlLookupFunctionEntry(value, &image, nullptr);
    if (!function || value == image + function->BeginAddress) continue;
    g_context.Rip = value;
    g_context.Rsp = at + 8;
    return true;
  }
  return false;
}

void Walk(const HangModule* modules, int count, HangThread* thread) {
  const uint64_t end = CopyBegins() + g_copied;
  while (thread->frames < kHangFrames) {
    const uint64_t at = g_context.Rsp;
    if (at + 8 > end) return;
    bool guess = false;
    if (!OneUp(modules, count, thread->frames == 1) || g_context.Rsp <= at || g_context.Rsp > end || g_context.Rsp % 8 != 0) {
      g_context.Rsp = at;
      guess = true;
      if (!GuessOneUp(modules, count, end)) return;
    }
    if (!g_context.Rip) return;   // where the thread began
    if (guess) thread->guesses |= 1u << thread->frames;
    thread->at[thread->frames++] = g_context.Rip;
  }
}

}  // namespace

void PrepareThreadStacks() {
  if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
    g_query = reinterpret_cast<QueryFn>(GetProcAddress(ntdll, "NtQuerySystemInformation"));
  }
}

int ReadHangModules(HangModule* modules, int most) {
  HMODULE handles[kMostModules];
  DWORD bytes = 0;
  if (!EnumProcessModules(GetCurrentProcess(), handles, sizeof(handles), &bytes)) return 0;
  const int there = std::min(static_cast<int>(bytes / sizeof(HMODULE)), std::min(most, kMostModules));
  int count = 0;
  for (int i = 0; i < there; ++i) {
    MODULEINFO info{};
    wchar_t name[MAX_PATH] = {};
    if (!GetModuleInformation(GetCurrentProcess(), handles[i], &info, sizeof(info))) continue;
    if (!GetModuleBaseNameW(GetCurrentProcess(), handles[i], name, MAX_PATH)) continue;
    HangModule& module = modules[count++];
    module.base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
    module.end = module.base + info.SizeOfImage;
    HangModuleName(name, &module);
  }
  std::sort(modules, modules + count, [](const HangModule& a, const HangModule& b) { return a.base < b.base; });
  return count;
}

int ReadHangThreads(HangThread* threads, int most, int known) {
  if (!g_query) return known;
  int count = known;
  for (SIZE_T room = kFirstRoom; room <= kMostRoom; room *= 2) {
    // Pages straight from the kernel: the heap may be locked.
    auto* const list = static_cast<uint8_t*>(VirtualAlloc(nullptr, room, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!list) return known;
    ULONG needed = 0;
    const LONG status = g_query(kProcessesAndThreads, list, static_cast<ULONG>(room), &needed);
    for (const uint8_t* at = list; status >= 0;) {
      const auto* const process = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(at);
      if (reinterpret_cast<uintptr_t>(process->UniqueProcessId) == GetCurrentProcessId()) {
        const auto* const all = reinterpret_cast<const SYSTEM_THREAD_INFORMATION*>(process + 1);
        for (ULONG i = 0; i < process->NumberOfThreads; ++i) {
          const uint32_t id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(all[i].ClientId.UniqueThread));
          // Its first two times are what it used of the processor, in the kernel and out of it.
          const uint64_t used = static_cast<uint64_t>(all[i].Reserved1[0].QuadPart + all[i].Reserved1[1].QuadPart);
          HangThread* thread = nullptr;
          if (known) {
            thread = std::find_if(threads, threads + known, [id](const HangThread& one) { return one.id == id; });
            if (thread == threads + known) continue;
            thread->busy_ms = used > thread->used ? static_cast<uint32_t>((used - thread->used) / 10000) : 0;
          } else {
            if (count == most) break;
            thread = &threads[count++];
            *thread = HangThread{};
            thread->id = id;
            thread->used = used;
          }
          thread->state = all[i].ThreadState;
          thread->reason = all[i].WaitReason;
        }
        break;
      }
      if (!process->NextEntryOffset) break;
      at += process->NextEntryOffset;
    }
    VirtualFree(list, 0, MEM_RELEASE);
    if (status != kTooSmall) break;
  }
  return count;
}

bool CopyThread(HangThread* thread) {
  thread->frames = 0;
  thread->guesses = 0;
  g_copied = 0;
  if (!thread->id || thread->id == GetCurrentThreadId()) return false;
  const HANDLE handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread->id);
  if (!handle) return false;
  // Its number may be another program's by now.
  const bool copied = GetProcessIdOfThread(handle) == GetCurrentProcessId() && CopySuspended(handle);
  CloseHandle(handle);
  if (!copied) return false;
  thread->at[0] = g_context.Rip;
  thread->frames = 1;
  return true;
}

void WalkCopy(const HangModule* modules, int count, HangThread* thread) {
  if (thread->frames != 1 || !g_copied) return;
  const uint64_t copy = CopyBegins();
  HangMovePointers(reinterpret_cast<uint64_t*>(copy), g_copied / 8, g_from, g_copied, copy);
  HangMovePointers(&g_context.Rax, 16, g_from, g_copied, copy);   // Rax to R15, which lie side by side
  // A stack that is not as its functions say can lead anywhere: what was found until then is kept.
  Guarded([&] { Walk(modules, count, thread); });
}

}  // namespace gta6d
