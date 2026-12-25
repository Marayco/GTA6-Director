#pragma once

// The ground under the marks that lie on it (core/ground_marks.h): how high it is and how it slopes, for each thing by its
// number. The answers come frames after they were asked for, and what is marked goes on meanwhile: a height kept by the
// place it was asked for was never known for anything that moved, and a mark jumped between the ground and the thing's own
// height. So what is kept is how far the ground is from the thing's own height, which goes along with it, and what is
// drawn eases over to a new answer.

#include <functional>
#include <map>

namespace gta6d {

struct GroundThere {
  float height = 0;            // of the ground's plane at the place
  float slope[2] = {0, 0};     // how much it rises for each metre along x and along z
  bool known = false;          // it was looked for
  bool found = false;          // ... and there is some at the thing's height or under it
};

class MarkGround {
 public:
  // The ground on the line straight down from `from` to `to`: false while it is not known yet, `met` false for none.
  using Ask = std::function<bool(const float from[3], const float to[3], float* height, bool* met)>;

  // The next picture, at `now` seconds: the one that waits longest is asked for.
  void Next(double now);
  // Under the thing `key` at `place`, its mark reaching `reach` metres around it. Asked again once it has gone on, and
  // every so often while it stands. One thing at a time, five places each: so many marks never put more in the game's way.
  // `own`: a line down through the thing meets the thing itself, so it is looked for beside it only, near its foot.
  GroundThere Under(int key, const float place[3], float reach, const Ask& ask, bool own = false);
  int asked() const { return asked_; }   // places asked for so far
  void Clear();

 private:
  static constexpr int kPlaces = 5;   // the middle, and to each side along x and z
  struct One {
    bool known = false, found = false;
    float over = 0, slope[2] = {0, 0};               // the last answer
    float shown_over = 0, shown_slope[2] = {0, 0};   // what is drawn
    float place[3] = {0, 0, 0};                      // where it was asked for
    double told = -1e9, used = 0;                    // seconds
  };
  void Solve(One* one);

  std::map<int, One> all_;
  double now_ = 0;
  float passed_ = 0;       // seconds since the last picture
  // Asked for now: for which thing, where, and what is known of it.
  int asking_ = 0;
  double asking_since_ = 0;
  float place_[3] = {0, 0, 0};
  float reach_ = 0;
  bool own_ = false;
  bool known_[kPlaces] = {}, met_[kPlaces] = {};
  float height_[kPlaces] = {};
  // Of those that want to be asked for in this picture, the one told longest ago.
  int waits_ = 0;
  double waits_told_ = 0;
  int asked_ = 0;
};

}  // namespace gta6d
