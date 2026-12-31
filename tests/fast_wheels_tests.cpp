// The shutter that is opened for a video's wheels (core/fast_wheels.h): for the shots in which a vehicle near the camera goes
// so fast that its wheels would seem to stand still, and for no others.

#include <cmath>
#include <vector>

#include "check.h"
#include "core/fast_wheels.h"
#include "core/wheel_sample.h"

namespace {

using namespace gta6d;

constexpr int kFps = 60;

// Along the x axis at `speed` metres a second.
DriveTrack Along(double seconds, double speed) {
  DriveTrack track;
  track.fps = kFps;
  for (int f = 0; f <= static_cast<int>(seconds * kFps); ++f) {
    VehiclePose pose;
    pose.position[0] = static_cast<float>(f * speed / kFps);
    track.poses.push_back(pose);
    track.travel.push_back(pose.position[0]);
  }
  return track;
}

std::vector<WheelPicture> Pictures(double seconds, int rate, float away) {
  std::vector<WheelPicture> out;
  const double step = static_cast<double>(kFps) / rate;
  for (int i = 0; i < static_cast<int>(seconds * rate); ++i) {
    WheelPicture one;
    one.frame = i * step;
    one.next = (i + 1) * step;
    one.eye[1] = away;
    out.push_back(one);
  }
  return out;
}

int Open(const std::vector<char>& open) {
  int n = 0;
  for (const char one : open) n += one ? 1 : 0;
  return n;
}

void AWheelsTurn() {
  const DriveTrack track = Along(4, 10);
  CHECK(std::fabs(WheelTurn(track, 0, 2.5) - (10.0 / 24 / 0.34 * 57.29578)) <= 0.05);   // the one that was measured in the game: 70 degrees
  CHECK(std::fabs(WheelTurn(track, 60, 61) - 28.09) <= 0.05);
  CHECK(std::fabs(WheelTurn(track, 10, 10) - 0.0) <= 1e-6);
  CHECK(std::fabs(WheelTurn(track, 9000, 9001) - 0.0) <= 1e-6);   // past its end
  const DriveTrack none;
  CHECK(WheelTurn(none, 0, 1) == 0);
  DriveTrack back = Along(4, -10);
  CHECK(WheelTurn(back, 0, 2.5) > 60);
  DriveTrack put = Along(4, 1);   // put 40 m on at a cut: its wheels did not turn by that
  for (size_t f = 120; f < put.travel.size(); ++f) put.travel[f] += 40;
  CHECK(std::fabs(WheelTurn(put, 118, 120.5) - 0.0) <= 1e-6);
  // A burnout on the spot, from second 1 to 2: its tires smoke, and its wheels are no still ones.
  DriveTrack burns = Along(4, 0);
  burns.burnout_frames = {60, 120};
  CHECK(WheelTurn(burns, 20, 22.5) == 0 && WheelTurn(burns, 80, 82.5) > 90 && WheelTurn(burns, 130, 132.5) == 0);
  CHECK(std::fabs(SlipAt(burns, 300) - WheelSlip::kBurns * kWheelRadius) < 1e-3);
  // ... and one that was recorded with its wheels. What only rolls slips by nothing.
  DriveTrack recorded = Along(4, 10);
  for (int i = 0; i <= 80; ++i) {
    WheelSample is;
    is.time = static_cast<float>(i) * 0.05f;
    is.valid = true;
    for (float& one : is.omega) one = 10 / kWheelRadius;
    if (i >= 40) is.omega[2] = is.omega[3] = 60;
    recorded.wheels.push_back(is);
  }
  CHECK(std::fabs(SlipAt(recorded, 100)) < 0.05 && SlipAt(recorded, 180) > 8);
}

void OnlyWhereAWheelGoesTooFast() {
  const DriveTrack fast = Along(4, 10), slow = Along(4, 1.5);
  const std::vector<WheelPicture> film = Pictures(3, 24, 8), smooth = Pictures(3, 60, 8), far_off = Pictures(3, 24, 400);
  CHECK(Open(OpenForWheels(film, {{&fast, nullptr}})) == 72);
  CHECK(Open(OpenForWheels(film, {{&slow, nullptr}})) == 0);
  CHECK(Open(OpenForWheels(film, {})) == 0);
  CHECK(Open(OpenForWheels(film, {{nullptr, nullptr}})) == 0);
  CHECK(Open(OpenForWheels(far_off, {{&fast, nullptr}})) == 0);   // nobody sees its wheels from there
  std::vector<WheelPicture> close = far_off;                        // but through a long lens
  for (WheelPicture& one : close) one.fov = 6;
  CHECK(Open(OpenForWheels(close, {{&fast, nullptr}})) == 72);
  const DriveTrack town = Along(4, 6);
  CHECK(Open(OpenForWheels(smooth, {{&town, nullptr}})) == 0);     // at 60 a second a wheel is seen to turn in town
  CHECK(Open(OpenForWheels(film, {{&town, nullptr}})) == 72);
  DriveTrack flies = Along(4, 30);
  flies.flies = true;
  CHECK(Open(OpenForWheels(film, {{&flies, nullptr}})) == 0);
}

// All of a shot, from cut to cut: a blur that comes and goes within one would be seen.
void AWholeShot() {
  const DriveTrack fast = Along(4, 10);
  std::vector<WheelPicture> film = Pictures(3, 24, 8);
  for (size_t i = 24; i < film.size(); ++i) film[i].eye[1] = 500;
  film[24].cuts = film[48].cuts = true;
  for (size_t i = 60; i < film.size(); ++i) film[i].eye[1] = 8;   // near again in the last shot's second half
  const std::vector<char> open = OpenForWheels(film, {{&fast, nullptr}});
  CHECK(open.size() == 72);
  for (size_t i = 0; i < open.size(); ++i) CHECK((open[i] != 0) == (i < 24 || i >= 48));
}

// Nobody in a vehicle sees its wheels, nor does a lens that looks away from it.
void OnlyWhatTheLensSees() {
  const DriveTrack fast = Along(4, 20);
  std::vector<WheelPicture> film = Pictures(1, 24, 8);
  for (WheelPicture& one : film) {
    const VehiclePose& pose = fast.poses[static_cast<size_t>(one.frame)];
    std::copy(pose.position, pose.position + 3, one.eye);
    one.eye[0] += 0.5f;
    one.eye[1] += 1.0f;
  }
  CHECK(Open(OpenForWheels(film, {{&fast, nullptr}})) == 0);
  for (WheelPicture& one : film) one.eye[0] += 9.0f;   // beside it, and it sees all round
  CHECK(Open(OpenForWheels(film, {{&fast, nullptr}})) == 24);
  for (WheelPicture& one : film) one.looks[0] = -1.0f;   // towards it
  CHECK(Open(OpenForWheels(film, {{&fast, nullptr}})) == 24);
  for (WheelPicture& one : film) one.looks[0] = 1.0f;    // away from it
  CHECK(Open(OpenForWheels(film, {{&fast, nullptr}})) == 0);
}

void NotWhileItIsAway() {
  const DriveTrack fast = Along(4, 10);
  const std::vector<WheelPicture> film = Pictures(3, 24, 8);
  Away gone;
  gone.from = 0;
  gone.until = 600;
  const std::vector<Away> away{gone};
  CHECK(Open(OpenForWheels(film, {{&fast, &away}})) == 0);
}

}  // namespace

