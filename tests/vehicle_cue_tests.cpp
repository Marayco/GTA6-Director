#include "core/vehicle_cue.h"
#include "core/world_time.h"
#include "core/wreck_lead.h"
#include "core/wreck_motion.h"
#include "core/wreck_stay.h"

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

// The rows that lead a wreck are those from its recording's own blast to the end of that drive. Fails if a blast the person put
// somewhere has any: the vehicle was whole in those.
void OnlyItsOwnBlastHasRows() {
  CHECK(kWrecksAreLed);
  DriveTrack track;
  track.fps = 60;
  track.blown = 100;
  track.blown_last = 400;
  const auto blows = [&](std::vector<int> frames) {
    std::vector<VehicleCue> cues;
    for (const int frame : frames) cues.push_back({frame, VehicleCueKind::Explode});
    return RowsOfWreck(track, cues);
  };
  CHECK(blows({100}).from == 100 && blows({100}).last == 400);
  CHECK(blows({99}).any() && blows({101}).any());    // to the frame, however it was rounded
  CHECK(!blows({103}).any() && !blows({40}).any());  // moved, or put there by hand
  CHECK(!blows({40, 100}).any());                    // one more by hand before it
  CHECK(blows({100, 250}).from == 100);              // a wreck blows up once
  CHECK(!blows({}).any());
  // It left the scene as it went up: too little to go by.
  track.blown_last = 106;
  CHECK(!blows({100}).any());
  track.blown_last = 112;
  CHECK(blows({100}).any());
  track.blown = -1;
  CHECK(!blows({100}).any());
  // It blew up before the film begins: it lies there, however short its rows are. Not so one that goes up in the first frame, or
  // that the person blows up later.
  track.blown = 0;
  track.blown_last = 6;
  CHECK(blows({0}).any() && blows({0}).before && blows({0}).last == 6 && BlewUpBefore(&track, {{0, VehicleCueKind::Explode}}));
  CHECK(!blows({40}).any() && !BlewUpBefore(&track, {{40, VehicleCueKind::Explode}}) && !BlewUpBefore(&track, {}));
  CHECK(!BlewUpBefore(nullptr, {{0, VehicleCueKind::Explode}}));
  track.blown = 0.06;
  CHECK(!blows({0}).any() && !BlewUpBefore(&track, {{0, VehicleCueKind::Explode}}));
  track.blown_last = 60;
  CHECK(blows({0}).any() && !blows({0}).before);
  // It went up before the film, and nobody saw it come to rest: it has no rows, and is a wreck all the same.
  track.blown = 0;
  track.blown_last = -1;
  CHECK(!blows({0}).any() && BlewUpBefore(&track, {{0, VehicleCueKind::Explode}}));
}

// The explosion of a vehicle that blew up before the film is over: it is a wreck at the film's first frame, also while a video gets
// ready there, is not seen or heard to go up when the film plays on, and is waited for. Any other in the first frame is held back
// until the video begins, and is seen. Fails if the one is told as the other.
void ABlastFromBeforeTheFilmIsNotSeen() {
  const std::vector<VehicleCue> cues = {{0, VehicleCueKind::Explode}};
  BlastNow now;
  now.here = true;
  now.shown = -0.001;   // a video gets ready
  BlastTold told = TellBlast(now);
  CHECK(!WreckedAt(cues, told.moment) && !told.waits && !told.anew);
  now.plays = true;     // ... and begins
  now.shown = 0;
  told = TellBlast(now);
  CHECK(WreckedAt(cues, told.moment) && told.seen && !told.waits);
  now.wrecked = now.of_before = true;
  CHECK(!TellBlast(now).anew && !TellBlast(now).waits);   // whole again by its cue alone
  now = BlastNow{};
  now.before = now.here = true;
  now.shown = -0.001;
  told = TellBlast(now);
  CHECK(WreckedAt(cues, told.moment) && !told.seen && told.waits && !told.anew);
  now.plays = true;
  now.shown = 0;
  CHECK(!TellBlast(now).seen && TellBlast(now).waits);
  now.time = now.shown = 40;   // made only as the film goes on already
  CHECK(TellBlast(now).moment == 40 && !TellBlast(now).seen && TellBlast(now).waits);
  now.wrecked = true;
  CHECK(!TellBlast(now).waits && !TellBlast(now).anew);
  now.here = false;            // hidden, out of the scene or not made yet: others wait for that
  now.wrecked = false;
  CHECK(!TellBlast(now).waits);
}

