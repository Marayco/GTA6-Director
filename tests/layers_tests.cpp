// The layers beside a still or a video (core/layers.h): their names and files, the game's depth packed, and a made-up
// street with a ball standing on it drawn as the game draws them (its depth two thirds as fine as its picture, a
// fraction of a pixel off from frame to frame), whose matte, depth and green screen are held against the street itself.

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/export_settings.h"
#include "core/fly_camera.h"
#include "core/grade.h"
#include "core/layers.h"
#include "core/render_samples.h"
#include "core/still_settings.h"

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))
#define CHECK_EQ(a, b) CHECK((a) == std::string(b))

using namespace gta6d;

namespace {

constexpr double kPi = 3.14159265358979323846;
const DepthRange kGames{0.15f, 10000.0f, 1};

struct Vec3 {
  double x, y, z;
};
Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Eye {
  Vec3 at, right, up, ahead;
  double wide, tall;
};

Eye EyeOf(const FlyPose& pose, float fov, double aspect) {
  float m[16];
  WriteFlyMatrix(pose, m);
  Eye eye;
  eye.at = {pose.position[0], pose.position[1], pose.position[2]};
  eye.right = {m[0], m[1], m[2]};
  eye.up = {m[4], m[5], m[6]};
  eye.ahead = {-m[8], -m[9], -m[10]};
  eye.tall = std::tan(fov * kPi / 360.0);
  eye.wide = eye.tall * aspect;
  return eye;
}

// The street: the ground at height 0, a wall `wall` metres before the first camera (0: none), the sky, and with
// `ball` a ball of 0.9 m that stands on the ground in front of it.
struct Street {
  FlyPose pose;
  float fov = 45;
  Vec3 ball_at{0, 0, 0};
  double radius = 0.9;
  double wall = 0;
  Vec3 wall_ahead{0, 0, 0}, wall_from{0, 0, 0};
};

Street AStreet(double wall = 0) {
  Street s;
  s.pose.position[1] = 1.6f;
  s.pose.yaw = 0.6f;
  s.pose.pitch = -0.12f;
  const Eye eye = EyeOf(s.pose, s.fov, 16.0 / 9);
  s.ball_at = eye.at + eye.ahead * 6.0 + eye.right * 0.35;
  s.ball_at.y = s.radius;
  s.wall = wall;
  s.wall_ahead = eye.ahead;
  s.wall_from = eye.at;
  return s;
}

// Along a direction that is one metre along the view's axis: how many metres to what is seen, 0 for the sky. `hit`: it
// is the ball.
double Seen(const Street& s, const Eye& eye, Vec3 d, bool ball, bool* hit) {
  double nearest = 0;
  *hit = false;
  const auto take = [&](double t) {
    if (t <= 0.15 || (nearest > 0 && t >= nearest)) return false;
    nearest = t;
    return true;
  };
  if (d.y < 0) take(-eye.at.y / d.y);
  if (s.wall > 0) {
    const Vec3 from = s.wall_from + eye.at * -1.0;
    take((s.wall + Dot3(from, s.wall_ahead)) / Dot3(d, s.wall_ahead));
  }
  if (ball) {
    const Vec3 o = eye.at + s.ball_at * -1.0;
    const double a = Dot3(d, d), b = Dot3(o, d), c = Dot3(o, o) - s.radius * s.radius;
    const double inside = b * b - a * c;
    if (inside > 0 && take((-b - std::sqrt(inside)) / a)) *hit = true;
  }
  return nearest;
}

template <typename Each>
void EachPixel(const FlyPose& pose, float fov, uint32_t w, uint32_t h, Each each) {
  const Eye eye = EyeOf(pose, fov, 16.0 / 9);
  for (uint32_t y = 0; y < h; ++y) {
    for (uint32_t x = 0; x < w; ++x) {
      const Vec3 d = eye.ahead + eye.right * (((x + 0.5) / w * 2 - 1) * eye.wide) + eye.up * ((1 - (y + 0.5) / h * 2) * eye.tall);
      each(static_cast<size_t>(y) * w + x, eye, d);
    }
  }
}

DepthFrame DrawDepth(const Street& s, const FlyPose& pose, float fov, uint32_t w, uint32_t h, bool ball) {
  std::vector<float> raw(static_cast<size_t>(w) * h);
  EachPixel(pose, fov, w, h, [&](size_t i, const Eye& eye, Vec3 d) {
    bool hit = false;
    const double metres = Seen(s, eye, d, ball, &hit);
    raw[i] = metres > 0 ? static_cast<float>((1 / metres - 1 / kGames.far_plane) / (1 / kGames.near_plane - 1 / kGames.far_plane)) : 0.0f;
  });
  DepthFrame out;
  CHECK(PackDepth(raw, w, h, kGames, &out));
  return out;
}

// The ball's true share of each pixel, 8 x 8 looks at each, and the metres at each pixel's middle.
Plane TrueCover(const Street& s, const FlyPose& pose, float fov, uint32_t w, uint32_t h) {
  Plane out{w, h, std::vector<float>(static_cast<size_t>(w) * h, 0.0f)};
  const uint32_t fine = 8;
  EachPixel(pose, fov, w * fine, h * fine, [&](size_t i, const Eye& eye, Vec3 d) {
    bool hit = false;
    Seen(s, eye, d, true, &hit);
    const size_t x = i % (w * fine) / fine, y = i / (w * fine) / fine;
    if (hit) out.value[y * w + x] += 1.0f / (fine * fine);
  });
  return out;
}

Plane TrueDepth(const Street& s, const FlyPose& pose, float fov, uint32_t w, uint32_t h, bool ball) {
  Plane out{w, h, std::vector<float>(static_cast<size_t>(w) * h, 0.0f)};
  EachPixel(pose, fov, w, h, [&](size_t i, const Eye& eye, Vec3 d) {
    bool hit = false;
    const double metres = Seen(s, eye, d, ball, &hit);
    out.value[i] = static_cast<float>(metres > 0 ? metres : kGames.far_plane);
  });
  return out;
}

// The matte as a still makes it: `samples` views nudged within a pixel, each cut out at the depth's own size.
Plane MatteOf(const Street& s, const FlyPose& pose, float fov, uint32_t w, uint32_t h, int samples) {
  CoverMean mean;
  for (int i = 0; i < samples; ++i) {
    float across = 0, down = 0;
    SampleOffset(i, &across, &down);
    const FlyPose nudged = NudgedByPixels(pose, fov, h, across, down);
    std::vector<uint8_t> covers;
    // The two are not of quite the same view: the game moves its picture by itself.
    const FlyPose off = NudgedByPixels(nudged, fov, h, i % 2 ? 0.2f : -0.2f, i % 3 ? 0.15f : -0.25f);
    CHECK(CutOut(DrawDepth(s, nudged, fov, w * 2 / 3, h * 2 / 3, true), DrawDepth(s, off, fov, w * 2 / 3, h * 2 / 3, false), &covers));
    CHECK(mean.Add(covers, w * 2 / 3, h * 2 / 3, w, h));
  }
  CHECK(mean.count() == samples);
  Plane out;
  CHECK(mean.Mean(&out));
  return out;
}

void TheirNames() {
  LayerChoice c;
  CHECK(!c.Any() && LayersText(c) == "none" && LayersWords(c).empty());
  c.far_metres = 30;
  c.who = {4};
  CHECK(ParseLayers("depth,matte", &c) && c.depth && c.matte && !c.green && !c.clean);
  CHECK(c.far_metres == 30 && c.who.size() == 1);   // the rest of the choice stays
  CHECK(c.Hides() && c.Cuts() && !c.Plate());
  CHECK_EQ(LayersText(c), "depth,matte");
  CHECK_EQ(LayersWords(c), "depth and matte");
  const LayerChoice before = c;
  for (const char* wrong : {"", "matt", "depth,", ",depth", "depth,,matte", "depth,all", "all,depth", "Depth", "depth, matte"}) {
    CHECK(!ParseLayers(wrong, &c) && c == before);
  }
  CHECK(ParseLayers("all", &c) && c.depth && c.green && c.matte && c.clean && c.overlays);
  CHECK_EQ(LayersWords(c), "depth, green screen, matte, clean plate and overlays");
  LayerChoice back;
  CHECK(ParseLayers(LayersText(c), &back) && back.depth && back.green && back.matte && back.clean && back.overlays);
  CHECK(ParseLayers("overlays", &back) && back.Any() && !back.Hides() && !back.Plate() && !back.depth);
  CHECK(ParseLayers("none", &c) && !c.Any());
  CHECK(ParseLayers("depth", &c) && !c.Hides());
  CHECK(ParseLayers("clean", &c) && c.Hides() && !c.Cuts() && c.Plate());

  CHECK(ParseLayerWho("3,7,3", &c) && c.who.size() == 2 && c.who[0] == 3 && c.who[1] == 7);
  for (const char* wrong : {"", "3,", "x", "0", "-2", "3,all", "3 7"}) CHECK(!ParseLayerWho(wrong, &c) && c.who.size() == 2);
  CHECK(ParseLayerWho("all", &c) && c.who.empty());

  CHECK_EQ(LayerPath("C:\\x\\Shot.png", Layer::Depth), "C:\\x\\Shot depth.png");
  CHECK_EQ(LayerPath("C:\\x\\Shot 1.5.PNG", Layer::Clean), "C:\\x\\Shot 1.5 clean plate.PNG");
  CHECK_EQ(LayerPath("C:\\x\\Shot.mp4", Layer::Green), "C:\\x\\Shot green screen.mp4");
  CHECK_EQ(LayerPath("C:\\x.y\\Shot", Layer::Matte), "C:\\x.y\\Shot matte");
  CHECK_EQ(LayerNotePath("C:\\x\\Shot depth.png"), "C:\\x\\Shot depth.txt");
  CHECK_EQ(LayerNotePath("C:\\x\\Shot depth.PNG"), "C:\\x\\Shot depth.txt");
  CHECK_EQ(LayerNotePath("C:\\x\\Shot depth"), "C:\\x\\Shot depth.txt");
  CHECK_EQ(WithPng("C:\\x\\Shot"), "C:\\x\\Shot.png");
  CHECK_EQ(WithPng("C:\\x\\Shot 1.5"), "C:\\x\\Shot 1.5.png");
  CHECK_EQ(WithPng("C:\\x\\Shot.PNG"), "C:\\x\\Shot.PNG");
  const std::string note = DepthNote("Shot depth.png", 50);
  CHECK(note.find("Shot depth.png") == 0 && note.find("50 m") != std::string::npos && note.find("65535 x 50") != std::string::npos);
}

// The game's depth is taken at every size the picture is drawn at up to 8K, upscaled or not, and never its half-size copy.
void TheSizesItIsReadAt() {
  struct Size {
    uint32_t width, height;
  };
  for (const Size picture : {Size{7680, 4320}, Size{3840, 2160}, Size{2560, 1440}, Size{1920, 1080}}) {
    for (const Size share : {Size{1, 1}, Size{2, 3}, Size{1, 2}}) {
      const uint32_t w = picture.width * share.width / share.height, h = picture.height * share.width / share.height;
      CHECK(RenderedFor(w, h, picture.width, picture.height) && DepthSizeTaken(w, h));
    }
  }
  CHECK(DepthSizeTaken(5120, 2880) && DepthSizeTaken(1280, 720));   // an 8K picture two thirds drawn, a third of a 4K one
  CHECK(!DepthSizeTaken(640, 360) && DepthTooSmall(640, 360) && !DepthTooSmall(800, 450));
  CHECK(!DepthSizeTaken(8192, 4608) && !DepthTooSmall(8192, 4608));
}

// Behind every shape of picture that is taken, at each share an upscaler draws it at, however the size is rounded. And no
// shadow map behind any of them, nor a target of another shape.
void TheShapesItIsReadAt() {
  struct Size {
    uint32_t width, height;
  };
  constexpr Size kPictures[] = {{1920, 1080}, {2560, 1440}, {3840, 2160}, {1680, 1050}, {1920, 1200}, {2560, 1600}, {2560, 1280}, {2160, 1080}, {2560, 1072},
                                {2560, 1080}, {3440, 1440}, {3840, 1600}, {5120, 2160}, {3840, 1080}, {5120, 1440}, {5120, 1369}, {7680, 2160}};
  for (const Size& picture : kPictures) {
    CHECK(PictureShapeTaken(picture.width, picture.height));
    for (const double share : {1.0, 0.77, 2 / 3.0, 1 / 1.7, 0.5}) {
      const double w = picture.width * share, h = picture.height * share;
      const auto up = [](double v) { return static_cast<uint32_t>(std::ceil(v / 16)) * 16; };
      for (const Size drawn : {Size{static_cast<uint32_t>(w), static_cast<uint32_t>(h)}, Size{static_cast<uint32_t>(std::ceil(w)), static_cast<uint32_t>(std::ceil(h))},
                               Size{std::min(up(w), picture.width), std::min(up(h), picture.height)}}) {
        CHECK(RenderedFor(drawn.width, drawn.height, picture.width, picture.height) && DepthSizeTaken(drawn.width, drawn.height));
      }
    }
    for (uint32_t w = 512; w <= 8192; w *= 2) {
      for (uint32_t h = 512; h <= 8192; h *= 2) CHECK(!RenderedFor(w, h, picture.width, picture.height));
      CHECK(!RenderedFor(w * 3 / 2, w * 3 / 2, picture.width, picture.height));
    }
  }
  CHECK(!RenderedFor(1920, 1080, 3440, 1440) && !RenderedFor(1280, 720, 2560, 1080) && !RenderedFor(1720, 720, 5120, 1440) && !RenderedFor(1720, 720, 2560, 1440));
  CHECK(RenderedFor(2048, 1024, 2048, 1024));   // a window of that size, drawn as it is
}

void ThePackedDepth() {
  std::vector<float> raw;
  std::vector<double> metres;
  for (double m = 0.151; m < 5500; m *= 1.013) {
    metres.push_back(m);
    raw.push_back(static_cast<float>((1 / m - 1 / kGames.far_plane) / (1 / kGames.near_plane - 1 / kGames.far_plane)));
  }
  DepthFrame packed;
  CHECK(PackDepth(raw, static_cast<uint32_t>(raw.size()), 1, kGames, &packed));
  double worst = 0;
  for (size_t i = 0; i < raw.size(); ++i) worst = std::max(worst, std::fabs(packed.Metres(i) / metres[i] - 1));
  CHECK(worst < 0.0006);
  for (size_t i = 1; i < raw.size(); ++i) CHECK(packed.near_weight[i] < packed.near_weight[i - 1]);   // nearer is more
  // The sky, and a buffer the other way round.
  CHECK(PackDepth({0.0f, 1.0f}, 2, 1, kGames, &packed));
  CHECK(packed.near_weight[0] == 0 && packed.Metres(0) > 9999);
  CHECK_NEAR(packed.Metres(1), 0.15, 0.001);
  CHECK(PackDepth({0.0f, 1.0f}, 2, 1, DepthRange{0.15f, 10000.0f, 0}, &packed));
  CHECK_NEAR(packed.Metres(0), 0.15, 0.001);
  CHECK(packed.Metres(1) > 9999);
  CHECK(!PackDepth({0.0f, 1.0f}, 3, 1, kGames, &packed));
  CHECK(!PackDepth({0.0f, 1.0f}, 2, 1, DepthRange{}, &packed));
}

void TheMatte() {
  const Street s = AStreet();
  const uint32_t w = 384, h = 216;
  const Plane matte = MatteOf(s, s.pose, s.fov, w, h, 8);
  const Plane truth = TrueCover(s, s.pose, s.fov, w, h);
  double off = 0, area = 0, found = 0;
  int torn = 0, stray = 0;
  for (size_t i = 0; i < truth.value.size(); ++i) {
    off += std::fabs(matte.value[i] - truth.value[i]);
    area += truth.value[i];
    found += matte.value[i];
    if (matte.value[i] > 0 && truth.value[i] == 0) ++stray;
    if (matte.value[i] < 1 && truth.value[i] == 1) ++torn;
  }
  // Along its outline it is right to a third of a pixel, its size to a fiftieth; within it nothing is torn and beyond it
  // there is nothing but the edge's softness.
  const double outline = 2 * std::sqrt(kPi * area);
  CHECK(area > 2000);
  CHECK(off / outline < 0.4);
  CHECK_NEAR(found / area, 1.0, 0.02);
  CHECK(stray < outline * 2 && torn < outline * 2);
  // The edge that endless frames would give it: eight are near it, one is a staircase.
  const Plane endless = MatteOf(s, s.pose, s.fov, w, h, 64), one = MatteOf(s, s.pose, s.fov, w, h, 1);
  double off_eight = 0, off_one = 0;
  for (size_t i = 0; i < truth.value.size(); ++i) {
    off_eight += std::fabs(matte.value[i] - endless.value[i]);
    off_one += std::fabs(one.value[i] - endless.value[i]);
  }
  std::printf("  the matte's outline is off by %.3f px; from endless frames' eight %.3f, one %.3f\n", off / outline,
              off_eight / outline, off_one / outline);
  CHECK(off_eight * 3 < off_one);

  // Nothing there but sky behind: all of the ball. And the street alone against itself: nothing.
  const DepthFrame ball = DrawDepth(s, s.pose, s.fov, 96, 54, true);
  DepthFrame sky = ball;
  std::fill(sky.near_weight.begin(), sky.near_weight.end(), uint16_t{0});
  std::vector<uint8_t> covers;
  CHECK(CutOut(ball, sky, &covers));
  size_t covered = 0, there = 0;
  for (size_t i = 0; i < covers.size(); ++i) {
    covered += covers[i] ? 1 : 0;
    there += ball.near_weight[i] ? 1 : 0;
  }
  CHECK(covered == there && covered > 1000);
  for (const float across : {-0.5f, 0.3f, 0.5f}) {
    const FlyPose moved = NudgedByPixels(s.pose, s.fov, 216, across, -across);
    CHECK(CutOut(DrawDepth(s, moved, s.fov, 256, 144, false), DrawDepth(s, s.pose, s.fov, 256, 144, false), &covers));
    CHECK(std::count(covers.begin(), covers.end(), uint8_t{255}) == 0);
  }
  CHECK(!CutOut(ball, DrawDepth(s, s.pose, s.fov, 95, 54, false), &covers));
}

// Far wires and leaves are in one reading of the depth and not in the next. Only what stands by those cut out is theirs;
// of them, what they hold and a vehicle's far end nothing is lost.
void OnlyWhatIsByThem() {
  Street s = AStreet();
  s.pose.roll = 0.2f;
  const uint32_t w = 256, h = 144;
  const FlyPose parts[] = {s.pose, NudgedByPixels(s.pose, s.fov, h, 60, -20)};   // the picture's middle, and a part beside it
  for (const FlyPose& pose : parts) {
    const DepthFrame without = DrawDepth(s, pose, s.fov, w, h, false);
    DepthFrame with = DrawDepth(s, pose, s.fov, w, h, true);
    std::vector<uint8_t> his;
    CHECK(CutOut(with, without, &his));
    const auto count = [](const std::vector<uint8_t>& covers) { return std::count(covers.begin(), covers.end(), uint8_t{255}); };
    CHECK(count(his) > 2000);
    // Wires 45 m away, in front of the sky.
    DepthFrame wire;
    CHECK(PackDepth({static_cast<float>((1 / 45.0 - 1 / kGames.far_plane) / (1 / kGames.near_plane - 1 / kGames.far_plane))}, 1, 1, kGames, &wire));
    size_t strung = 0;
    for (uint32_t y = 2; y < h; y += 9) {
      for (uint32_t x = 0; x < w; ++x) {
        if (with.near_weight[static_cast<size_t>(y) * w + x]) continue;
        with.near_weight[static_cast<size_t>(y) * w + x] = wire.near_weight[0];
        ++strung;
      }
    }
    CHECK(strung > 500);
    std::vector<uint8_t> covers;
    CHECK(CutOut(with, without, &covers) && count(covers) == count(his) + static_cast<ptrdiff_t>(strung));
    // The ball is a person whose middle is 2 m off it to the side: what is that far out, a long weapon's end, stays.
    CutView view{pose, s.fov, {}};
    CutPlace person;
    person.at[0] = static_cast<float>(s.ball_at.x + 2);
    person.at[1] = static_cast<float>(s.ball_at.y);
    person.at[2] = static_cast<float>(s.ball_at.z);
    person.reach = kPersonReach;
    view.places = {person};
    CHECK(CutOut(with, without, &covers, &view) && covers == his);
    // Its near side is `radius` from its middle, to a few centimetres: the places are the level's.
    CutPlace middle;
    middle.at[0] = static_cast<float>(s.ball_at.x);
    middle.at[1] = static_cast<float>(s.ball_at.y);
    middle.at[2] = static_cast<float>(s.ball_at.z);
    middle.reach = static_cast<float>(s.radius) + 0.02f;
    view.places = {middle};
    CHECK(CutOut(with, without, &covers, &view) && covers == his);
    view.places[0].reach = static_cast<float>(s.radius) - 0.02f;
    CHECK(CutOut(with, without, &covers, &view) && count(covers) == 0);
    // One of two is enough, and with nobody there nothing is anyone's.
    view.places = {middle, CutPlace{}};
    CHECK(CutOut(with, without, &covers, &view) && covers == his);
    view.places.clear();
    CHECK(CutOut(with, without, &covers, &view) && count(covers) == 0);
  }
  // From a vehicle's middle to a corner of its box, and more: a car, a bus, an airliner.
  for (const float length : {4.7f, 12.0f, 60.0f}) {
    const float width = length < 20 ? length * 0.3f : length;
    const float corner = 0.5f * std::sqrt(length * length + width * width);
    CHECK(VehicleReach(length, width) > corner + 2 && VehicleReach(length, width) < corner + 4);
  }
}

void WhatDoesNotFit() {
  CoverMean mean;
  Plane out;
  CHECK(!mean.Mean(&out));
  const std::vector<uint8_t> covers(6, 255);
  CHECK(!mean.Add(covers, 2, 2, 4, 4));
  CHECK(mean.Add(covers, 3, 2, 6, 4) && !mean.Add(covers, 3, 2, 6, 5) && mean.count() == 1);
  CHECK(mean.Mean(&out) && out.width == 6 && out.value.size() == 24 && out.value[0] == 1.0f);
  mean.Clear();
  CHECK(mean.count() == 0 && !mean.Mean(&out));
  CHECK(!DepthPlane({}, 4, 4, &out));

  // Pieces of a few pixels go, what hangs together stays.
  Plane matte{20, 10, std::vector<float>(200, 0.0f)};
  matte.value[3 * 20 + 3] = 1;
  matte.value[4 * 20 + 4] = 0.5f;   // corner to corner: two
  for (int y = 5; y < 9; ++y) {
    for (int x = 10; x < 15; ++x) matte.value[static_cast<size_t>(y) * 20 + x] = 0.7f;
  }
  DropSpecks(3, &matte);
  CHECK(matte.value[3 * 20 + 3] == 0 && matte.value[4 * 20 + 4] == 0 && matte.value[5 * 20 + 10] == 0.7f);
  CHECK(LeastPiece(3840, 2160) == 103);
}

void TheDepth() {
  const Street s = AStreet();
  const uint32_t w = 384, h = 216;
  std::vector<DepthFrame> frames;
  for (int i = 0; i < 8; ++i) {
    float across = 0, down = 0;
    SampleOffset(i, &across, &down);
    frames.push_back(DrawDepth(s, NudgedByPixels(s.pose, s.fov, h, across, down), s.fov, 256, 144, true));
  }
  Plane depth;
  CHECK(DepthPlane(frames, w, h, &depth));
  const Plane truth = TrueDepth(s, s.pose, s.fov, w, h, true);
  // Nowhere a distance at which nothing is: each is of the street beside it.
  int wrong = 0, between = 0;
  for (uint32_t y = 1; y + 1 < h; ++y) {
    for (uint32_t x = 1; x + 1 < w; ++x) {
      const float here = depth.value[static_cast<size_t>(y) * w + x];
      float best = 1e9f;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) best = std::min(best, std::fabs(here / truth.value[(y + dy) * w + x + dx] - 1));
      }
      // Far off the ground runs away by metres from one row to the next.
      if (truth.value[static_cast<size_t>(y) * w + x] > 20) continue;
      if (best > 0.05f) ++between;
      if (std::fabs(here / truth.value[static_cast<size_t>(y) * w + x] - 1) > 0.1f) ++wrong;
    }
  }
  CHECK(between == 0);
  CHECK(wrong < 300);   // the ball's outline, a pixel of it

  Plane16 coded;
  CodePlane(Plane{4, 1, {0.0f, 25.0f, 50.0f, 900.0f}}, 50.0f, &coded);
  CHECK(coded.value[0] == 0 && std::abs(coded.value[1] - 32768) <= 1 && coded.value[2] == 65535 && coded.value[3] == 65535);
}

