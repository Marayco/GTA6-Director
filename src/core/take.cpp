#include "core/take.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/camera_track.h"

namespace gta6d {

namespace {

bool SameView(const TakeSample& a, const TakeSample& b) {
  return a.pose.position[0] == b.pose.position[0] && a.pose.position[1] == b.pose.position[1] &&
         a.pose.position[2] == b.pose.position[2] && a.pose.yaw == b.pose.yaw && a.pose.pitch == b.pose.pitch &&
         a.pose.roll == b.pose.roll && a.fov == b.fov;
}

}  // namespace

void TakeRecorder::Add(const TakeSample& sample) {
  if (!std::isfinite(sample.seconds)) return;
  if (!samples_.empty()) {
    const double latest = has_repeat_ ? repeat_.seconds : samples_.back().seconds;
    if (!(sample.seconds > latest)) return;
    if (SameView(sample, samples_.back())) {
      repeat_ = sample;
      has_repeat_ = true;
      return;
    }
    // The camera moves again: a view it stayed on for a while was a hold, kept to its end.
    if (has_repeat_ && repeat_.seconds - samples_.back().seconds > kHeldSeconds) samples_.push_back(repeat_);
  }
  has_repeat_ = false;
  samples_.push_back(sample);
}

std::vector<TakeSample> TakeRecorder::Finish() {
  if (has_repeat_) samples_.push_back(repeat_);
  has_repeat_ = false;
  std::vector<TakeSample> out;
  out.swap(samples_);
  return out;
}

double TakeRecorder::seconds() const {
  if (samples_.empty()) return 0;
  return (has_repeat_ ? repeat_.seconds : samples_.back().seconds) - samples_.front().seconds;
}

std::string TakeClock(double seconds) {
  const long long tenths = std::isfinite(seconds) && seconds > 0 ? static_cast<long long>(seconds * 10.0 + 1e-6) : 0;
  const long long whole = tenths / 10;
  char text[32];
  if (whole >= 3600) {
    std::snprintf(text, sizeof(text), "%lld:%02lld:%02lld.%lld", whole / 3600, whole / 60 % 60, whole % 60, tenths % 10);
  } else {
    std::snprintf(text, sizeof(text), "%02lld:%02lld.%lld", whole / 60, whole % 60, tenths % 10);
  }
  return text;
}

std::string NextTakeName(const Shot& shot) {
  constexpr char kPrefix[] = "Take ";
  constexpr size_t kPrefixLength = sizeof(kPrefix) - 1;
  long highest = 0;
  // The cameras' names, and the names of the actors' takes (core/walk.h Walk::take).
  std::vector<const std::string*> names;
  for (const Item& item : shot.items) {
    names.push_back(&item.name);
    for (const Walk& walk : item.walks) {
      if (!walk.take.empty()) names.push_back(&walk.name);
    }
  }
  for (const std::string* named : names) {
    const std::string& name = *named;
    if (name.size() <= kPrefixLength || name.size() > kPrefixLength + 6 || name.compare(0, kPrefixLength, kPrefix) != 0) continue;
    long n = 0;
    bool digits = true;
    for (size_t i = kPrefixLength; i < name.size(); ++i) {
      if (name[i] < '0' || name[i] > '9') {
        digits = false;
        break;
      }
      n = n * 10 + (name[i] - '0');
    }
    if (digits) highest = std::max(highest, n);
  }
  return kPrefix + std::to_string(highest + 1);
}

int AddTake(Document* doc, const std::string& name, const std::vector<TakeKey>& keys, double seconds) {
  if (keys.empty()) return 0;
  constexpr char kGesture[] = "record-take";
  doc->Stop();
  const int id = doc->AddItem(ItemKind::Camera, name, kGesture);
  Item* take = doc->EditItem(id, "Record take", kGesture);
  take->keys.clear();
  take->views.clear();
  for (const TakeKey& key : keys) {
    take->keys.push_back(key.frame);
    take->views.push_back(ViewOf(key.pose, key.fov));
  }
  char detail[48];
  std::snprintf(detail, sizeof(detail), "Recorded, %.1f s", seconds);
  take->detail = detail;
  const int last = keys.back().frame;
  if (last >= doc->shot().length) doc->EditShot("Record take", kGesture)->length = last + 1;
  doc->EndGesture();
  doc->SetPlayhead(0);
  return id;
}

}  // namespace gta6d