// Each pass of a video has its own wreck of it, which burns from that pass on, and waits for it. Fails if the pictures are made
// with the one that burnt out in the pass for the sound, or in the editor.
void EachPassOfAVideoHasItsOwnWreck() {
  BlastNow now;
  now.before = now.here = now.wrecked = now.of_before = true;
  now.shown = -0.001;
  CHECK(TellBlast(now).anew && TellBlast(now).waits);
  now.of_before = false;   // it is this one's
  CHECK(!TellBlast(now).anew && !TellBlast(now).waits);
  now.of_before = true;
  now.wrecked = false;     // whole: it goes up as it is
  CHECK(!TellBlast(now).anew && TellBlast(now).waits);
  now.wrecked = true;
  now.here = false;
  CHECK(!TellBlast(now).anew);
}

constexpr WreckRows kRows = {100, 400};
// A row a metre a second on, turning over as it goes.
WreckLead::Now AtRow(double frame, bool goes = true) {
  WreckLead::Now now;
  now.frame = frame;
  now.burnt = now.goes = goes;
  const float seconds = static_cast<float>((frame - 100) / 60);
  now.row = {{10 + seconds, 2, -5}, {0, 2.9f + seconds, 1}};
  now.is = now.row;
  return now;
}
float Away(const WreckPose& a, const WreckPose& b) {
  return std::hypot(a.place[0] - b.place[0], a.place[1] - b.place[1], a.place[2] - b.place[2]);
}
float Turned(const WreckPose& a, const WreckPose& b) {
  float turn[3];
  TurnBetween(a.turn, b.turn, turn);
  return std::hypot(turn[0], turn[1], turn[2]);
}

// Nothing leads it before the game says that it is a wreck; then it comes from where the blast has it onto its rows, in 0.15 s
// and without a jump. Fails if it is put on its rows at once, or led away from its blast.
void AWreckComesOntoItsRows() {
  WreckLead lead;
  for (int frame = 100; frame < 103; ++frame) {
    WreckLead::Now now = AtRow(frame);
    now.burnt = false;
    CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Falls && !lead.led() && lead.asks());
  }
  WreckLead::Now now = AtRow(103);
  now.is.place[0] -= 0.3f;
  now.is.place[1] += 0.4f;
  now.is.turn[1] += 0.5f;   // and on the other side of upside down
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led && !lead.asks());
  CHECK(Away(lead.pose(), now.is) < 1e-4f && Turned(lead.pose(), now.is) < 1e-3f);
  float away = 0.5f, turned = 0.5f;
  for (int frame = 104; frame < 112; ++frame) {
    now = AtRow(frame);
    now.is = {};   // not asked for any more
    CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led);
    const float off = Away(lead.pose(), now.row), lies = Turned(lead.pose(), now.row);
    CHECK(off < away && away - off < 0.1f && lies < turned && turned - lies < 0.1f);
    away = off;
    turned = lies;
  }
  CHECK(away > 0 && away < 0.03f);
  for (const int frame : {112, 113, 250, 400}) {
    now = AtRow(frame);
    CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led && Away(lead.pose(), now.row) == 0 && Turned(lead.pose(), now.row) < 1e-3f);
  }
}

