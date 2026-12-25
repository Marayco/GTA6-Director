#include "core/vehicle_cue.h"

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

void ExplosionAge() {
  const std::vector<VehicleCue> cues = {{120, VehicleCueKind::Explode}, {240, VehicleCueKind::Explode}};
  CHECK(FirstExplodeFrame({}) == -1);
  CHECK(FirstExplodeFrame(cues) == 120);
  CHECK(ExplosionAgeSeconds(cues, 119.0, 30) < 0.0);
  CHECK(ExplosionAgeSeconds(cues, 120.0, 30) == 0.0);
  CHECK(ExplosionAgeSeconds(cues, 150.0, 30) == 1.0);
}

}  // namespace

int main() {
  CuesAreSettled();
  NamesRoundTrip();
  AWreckFromTheCuesFrameOn();
  APlayingFilmActsAtOnceAStandingOneAfterARest();
  ExplosionAge();
  return test::Finish("vehicle_cue_tests");
}
