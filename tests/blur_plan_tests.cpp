// A video's motion blur (core/blur_plan.h, core/render_samples.h, core/open_shutter.h): how many of the game's frames each picture is
// made of, their light, their moments, and that nobody is seen at two places at a cut.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <vector>

#include "check.h"
#include "core/blur_plan.h"
#include "core/drive_plan.h"
#include "core/open_shutter.h"
#include "core/render_samples.h"

namespace {

using namespace gta6d;

constexpr int kFps = 60;               // the film's
constexpr double kAspect = 16.0 / 9;
constexpr double kNever = std::numeric_limits<double>::quiet_NaN();

BlurView Looking(float x, float y, float z, float yaw = 0) {
  BlurView view;
  view.pose.position[0] = x;
  view.pose.position[1] = y;
  view.pose.position[2] = z;
  view.pose.yaw = yaw;
  return view;
}

// A thing that goes along x at `speed`, `away` metres in front of a camera at the origin that looks along -z.
BlurThing Crossing(double speed, float away, bool limbs = false) {
  BlurThing thing;
  thing.at = [=](double frame, float place[3], float* heading) {
    place[0] = static_cast<float>(speed * frame / kFps);
    place[1] = 0;
    place[2] = -away;
    *heading = 0;
  };
  thing.limbs = limbs;
  return thing;
}

// A picture of a video of `rate` pictures a second, its shutter half open, the camera still.
BlurPicture Still(double rate = 24) {
  BlurPicture one;
  one.opens = -0.25 * kFps / rate;
  one.closes = -one.opens;
  one.from = one.to = Looking(0, 0, 0);
  one.world = (one.closes - one.opens) / kFps;
  return one;
}

double Focal(double fov) { return 540.0 / std::tan(fov / 2 * 3.14159265358979 / 180); }

void NothingMoves() {
  CHECK(PixelsMoved(Still(), {}, kFps, kAspect) < 0.01f);
  CHECK(SamplesFor(0) == 1 && SamplesFor(0.9f) == 1 && SamplesFor(std::nanf("")) == 1);
  CHECK(PixelsMoved(Still(), {Crossing(0, 6)}, kFps, kAspect) < 0.01f);
}

// Two of a picture's frames are a few pixels apart at most, and a longer way has more of them.
void NoGhosts() {
  int before = 1;
  for (float pixels = 1; pixels <= 2000; pixels += 0.5f) {
    const int samples = SamplesFor(pixels);
    CHECK(samples >= before && samples >= 2 && samples <= kMostFittedSamples);
    if (pixels <= kFittedEvenly) CHECK(pixels / samples < kFittedApart);
    // Past that the steps are as faint as they are wide: what one frame adds is never more than a 12th of the picture.
    else CHECK(samples >= 12 && (samples == kMostFittedSamples || pixels / samples <= 18.0f));
    before = samples;
  }
  CHECK(SamplesFor(8) == 3 && SamplesFor(32) == 7 && SamplesFor(64) == 12 && SamplesFor(5000) == kMostFittedSamples);
}

void WhatGoesHowFar() {
  // A car at 20 m/s ten metres away: 42 cm while the shutter is open.
  const double metre = Focal(50) / 10;
  const float car = PixelsMoved(Still(), {Crossing(20, 10)}, kFps, kAspect);
  CHECK(std::fabs(car - 20.0 / 48 * metre) < 0.5);
  CHECK(SamplesFor(car) == 10);   // 48 pixels: six apart at most, and one more
  // Twice the pictures a second: half as far.
  CHECK(std::fabs(PixelsMoved(Still(48), {Crossing(20, 10)}, kFps, kAspect) - car / 2) < 0.5);
  // Behind the camera, or far to the side of its picture: nobody sees it.
  CHECK(PixelsMoved(Still(), {Crossing(20, -10)}, kFps, kAspect) < 0.01f);
  BlurThing aside = Crossing(20, 10);
  aside.at = [](double frame, float place[3], float* heading) {
    place[0] = static_cast<float>(60 + 20 * frame / kFps);
    place[1] = 0;
    place[2] = -10;
    *heading = 0;
  };
  CHECK(PixelsMoved(Still(), {aside}, kFps, kAspect) < 0.01f);
  // Out of the scene.
  BlurThing gone = Crossing(20, 10);
  gone.there = [](double) { return false; };
  CHECK(PixelsMoved(Still(), {gone}, kFps, kAspect) < 0.01f);
  // Somebody who stands still moves their hands, and those of one who runs go twice as far as they do.
  const float stands = PixelsMoved(Still(), {Crossing(0, 2, true)}, kFps, kAspect), runs = PixelsMoved(Still(), {Crossing(5, 4, true)}, kFps, kAspect);
  CHECK(stands > 3 && stands < 10 && runs > 1.9 * 5.0 / 48 * Focal(50) / 4);
  // In a freeze nothing of the film goes, and the camera does.
  BlurPicture frozen = Still();
  frozen.world = 0;
  CHECK(PixelsMoved(frozen, {Crossing(0, 2, true)}, kFps, kAspect) < 0.01f);
  frozen.to = Looking(0, 0, 0, 0.05f);
  CHECK(PixelsMoved(frozen, {}, kFps, kAspect) > 0.05 * Focal(50));
}

// The camera goes along with a car: the car stands on the picture, and the street flies past.
void TheCameraGoesAlong() {
  BlurPicture along = Still();
  const float half = static_cast<float>(20.0 / 48 / 2);
  along.from = Looking(-half, 0, 0);
  along.to = Looking(half, 0, 0);
  const float with = PixelsMoved(along, {Crossing(20, 6)}, kFps, kAspect);
  CHECK(std::fabs(with - 20.0 / 48 * Focal(50) / 6) < 1);   // what stands beside the car
  CHECK(std::fabs(PixelsMoved(along, {}, kFps, kAspect) - 20.0 / 48 * Focal(50) / kSurroundsUsual) < 1);
  // A zoom moves the edges.
  BlurPicture zoom = Still();
  zoom.to.fov = 45;
  CHECK(PixelsMoved(zoom, {}, kFps, kAspect) > 50);
}

DriveTrack Drives(double speed, double lateral = 0) {
  DriveTrack track;
  track.fps = kFps;
  for (int f = 0; f <= 4 * kFps; ++f) {
    VehiclePose pose;
    pose.position[0] = static_cast<float>(lateral + f * speed / kFps);
    pose.position[2] = -5;
    pose.heading = 1.5707963f;   // along its way
    track.poses.push_back(pose);
    track.travel.push_back(static_cast<float>(f * speed / kFps));
  }
  return track;
}

BlurThing OnATrack(const std::shared_ptr<const DriveTrack>& track) {
  BlurThing car;
  car.half = 2.2f;
  car.at = [track](double frame, float place[3], float* heading) {
    const VehiclePose pose = TrackAt(*track, frame);
    std::copy_n(pose.position, 3, place);
    *heading = pose.heading;
  };
  car.rolled = [track](double frame) { return static_cast<double>(TrackTravelAt(*track, frame)); };
  return car;
}

// The wheels of a car the camera keeps to: the car stands on the picture and they turn.
void ItsWheelsTurn() {
  const auto track = std::make_shared<DriveTrack>(Drives(10));
  BlurPicture one;
  one.opens = 60;
  one.closes = 61.25;
  one.world = 1.25 / kFps;
  one.from = Looking(10, 0, 0);
  one.to = Looking(static_cast<float>(61.25 * 10 / kFps), 0, 0);
  BlurThing car = OnATrack(track);
  const double rim = 10 * 1.25 / kFps * 0.75 * Focal(50) / 5;
  CHECK(rim > 30);
  CHECK(PixelsMoved(one, {car}, kFps, kAspect) >= rim - 0.1);
  CHECK(SamplesFor(static_cast<float>(rim)) >= 8);   // four were four times its spokes
  // However fast, a wheel's smear is once round at most.
  const auto mad = std::make_shared<DriveTrack>(Drives(0));
  for (size_t f = 0; f < mad->travel.size(); ++f) mad->travel[f] = static_cast<float>(f);
  BlurPicture stands = one;
  stands.from = stands.to = Looking(0, 0, 0);
  CHECK(PixelsMoved(stands, {OnATrack(mad)}, kFps, kAspect) < 2 * 3.15 * 0.34 * 0.75 * Focal(50) / 5 + 1);
}

// Within a shot the number halves at most from one picture to the next; over a cut it is each shot's own.
void NoBlurComesInOneStep() {
  const auto at = [](int i) {
    BlurPicture one = Still();
    one.cuts = i == 40;
    if (i == 20 || i >= 40) one.to = Looking(0, 0, 0, 0.4f);
    return one;
  };
  FittedSamples fitted(80, kFps, kAspect, {}, at);
  std::vector<int> n;
  for (int i = 0; i < 80; ++i) n.push_back(fitted.Of(i));
  CHECK(n[20] == 32 && n[19] == 16 && n[21] == 16 && n[18] == 8 && n[15] == 1 && n[25] == 1 && n[39] == 1 && n[40] == 32);
  for (int i = 1; i < 80; ++i) {
    if (i != 40) CHECK(2 * n[i] >= n[i - 1] && 2 * n[i - 1] >= n[i]);
  }
  // Asked for from the end, they are the same; and beside the video there are none.
  FittedSamples back(80, kFps, kAspect, {}, at);
  for (int i = 79; i >= 0; --i) CHECK(back.Of(i) == n[static_cast<size_t>(i)]);
  CHECK(fitted.Of(-1) == 1 && fitted.Of(80) == 1 && std::isnan(fitted.Jump(500)));
  // The city's own traffic, of which the film knows nothing.
  FittedSamples among(4, kFps, kAspect, {}, [](int) { return Still(); }, kLeastAmongOthers);
  CHECK(among.Of(2) == kLeastAmongOthers);
  FittedSamples freeze(4, kFps, kAspect, {}, [](int) { BlurPicture one = Still(); one.world = 0; return one; }, kLeastAmongOthers);
  CHECK(freeze.Of(2) == 1);
}

// A recorded scene cuts while the shutter is open: the car is at one place in the picture, not at both.
void NobodyIsAtTwoPlaces() {
  auto track = std::make_shared<DriveTrack>(Drives(3));
  for (size_t f = 100; f < track->poses.size(); ++f) track->poses[f].position[0] += 40;
  for (const double frame : {99.7, 100.2}) {
    for (const int samples : {2, 7, 32}) {
      OpenShutter open(frame, 2.5, samples, 0.5f, false);
      BlurPicture one;
      one.opens = open.Opens();
      one.closes = open.Closes();
      one.world = (one.closes - one.opens) / kFps;
      one.from = one.to = Looking(5, 0, 10);
      double jump = kNever;
      const float moved = PixelsMoved(one, {OnATrack(track)}, kFps, kAspect, &jump);
      if (frame > 100 && std::isnan(jump)) continue;   // it is out of the picture all the while
      CHECK(jump >= 99 && jump <= 100.01);   // its poses lie a frame apart
      CHECK(moved < 20);   // no way it goes
      open.KeepBeside(jump);
      const bool after = jump <= frame + OpenShutter::kBesideACut;
      double before = -1;
      for (int j = 0; j < samples; ++j) {
        const double at = open.Moment(j);
        CHECK((after ? at >= jump : at <= jump) && at > before);
        before = at;
      }
      CHECK(open.Opens() >= one.opens && open.Closes() <= one.closes && open.Closes() > open.Opens());
    }
  }
  // Nobody is, or not in this picture: as it was.
  OpenShutter open(50, 2.5, 8, 0.5f, false), same(50, 2.5, 8, 0.5f, false);
  open.KeepBeside(kNever);
  open.KeepBeside(60);
  for (int j = 0; j < 8; ++j) CHECK(open.Moment(j) == same.Moment(j));
  CHECK(std::fabs(open.Opens() - 49.375) < 1e-9 && std::fabs(open.Closes() - 50.625) < 1e-9);
}

// Half a frame's time, round the picture's own moment, whatever the number: pictures of 3 and of 32 frames follow each other evenly.
void TheMiddleStays() {
  for (int samples = 2; samples <= kMostFittedSamples; ++samples) {
    double sum = 0;
    for (int j = 0; j < samples; ++j) sum += ShutterOffset(j, samples, 0.5f);
    CHECK(std::fabs(sum) < 1e-9);
    CHECK(std::fabs(ShutterOffset(1, samples, 0.5f) - ShutterOffset(0, samples, 0.5f) - 0.5 / samples) < 1e-12);
    // And the camera's nudges within a pixel have their middle on it, or a picture beside another would tremble.
    double across = 0, down = 0;
    for (int j = 0; j < samples; ++j) {
      float a = 0, d = 0;
      SampleOffset(j, samples, &a, &d);
      CHECK(std::fabs(a) < 1 && std::fabs(d) < 1);
      across += a;
      down += d;
    }
    CHECK(std::fabs(across / samples) < 1e-6 && std::fabs(down / samples) < 1e-6);
  }
  float a = 1, d = 1;
  SampleOffset(0, 1, &a, &d);
  CHECK(a == 0 && d == 0);
}

// Added up in light: half white and half black is half the light, not half the number.
void InLight() {
  const std::vector<uint16_t> white(64 * 64 * 3, 65535), black(64 * 64 * 3, 0);
  LinearMean mean;
  std::vector<uint16_t> out;
  CHECK(mean.Add(white.data(), 64, 64) && mean.Add(black.data(), 64, 64) && mean.Mean(&out));
  CHECK(std::abs(out[0] - Coded16(0.5)) <= 1 && out[0] > 48000);
}

// A lamp that is in a place for a sixteenth of the time is a bright line there, and a picture nothing moves in is as it was.
void ALampDrawsALine() {
  std::vector<uint16_t> shades(256 * 256 * 3);
  for (size_t i = 0; i < 65536; ++i) {
    shades[i * 3] = static_cast<uint16_t>(i);
    shades[i * 3 + 1] = static_cast<uint16_t>((i * 7) & 65535);
    shades[i * 3 + 2] = static_cast<uint16_t>(65535 - i);
  }
  LinearMean same;
  std::vector<uint16_t> out;
  for (int i = 0; i < 9; ++i) CHECK(same.Add(shades.data(), 256, 256, true));
  CHECK(same.Mean(&out));
  int off = 0;
  for (size_t i = 0; i < shades.size(); ++i) off = std::max(off, std::abs(out[i] - shades[i]));
  CHECK(off <= 2);

  const std::vector<uint16_t> lamp(12, 65535), night(12, 0);
  LinearMean plain, drawn;
  for (int i = 0; i < 16; ++i) {
    const uint16_t* one = (i == 3 ? lamp : night).data();
    CHECK(plain.Add(one, 2, 2) && drawn.Add(one, 2, 2, true));
  }
  std::vector<uint16_t> thin, line;
  CHECK(plain.Mean(&thin) && drawn.Mean(&line));
  CHECK(std::fabs(Linear16(thin[0]) - 1.0 / 16) < 1e-3 && std::fabs(Linear16(line[0]) - kStreakPeak / 16) < 1e-3);
  CHECK(!drawn.Add(lamp.data(), 2, 2));   // one way or the other, not both
  drawn.Clear();
  CHECK(drawn.Add(lamp.data(), 2, 2));

  // What is not near white is added up as ever, the change begins without a step, and it goes back.
  float before = 0;
  for (int i = 0; i <= 1000; ++i) {
    const float light = i / 1000.0f, taken = StreakLight(light);
    CHECK(i == 0 || taken > before);
    CHECK(light > kStreakFrom || taken == light);
    CHECK(std::fabs(StreakShown(taken) - light) < 1e-5);
    before = taken;
  }
  CHECK(std::fabs(StreakLight(1) - kStreakPeak) < 1e-4 && StreakLight(0.51f) - 0.51f < 0.001f);
}

// Quality tiers scale temporal sampling across 24, 30 and 60 FPS for fast wheels, burnouts,
// camera pans and moving actors while keeping still frames at 1 and never blending across cuts.
void QualityTiersAndRates() {
  for (const float px : {0.0f, 0.5f}) {
    for (const MotionBlurQuality q : {MotionBlurQuality::Low, MotionBlurQuality::Medium, MotionBlurQuality::High, MotionBlurQuality::Maximum}) {
      CHECK(SamplesFor(px, q) == 1);
    }
  }
  for (const float px : {20.0f, 60.0f, 180.0f}) {
    const int lo = SamplesFor(px, MotionBlurQuality::Low);
    const int med = SamplesFor(px, MotionBlurQuality::Medium);
    const int hi = SamplesFor(px, MotionBlurQuality::High);
    const int mx = SamplesFor(px, MotionBlurQuality::Maximum);
    CHECK(lo <= med && med <= hi && hi <= mx);
    CHECK(lo <= 8 && med <= 16 && hi <= 32 && mx <= 32);
    CHECK(mx > lo);
  }
  // Stationary burnout and fast wheels at 24, 30 and 60 FPS naturally drive temporal samples through FittedSamples.
  BlurThing burnout;
  burnout.half = 2.2f;
  burnout.at = [](double, float place[3], float* heading) {
    place[0] = 0.0f;
    place[1] = 0.0f;
    place[2] = -4.0f;
    *heading = 1.5707963f;
  };
  burnout.rolled = [](double frame) { return frame / kFps * 35.0 * 0.34; };   // 35 rad/s stationary wheelspin
  for (const double rate : {24.0, 30.0, 60.0}) {
    const float moved = PixelsMoved(Still(rate), {burnout}, kFps, kAspect);
    CHECK(moved > 15.0f);
    CHECK(SamplesFor(moved, MotionBlurQuality::Low) < SamplesFor(moved, MotionBlurQuality::Maximum));
  }
}

}  // namespace

int main() {
  NothingMoves();
  NoGhosts();
  WhatGoesHowFar();
  TheCameraGoesAlong();
  ItsWheelsTurn();
  NoBlurComesInOneStep();
  NobodyIsAtTwoPlaces();
  TheMiddleStays();
  InLight();
  ALampDrawsALine();
  QualityTiersAndRates();
  return test::Finish("blur_plan_tests");
}