// Under a film that stands, or is dragged or put somewhere, it is at its row at once: what is seen at a frame is the same however
// the playhead came there.
void PutSomewhereAWreckIsAtItsRow() {
  WreckLead lead;
  WreckLead::Now now = AtRow(300, false);
  now.burnt = true;
  now.is.place[0] += 2;
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led && Away(lead.pose(), now.row) == 0);
  now = AtRow(180, false);
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led && Away(lead.pose(), now.row) == 0);
  // Also out of the way onto its rows, and it goes on from there on them.
  WreckLead comes;
  now = AtRow(103);
  now.is.place[0] += 2;
  CHECK(comes.Tick(kRows, now, 60) == WreckDoes::Led && Away(comes.pose(), now.row) > 1.9f);
  now = AtRow(104, false);
  CHECK(comes.Tick(kRows, now, 60) == WreckDoes::Led && Away(comes.pose(), now.row) == 0);
  now = AtRow(105);
  CHECK(comes.Tick(kRows, now, 60) == WreckDoes::Led && Away(comes.pose(), now.row) == 0);
}

// The game has it again once its drive is over, where it goes under water, and when the film has no rows for it any more; let go once.
void AWreckIsLetGoWhereItsRowsEnd() {
  WreckLead lead;
  CHECK(lead.Tick(kRows, AtRow(399), 60) == WreckDoes::Led);
  CHECK(lead.Tick(kRows, AtRow(400.5), 60) == WreckDoes::LetGo);
  CHECK(lead.Tick(kRows, AtRow(401.5), 60) == WreckDoes::Falls && !lead.led());
  CHECK(lead.Tick(kRows, AtRow(300, false), 60) == WreckDoes::Led);
  // The playhead put past the end: it lies at its last row first (which the track has for every later frame).
  CHECK(lead.Tick(kRows, AtRow(600, false), 60) == WreckDoes::Led);
  CHECK(lead.Tick(kRows, AtRow(600, false), 60) == WreckDoes::LetGo);
  CHECK(lead.Tick(kRows, AtRow(600, false), 60) == WreckDoes::Falls);

  WreckLead sinks;
  CHECK(sinks.Tick(kRows, AtRow(199), 60) == WreckDoes::Led);
  WreckLead::Now now = AtRow(200);
  now.deep = true;
  CHECK(sinks.Tick(kRows, now, 60) == WreckDoes::LetGo);
  CHECK(sinks.Tick(kRows, AtRow(201), 60) == WreckDoes::Falls);         // for good, also as it comes up
  CHECK(sinks.Tick(kRows, AtRow(198, false), 60) == WreckDoes::Led);    // the film is before that again
  CHECK(sinks.Tick({}, AtRow(198, false), 60) == WreckDoes::LetGo);     // its blast was moved
  CHECK(sinks.Tick({}, AtRow(198, false), 60) == WreckDoes::Falls);
}

// One that blew up before the film begins is put where it lies in one go, from wherever that threw it, also when it is made only
// after its short drive; from then on it is as any other. Fails if it comes onto its rows in sight, or stays where it was thrown.
void AWreckFromBeforeTheFilmLiesThere() {
  constexpr WreckRows kLies = {0, 6, true};
  const auto lies = [](double frame, bool goes) {
    WreckLead::Now now;
    now.frame = frame;
    now.goes = goes;
    now.burnt = now.rests = true;
    now.row = {{10, 2, -5}, {0, 2.9f, 1}};
    now.is = {{10.4f, 2.6f, -5}, {0.3f, 2.5f, 1}};
    return now;
  };
  for (const bool goes : {false, true}) {
    for (const double frame : {0.0, 3.0, 200.0}) {
      WreckLead lead;
      WreckLead::Now now = lies(frame, goes);
      now.burnt = false;
      CHECK(lead.Tick(kLies, now, 60) == WreckDoes::Falls);
      now = lies(frame, goes);
      CHECK(lead.Tick(kLies, now, 60) == WreckDoes::Led && Away(lead.pose(), now.row) == 0 && Turned(lead.pose(), now.row) < 1e-3f);
      CHECK(lead.rests());
      // Its drive over it is the game's, and lies as it lay.
      CHECK(lead.Tick(kLies, lies(std::max(frame, 6.0) + 1, true), 60) == WreckDoes::LetGo);
      CHECK(lead.Tick(kLies, lies(std::max(frame, 6.0) + 2, true), 60) == WreckDoes::Falls);
      CHECK(lead.Tick(kLies, lies(0, true), 60) == WreckDoes::Led && Away(lead.pose(), now.row) == 0);   // the film goes round
    }
  }
}

