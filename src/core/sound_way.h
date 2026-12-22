#pragma once

// Where a video's sound is taken from (plugin/director.cpp WriteVideo).
//
// The film is played through once for its sound, before its pictures are made. The sound is recorded by the clock on the
// wall and the film goes by the game's own frames (core/game_timer.h): a slow frame holds up the film and not the
// recording. So where the film was at each moment of the recording is kept, and a picture takes the sound of the moment
// the film was at it.

#include <algorithm>
#include <vector>

namespace gta6d {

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
  bool empty() const { return marks_.empty(); }

 private:
  struct Mark {
    double seconds, film;
  };
  std::vector<Mark> marks_;
};

}  // namespace gta6d
