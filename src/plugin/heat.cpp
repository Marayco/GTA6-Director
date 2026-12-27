#include "plugin/heat.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "core/guarded_work.h"
#include "plugin/game_image.h"
#include "plugin/log.h"

namespace gta6d::heat {
namespace {

constexpr uint32_t kBuild = 1794606036u;   // Xbox Series 1.0.2.1
constexpr uint32_t kTiers[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu};
constexpr uint32_t kTierTag = 0x6B1418B5u;
constexpr size_t kPairOff = 0xC0;
constexpr size_t kTierOff = 0xD0;
constexpr size_t kRecordSize = 0xD8;
constexpr uintptr_t kScanFrom = 0x10000;
constexpr uintptr_t kScanTo = 0x200000000ull;
constexpr size_t kChunk = 0x10000;
constexpr int kMaxHits = 64;
constexpr int kMaxRecords = 32;

std::mutex g_mutex;
std::thread g_worker;
std::atomic<bool> g_running{false};
std::atomic<bool> g_stop{false};
std::atomic<bool> g_cancel{false};   // the scan under way only
std::atomic<uint64_t> g_cleared_serial{0};

bool Ends() { return g_stop.load(std::memory_order_acquire) || g_cancel.load(std::memory_order_acquire); }

bool IsTier(uint32_t v) {
  for (uint32_t t : kTiers) {
    if (t == v) return true;
  }
  return false;
}

int TierOf(uint32_t v) {
  for (int i = 0; i < 6; ++i) {
    if (kTiers[i] == v) return i + 1;
  }
  return 0;
}

bool Peek(uintptr_t src, void* dst, size_t n) {
  __try {
    std::memcpy(dst, reinterpret_cast<const void*>(src), n);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

bool Swap32(uintptr_t at, uint32_t expected, uint32_t value) {
  __try {
    return static_cast<uint32_t>(
               InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), static_cast<LONG>(value),
                                          static_cast<LONG>(expected))) == expected;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

int ScanChunk(uintptr_t p, size_t len, uint32_t* hits, int max_hits) {
  int n = 0;
  __try {
    const uint32_t* d = reinterpret_cast<const uint32_t*>(p);
    for (size_t i = 0; i + 1 < len / 4 && n < max_hits; i += 2) {
      if (d[i + 1] == kTierTag && IsTier(d[i])) hits[n++] = static_cast<uint32_t>(i * 4);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
  return n;
}

bool QueryRegion(uintptr_t at, uintptr_t* end, bool* searchable) {
  MEMORY_BASIC_INFORMATION mi{};
  if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof(mi))) return false;
  *end = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
  *searchable = mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE &&
                (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) != 0 &&
                (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0;
  return *end > at;
}

bool IsRecord(uintptr_t r, uint32_t* tier_out) {
  uint8_t b[kRecordSize];
  if (r < kScanFrom || !Peek(r, b, sizeof(b))) return false;
  uint32_t head[2], pair[2], tier = 0, tag = 0;
  std::memcpy(head, b, 8);
  std::memcpy(pair, b + kPairOff, 8);
  std::memcpy(&tier, b + kTierOff, 4);
  std::memcpy(&tag, b + kTierOff + 4, 4);
  if (head[1] != 1 || head[0] == 0 || head[0] > 255 || pair[1] == 0 || pair[1] > pair[0] || pair[0] > 255 ||
      tag != kTierTag || !IsTier(tier)) {
    return false;
  }
  if (tier_out) *tier_out = tier;
  return true;
}

void RunClear() {
  const ULONGLONG t0 = GetTickCount64();
  ULONGLONG slice = t0;
  int cleared = 0;
  int top = 0;
  uintptr_t found[kMaxRecords];
  int found_count = 0;
  uint32_t hits[kMaxHits];

  uintptr_t at = kScanFrom;
  uintptr_t end = 0;
  bool searchable = false;
  while (!Ends() && at < kScanTo && found_count < kMaxRecords &&
         QueryRegion(at, &end, &searchable)) {
    for (uintptr_t p = searchable ? at : end;
         !Ends() && p < end && p < kScanTo && found_count < kMaxRecords;
         p += kChunk) {
      const size_t len = static_cast<size_t>(std::min<uintptr_t>(kChunk, end - p));
      const int h = ScanChunk(p, len, hits, kMaxHits);
      for (int k = 0; k < h && found_count < kMaxRecords && !Ends(); ++k) {
        if (p + hits[k] < kTierOff) continue;
        const uintptr_t r = p + hits[k] - kTierOff;
        uint32_t tier = 0;
        if (!IsRecord(r, &tier)) continue;
        if (std::find(found, found + found_count, r) != found + found_count) continue;
        found[found_count++] = r;
        if (Swap32(r + kTierOff, tier, 0)) {
          ++cleared;
          top = std::max(top, TierOf(tier));
        }
      }
      const ULONGLONG now = GetTickCount64();
      if (now - slice >= 8) {
        Sleep(1);
        slice = GetTickCount64();
      }
    }
    at = end;
  }
  if (cleared > 0) {
    g_cleared_serial.fetch_add(1, std::memory_order_release);
    log::Line("heat: cleared %d police heat record(s) (tier %d) in %llu ms", cleared, top,
              static_cast<unsigned long long>(GetTickCount64() - t0));
  }
  g_running.store(false, std::memory_order_release);
}

}  // namespace

void ClearAsync() {
  if (g_stop.load(std::memory_order_acquire)) return;
  const game_image::Image& image = game_image::Get();
  if (!image.base || image.timestamp != kBuild) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  // One that was cancelled is at its end, some milliseconds away.
  if (g_stop.load(std::memory_order_acquire) || (g_running.load(std::memory_order_acquire) && !g_cancel.load(std::memory_order_acquire))) return;
  if (g_worker.joinable()) g_worker.join();
  g_cancel.store(false, std::memory_order_release);
  g_running.store(true, std::memory_order_release);
  const bool runs = RunWork([] {
    g_worker = std::thread([] {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
      RunClear();
    });
  });
  if (!runs) g_running.store(false, std::memory_order_release);
}

void Cancel() { g_cancel.store(true, std::memory_order_release); }

uint64_t ClearedSerial() { return g_cleared_serial.load(std::memory_order_acquire); }

void Shutdown() {
  g_stop.store(true, std::memory_order_release);
  std::thread worker;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    worker = std::move(g_worker);
  }
  if (worker.joinable()) worker.join();
  g_running.store(false, std::memory_order_release);
}

}  // namespace gta6d::heat