// Before its blast again it waits to be made anew where it is: at rest, or, dragged back through its flight, where it went up.
void AWreckWaitsWhereItIs() {
  WreckLead lead;
  WreckLead::Now now = AtRow(380, false);
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Falls);   // no wreck yet
  now.burnt = now.rests = true;
  const WreckPose lay = now.row;
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Led);
  now = AtRow(100, false);
  now.frame = 20;
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Stays && Away(lead.pose(), lay) == 0 && lead.rests());
  CHECK(lead.Tick(kRows, AtRow(130, false), 60) == WreckDoes::Led && !lead.rests());   // in the air
  CHECK(lead.Tick(kRows, now, 60) == WreckDoes::Stays && Away(lead.pose(), now.row) == 0 && lead.rests());
  // So it is where a film that plays goes back in its flight (it ends there, or goes round): in that very tick.
  WreckLead round;
  CHECK(round.Tick(kRows, AtRow(130), 60) == WreckDoes::Led && !round.rests());
  now.goes = true;
  CHECK(round.Tick(kRows, now, 60) == WreckDoes::Stays && Away(round.pose(), now.row) == 0 && round.rests());
  // One that flew as it was blown up would hang there: it does not rest, unless it had come down.
  WreckLead helicopter;
  now.flies = true;
  CHECK(helicopter.Tick(kRows, AtRow(130), 60) == WreckDoes::Led);
  CHECK(helicopter.Tick(kRows, now, 60) == WreckDoes::Stays && !helicopter.rests());
  WreckLead::Now down = AtRow(380);
  down.rests = true;
  CHECK(helicopter.Tick(kRows, down, 60) == WreckDoes::Led);
  CHECK(helicopter.Tick(kRows, now, 60) == WreckDoes::Stays && helicopter.rests());
}

// One the game's physics have is waited with only once it lies: thrown up it would hang in the air until the new one can be seen.
void AWreckInTheAirDoesNotLie() {
  CHECK(WreckLies(Motion{}));
  CHECK(WreckLies(Motion{{0.1f, -0.2f, 0.1f}, {0, 0.2f, 0}}));   // a tyre gives
  CHECK(!WreckLies(Motion{{0, 6, 0}, {0, 0, 0}}));
  CHECK(!WreckLies(Motion{{0, 0, 0}, {0, 0, 2}}));               // at the top of its flight
  CHECK(!WreckLies(Motion{{NAN, 0, 0}, {0, 0, 0}}));
}

StayNow Ready(double seconds, bool made, bool look, bool damage, bool drawn) {
  StayNow now;
  now.film = 7;
  now.seconds = seconds;
  now.made = made;
  now.look = look;
  now.damage = damage;
  now.drawn = drawn;
  return now;
}

