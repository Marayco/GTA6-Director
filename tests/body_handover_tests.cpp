#include <atomic>
#include <memory>
#include <thread>
#include <vector>

#include "check.h"
#include "core/body_handover.h"

using namespace gta6d;

namespace {

struct Large {
  uint64_t number = 0;
  uint64_t cells[256] = {};
  std::atomic<bool> alive{true};
  Large() = default;
  ~Large() { alive = false; }
  void Fill(uint64_t n) {
    number = n;
    for (uint64_t& cell : cells) cell = n;
  }
  bool Whole() const {
    for (const uint64_t cell : cells) {
      if (cell != number) return false;
    }
    return true;
  }
};

void TestTheLatest() {
  LatestOf<Large> latest;
  CHECK(latest.Take() == nullptr);
  latest.Begin()->Fill(1);
  CHECK(latest.Begin() == nullptr);   // one at a time
  latest.End(true);
  latest.Begin()->Fill(2);
  latest.End(true);
  const Large* got = latest.Take();
  CHECK(got && got->number == 2);
  CHECK(latest.Take() == nullptr);
  latest.Begin()->Fill(3);
  latest.End(false);
  CHECK(latest.Take() == nullptr);
  CHECK(got->number == 2 && got->Whole());
}

void TestTheLatestAcrossThreads() {
  LatestOf<Large> latest;
  std::atomic<uint64_t> next{1};
  constexpr uint64_t kLast = 60000;
  std::vector<std::thread> writers;
  for (int i = 0; i < 3; ++i) {
    writers.emplace_back([&] {
      for (;;) {
        Large* to = latest.Begin();
        if (!to) continue;
        const uint64_t n = next.fetch_add(1);
        to->Fill(n);
        latest.End(true);
        if (n >= kLast) return;
      }
    });
  }
  uint64_t seen = 0;
  bool good = true;
  while (seen < kLast) {
    const Large* got = latest.Take();
    if (!got) continue;
    good = good && got->Whole() && got->number > seen;
    seen = got->number;
  }
  for (std::thread& writer : writers) writer.join();
  CHECK(good);
}

void TestWhatIsShownStaysWhileLookedAt() {
  Shown<Large> shown;
  std::atomic<bool> stop{false};
  std::atomic<bool> good{true};
  std::atomic<uint64_t> looks{0};
  std::vector<std::thread> readers;
  for (int i = 0; i < 3; ++i) {
    readers.emplace_back([&] {
      while (!stop) {
        Shown<Large>::Look look(&shown);
        if (!look.get()) continue;
        if (!look.get()->alive || !look.get()->Whole()) good = false;
        ++looks;
      }
    });
  }
  size_t made = 0, most_old = 0;
  for (uint64_t n = 1; n <= 40000 || looks < 1000; ++n) {
    std::unique_ptr<Large> next = shown.Spare();
    if (!next) {
      next = std::make_unique<Large>();
      ++made;
    }
    next->Fill(n);
    shown.Show(std::move(next));
    most_old = std::max(most_old, shown.old());
    if (n % 1000 == 0) shown.Show(nullptr);
    if (n % 64 == 0) std::this_thread::yield();
  }
  stop = true;
  for (std::thread& reader : readers) reader.join();
  CHECK(good);
  CHECK(shown.Settle() && shown.old() == 0);
  {
    Shown<Large>::Look look(&shown);
    shown.Show(std::make_unique<Large>());
    CHECK(!shown.Spare());   // somebody looks
  }
  CHECK(shown.Settle());
}

}  // namespace

int main() {
  TestTheLatest();
  TestTheLatestAcrossThreads();
  TestWhatIsShownStaysWhileLookedAt();
  return test::Finish("body_handover_tests");
}
