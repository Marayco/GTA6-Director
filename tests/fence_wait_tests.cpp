#include "core/fence_wait.h"

#include <mutex>
#include <thread>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// The two calls of an ID3D12Fence that are waited with, and the card's side of it.
class FakeFence {
 public:
  uint64_t GetCompletedValue() {
    std::lock_guard<std::mutex> lock(mutex_);
    return completed_;
  }
  HRESULT SetEventOnCompletion(uint64_t value, HANDLE event) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (refuses) return E_FAIL;
    if (completed_ >= value) SetEvent(event);
    else waiting_.push_back({value, event});
    return S_OK;
  }
  void Pass(uint64_t value) {
    std::lock_guard<std::mutex> lock(mutex_);
    completed_ = value;
    for (size_t i = 0; i < waiting_.size();) {
      if (waiting_[i].value > value) {
        ++i;
        continue;
      }
      SetEvent(waiting_[i].event);
      waiting_.erase(waiting_.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }
  bool refuses = false;

 private:
  struct Waiting {
    uint64_t value;
    HANDLE event;
  };
  std::mutex mutex_;
  uint64_t completed_ = 0;
  std::vector<Waiting> waiting_;
};

// The card stood for longer than a wait: the event it signalled late ended the next wait at once, and what the card was
// still drawing with was let go of.
void ALateSignalIsNotTheNextValues() {
  FakeFence fence;
  const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  CHECK(!WaitForFenceValue(&fence, 1, event, 20));
  fence.Pass(1);   // the event is signalled now, and nobody waits
  CHECK(!WaitForFenceValue(&fence, 2, event, 50));
  fence.Pass(2);
  CHECK(WaitForFenceValue(&fence, 2, event, 0));
  CHECK(WaitForFenceValue(&fence, 1, event, 0));
  CloseHandle(event);
}

void AValueThatComesEndsTheWait() {
  FakeFence fence;
  const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::thread card([&fence] {
    Sleep(50);
    fence.Pass(1);
    Sleep(50);
    fence.Pass(2);
  });
  CHECK(WaitForFenceValue(&fence, 2, event, 20000));
  CHECK(fence.GetCompletedValue() == 2);
  card.join();
  // A device that is gone has passed every value, and a wait that cannot be asked for is none.
  fence.refuses = true;
  CHECK(!WaitForFenceValue(&fence, 3, event, 1000));
  fence.Pass(UINT64_MAX);
  CHECK(WaitForFenceValue(&fence, 3, event, 0));
  CloseHandle(event);
}

}  // namespace

int main() {
  ALateSignalIsNotTheNextValues();
  AValueThatComesEndsTheWait();
  return test::Finish("fence_wait_tests");
}