// The wreck goes in the tick in which the one made in its place is there, has its look and its damage and is drawn, and not
// before, in whatever order that comes. Fails if the place is empty in between, or two stand in it.
void TheWreckGoesAsTheNewOneIsSeen() {
  for (int has = 0; has < 15; ++has) {
    WreckStay stay(7, 50);
    CHECK(stay.Tick(Ready(51, (has & 1) != 0, (has & 2) != 0, (has & 4) != 0, (has & 8) != 0)) == StayDoes::Stays);
    CHECK(stay.hides() == ((has & 8) != 0));   // drawn beside the wreck, also while it still comes to rest, it is hidden
  }
  WreckStay stay(7, 50);
  CHECK(stay.Tick(Ready(50.0, false, false, false, false)) == StayDoes::Stays);
  CHECK(stay.Tick(Ready(50.1, true, false, false, false)) == StayDoes::Stays);
  CHECK(stay.Tick(Ready(50.9, true, true, false, false)) == StayDoes::Stays);
  CHECK(stay.Tick(Ready(51.6, true, true, true, false)) == StayDoes::Stays && !stay.hides());   // the game fades it in
  CHECK(stay.Tick(Ready(51.9, true, true, true, true)) == StayDoes::Changes);
  // Drawn before it is as the film has it: it is hidden, and not drawn for that, until it is.
  WreckStay early(7, 50);
  CHECK(early.Tick(Ready(50.5, true, false, false, true)) == StayDoes::Stays && early.hides());
  CHECK(early.Tick(Ready(50.9, true, true, false, false)) == StayDoes::Stays && early.hides());
  CHECK(early.Tick(Ready(51.6, true, true, true, false)) == StayDoes::Changes);
  WreckStay falls(7, 50);
  CHECK(falls.Tick(Ready(51.0, false, false, false, true)) == StayDoes::Stays && falls.hides());
  CHECK(falls.Tick(Ready(51.4, true, true, true, false)) == StayDoes::Changes);
}

// Two that blew up beside each other go together, for what lies between them changes once. One far off, or one that goes anyway, is
// not waited for.
void ThoseNearEachOtherGoTogether() {
  std::vector<StayPlace> all(3);
  all[0].ready = true;
  all[1].at[0] = 6;
  all[2].at[0] = 100;
  CHECK(OthersToCome(all, 0) && OthersToCome(all, 1));
  all[1].ready = true;
  CHECK(!OthersToCome(all, 0) && !OthersToCome(all, 1));
  WreckStay stay(7, 50);
  StayNow now = Ready(51, true, true, true, true);
  now.others = true;
  CHECK(stay.Tick(now) == StayDoes::Stays && stay.hides());
  now.others = false;
  CHECK(stay.Tick(now) == StayDoes::Changes);
  WreckStay late(7, 50);
  now.others = true;
  now.seconds = 53;
  CHECK(late.Tick(now) == StayDoes::Goes);
}

SceneryThing At(uint32_t number, float x, bool broken, bool of_the_map = true) {
  SceneryThing thing;
  thing.number = number;
  thing.at[0] = x;
  thing.broken = broken;
  thing.of_the_map = of_the_map;
  return thing;
}
std::vector<uint32_t> Numbers(const std::vector<SceneryKeeper::Change>& changes) {
  std::vector<uint32_t> numbers;
  for (const SceneryKeeper::Change& change : changes) numbers.push_back(change.number);
  return numbers;
}

// A film broke a window far away at frame 40, a lamp near one wreck at 60, and with the blast of the other, at 600, a pump beside
// that, of which two parts flew off. Back at its start the window is whole at once: once the wrecks have gone, at frame 90, its time
// would be over, and it stayed broken for that whole round. What is near a wreck waits for it, and that goes before the film breaks
// any of it again.
void WhatLiesNearAWreckWaits() {
  const std::vector<SceneryMark> marks{{40, {500, 0, 0}}, {60, {300, 0, 0}}, {600, {0, 0, 0}, true}};
  SceneryKeeper keeper;
  const auto look = [&](double frame, bool window, bool lamp, bool pump) {
    const std::vector<SceneryThing> things{At(1, 500, window), At(2, 310, lamp), At(3, 10, pump), At(4, 1, pump, false),
                                           At(5, 15, pump, false)};
    keeper.Look(things, frame, false, frame > 0 || pump, marks);
  };
  look(0, false, false, false);
  look(41, true, false, false);
  look(61, true, true, false);
  look(601, true, true, true);
  look(0, true, true, true);
  SceneryWreck wreck, other;
  wreck.item = 7;
  wreck.at[0] = 4;
  wreck.clear = 3;    // made anew at 0
  other.item = 8;
  other.at[0] = 300;
  other.mark[0] = 290;
  other.clear = 3;
  const auto due = [&](SceneryWaits* waits, double frame) {
    std::vector<SceneryKeeper::Change> things = keeper.Due(frame);
    waits->Things(&things);
    return Numbers(things);
  };
  SceneryWaits waits;
  CHECK(waits.Next(7) == SceneryKeeper::kUnknown);
  CHECK(due(&waits, 0).size() == 5);
  waits.Wrecks({wreck, other});
  // And the part that lies where the new one is let down (4) goes at once, or that would come to rest on it.
  CHECK((due(&waits, 0) == std::vector<uint32_t>{1, 4}));
  CHECK((Numbers(keeper.Due(90)) == std::vector<uint32_t>{3, 4, 5}));
  CHECK(waits.Next(7) == 600 && waits.Next(8) == 60 && waits.Next(9) == SceneryKeeper::kUnknown);
  WreckStay stay(7, 50);
  StayNow now = Ready(50.2, false, false, false, false);
  now.plays = true;
  now.breaks_in = (waits.Next(8) - 28) / 60;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  now.breaks_in = (waits.Next(8) - 31) / 60;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  now.plays = false;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  keeper.PutRight(1);
  keeper.PutRight(4);
  waits.Wrecks({wreck});
  CHECK((due(&waits, 31) == std::vector<uint32_t>{2}) && waits.Next(8) == SceneryKeeper::kUnknown);   // the lamp, in time
  keeper.PutRight(2);
  waits.Wrecks({});
  CHECK((due(&waits, 90) == std::vector<uint32_t>{3, 5}));
}

