#include "core/vehicle_cue.h"
#include "core/wreck_motion.h"

#include <cmath>
#include <string>

#include "check.h"

using namespace gta6d;

namespace {

// Cues are kept in the order of their frames, none before frame 0, one at a frame.
void CuesAreSettled() {
  std::vector<VehicleCue> cues = {{300, VehicleCueKind::Explode}, {-5, VehicleCueKind::Explode},
                                  {100, VehicleCueKind::Explode}, {300, VehicleCueKind::Explode}};
  SettleVehicleCues(&cues);
  CHECK(cues.size() == 3);
  CHECK(cues[0].frame == 0 && cues[1].frame == 100 && cues[2].frame == 300);
}

void NamesRoundTrip() {
  VehicleCueKind kind;
  CHECK(std::string(VehicleCueName(VehicleCueKind::Explode)) == "explode");
  CHECK(VehicleCueFromName("explode", &kind) && kind == VehicleCueKind::Explode);
  CHECK(!VehicleCueFromName("sink", &kind));
  CHECK(!VehicleCueFromName(nullptr, &kind));
}

// A vehicle is a wreck from its Explode cue's frame on, and whole before it. Fails if the frame is
// excluded, or a cue is read the other way round.
void AWreckFromTheCuesFrameOn() {
  const std::vector<VehicleCue> cues = {{100, VehicleCueKind::Explode}};
  CHECK(!WreckedAt(cues, 0));
  CHECK(!WreckedAt(cues, 99.9));
  CHECK(WreckedAt(cues, 100));
  CHECK(WreckedAt(cues, 5000));
  CHECK(!WreckedAt({}, 5000));
  const std::vector<VehicleCue> two = {{100, VehicleCueKind::Explode}, {400, VehicleCueKind::Explode}};
  CHECK(!WreckedAt(two, 50) && WreckedAt(two, 250) && WreckedAt(two, 450));   // one explosion, the first
}

// A film that plays wrecks it at the cue's frame at once and makes it whole again at once; one that
// stands changes it only after the playhead rested kCueRestNs there. Fails if a dragged playhead is acted
// on at every pixel, or a playing film waits.
void APlayingFilmActsAtOnceAStandingOneAfterARest() {
  const std::vector<VehicleCue> cues = {{100, VehicleCueKind::Explode}};
  CHECK(!WreckWanted(cues, 99, true, false, 0));
  CHECK(WreckWanted(cues, 100, true, false, 0));        // playing: at the frame
  CHECK(!WreckWanted(cues, 50, true, true, 0));          // played back to before it: whole
  CHECK(!WreckWanted(cues, 150, false, false, 0));       // scrubbed past it: not yet
  CHECK(!WreckWanted(cues, 150, false, false, kCueRestNs - 1));
  CHECK(WreckWanted(cues, 150, false, false, kCueRestNs));   // rested: wrecked
  CHECK(WreckWanted(cues, 50, false, true, kCueRestNs - 1));   // crossing back briefly keeps the frozen wreck
  CHECK(WreckWanted(cues, 99.9, false, true, 0));
  // Back to before it costs seconds (the wreck is taken away and the vehicle made again): only after
  // the longer rest, so a row of steps backwards is one of them.
  CHECK(WreckWanted(cues, 50, false, true, kCueRestNs));
  CHECK(WreckWanted(cues, 50, false, true, kCueRewindRestNs - 1));
  CHECK(!WreckWanted(cues, 50, false, true, kCueRewindRestNs));
  CHECK(WreckWanted(cues, 150, false, true, 0));         // nothing changes: it stays a wreck
  CHECK(!WreckWanted(cues, 50, false, false, 0));        // and whole stays whole
  // Under a drag of the ruler the blast follows the playhead forwards, at once (the person scrubs
  // slowly to see it happen), and is never taken back before the drag ends.
  CHECK(WreckWanted(cues, 150, false, false, 0, true));
  CHECK(WreckWanted(cues, 100, false, false, 0, true));
  CHECK(!WreckWanted(cues, 99, false, false, kCueRestNs * 20, true));
  CHECK(WreckWanted(cues, 50, false, true, kCueRewindRestNs * 20, true));
  CHECK(WreckWanted(cues, 150, true, false, 0, true));
  CHECK(!WreckWanted(cues, 50, true, true, 0, true));
}

// Hidden, its explosions are too: nothing blows up, however the playhead comes past the cue. A wreck that is hidden stays
// one past it, and is whole again before it like any other.
void AHiddenOneDoesNotBlowUp() {
  const std::vector<VehicleCue> cues = {{100, VehicleCueKind::Explode}};
  CHECK(!WreckWanted(cues, 100, true, false, 0, false, true));
  CHECK(!WreckWanted(cues, 150, false, false, kCueRestNs, false, true));
  CHECK(!WreckWanted(cues, 150, false, false, 0, true, true));
  CHECK(WreckWanted(cues, 150, true, true, 0, false, true) && WreckWanted(cues, 150, false, true, kCueRestNs, false, true));
  CHECK(!WreckWanted(cues, 50, true, true, 0, false, true));
}

void ExplosionAge() {
  const std::vector<VehicleCue> cues = {{120, VehicleCueKind::Explode}, {240, VehicleCueKind::Explode}};
  CHECK(FirstExplodeFrame({}) == -1);
  CHECK(FirstExplodeFrame(cues) == 120);
  CHECK(ExplosionAgeSeconds(cues, 119.0, 30) < 0.0);
  CHECK(ExplosionAgeSeconds(cues, 120.0, 30) == 0.0);
  CHECK(ExplosionAgeSeconds(cues, 150.0, 30) == 1.0);
}

Motion Going(float x, float y, float z, float turning = 0) {
  Motion motion;
  motion.velocity[0] = x;
  motion.velocity[1] = y;
  motion.velocity[2] = z;
  motion.spin[2] = turning;
  return motion;
}

// Between two steps of a video a wreck is thrown at hundreds of metres a second by frames of a millionth of a second: it
// goes on as the last step left it. Fails if one of those speeds is taken for its own, or a step's is not.
void AWreckGoesOnByTheWorldsTime() {
  constexpr double kStands = 1e-6, kStep = 1.0 / 24;
  WreckMotion wreck;
  wreck.Begin(Going(12, 0, 0));
  CHECK(!wreck.Tick(kStands, Going(12, 0, 0)));             // nothing came of it: not touched
  CHECK(wreck.Tick(kStands, Going(12, 410, 3, 90)));        // the blast's push in a frame of no length
  CHECK(wreck.kept().velocity[0] == 12 && wreck.kept().velocity[1] == 0 && wreck.kept().spin[2] == 0);
  CHECK(wreck.put() == 1 && wreck.worst() > 409);
  CHECK(!wreck.Tick(kStep, Going(9, 2.5f, 0, 1.5f)));       // a real step's own: kept, and not given back to it
  CHECK(wreck.kept().velocity[1] == 2.5f && wreck.kept().spin[2] == 1.5f);
  CHECK(wreck.Tick(kStands, Going(9, 0, 0, 1.5f)));         // one that takes its speed away counts as little
  CHECK(wreck.Tick(kStands, Going(9, 2.5f, 0, 40)));        // nor does its turning
  CHECK(!wreck.Tick(kStands, Going(9, 2.51f, 0, 1.5f)));

  // The short steps of a video's motion blur are steps too.
  CHECK(!wreck.Tick(1.0 / (240 * 64), Going(3, 1, 0)));
  CHECK(wreck.kept().velocity[0] == 3);

  // The step after them that throws it off all the same is held to what a blast can do.
  CHECK(!wreck.Tick(kStands, Going(3, 1, 0)));
  CHECK(wreck.Tick(kStep, Going(0, 600, 0)));
  CHECK(wreck.kept().velocity[1] > 33 && wreck.kept().velocity[1] < 33.5f);

  // Played, with one step after the other, nothing is asked of it: a jet goes up at 300 m/s, and falls on as it does.
  wreck.Begin(Going(300, 0, 0));
  CHECK(!wreck.Tick(kStep, Going(300, 40, 0, 30)) && !wreck.Tick(kStep, Going(200, 90, 0, 60)));
  CHECK(wreck.kept().velocity[0] == 200 && wreck.kept().spin[2] == 60);
  CHECK(wreck.Tick(kStep, Going(0, NAN, 0)));               // but nothing that is no number is kept
  CHECK(wreck.kept().velocity[0] == 200);
  CHECK(!wreck.Tick(kStep, Going(150, 90, 0)));

  wreck.Begin();
  CHECK(!wreck.Tick(kStands, Going(0, 0.01f, 0)));          // at rest it is left at rest
  CHECK(wreck.put() == 0 && wreck.worst() == 0);
}

}  // namespace

int main() {
  AWreckGoesOnByTheWorldsTime();
  CuesAreSettled();
  NamesRoundTrip();
  AWreckFromTheCuesFrameOn();
  APlayingFilmActsAtOnceAStandingOneAfterARest();
  AHiddenOneDoesNotBlowUp();
  ExplosionAge();
  return test::Finish("vehicle_cue_tests");
}