// In a burnout the car goes nowhere and its rear wheels turn: they gather speed, go on at one pace, and stop with it where they are.
void SpinsOnTheSpot() {
  WheelSlip slip;
  float before = 0, went = 0;
  for (int i = 0; i < 240; ++i) {
    slip.Step(i < 120, 1 / 60.0);
    went += std::fabs(std::remainder(slip.turned() - before, 6.28318531f));
    before = slip.turned();
    if (i == 60) CHECK(slip.rate() == WheelSlip::kBurns);
  }
  CHECK(slip.rate() == 0 && went > 60 && went < 100);
  const float stands = slip.turned();
  slip.Step(false, 1 / 60.0);
  CHECK(slip.turned() == stands);
  slip.Step(true, 5);   // the playhead is put into the middle of one
  CHECK(slip.rate() == WheelSlip::kBurns && slip.turned() == stands);
  CHECK(!SlipsInABurnout(0, 4) && !SlipsInABurnout(1, 4) && SlipsInABurnout(2, 4) && SlipsInABurnout(3, 4) && SlipsInABurnout(1, 2));
}

int main() {
  AWheelsTurn();
  SpinsOnTheSpot();
  OnlyWhereAWheelGoesTooFast();
  AWholeShot();
  OnlyWhatTheLensSees();
  NotWhileItIsAway();
  return test::Finish("fast_wheels_tests");
}