// The fires and marks near a wreck wait with it, once, and not those far off. Those the film made again meanwhile are its own.
void TheFiresNearAWreckWait() {
  const std::vector<SceneryMark> marks{{40, {500, 0, 0}, true}, {600, {0, 0, 0}, true}};
  SceneryWreck wreck;
  wreck.item = 7;
  wreck.at[0] = 4;
  SceneryWaits waits;
  CHECK(waits.Fires(marks, 0, marks).size() == 2 && waits.Fires({}, 1, marks).empty());
  waits.Wrecks({wreck});
  std::vector<SceneryMark> out = waits.Fires(marks, 0, marks);
  CHECK(out.size() == 1 && out[0].frame == 40 && waits.Next(7) == 600);
  waits.Wrecks({wreck});
  CHECK(waits.Fires({}, 1, marks).empty() && waits.Next(7) == 600);
  SceneryWaits again = waits, taken_out = waits;
  waits.Wrecks({});
  out = waits.Fires({}, 2, marks);
  CHECK(out.size() == 1 && out[0].frame == 600);
  CHECK(waits.Fires({}, 3, marks).empty());
  again.Wrecks({});
  CHECK(again.Fires({}, 600, marks).empty() && again.Fires({}, 0, marks).empty());   // the film is past it: it burns there
  taken_out.Wrecks({});
  CHECK(taken_out.Fires({}, 700, {}).size() == 1);
}

// A lamp post that fell in its joints across the place the new vehicle is let down at neither broke nor moved. It goes at once too, or
// that comes to rest on it; the one beside it waits as the pumps do.
void APostThatFellAcrossTheNewOneDoesNotWait() {
  const std::vector<SceneryMark> marks{{600, {0, 0, 0}, true}};
  SceneryKeeper keeper;
  const auto look = [&](double frame, bool fallen) {
    std::vector<SceneryThing> posts{At(1, 2, false), At(2, 12, false)};
    for (SceneryThing& post : posts) {
      post.body = post.rests = post.joints.read = true;
      post.joints.parts = 10;
      post.joints.bent = fallen;
    }
    keeper.Look(posts, frame, false, frame > 0 || fallen, marks);
  };
  look(0, false);
  look(601, true);
  look(0, true);
  std::vector<SceneryKeeper::Change> due = keeper.Due(0);
  CHECK((Numbers(due) == std::vector<uint32_t>{1, 2}));
  SceneryWreck wreck;
  wreck.item = 7;
  wreck.clear = 3;
  SceneryWaits waits;
  waits.Wrecks({wreck});
  waits.Things(&due);
  CHECK((Numbers(due) == std::vector<uint32_t>{1}));
}

