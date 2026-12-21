#pragma once

#include "core/film.h"

namespace gta6d {

// Capture the operator's lens before the phone gait is applied. The resulting
// camera uses the same time samples as a recorded player view. Nothing in the
// film changes until the take is complete.
class PhoneTake {
 public:
  bool active() const { return camera_ != 0 && !views_.empty(); }
  bool armed() const { return camera_ != 0 && views_.empty(); }
  bool Arm(Document& doc, const Item& camera);
  void Cancel() { camera_ = 0; views_.clear(); }
  void Tick(Document& doc, const CameraView& lens);
  bool Matches(const Document& doc) const;
  int Finish(Document& doc);

 private:
  int camera_ = 0, shot_ = 0;
  uint64_t serial_ = 0;
  std::vector<PlayedView> views_;
};

}  // namespace gta6d