void JoinedFromParts() {
  const uint32_t w = 192, h = 108;
  for (int parts = 2; parts <= 3; ++parts) {
    const float overlap = 0.12f;
    const auto joined = [&](const Street& s, bool depth, Plane* out) {
      const std::vector<StillPart> plan = PlanStillParts(s.pose, s.fov, 16.0f / 9, parts, overlap);
      std::vector<Plane> planes;
      for (const StillPart& part : plan) {
        if (depth) {
          planes.push_back(TrueDepth(s, part.pose, part.fov, w, h, false));
        } else {
          planes.push_back(MatteOf(s, part.pose, part.fov, w, h, 8));
        }
      }
      CHECK(JoinStillPlanes(s.pose, s.fov, parts, overlap, plan, planes, depth, out));
      CHECK(out->width == w * parts && out->height == h * parts);
      planes.pop_back();
      Plane none;
      CHECK(!JoinStillPlanes(s.pose, s.fov, parts, overlap, plan, planes, depth, &none));
    };
    // A wall square to the whole's view, before anything else: one distance all over, though every part looks at it
    // from the side.
    const Street wall = AStreet(1.1);
    Plane depth;
    joined(wall, true, &depth);
    float least = 1e9f, most = 0;
    for (const float metres : depth.value) {
      least = std::min(least, metres);
      most = std::max(most, metres);
    }
    CHECK_NEAR(least, 1.1, 0.002);
    CHECK_NEAR(most, 1.1, 0.002);
    // The ball's matte, across the seams.
    const Street s = AStreet();
    Plane matte;
    joined(s, false, &matte);
    const Plane truth = TrueCover(s, s.pose, s.fov, w * parts, h * parts);
    double off = 0, area = 0;
    for (size_t i = 0; i < truth.value.size(); ++i) {
      off += std::fabs(matte.value[i] - truth.value[i]);
      area += truth.value[i];
    }
    CHECK(off / (2 * std::sqrt(kPi * area)) < 0.7);   // twice taken bilinear, as the picture is
  }
}