// It stays no longer than 3 seconds, and not into the next blast of a film that plays.
void AWreckDoesNotStayForLong() {
  WreckStay stay(7, 50);
  CHECK(stay.Tick(Ready(52.99, true, true, true, false)) == StayDoes::Stays);
  CHECK(stay.Tick(Ready(53.0, true, true, true, false)) == StayDoes::Goes);
  StayNow now = Ready(51, true, false, false, false);
  now.plays = true;
  now.blast_in = 0.6;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  now.blast_in = 0.4;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  now.blast_in = -2;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  now.plays = false;
  now.blast_in = 0.4;   // the playhead rests shortly before it
  CHECK(stay.Tick(now) == StayDoes::Stays);
  // Nor into what else the film breaks near it.
  now.plays = true;
  now.blast_in = 9;
  now.breaks_in = 0.6;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  now.breaks_in = 0.4;
  CHECK(stay.Tick(now) == StayDoes::Goes);
}

// Back twice quickly: once more back before the blast is the same wait, and past the blast in between the wreck is the film's
// vehicle again, as it is, with a wait of its own the next time.
void BackTwiceIsOneWreck() {
  WreckStay stay(7, 50);
  StayNow now = Ready(51, true, true, false, false);
  now.blast_in = 1;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  now.seconds = 52;
  now.blast_in = 3;
  CHECK(stay.Tick(now) == StayDoes::Stays);
  now.seconds = 53.1;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  WreckStay other(7, 50);
  now = Ready(51, true, true, true, true);   // even when the new one could be seen by now
  now.blast_in = 0;
  CHECK(other.Tick(now) == StayDoes::Returns);
  WreckStay again(7, 52);
  CHECK(again.Tick(Ready(54.9, false, false, false, false)) == StayDoes::Stays);
}

// Another film, or none, or the vehicle is not to be seen there any more: the wreck goes at once.
void AWreckDoesNotOutliveItsFilm() {
  WreckStay stay(7, 50);
  StayNow now = Ready(50.1, false, false, false, false);
  now.film = 8;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  now.film = 7;
  now.wanted = false;
  CHECK(stay.Tick(now) == StayDoes::Goes);
  now.blast_in = -1;
  CHECK(stay.Tick(now) == StayDoes::Goes);   // nor does it come back
}

// The fires go out in the tick in which the wreck goes, and in the one in which the new one is seen, be it the same or a later one.
void TheFiresGoOutWithTheWreck() {
  const float at[3] = {1, 2, 3};
  WreckFires fires(7, 50, at);
  CHECK(fires.at()[0] == 1 && fires.at()[2] == 3);
  CHECK(fires.Tick(7, 50, false) && !fires.over());
  CHECK(!fires.Tick(7, 50.1, false) && !fires.Tick(7, 51, false) && !fires.over());
  CHECK(fires.Tick(7, 51.1, true) && fires.over());
  CHECK(!fires.Tick(7, 51.2, true));
  WreckFires both(7, 50, at);
  CHECK(both.Tick(7, 50, true) && both.over());
  // It never comes, or the film is another by then: what burns there is not the wreck's.
  WreckFires never(7, 50, at);
  CHECK(never.Tick(7, 50, false) && !never.Tick(7, 60, false) && never.over() && !never.Tick(7, 60.1, true));
  WreckFires other(7, 50, at);
  CHECK(other.Tick(7, 50, false) && !other.Tick(8, 51, true) && other.over());
}

