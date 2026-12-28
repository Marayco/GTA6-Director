#include "core/seen_stands.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/film.h"

namespace gta6d {
namespace {

constexpr uint64_t kOld = 8;            // frames: what was told longer ago is not what the picture shows
constexpr double kMostFilmStep = 12;    // the film's frames, and metres, that are gone in a few frames; more is a jump
constexpr float kMostStep = 4.0f;
constexpr double kTurn = 6.283185307179586;

void Between(const float a[3], const float b[3], float t, float out[3]) {
  if (std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) > kMostStep) return;
  for (int i = 0; i < 3; ++i) out[i] = a[i] + (b[i] - a[i]) * t;
}

}  // namespace

const SeenStand* SeenFilm::Find(int item) const {
  for (const SeenStand& one : stands) {
    if (one.item == item) return &one;
  }
  return nullptr;
}

void AddThings(const Shot& shot, SeenFilm* film) {
  for (const Item& item : shot.items) {
    if ((item.kind != ItemKind::Vehicle && item.kind != ItemKind::Prop) || item.hidden) continue;
    SeenStand one;
    one.item = item.id;
    one.marked = true;
    std::copy(item.position, item.position + 3, one.place);
    std::copy(item.position, item.position + 3, one.body);
    one.heading = item.heading * static_cast<float>(kTurn / 360);
    std::copy(item.tilt, item.tilt + 2, one.tilt);
    film->stands.push_back(one);
  }
}

void SeenFilms::Push(uint64_t frame, SeenFilm film) { kept_.Push(frame, std::make_shared<const SeenFilm>(std::move(film))); }

bool SeenFilms::Seen(double moment, SeenFilm* out) const {
  const uint64_t frame = static_cast<uint64_t>(std::max(moment, 0.0));
  const double part = std::max(moment, 0.0) - static_cast<double>(frame);
  std::shared_ptr<const SeenFilm> next;
  uint64_t next_frame = 0;
  for (size_t back = 0; back < kKept; ++back) {
    std::shared_ptr<const SeenFilm> one;
    uint64_t at = 0;
    if (!kept_.Back(back, &one, &at)) return false;
    if (at > frame) {
      next = std::move(one);
      next_frame = at;
      continue;
    }
    if (frame - at > kOld) return false;
    *out = *one;
    if ((at == frame && part <= 0) || !next || next_frame - at > kOld) return true;
    const float t = static_cast<float>((static_cast<double>(frame - at) + part) / static_cast<double>(next_frame - at));
    if (std::fabs(next->time - one->time) <= kMostFilmStep) out->time += (next->time - one->time) * t;
    for (SeenStand& stand : out->stands) {
      const SeenStand* to = next->Find(stand.item);
      if (!to || to->marked != stand.marked) continue;
      Between(stand.place, to->place, t, stand.place);
      Between(stand.body, to->body, t, stand.body);
      stand.heading += static_cast<float>(std::remainder(static_cast<double>(to->heading) - stand.heading, kTurn)) * t;
    }
    return true;
  }
  return false;
}

}  // namespace gta6d
