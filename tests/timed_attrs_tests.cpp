#include "core/timed_attrs.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_failed = 0;

void Check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "FAIL: %s\n", msg);
    ++g_failed;
  }
}

using gta6d::CompactTimedAttrs;
using gta6d::IsPureOverwriteTimedAttr;
using gta6d::SubMillisecondRemainder;
using gta6d::TimedAttrEntry;

void TestFlagClassification() {
  Check(IsPureOverwriteTimedAttr(0x1u), "flag 0x1 is pure overwrite");
  Check(IsPureOverwriteTimedAttr(0x20000u), "flag 0x20000 is pure overwrite");
  Check(IsPureOverwriteTimedAttr(0x20001u), "flag 0x20001 is pure overwrite");
  Check(!IsPureOverwriteTimedAttr(0x0u), "flag 0 is not pure overwrite");
  Check(!IsPureOverwriteTimedAttr(0x3u), "combine bit 1 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x5u), "combine bit 2 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x9u), "combine bit 3 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x11u), "combine bit 4 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x81u), "special bit 7 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x101u), "special bit 8 blocks dedup");
  Check(!IsPureOverwriteTimedAttr(0x10001u), "linear decay bit 16 blocks dedup");
}

void TestOverwriteBurstCollapses() {
  // Simulate the exact diag_banshee failure mode: 644 duplicates of 0xEA0151DC + 13 duplicates of 0x0E83633C.
  std::vector<TimedAttrEntry> entries;
  constexpr uint64_t kA = 0xEA0151DC00000000ull;
  constexpr uint64_t kB = 0x0E83633C00000000ull;
  for (uint32_t i = 0; i < 644; ++i) {
    entries.push_back({kA, 1000u + i, 0u, 1u, i < 273 ? 32u : (i < 561 ? 39u : 55u)});
    if (i % 50 == 0 && i / 50 < 13) {
      entries.push_back({kB, 2000u + i, 0u, 1u, i < 273 ? 32u : (i < 561 ? 39u : 55u)});
    }
  }
  const uint32_t kept = CompactTimedAttrs(entries.data(), static_cast<uint32_t>(entries.size()));
  Check(kept == 2, "657 duplicate overwrite entries collapse to 2 unique keys");
  Check(entries[0].key == kB && entries[0].value == 2600u && entries[0].rem_ms == 55u,
        "surviving kB entry is the newest one and preserves chronological order");
  Check(entries[1].key == kA && entries[1].value == 1643u && entries[1].rem_ms == 55u,
        "surviving kA entry is the newest one");
}

void TestLongerEarlierEntryPreserved() {
  // If an earlier entry outlives a newer shorter entry, the earlier entry must remain so it takes effect after the shorter one expires.
  std::vector<TimedAttrEntry> entries = {
      {0x1111ull, 10u, 0u, 1u, 500u},
      {0x1111ull, 20u, 0u, 1u, 55u},
      {0x1111ull, 30u, 0u, 1u, 55u},
  };
  const uint32_t kept = CompactTimedAttrs(entries.data(), static_cast<uint32_t>(entries.size()));
  Check(kept == 2, "earlier longer-lived entry is kept while duplicate shorter entry is dropped");
  Check(entries[0].value == 10u && entries[0].rem_ms == 500u, "long entry kept first");
  Check(entries[1].value == 30u && entries[1].rem_ms == 55u, "newest short entry kept second");
}

void TestNonOverwriteNotDedupedButHardCapped() {
  // Additive entries (flags=0x02) must NOT be deduplicated below the cap, but must be hard-capped to prevent pool overflow.
  std::vector<TimedAttrEntry> small(10);
  for (uint32_t i = 0; i < 10; ++i) small[i] = {0x2222ull, i, 0u, 0x2u, 55u};
  Check(CompactTimedAttrs(small.data(), 10) == 10, "10 additive entries preserved intact");

  std::vector<TimedAttrEntry> huge(200);
  for (uint32_t i = 0; i < 200; ++i) huge[i] = {0x2222ull, i, 0u, 0x2u, 55u};
  const uint32_t kept = CompactTimedAttrs(huge.data(), 200);
  Check(kept == gta6d::kMaxTimedAttrsPerEntity, "200 additive entries capped to kMaxTimedAttrsPerEntity");
  Check(huge[0].value == 200u - gta6d::kMaxTimedAttrsPerEntity && huge[kept - 1].value == 199u,
        "hard cap preserves the newest entries in order");
}

void TestSubMillisecondAccumulation() {
  // Simulate 32 motion-blur sub-steps of 0.538 ms each (17.216 ms total): must drain 17 ms instead of 0 ms.
  float accum = 0.0f;
  int drained_ms = 0;
  for (int i = 0; i < 32; ++i) {
    const float step = 0.000538f;
    const float total = accum + step;
    const int ms = static_cast<int>(1000.0f * total);
    drained_ms += ms;
    accum = SubMillisecondRemainder(accum, step);
  }
  Check(drained_ms == 17, "32 x 0.538 ms steps accumulate to 17 whole milliseconds");
  Check(accum > 0.0002f && accum < 0.0003f, "leftover sub-ms remainder is ~0.216 ms");

  // Simulate 25 standing frames of kStandStep = 0.0001 s (2.5 ms total): must drain 2 ms.
  accum = 0.0f;
  drained_ms = 0;
  for (int i = 0; i < 25; ++i) {
    const float step = 0.0001f;
    const float total = accum + step;
    const int ms = static_cast<int>(1000.0f * total);
    drained_ms += ms;
    accum = SubMillisecondRemainder(accum, step);
  }
  Check(drained_ms == 2, "25 x 0.1 ms standing steps accumulate to 2 whole milliseconds");
  Check(SubMillisecondRemainder(NAN, 0.0001f) == 0.0f, "NaN accum returns 0");
  Check(SubMillisecondRemainder(0.0f, -1.0f) == 0.0f, "negative step returns 0");
}

}  // namespace

int main() {
  TestFlagClassification();
  TestOverwriteBurstCollapses();
  TestLongerEarlierEntryPreserved();
  TestNonOverwriteNotDedupedButHardCapped();
  TestSubMillisecondAccumulation();
  if (g_failed == 0) std::printf("timed_attrs_tests: all checks passed\n");
  return g_failed ? 1 : 0;
}