// The matte bent and made smaller lies on the picture bent and made smaller by the export: a white ball on black, whose
// picture is its matte.
void OnThePicture() {
  const Street s = AStreet();
  for (const bool portrait : {false, true}) {
    for (const float fisheye : {0.0f, 0.4f, 0.9f}) {
      const Plane truth = TrueCover(s, s.pose, s.fov, 384, 216);
      Picture16 picture{384, 216, {}};
      for (const float there : truth.value) picture.rgb.insert(picture.rgb.end(), size_t{3}, Coded16(there));
      Grade grade;
      grade.fisheye = fisheye;
      GradePicture(grade, 0, &picture, portrait);
      Plane matte = truth, metres = truth;
      BendPlane(fisheye, portrait, false, &matte);
      BendPlane(fisheye, portrait, true, &metres);
      const uint32_t out_w = portrait ? 90 : 256, out_h = portrait ? 160 : 144;
      std::vector<uint16_t> small;
      ShrinkRgb16(picture.rgb.data(), 384, 216, 384, out_w, out_h, &small);
      Plane there, nearest;
      ShrinkPlane(matte, out_w, out_h, false, &there);
      ShrinkPlane(metres, out_w, out_h, true, &nearest);
      CHECK(there.value.size() == small.size() / 3 && nearest.value.size() == there.value.size());
      double off = 0, area = 0, off_nearest = 0;
      for (size_t i = 0; i < there.value.size(); ++i) {
        const double lit = Linear16(small[i * 3]);
        off += std::fabs(there.value[i] - lit);
        off_nearest += std::fabs(nearest.value[i] - lit);
        area += lit;
      }
      const double outline = 2 * std::sqrt(kPi * area);
      CHECK(area > 300);
      CHECK(off / outline < 0.2);   // of a pixel: the picture is bent in its code values, not in light
      CHECK(off_nearest / outline < 0.6);
    }
  }
  // The same size: nothing changes.
  const Plane a{5, 3, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}};
  Plane b;
  ShrinkPlane(a, 5, 3, true, &b);
  CHECK(b.value == a.value);
  ShrinkPlane(a, 5, 3, false, &b);
  for (size_t i = 0; i < a.value.size(); ++i) CHECK_NEAR(b.value[i], a.value[i], 1e-4);
}

