// The camera's pose the presented picture was drawn from (core/seen_pose.h, core/shown_frame.h).

#include <algorithm>
#include <cmath>
#include <vector>

#include "check.h"
#include "core/seen_pose.h"
#include "core/shown_frame.h"

namespace gta6d {
namespace {

void TestThePictureIsDrawnWithAnOlderPose() {
  PoseHistory<int, 8> history;
  int pose = -1;
  CHECK(!history.Seen(10, &pose));   // nothing given yet
  for (int n = 0; n < 20; ++n) history.Push(static_cast<uint64_t>(n), n);
  CHECK(history.Seen(19, &pose) && pose == 19);
  CHECK(history.Seen(16, &pose) && pose == 16);
  CHECK(history.Seen(25, &pose) && pose == 19);
  // Further back than is kept: none.
  CHECK(!history.Seen(7, &pose));
}

void TestTwoPosesInOneFrameAndNoneInAnother() {
  // The newest old enough is taken.
  PoseHistory<int, 8> history;
  history.Push(5, 50);
  history.Push(5, 51);
  history.Push(7, 70);
  int pose = -1;
  CHECK(history.Seen(5, &pose) && pose == 51);
  CHECK(history.Seen(6, &pose) && pose == 51);
  CHECK(history.Seen(7, &pose) && pose == 70);
  CHECK(history.count() == 3);
  uint64_t frame = 0;
  CHECK(history.Back(0, &pose, &frame) && pose == 70 && frame == 7);
  CHECK(history.Back(2, &pose, &frame) && pose == 50 && frame == 5);
  CHECK(!history.Back(3, &pose, &frame));
  history.Clear();
  CHECK(!history.Seen(7, &pose));
}

// The editor's blur over a film that cuts from somebody 20 m off to somebody at 2 m: the last pictures of the first shot are
// still to be presented when the ticks give the second one's lens.
void TestAPictureHasTheLensOfItsOwnShot() {
  for (uint64_t behind = 1; behind <= 3; ++behind) {
    PoseHistory<float> lenses;
    for (uint64_t tick = 100; tick < 160; ++tick) {
      const auto focus = [](uint64_t of) { return of < 130 ? 20.0f : 2.0f; };
      lenses.Push(tick, focus(tick));
      const float newest = focus(tick);
      if (tick < 100 + behind) {
        CHECK(GivenForPicture(lenses, tick - behind, newest, false) == newest);   // none for it: the first there is
        continue;
      }
      CHECK(GivenForPicture(lenses, tick - behind, newest, false) == focus(tick - behind));
      CHECK(GivenForPicture(lenses, tick - behind, newest, true) == newest);
    }
  }
}

void TestTheTwoPosesAGeneratedPictureIsBetween() {
  PoseHistory<int, 8> history;
  int from = -1, to = -1;
  float part = -1;
  CHECK(!history.Around(3.5, &from, &to, &part));
  history.Push(5, 50);
  history.Push(6, 60);
  history.Push(6, 61);
  history.Push(9, 90);
  CHECK(history.Around(5.5, &from, &to, &part) && from == 50 && to == 61 && part == 0.5f);
  CHECK(history.Around(5.0, &from, &to, &part) && from == 50 && to == 50 && part == 0);
  CHECK(history.Around(6.0, &from, &to, &part) && from == 61 && to == 61 && part == 0);
  // No pose was given in the frames 7 and 8: at a whole frame the one before, as Seen has it, else between the two.
  CHECK(history.Around(7.0, &from, &to, &part) && from == 61 && to == 61 && part == 0);
  CHECK(history.Around(7.5, &from, &to, &part) && from == 61 && to == 90 && part == 0.5f);
  CHECK(history.Around(9.5, &from, &to, &part) && from == 90 && to == 90 && part == 0);
  CHECK(!history.Around(4.5, &from, &to, &part));
  CHECK(!history.Around(-2, &from, &to, &part));
}

void TestThePoseBetweenTwo() {
  const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
  FlyPose from, to;
  from.position[0] = 1;
  to.position[0] = 2;
  from.yaw = 3.1f;   // over the half turn: the short way
  to.yaw = -3.1f;
  to.pitch = 0.2f;
  FlyPose pose = PoseBetween(from, to, 0.5f);
  CHECK(near(pose.position[0], 1.5f) && near(pose.pitch, 0.1f));
  CHECK(near(std::fabs(std::remainder(pose.yaw, 6.2831853f)), 3.1415927f));
  CHECK(PoseBetween(from, to, 0).yaw == from.yaw);
  // A cut has nothing in between.
  to.position[0] = 100;
  CHECK(PoseBetween(from, to, 0.25f).position[0] == 1 && PoseBetween(from, to, 0.5f).position[0] == 100);
}

// A game whose picture of the frame f is the present f + 3338, with some finished frames waiting.
struct Game {
  PictureFrame picture;
  uint64_t frame = 1000, presents = 1000 + 3338;
  double ms = 0;
  // One present with so many waiting before it; true when the frame in the picture is the right one.
  bool Present(uint64_t waiting, double took = 40) {
    ++presents;
    ms += took;
    frame = presents - 3338 + waiting;
    return picture.Present(presents, frame, frame, ms) == presents - 3338;
  }
};

void TestTheFrameInThePictureAtTheLimitAndBelowIt() {
  Game game;
  // At the frame rate's limit two wait, from the first present on.
  for (int i = 0; i < 100; ++i) CHECK(game.Present(2));
  // Below it none does, and it comes and goes.
  for (int i = 0; i < 100; ++i) CHECK(game.Present(0));
  for (int i = 0; i < 100; ++i) CHECK(game.Present(static_cast<uint64_t>(i * 7 % 3)));
}

void TestTheFrameInThePictureIsLearned() {
  // Started below the limit it is not known at first, and is from the limit on.
  Game game;
  CHECK(!game.Present(0));
  for (int i = 0; i < 10; ++i) game.Present(2);
  CHECK(game.Present(2));
  for (int i = 0; i < 100; ++i) CHECK(game.Present(0));
  // The game counts on without its scripts (its pause menu): nothing is learned from the last tick, which stays.
  const uint64_t tick = game.frame;
  for (uint64_t i = 1; i <= 50; ++i) game.picture.Present(game.presents + i, tick, tick + i, game.ms);
  game.presents += 50;
  CHECK(game.Present(0));
  CHECK(game.Present(2));
  // Presents without a frame of the game: right again once the limit and what is below it were seen.
  game.presents += 5;
  const auto moved = [&](uint64_t waiting) {
    ++game.presents;
    const uint64_t shown = game.presents - 3343;
    return game.picture.Present(game.presents, shown + waiting, shown + waiting, game.ms += 40) == shown;
  };
  moved(2);
  moved(0);
  CHECK(moved(0));
  CHECK(moved(2));
  CHECK(moved(1));
}

void TestOneMoreThatWaitedForAMoment() {
  Game game;
  CHECK(game.Present(2));
  for (int i = 0; i < 5; ++i) CHECK(game.Present(3));
  CHECK(game.Present(2));
  // For longer: one short from there on.
  for (int i = 0; i < 20; ++i) game.Present(3);
  CHECK(!game.Present(2));
  // Uneven frames say nothing of how many wait; even ones for a while do.
  for (int i = 0; i < 200; ++i) game.Present(1, i % 2 ? 34 : 39);
  CHECK(!game.Present(1));
  for (int i = 0; i < 200; ++i) game.Present(2, i % 40 == 9 ? 45 : i % 3 ? 33.1 : 33.7);   // a hitch now and then
  CHECK(game.Present(2, 33.3));
  CHECK(game.Present(0, 40));
  // Even with none waiting, or for a moment with one: not taken for the limit.
  for (int i = 0; i < 300; ++i) CHECK(game.Present(0, 40));
  for (int i = 0; i < 40; ++i) CHECK(game.Present(1, 33.3));
}

// A game whose scripts begin the frame n at a time of its own. The host hands the frame n over while so many newer ones have
// begun, and the card shows its pictures: the frame itself, in the host's own call; or, with frame generation, from the
// card's own thread, the generated ones first.
class Pictures {
 public:
  bool host_seen = true;     // the plugin is told of the host's calls
  int each = 1, waiting = 0;
  bool direct = true;        // without frame generation: in the host's own call
  bool first_within = false; // with it the first one is, the others come later
  double took = 25, making = 3;
  int drop = 0;              // so many of the next generated pictures are never made
  double worst = 0;          // the furthest the answer was off since Reset, in frames
  double back = 0;           // the most the answer went back from one picture to the next
  double jump = 0;           // and the most it went on
  int pictures = 0, wrong = 0;
  ShownFrame shown;

