#pragma once

// Where a video's sound is taken from (plugin/director.cpp WriteVideo).
//
// The film is played through once for its sound, before its pictures are made. The sound is recorded by the clock on the
// wall and the film goes by the game's own frames (core/game_timer.h): a slow frame holds up the film and not the
// recording. So where the film was at each moment of the recording is kept, and a picture takes the sound of the moment
// the film was at it.
//
// Each of those moments is a little early or late by the clock on the wall, and a sound fitted to every one of them
// wobbles in pitch. So before it is used the way is thinned (Thin): it goes straight for about half a second at a time,
// and only a real stall keeps its own two ends.

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace gta6d {

// What follows that pass, the `tries`th of at most `most`: it was stopped, or the game was still loading and played the film `too_slow`
// for its end to be reached.
enum class AfterSoundPass {
  Pictures,   // they are made, with the sound there is
  Again,      // the film is gone through once more for it, with its place there by now
  Silent,     // the game is too slow each time: they are made without it, for a video without sound is better than none
  Nothing,    // it was stopped
};
inline AfterSoundPass FollowsSoundPass(bool stopped, bool too_slow, int tries, int most) {
  if (stopped) return AfterSoundPass::Nothing;
  if (!too_slow) return AfterSoundPass::Pictures;
  return tries < most ? AfterSoundPass::Again : AfterSoundPass::Silent;
}

class SoundWay {
 public:
  void Clear() { marks_.clear(); }
  // The film was at `film` (in its frames) `seconds` into the recording; neither ever goes back.
  void Add(double seconds, double film) {
    if (!marks_.empty()) {
      if (seconds <= marks_.back().seconds) return;
      film = std::max(film, marks_.back().film);
      if (marks_.size() == 1 && film == marks_.front().film) marks_.clear();   // it stands yet: it begins as it moves
    }
    marks_.push_back({seconds, film});
  }
  // The seconds into the recording at which the film came to `film`; past what was played, on at `fps`.
  double SecondsAt(double film, int fps) const {
    if (marks_.empty()) return 0;
    const double rate = std::max(1, fps);
    if (film <= marks_.front().film) return marks_.front().seconds;
    if (film > marks_.back().film) return marks_.back().seconds + (film - marks_.back().film) / rate;
    const auto after = std::lower_bound(marks_.begin(), marks_.end(), film, [](const Mark& mark, double at) { return mark.film < at; });
    const Mark &b = *after, &a = *(after - 1);
    return b.film > a.film ? a.seconds + (film - a.film) / (b.film - a.film) * (b.seconds - a.seconds) : b.seconds;
  }
  // Once all is added: the first and the last mark stay, one about every kThinSeconds, both ends of a stall (the film
  // behind or ahead of its usual pace by more than kStallSeconds between two marks), and what the straight pieces
  // between those would miss by more than that.
  void Thin() {
    const size_t count = marks_.size();
    if (count < 3) return;
    std::vector<double> paces;   // the seconds a frame of the film takes: 1 / fps at full speed, more in slow motion
    for (size_t i = 1; i < count; ++i) {
      const double film = marks_[i].film - marks_[i - 1].film;
      if (film > 0) paces.push_back((marks_[i].seconds - marks_[i - 1].seconds) / film);
    }
    if (paces.empty()) return;
    std::nth_element(paces.begin(), paces.begin() + paces.size() / 2, paces.end());
    const double pace = paces[paces.size() / 2];
    std::vector<size_t> kept{0};
    size_t fixed = 0;   // the last kept that has to stay
    const auto keep = [&](size_t i) {
      // One kept for the time alone is not left just before it: a short piece would show how early or late its ends are.
      if (kept.back() != fixed && marks_[i].seconds - marks_[kept.back()].seconds < kThinSeconds / 2) kept.pop_back();
      if (kept.back() != i) kept.push_back(i);
      fixed = i;
    };
    for (size_t i = 1; i < count; ++i) {
      const double took = marks_[i].seconds - marks_[i - 1].seconds;
      if (std::fabs(took - (marks_[i].film - marks_[i - 1].film) * pace) > kStallSeconds) {
        keep(i - 1);
        keep(i);
      } else if (marks_[i].seconds - marks_[kept.back()].seconds >= kThinSeconds) {
        kept.push_back(i);
      }
    }
    keep(count - 1);
    std::vector<Mark> thin{marks_.front()};
    for (size_t k = 1; k < kept.size(); ++k) Straight(kept[k - 1], kept[k], &thin);
    marks_ = std::move(thin);
  }
  bool empty() const { return marks_.empty(); }
  size_t size() const { return marks_.size(); }

 private:
  static constexpr double kThinSeconds = 0.5;
  static constexpr double kStallSeconds = 0.05;
  struct Mark {
    double seconds, film;
  };
  // Adds the marks after `a` up to `b` that a way straight between them needs to miss none by more than kStallSeconds.
  void Straight(size_t a, size_t b, std::vector<Mark>* out) const {
    const Mark &from = marks_[a], &to = marks_[b];
    size_t worst = a;
    double most = kStallSeconds;
    for (size_t i = a + 1; i < b && to.film > from.film; ++i) {
      const double at = from.seconds + (marks_[i].film - from.film) / (to.film - from.film) * (to.seconds - from.seconds);
      if (const double off = std::fabs(at - marks_[i].seconds); off > most) {
        most = off;
        worst = i;
      }
    }
    if (worst != a) {
      Straight(a, worst, out);
      Straight(worst, b, out);
    } else {
      out->push_back(to);
    }
  }
  std::vector<Mark> marks_;
};

}  // namespace gta6d