// A film's vehicles blow up as it plays, however fast the world goes. Fails if in slow motion the blast waits for a playhead that
// rests, which it never does, or the wreck stays on before it.
void CuesPlayInSlowMotion() {
  const auto CuesPlay = [](bool film_runs, bool stands) { return FilmMeets(film_runs, stands, false) != Meets::PutPast; };
  CHECK(CuesPlay(true, false) && !CuesPlay(true, true) && !CuesPlay(false, false) && !CuesPlay(false, true));
  const std::vector<VehicleCue> cues = {{100, VehicleCueKind::Explode}};
  bool wreck = false;
  for (double frame = 90; frame < 110; frame += 0.016 * 60 * 0.5) {   // at half the speed the playhead never rests
    wreck = WreckWanted(cues, frame, CuesPlay(true, false), wreck, 0);
    CHECK(wreck == (frame >= 100));
  }
  CHECK(!WreckWanted(cues, 50, CuesPlay(true, false), wreck, 0));
  CHECK(!WreckWanted(cues, 99.5, CuesPlay(true, false), false, 0));
  // A film that stands, or whose world does, goes by the playhead's rest as before.
  CHECK(!WreckWanted(cues, 120, CuesPlay(false, false), false, 0) && WreckWanted(cues, 120, CuesPlay(false, false), false, kCueRestNs));
  CHECK(WreckWanted(cues, 50, CuesPlay(true, true), true, 0) && !WreckWanted(cues, 50, CuesPlay(true, true), true, kCueRewindRestNs));
}

// In the picture of a video a car goes up in, the hour jumps to another part of the day, and the world runs 2.5 s for that light: the car
// is whole until then, and goes up seen as the next step is told. Fails if that is a stand of the film: the car burns before the picture
// is read, and nobody saw or heard it go up. In a freeze of the shot it was put past its blast, whatever the light does.
void ABlastWaitsForTheLight() {
  const std::vector<VehicleCue> cues = {{100, VehicleCueKind::Explode}};
  constexpr int kWhole = 0, kUnseen = 1, kSeen = 2;
  const auto goes = [&](bool stands, bool light_settles, bool coming, int64_t rested) {
    const Meets film = FilmMeets(true, stands, light_settles);
    const bool plays = film != Meets::PutPast;
    if (!WreckWanted(cues, 100, plays, false, rested) || BlastWaits(film, true, coming)) return kWhole;
    return plays ? kSeen : kUnseen;
  };
  constexpr int64_t kLight = 2'500'000'000;
  for (const int64_t rested : {int64_t{0}, kCueRestNs, kLight}) CHECK(goes(false, true, false, rested) == kWhole);
  CHECK(goes(false, false, false, kLight) == kWhole);   // the picture is read
  CHECK(goes(false, false, true, kLight) == kSeen);
  for (const bool light_settles : {false, true}) {
    CHECK(goes(true, light_settles, false, 0) == kWhole && goes(true, light_settles, false, kCueRestNs) == kUnseen);
  }
  CHECK(!BlastWaits(FilmMeets(true, false, false), false, false));   // played in the editor it goes at once
}

}  // namespace

int main() {
  OnlyItsOwnBlastHasRows();
  ABlastFromBeforeTheFilmIsNotSeen();
  EachPassOfAVideoHasItsOwnWreck();
  AWreckComesOntoItsRows();
  PutSomewhereAWreckIsAtItsRow();
  AWreckIsLetGoWhereItsRowsEnd();
  AWreckFromBeforeTheFilmLiesThere();
  AWreckWaitsWhereItIs();
  AWreckInTheAirDoesNotLie();
  TheWreckGoesAsTheNewOneIsSeen();
  ThoseNearEachOtherGoTogether();
  WhatLiesNearAWreckWaits();
  APostThatFellAcrossTheNewOneDoesNotWait();
  TheFiresNearAWreckWait();
  AWreckDoesNotStayForLong();
  BackTwiceIsOneWreck();
  AWreckDoesNotOutliveItsFilm();
  TheFiresGoOutWithTheWreck();
  CuesPlayInSlowMotion();
  ABlastWaitsForTheLight();
  AWreckGoesOnByTheWorldsTime();
  CuesAreSettled();
  NamesRoundTrip();
  AWreckFromTheCuesFrameOn();
  APlayingFilmActsAtOnceAStandingOneAfterARest();
  AHiddenOneDoesNotBlowUp();
  ExplosionAge();
  return test::Finish("vehicle_cue_tests");
}