  void Reset() { worst = back = jump = 0, pictures = wrong = 0; }

  void Frame() {
    begins_.push_back(begins_.back() + took);
    ++newest_;
    // Every frame that has only `waiting` newer ones is handed over now, a while into this one.
    while (handed_ + static_cast<uint64_t>(waiting) < newest_) {
      // Streamline lets the host wait while the pictures of an older frame than the last are still to come.
      const double at = std::max({begins_.back() + 2, last_host_ + 0.5, older_shown_});
      ++handed_;
      PlayUntil(at);
      last_host_ = at;
      older_shown_ = last_shown_;
      if (host_seen) shown.HostPresents(At(at));
      if (each == 1) {
        Show(at, static_cast<double>(handed_), direct && host_seen);
        continue;
      }
      for (int k = 1; k <= each; ++k) {
        if (k < each && drop > 0) {
          --drop;
          continue;
        }
        if (k == 1 && first_within) {
          Show(at, static_cast<double>(handed_) - static_cast<double>(each - k) / each, true);
          continue;
        }
        coming_.push_back({std::max(at + making + (k - 1) * paced_ / each, last_shown_), static_cast<double>(handed_) - static_cast<double>(each - k) / each});
        last_shown_ = coming_.back().at + 0.1;
      }
    }
    paced_ = took;
  }
  void Frames(int count) {
    for (int i = 0; i < count; ++i) Frame();
  }
  // Seen with none and with two waiting, the number that stays is exact.
  void Learn() {
    const int kept = waiting;
    for (int i = 0; i < 40; ++i) {
      waiting = i / 5 % 2 ? 0 : 2;
      Frame();
    }
    waiting = kept;
    Frames(4);
    Reset();
  }

