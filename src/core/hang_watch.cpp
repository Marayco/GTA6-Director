#include "core/hang_watch.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace gta6d {
namespace {

// Windows' numbers (KTHREAD_STATE, KWAIT_REASON).
constexpr uint32_t kReady = 1, kRunning = 2, kStandby = 3, kWaiting = 5, kDeferredReady = 7;
constexpr uint32_t kPageIn = 2, kDelay = 4, kSuspended = 5, kUserRequest = 6, kWrPageIn = 9, kWrDelay = 11, kWrSuspended = 12,
                   kWrUserRequest = 13, kWrQueue = 15, kWrLpcReceive = 16, kWrLpcReply = 17, kWrAlertByThreadId = 37;

bool WaitsForALock(const HangThread& thread) { return thread.state == kWaiting && thread.reason == kWrAlertByThreadId; }

bool Before(const HangThread& a, const HangThread& b) {
  if (a.busy_ms != b.busy_ms) return a.busy_ms > b.busy_ms;
  if (a.in_game != b.in_game) return a.in_game;
  if (WaitsForALock(a) != WaitsForALock(b)) return WaitsForALock(a);
  return a.id < b.id;
}

bool SameStack(const HangThread& a, const HangThread& b) { return a.frames == b.frames && std::equal(a.at, a.at + a.frames, b.at); }

}  // namespace

HangStep HangLook(HangWatch* watch, bool scripts_run, bool window_answers, uint64_t now_ms) {
  const uint64_t gap = watch->looked_ms && now_ms > watch->looked_ms ? now_ms - watch->looked_ms : 0;
  watch->looked_ms = now_ms;
  if (!watch->stands) {
    if (scripts_run || window_answers) return HangStep::Nothing;
    watch->stands = true;
    watch->stood_ms = kHangQuietMs;   // the scripts have been silent for that long already
    watch->written = 0;
    return HangStep::Nothing;
  }
  watch->stood_ms += std::min(gap, kHangGapMs);
  if (watch->written ? scripts_run && window_answers : scripts_run || window_answers) {
    const bool written = watch->written > 0;
    watch->stands = false;
    watch->written = 0;
    if (!written) watch->stood_ms = 0;
    return written ? HangStep::RunsAgain : HangStep::Nothing;
  }
  if (watch->written == 0 && watch->stood_ms >= kHangFirstMs && watch->hangs < kMostHangs) {
    watch->written = 1;
    ++watch->hangs;
    return HangStep::Write;
  }
  if (watch->written == 1 && watch->stood_ms >= kHangAgainMs) {
    watch->written = 2;
    return HangStep::WriteAgain;
  }
  return HangStep::Nothing;
}

void HangModuleName(const wchar_t* name, HangModule* module) {
  size_t i = 0;
  for (; name[i] && i + 1 < sizeof(module->name); ++i) module->name[i] = name[i] >= 0x20 && name[i] < 0x7F ? static_cast<char>(name[i]) : '?';
  module->name[i] = 0;
}

const HangModule* HangModuleOf(const HangModule* modules, int count, uintptr_t address) {
  const HangModule* const after =
      std::upper_bound(modules, modules + count, address, [](uintptr_t at, const HangModule& module) { return at < module.base; });
  if (after == modules) return nullptr;
  const HangModule* const module = after - 1;
  return address < module->end ? module : nullptr;
}

bool HangIdle(uint32_t state, uint32_t reason) { return state == kWaiting && (reason == kWrQueue || reason == kWrLpcReceive); }

const char* HangDoes(uint32_t state, uint32_t reason) {
  switch (state) {
    case kRunning: return "runs";
    case kReady:
    case kStandby:
    case kDeferredReady: return "is about to run";
    case kWaiting: break;
    default: return "does what is not known";
  }
  switch (reason) {
    case kDelay:
    case kWrDelay: return "sleeps";
    case kUserRequest: return "waits for an object";
    case kWrUserRequest: return "waits for a window's message";   // for one to come, or for one sent to be answered
    case kWrAlertByThreadId: return "waits for a lock";           // or for a condition
    case kWrQueue: return "waits for work";
    case kWrLpcReceive: return "waits for a request";
    case kWrLpcReply: return "waits for another program's answer";
    case kPageIn:
    case kWrPageIn: return "waits for memory from the disk";
    case kSuspended:
    case kWrSuspended: return "is suspended";
    default: return "waits";
  }
}

void HangFrameText(char (&text)[kHangFrameRoom], uintptr_t address, bool guess, const HangModule* modules, int count) {
  const HangModule* const module = HangModuleOf(modules, count, address);
  if (module) {
    std::snprintf(text, sizeof(text), "%s+0x%llX%s", module->name, static_cast<unsigned long long>(address - module->base), guess ? " ?" : "");
  } else {
    std::snprintf(text, sizeof(text), "0x%llX in no module%s", static_cast<unsigned long long>(address), guess ? " ?" : "");
  }
}

int HangPick(HangThread* threads, int count, int* picked, int most) {
  int order[kHangThreads];
  int have = 0;
  for (int i = 0; i < count && i < kHangThreads; ++i) {
    threads[i].like = 0;
    if (threads[i].frames > 0) order[have++] = i;
  }
  std::sort(order, order + have, [threads](int a, int b) { return Before(threads[a], threads[b]); });
  int stacks = 0;
  for (int i = 0; i < have; ++i) {
    const HangThread& thread = threads[order[i]];
    int* const same = std::find_if(picked, picked + stacks, [&](int other) { return SameStack(threads[other], thread); });
    if (same != picked + stacks) ++threads[*same].like;
    else if (stacks < most) picked[stacks++] = order[i];
  }
  return stacks;
}

void HangMovePointers(uint64_t* values, size_t count, uint64_t from, uint64_t size, uint64_t to) {
  for (size_t i = 0; i < count; ++i) {
    if (values[i] >= from && values[i] - from < size) values[i] = values[i] - from + to;
  }
}

}  // namespace gta6d
