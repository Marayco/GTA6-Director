#pragma once

// Ready-made camera moves: a push in, a slide, a crane, an orbit, a dolly zoom or a roll, begun on exactly the view that
// is framed and made of ordinary camera keys, which can be changed like any others. With an actor or a vehicle the move
// is about them: it goes towards or around them, keeps them where they are in the picture, and goes along when they move.

#include <functional>
#include <string>
#include <vector>

#include "core/camera_rig.h"
#include "core/film.h"

namespace gta6d {

enum class ReadyMoveKind : uint8_t { Push, Slide, Crane, Orbit, DollyZoom, Roll };
inline constexpr int kReadyMoveKinds = 6;

// Where the move eases: at both ends, only out of its start, only into its end, or nowhere (one steady speed).
enum class ReadyMoveEase : uint8_t { Both, Start, End, None };

struct ReadyMove {
  ReadyMoveKind kind = ReadyMoveKind::Push;
  bool other_way = false;   // out, right and down instead of in, left and up (ReadyMoveName)
  float amount = 2.0f;      // metres; degrees for an orbit and a roll
  ReadyMoveEase ease = ReadyMoveEase::Both;
  bool framed = true;       // a slide or a crane turns the camera so that the subject stays where it is in the picture
  bool along = true;        // the camera goes along with a subject that moves
  float ahead = 6.0f;       // without a subject: how far ahead the point is that it goes around or holds the size of, metres
};

// "Push in", "Pull out", "Slide left": what a move is called, and the camera made for it.
std::string ReadyMoveName(ReadyMoveKind kind, bool other_way);
// Whether its amount is in degrees, and what amounts there are: the least, the most and the one it starts with.
bool ReadyMoveInDegrees(ReadyMoveKind kind);
struct ReadyMoveRange {
  float least, most, usual;
};
ReadyMoveRange ReadyMoveAmounts(ReadyMoveKind kind);

// Where the subject of a move is at a time (frames): the point the camera has in view. False when it is nowhere then.
using MoveAim = std::function<bool(double frame, float point[3])>;
// That of an actor or a vehicle of `shot`, from the film's plan of it; empty for anything else.
MoveAim AimOf(const Shot& shot, int subject, const PlanSource& source);
// Whether it moves between two frames of the film.
bool MovesBetween(const MoveAim& subject, int first, int last);

// The actor or vehicle the picture is of at `frame`: of those shown in it, near enough and not hidden, the one nearest
// its middle. 0 for none.
int SubjectInView(const Shot& shot, const CameraView& view, float aspect, int frame, const PlanSource& source);

struct MoveKeys {
  std::vector<int> frames;
  std::vector<CameraView> views;
  float amount = 0;   // as it was made: less than was asked where it would run into the subject or past the lens's range
};
// The keys of `move` from `start`, on the frames `first` to `last`. The first key is `start` to the last digit. False,
// with a reason for the person, when it cannot be made from there.
bool MakeReadyMove(const CameraView& start, const ReadyMove& move, int first, int last, int fps, const MoveAim& subject,
                   MoveKeys* out, std::string* error);

// Puts the keys into a camera of keys, in place of those it has between the first and the last of them.
void PutMoveKeys(const MoveKeys& move, Item* camera);

}  // namespace gta6d