 private:
  struct Coming {
    double at = 0, truth = 0;
  };
  ShownFrame::Moment At(double ms) const {
    size_t tick = begins_.size() - 1;
    while (tick > 0 && begins_[tick] > ms) --tick;
    const uint64_t frame = 1000 + tick;
    return {frame, frame, ms};
  }
  void PlayUntil(double ms) {
    size_t done = 0;
    for (; done < coming_.size() && coming_[done].at < ms; ++done) Show(coming_[done].at, coming_[done].truth, false);
    coming_.erase(coming_.begin(), coming_.begin() + static_cast<std::ptrdiff_t>(done));
  }
  void Show(double ms, double truth, bool within) {
    const double told = shown.Present(At(ms), within);
    worst = std::max(worst, std::fabs(told - truth));
    wrong += std::fabs(told - truth) > 1e-6 ? 1 : 0;
    ++pictures;
    if (told_ > 0) {
      back = std::max(back, told_ - told);
      jump = std::max(jump, told - told_);
    }
    told_ = told;
  }

  std::vector<double> begins_{0};
  std::vector<Coming> coming_;
  uint64_t newest_ = 1000, handed_ = 999;
  double last_host_ = 0, last_shown_ = 0, older_shown_ = 0, paced_ = 25, told_ = 0;
};

void TestOnePictureAFrameIsAsItWas() {
  // The host's own calls counted, or the pictures: PictureFrame's answer each time.
  for (const bool within : {true, false}) {
    ShownFrame shown;
    PictureFrame plain;
    uint64_t presents = 7000;
    double ms = 0;
    uint64_t frame = 1000;
    for (int i = 0; i < 2000; ++i) {
      const uint64_t waiting = i % 400 < 150 ? 1 : static_cast<uint64_t>(i * 7 / 3 % 3);
      const double took = i % 97 == 5 ? 70 : i % 400 < 150 ? 25 : 20 + i % 5;
      ++frame;
      const ShownFrame::Moment at{frame + waiting, frame + waiting + (i % 500 > 480 ? 5 : 0), ms += took};
      if (within) shown.HostPresents({at.at_tick - 1, at.at_tick - 1, ms - 1});   // something else by the time of the picture
      CHECK(shown.Present(at, within) == static_cast<double>(plain.Present(++presents, at.at_tick, at.now, at.ms)));
      CHECK(shown.each() == 1 && shown.by_host() == within);
    }
  }
}

void TestGeneratedPicturesLieBetweenTheFrames() {
  for (int each = 1; each <= 4; ++each) {
    for (int waiting = 0; waiting <= 2; ++waiting) {
      Pictures game;
      game.waiting = waiting;
      game.Learn();
      CHECK(game.worst == 0);
      game.each = each;
      game.Frames(8);   // until it is believed that they are so many
      CHECK(game.worst < 1.01);
      game.Reset();
      game.Frames(50);
      CHECK(game.pictures >= 49 * each);
      CHECK(game.worst < 1e-6);
      if (each == 1) continue;   // of the same frames for long, PictureFrame has a rule of its own
      game.Frames(400);
      CHECK(game.worst < 1e-6 && game.back == 0 && game.jump < 1.0 / each + 1e-6);
      CHECK(game.shown.each() == each && game.shown.by_host());
    }
  }
}

void TestTheFirstGeneratedPictureComesWithinTheHostsCall() {
  Pictures game;
  game.Learn();
  game.first_within = true;
  for (int i = 0; i < 6; ++i) {
    game.each = 2 + i % 3;
    game.Frames(8);
    game.Reset();
    game.Frames(100);
    CHECK(game.worst < 1e-6);
    game.each = 1;
    game.Reset();
    game.Frames(3);
    CHECK(game.worst < 1.01);
    game.Reset();
    game.Frames(20);
    CHECK(game.worst == 0);
  }
}

void TestUnevenFramesWithGeneration() {
  for (int each = 2; each <= 4; ++each) {
    Pictures game;
    game.waiting = 1;
    game.Learn();
    game.each = each;
    game.making = 2;
    game.Frames(8);
    game.Reset();
    // A short frame after a long one: the last picture of one comes after the host's next call.
    for (int i = 0; i < 600; ++i) {
      game.took = 22 + i * 7 % 9;
      if (i % 50 == 20) game.took = 60;
      game.waiting = i / 40 % 3;
      game.Frame();
    }
    CHECK(game.worst < 1.01);
    CHECK(game.back < 1.0 / each + 1e-6);
    CHECK(game.wrong * 10 < game.pictures);
  }
}

void TestFrameGenerationGoesOnAndOff() {
  for (int waiting = 0; waiting <= 2; ++waiting) {
    for (const bool direct : {true, false}) {
      Pictures game;
      game.waiting = waiting;
      game.direct = direct;
      game.Learn();
      for (int i = 0; i < 30; ++i) {
        game.each = i % 2 ? 1 : i % 3 == 2 ? 3 : 2;
        game.Reset();
        game.Frames(6);
        CHECK(game.worst < 1.34 && game.back < 0.51 && game.jump < 1.7);   // for the first few of them
        game.Reset();
        game.Frames(14 + i % 5);
        CHECK(game.worst < 1e-6);
      }
    }
  }
}

void TestAGeneratedPictureIsMissing() {
  for (int each = 2; each <= 4; ++each) {
    Pictures game;
    game.waiting = 1;
    game.Learn();
    game.each = each;
    game.Frames(10);
    for (int i = 0; i < 10; ++i) {
      game.Reset();
      game.drop = 1;
      game.Frames(4);
      CHECK(game.wrong > 0 && game.worst < 1.01);
      game.Reset();
      game.Frames(6);
      CHECK(game.worst < 1e-6);
    }
  }
}

void TestTheHostsCallsAreNotSeen() {
  // Which picture is the game's own is not known then: less than a frame off, evenly on, and right again without them.
  for (int each = 2; each <= 4; ++each) {
    Pictures game;
    game.host_seen = false;
    game.waiting = 1;
    game.Learn();
    CHECK(game.worst == 0 && !game.shown.by_host());
    game.each = each;
    game.Frames(24);
    game.Reset();
    game.Frames(300);
    CHECK(game.worst < 1 && game.back == 0 && game.jump < 1.0 / each + 1e-6);
    CHECK(game.shown.each() == each && !game.shown.by_host());
    game.each = 1;
    game.Frames(24);
    game.Reset();
    game.Frames(30);
    CHECK(game.worst < 1.01 && game.shown.each() == 1);
  }
}

void TestTheHostPresentsAnotherWay() {
  // Its calls end, and the pictures go on: they are counted themselves, and the answer stays.
  Pictures game;
  game.waiting = 0;
  game.Learn();
  game.Frames(20);
  game.host_seen = false;
  game.Frames(20);
  game.Reset();
  game.Frames(20);
  CHECK(!game.shown.by_host() && game.worst < 1.01);
  game.host_seen = true;
  game.Learn();
  game.Frames(20);
  CHECK(game.shown.by_host() && game.worst == 0);
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestThePictureIsDrawnWithAnOlderPose();
  gta6d::TestTwoPosesInOneFrameAndNoneInAnother();
  gta6d::TestAPictureHasTheLensOfItsOwnShot();
  gta6d::TestTheTwoPosesAGeneratedPictureIsBetween();
  gta6d::TestThePoseBetweenTwo();
  gta6d::TestTheFrameInThePictureAtTheLimitAndBelowIt();
  gta6d::TestTheFrameInThePictureIsLearned();
  gta6d::TestOneMoreThatWaitedForAMoment();
  gta6d::TestOnePictureAFrameIsAsItWas();
  gta6d::TestGeneratedPicturesLieBetweenTheFrames();
  gta6d::TestTheFirstGeneratedPictureComesWithinTheHostsCall();
  gta6d::TestUnevenFramesWithGeneration();
  gta6d::TestFrameGenerationGoesOnAndOff();
  gta6d::TestAGeneratedPictureIsMissing();
  gta6d::TestTheHostsCallsAreNotSeen();
  gta6d::TestTheHostPresentsAnotherWay();
  return test::Finish("seen_pose_tests");
}
