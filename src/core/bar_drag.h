#pragma once

// A bar of the timeline held by the mouse: a walk, a drive or a performance. Each step of the drag is worked out from what was there
// as the bar was taken, so that what it pushes ahead or cuts short on its way is as it was once it has gone past.

#include <utility>
#include <vector>

namespace gta6d {

template <class T>
class BarDrag {
 public:
  void Take(const std::vector<T>& all, int index) {
    taken_ = all;
    index_ = index >= 0 && index < static_cast<int>(all.size()) ? index : -1;
    asked_ = held() ? held()->start : 0;
    moved_ = false;
  }
  void End() { *this = BarDrag(); }
  // The one that is held as it was; null for none.
  const T* held() const { return index_ >= 0 ? &taken_[static_cast<size_t>(index_)] : nullptr; }
  // All of them as they were, and which is held.
  const std::vector<T>& taken() const { return taken_; }
  int index() const { return index_; }
  bool moved() const { return moved_; }
  void Moved() { moved_ = true; }
  // All of them with the one that is held at `start`; false when that is where it was put last.
  bool To(int start, std::vector<T>* all) {
    if (!held() || start == asked_) return false;
    asked_ = start;
    moved_ = true;
    *all = taken_;
    (*all)[static_cast<size_t>(index_)].start = start;
    return true;
  }

 private:
  std::vector<T> taken_;
  int index_ = -1;
  int asked_ = 0;
  bool moved_ = false;
};

}  // namespace gta6d