void TheGreenScreen() {
  const Street s = AStreet();
  const uint32_t w = 384, h = 216;
  const Plane matte = TrueCover(s, s.pose, s.fov, w, h);
  // A bright street behind a dark red ball, mixed at its outline as light mixes, the ball's shadow on the street below.
  const float ball[3] = {0.20f, 0.03f, 0.02f}, street[3] = {0.55f, 0.60f, 0.70f};
  Picture16 picture{w, h, {}}, clean{w, h, {}};
  for (size_t i = 0; i < matte.value.size(); ++i) {
    const float shade = i / w > h * 2 / 3 ? 0.6f : 1.0f;
    for (int c = 0; c < 3; ++c) {
      picture.rgb.push_back(Coded16(ball[c] * matte.value[i] + street[c] * shade * (1 - matte.value[i])));
      clean.rgb.push_back(Coded16(street[c]));
    }
  }
  Picture16 alone;
  CHECK(OffThePlate(picture, clean, matte, &alone));
  // At the outline it is the ball's own colour, but where its shadow makes the street darker than the plate; there it
  // is darker, never lighter.
  double off = 0;
  int edge = 0;
  for (size_t i = 0; i < matte.value.size(); ++i) {
    if (matte.value[i] <= 0.1f) continue;
    const double red = Linear16(alone.rgb[i * 3]), blue = Linear16(alone.rgb[i * 3 + 2]);
    CHECK(red < ball[0] + 0.01 && blue < ball[2] + 0.01);
    if (i / w > h * 2 / 3 || matte.value[i] >= 1) continue;
    off = std::max(off, std::fabs(red - ball[0]) + std::fabs(blue - ball[2]));
    ++edge;
  }
  CHECK(edge > 100);
  CHECK(off < 0.01);
  // Beyond the outline its colour goes on for a few pixels, and the street is not there.
  for (uint32_t y = 0; y < h * 2 / 3; ++y) {
    for (uint32_t x = 1; x + 1 < w; ++x) {
      const size_t i = static_cast<size_t>(y) * w + x;
      if (matte.value[i] == 0 && (matte.value[i - 1] > 0.1f || matte.value[i + 1] > 0.1f)) CHECK(Linear16(alone.rgb[i * 3 + 2]) < 0.1);
    }
  }
  // The strongest grade leaves the green as it is.
  Grade grade;
  grade.exposure = 1.2f;
  grade.sharpness = 2.0f;
  grade.fade = 0.3f;
  grade.vignette = true;
  grade.grain = true;
  grade.grain_amount = 8;
  CubeLut lut;   // a film's LUT, which would make red of it
  lut.size = 2;
  for (int i = 0; i < 8; ++i) lut.table.insert(lut.table.end(), {1.0f, 0.2f, i / 7.0f});
  grade.lut = std::make_shared<const CubeLut>(lut);
  CHECK(LutShows(grade) == 1.0f);
  GradePicture(grade, 0, &alone);
  CHECK(LayOnGreen(matte, &alone));
  int of_green = 0;
  for (size_t i = 0; i < matte.value.size(); ++i) {
    if (matte.value[i] > 0) continue;
    for (int c = 0; c < 3; ++c) CHECK(alone.rgb[i * 3 + c] == kGreenScreen[c] * 257);
    ++of_green;
  }
  CHECK(of_green > 10000);
  Plane small{4, 4, std::vector<float>(16, 0.0f)};
  CHECK(!LayOnGreen(small, &alone));
  CHECK(!OffThePlate(picture, clean, small, &alone));
}

// A still of 3 x 3 views and 64 frames a view takes some 7000 of the game's frames, in each of which a standing world creeps:
// of one moment all the same. One frame of a world that runs is not.
void OfOneMoment() {
  const double crept = 0.057;
  CHECK(MovedApart(crept, crept) == 0);
  CHECK(MovedApart(0, 1e-4) == 0 && MovedApart(0.003, 1e-4) == 0);
  CHECK_NEAR(MovedApart(crept + 1.0 / 30, crept), 1.0 / 30, 1e-9);
}

}  // namespace

int main() {
  TheirNames();
  OfOneMoment();
  TheSizesItIsReadAt();
  TheShapesItIsReadAt();
  ThePackedDepth();
  TheMatte();
  OnlyWhatIsByThem();
  WhatDoesNotFit();
  TheDepth();
  JoinedFromParts();
  OnThePicture();
  TheGreenScreen();
  return test::Finish("layers");
}
