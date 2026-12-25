// The ground under the marks (core/mark_ground.h).

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "check.h"
#include "core/mark_ground.h"

namespace gta6d {
namespace {

// The level's answers, which come three frames after they were asked for.
struct Level {
  std::function<float(float x, float z)> height;
  struct Line {
    float x, z;
    int asked;
  };
  std::vector<Line> lines;
  int frame = 0, cast = 0, most_at_once = 0;
  MarkGround::Ask Ask() {
    return [this](const float from[3], const float to[3], float* hit, bool* met) {
      (void)to;
      for (const Line& line : lines) {
        if (line.x != from[0] || line.z != from[2]) continue;
        if (frame - line.asked < 3) return false;
        *hit = height(line.x, line.z);
        *met = std::isfinite(*hit) && *hit <= from[1];
        return true;
      }
      lines.push_back({from[0], from[2], frame});
      ++cast;
      int waiting = 0;
      for (const Line& line : lines) waiting += frame - line.asked < 3 ? 1 : 0;
      most_at_once = std::max(most_at_once, waiting);
      return false;
    };
  }
};

GroundThere Watch(MarkGround* ground, Level* level, int key, const float place[3], float reach, int frames, bool own = false,
                  float heading = 0) {
  GroundThere under;
  for (int i = 0; i < frames; ++i) {
    ++level->frame;
    ground->Next(level->frame / 60.0);
    under = ground->Under(key, place, heading, reach, reach, level->Ask(), own);
  }
  return under;
}

void TestASlopeAStepAndNothing() {
  MarkGround ground;
  Level level;
  // Up 1 in 5 along x, down 1 in 10 along z.
  level.height = [](float x, float z) { return 3 + 0.2f * x - 0.1f * z; };
  const float place[3] = {10, 4.1f, 20};   // the ground there is at 3
  CHECK(Watch(&ground, &level, 1, place, 0.5f, 1).height == 4.1f);   // its own until it is known
  GroundThere under = Watch(&ground, &level, 1, place, 0.5f, 90);
  CHECK(std::fabs(under.height - 3) < 0.01f && std::fabs(under.slope[0] - 0.2f) < 0.01f && std::fabs(under.slope[1] - 0.1f) < 0.01f);
  // Turned to the left it has the rise at its back, and at once: not only when it is asked again.
  under = Watch(&ground, &level, 1, place, 0.5f, 12, false, 1.5707963f);
  CHECK(std::fabs(under.slope[0] - 0.1f) < 0.02f && std::fabs(under.slope[1] + 0.2f) < 0.02f);
  // A kerb beside the feet: the mark lies flat, at the feet.
  level.height = [](float x, float) { return x > 0.2f ? 0.15f : 0.0f; };
  const float kerb[3] = {0, 0, 0};
  under = Watch(&ground, &level, 2, kerb, 0.5f, 90);
  CHECK(std::fabs(under.height) < 0.005f && std::fabs(under.slope[0]) < 0.005f);
  // Over a hump that lies across: it falls ahead and behind, and not to its sides.
  level.height = [](float x, float z) { return 0.05f * x - 0.03f * z * z; };
  const float hump[3] = {0, 0, 0};
  under = Watch(&ground, &level, 4, hump, 2.0f, 90);
  CHECK(std::fabs(under.height) < 0.005f && std::fabs(under.slope[0] - 0.05f) < 0.005f && std::fabs(under.slope[1]) < 0.005f);
  CHECK(std::fabs(under.bend[0]) < 0.002f && std::fabs(under.bend[1] + 0.03f) < 0.002f);
  // Nothing under it: at its own height.
  level.height = [](float, float) { return NAN; };
  const float out[3] = {50, 7, 0};
  under = Watch(&ground, &level, 3, out, 0.5f, 90);
  CHECK(std::fabs(under.height - 7) < 0.005f && !under.found);
}

void TestWhatStandsInItsOwnWay() {
  // A crate of 1 m on a slope: a line down through its middle meets its lid.
  MarkGround ground;
  Level level;
  level.height = [](float x, float z) { return std::fabs(x) < 0.5f && std::fabs(z) < 0.5f ? 1.0f : 0.1f * x; };
  const float place[3] = {0, 0, 0};
  GroundThere under = Watch(&ground, &level, 1, place, 0.8f, 90, true);
  CHECK(under.found && std::fabs(under.height) < 0.01f && std::fabs(under.slope[0] - 0.1f) < 0.01f);
  // Lifted 2 m off the ground it lies flat where it is, and there is none beside it.
  const float up[3] = {0, 2, 0};
  under = Watch(&ground, &level, 2, up, 0.8f, 90, true);
  CHECK(!under.found && std::fabs(under.height - 2) < 0.01f && std::fabs(under.slope[0]) < 0.01f);
}

void TestOneThatGoesKeepsItsGround() {
  // A person going up a ramp, his feet a little under what the game's lines meet: the mark goes with him without a
  // jump, though every answer comes for where he was.
  MarkGround ground;
  Level level;
  level.height = [](float x, float) { return 0.12f * x + 0.03f; };
  float before = 0;
  double most_step = 0, most_off = 0;
  for (int i = 0; i < 600; ++i) {
    ++level.frame;
    ground.Next(level.frame / 60.0);
    const float x = i * 1.4f / 60;
    const float place[3] = {x, 0.12f * x, 0};
    const float height = ground.Under(9, place, 0, 0.5f, 0.5f, level.Ask()).height;
    if (i > 0) most_step = std::max(most_step, static_cast<double>(std::fabs(height - before)));
    if (i > 60) most_off = std::max(most_off, static_cast<double>(std::fabs(height - level.height(x, 0))));
    before = height;
  }
  CHECK(most_step < 0.012);   // his own way up is 0.003 a frame
  CHECK(most_off < 0.01);
  CHECK(level.cast < 160);    // in ten seconds: not one a frame for each
}

void TestOneThatFallsLeavesItsMarkOnTheGround() {
  // Off a roof of 6 m, and up from the ground in a jump: once the ground is known, the mark stays on it.
  MarkGround ground;
  Level level;
  level.height = [](float x, float) { return x < 0 ? 6.0f : 0.0f; };
  Watch(&ground, &level, 1, std::vector<float>{-0.5f, 6, 0}.data(), 0.5f, 60);
  float below = 0, above = 0, rest = 0;
  for (int i = 0; i < 120; ++i) {
    ++level.frame;
    ground.Next(level.frame / 60.0);
    const float t = i / 60.0f, place[3] = {0.6f + t, std::max(0.0f, 6 - 4.9f * t * t), 0};
    const float height = ground.Under(1, place, 0, 0.5f, 0.5f, level.Ask()).height;
    below = std::min(below, height);
    if (t > 0.8f) above = std::max(above, height);
    rest = height;
  }
  CHECK(below > -0.05f && std::fabs(rest) < 0.01f);
  CHECK(above < 0.15f);   // he is 2.9 m up then
}

void TestManyMarksAskForFewLines() {
  MarkGround ground;
  Level level;
  level.height = [](float x, float z) { return 0.1f * x + 0.05f * z; };
  constexpr int kThings = 50;
  std::vector<GroundThere> under(kThings);
  int frames = 0;
  const auto run = [&](int count) {
    for (int i = 0; i < count; ++i, ++frames) {
      ++level.frame;
      ground.Next(level.frame / 60.0);
      for (int k = 0; k < kThings; ++k) {
        const float place[3] = {k * 3.0f, 0.35f * k + 0.2f, k * 1.0f};
        under[static_cast<size_t>(k)] = ground.Under(k + 1, place, 0, 1.0f, 1.0f, level.Ask());
      }
    }
  };
  run(60 * 8);
  for (int k = 0; k < kThings; ++k) CHECK(std::fabs(under[static_cast<size_t>(k)].height - 0.35f * k) < 0.01f);
  CHECK(level.most_at_once <= 5);
  CHECK(ground.asked() <= 5 * (frames / 4 + 1));
}

}  // namespace
}  // namespace gta6d

int main() {
  gta6d::TestASlopeAStepAndNothing();
  gta6d::TestWhatStandsInItsOwnWay();
  gta6d::TestOneThatGoesKeepsItsGround();
  gta6d::TestOneThatFallsLeavesItsMarkOnTheGround();
  gta6d::TestManyMarksAskForFewLines();
  return test::Finish("mark_ground_tests");
}
