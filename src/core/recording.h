#pragma once

// A recording (record mode): the person plays the game, and what their character did is the film. So a recording is
// one bar on the timeline, as long as the
// recording, on the row of what the person drove (a vehicle's drive, core/drive.h Drive::take) or, on
// foot all along, of an actor that stands in for their character (a walk, core/walk.h Walk::take); the
// film is as long as the recording; and no camera with a key for every movement is made of it.

#include <string>
#include <vector>

#include "core/film.h"
#include "core/walk_plan.h"

namespace gta6d {

struct Recording {
  double seconds = 0;             // from Record to the stop
  // The person's character with each tick it was on foot: its feet and the way it faced.
  std::vector<BodySample> body;
  // The vehicle it drove with each tick it was in one: the ground under the vehicle's origin, its heading
  // and how it rose and leaned; `car_from`: how far into the recording its first sample is.
  std::vector<BodySample> car;
  double car_from = 0;
  // The outfit the person's character wore, as an actor's outfit is counted (Item::outfit: from 1, 0 as the
  // game dressed it): the actor that walks a recording on foot wears the same.
  int outfit = 0;
};

// Whether it is a drive: the person was in a vehicle at some time in it. Else it is their walk.
bool IsRecordedDrive(const Recording& recording);
// The frames it takes on a film at `fps`: at least two.
int RecordingFrames(double seconds, int fps);
// "Recording N", N one more than the highest among the shot's takes (walks and drives).
std::string NextRecordingName(const Shot& shot);
// How long the shot is once `item` has a recording of `frames`: that long, or as long as the walks and
// drives of its other items take, when those end later. Camera keys and clips do not hold it: the
// recording is what the timeline's length is based on.
int LengthAfterRecording(const Shot& shot, int item, int frames, int fps, const GaitTable& gaits);

struct Recorded {
  int item = 0;        // 0, and nothing changed: the recording had nothing to keep
  int start = 0;       // the frame its bar begins at
  int frames = 0;      // the recording's, which the shot is now at least
  std::string name;    // "Recording 3"
};
// Puts a recorded drive in the document, one undo step, the film stopped and the playhead at its start:
// the vehicle `item` stands where the drive began and has this drive and no other; 0 makes a new vehicle
// of `kit` named `title` (`version` its detail). The shot gets LengthAfterRecording.
Recorded AddRecordedDrive(Document* doc, int item, const std::string& kit, const std::string& title, const std::string& version,
                          const Recording& recording, const GaitTable& gaits);
// The same for a recording on foot: the actor `item` stands where the person began and has this walk and
// no other; 0 makes a new actor of `kit` named `name` (`detail` its line).
Recorded AddRecordedWalk(Document* doc, int item, const std::string& kit, const std::string& name, const std::string& detail,
                         const Recording& recording, const GaitTable& gaits);

}  // namespace gta6d
