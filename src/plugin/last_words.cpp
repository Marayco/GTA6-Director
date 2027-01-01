#include "plugin/last_words.h"

#include <windows.h>

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "core/last_words.h"
#include "plugin/log.h"

namespace gta6d::last_words {
namespace {

using SignalHandler = void(__cdecl*)(int);

SignalHandler g_before = SIG_DFL;
LPTOP_LEVEL_EXCEPTION_FILTER g_before_uef = nullptr;
std::atomic<bool> g_in{false};
std::atomic<bool> g_spoken{false};

constexpr ULONG kMostFrames = 48;

void LogModuleFrame(int index, uintptr_t address) {
  HMODULE module = nullptr;
  char path[MAX_PATH] = {};
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCSTR>(address), &module) &&
      module) {
    GetModuleFileNameA(module, path, MAX_PATH);
  }
  log::Fatal(StackFrameLine(index, address, path, reinterpret_cast<uintptr_t>(module)).c_str());
}

void __cdecl OnAbort(int) {
  // Once: a second abort on another thread meanwhile only waits for the process to end.
  if (g_spoken.exchange(true)) return;
  char head[160];
  std::snprintf(head, sizeof(head),
                "fatal: abort on thread %lu (std::terminate: an exception nobody caught, a thread let go while "
                "joinable, or a lock taken twice); the stack, innermost first, names gta6director.map:",
                GetCurrentThreadId());
  log::Fatal(head);
  void* frames[kMostFrames] = {};
  const USHORT count = RtlCaptureStackBackTrace(0, kMostFrames, frames, nullptr);
  for (USHORT i = 0; i < count; ++i) LogModuleFrame(i, reinterpret_cast<uintptr_t>(frames[i]));
  // Back to abort, which ends the process.
}

bool ReadU64Safe(DWORD64 addr, DWORD64* out) {
  __try {
    *out = *reinterpret_cast<const DWORD64*>(addr);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* ep) {
  if (ep && ep->ExceptionRecord && !g_spoken.exchange(true)) {
    const auto* rec = ep->ExceptionRecord;
    const auto rip = reinterpret_cast<uintptr_t>(rec->ExceptionAddress);
    HMODULE mod = nullptr;
    char mod_path[MAX_PATH] = {};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(rip), &mod) &&
        mod) {
      GetModuleFileNameA(mod, mod_path, MAX_PATH);
    }
    const char* mod_name = mod_path;
    for (const char* p = mod_path; *p; ++p) {
      if (*p == '\\' || *p == '/') mod_name = p + 1;
    }
    char head[320];
    if (mod) {
      std::snprintf(head, sizeof(head),
                    "fatal: unhandled exception 0x%08lX on thread %lu at %s+0x%llX (0x%llX)",
                    rec->ExceptionCode, GetCurrentThreadId(), mod_name,
                    static_cast<unsigned long long>(rip - reinterpret_cast<uintptr_t>(mod)),
                    static_cast<unsigned long long>(rip));
    } else {
      std::snprintf(head, sizeof(head), "fatal: unhandled exception 0x%08lX on thread %lu at 0x%llX",
                    rec->ExceptionCode, GetCurrentThreadId(), static_cast<unsigned long long>(rip));
    }
    log::Fatal(head);
    if (ep->ContextRecord) {
      CONTEXT ctx = *ep->ContextRecord;
      char regs[320];
      std::snprintf(regs, sizeof(regs),
                    "fatal: regs RAX=0x%llX RCX=0x%llX RDX=0x%llX RBX=0x%llX RSP=0x%llX RBP=0x%llX RSI=0x%llX RDI=0x%llX",
                    static_cast<unsigned long long>(ctx.Rax), static_cast<unsigned long long>(ctx.Rcx),
                    static_cast<unsigned long long>(ctx.Rdx), static_cast<unsigned long long>(ctx.Rbx),
                    static_cast<unsigned long long>(ctx.Rsp), static_cast<unsigned long long>(ctx.Rbp),
                    static_cast<unsigned long long>(ctx.Rsi), static_cast<unsigned long long>(ctx.Rdi));
      log::Fatal(regs);
      // Unwind from the crashing context (innermost first) without dbghelp.
      for (int i = 0; i < static_cast<int>(kMostFrames) && ctx.Rip != 0; ++i) {
        LogModuleFrame(i, static_cast<uintptr_t>(ctx.Rip));
        DWORD64 image_base = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image_base, nullptr);
        if (fn) {
          void* handler_data = nullptr;
          DWORD64 establisher_frame = 0;
          RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, ctx.Rip, fn, &ctx, &handler_data, &establisher_frame, nullptr);
        } else {
          // Leaf function: return address is at [RSP].
          DWORD64 next_rip = 0;
          if (ctx.Rsp < 0x10000 || (ctx.Rsp & 7) != 0 || !ReadU64Safe(ctx.Rsp, &next_rip)) break;
          ctx.Rip = next_rip;
          ctx.Rsp += 8;
        }
      }
    }
  }
  return g_before_uef ? g_before_uef(ep) : EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void Install() {
  if (g_in.exchange(true)) return;
  g_before = std::signal(SIGABRT, OnAbort);
  if (g_before == SIG_ERR) g_before = SIG_DFL;
  g_before_uef = SetUnhandledExceptionFilter(OnUnhandledException);
}

void Uninstall() {
  if (!g_in.exchange(false)) return;
  SetUnhandledExceptionFilter(g_before_uef);
  g_before_uef = nullptr;
  std::signal(SIGABRT, g_before);
}

void DieForTest(bool terminate) {
  // The last words as in any abort, but then a plain exit (code 3) instead of a report to Windows: a
  // crash dump for every test run would push the game's own dumps out of the folder they share.
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  if (terminate) {
    // A std::thread let go while joinable ends the process through std::terminate.
    std::thread left([] {});
  }
  std::abort();
}

}  // namespace gta6d::last_words
