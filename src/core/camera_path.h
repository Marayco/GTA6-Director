#pragma once

// A camera path: views keyed in time, and the smooth flight through them.
//
// A key sits at a time of its own (Set), or one segment after the last (Add). The path
// passes through every key and keeps its speed through them (a Catmull-Rom curve, with the
// speed at a key taken from the keys either side of it and the time between them), so a
// flight has no kinks. Where it looks and its lens never go past a key: they slow down for one
// they turn back at. Heading and roll turn the short way round between keys. Before the
// first key and after the last the path holds its ends.
//
// A key's ease (core/key_ease.h) says how the camera comes to it and leaves it: at speed
// (smooth, as above), to rest and from rest (ease, ease in, ease out: the same line through
// space, flown slower near the key), in straight lines at a steady speed (linear), or to rest
// and no further until the next key's time, where the view cuts to that key (hold).
//
// Each of the seven values of a view can have handles of its own at a key (core/key_bend.h): between two keys the value
// then runs as its handles draw it, and the others as they did.

#include <cstddef>
#include <vector>

#include "core/fly_camera.h"
#include "core/key_bend.h"
#include "core/key_ease.h"

namespace gta6d {

struct PathKey {
  float time = 0;      // seconds
  FlyPose pose;
  float fov = 55.0f;   // degrees
  KeyEase ease = KeyEase::Smooth;
  KeyBend bends[kViewValueCount];   // slopes a second
};

class CameraPath {
 public:
  // Appends a key one segment after the last.
  void Add(const FlyPose& pose, float fov);
  // Puts a key at `time`, in its place among the others. A key already at that time (to the
  // millisecond) is replaced.
  void Set(float time, const FlyPose& pose, float fov, KeyEase ease = KeyEase::Smooth);
  // Gives the key at `time` its handles.
  void Bend(float time, ViewValue value, const KeyBend& bend);
  bool RemoveLast();
  void Clear();

  size_t size() const { return keys_.size(); }
  const std::vector<PathKey>& keys() const { return keys_; }
  // Seconds from the first key to the last.
  float duration() const;
  // The times of the first and of the last key; 0 without keys.
  float start() const;
  float end() const;

  // How long the flight from one key to the next takes. Retimes the keys already placed.
  void SetSegmentSeconds(float seconds);
  float segment_seconds() const { return segment_seconds_; }

  // The view at `time`. False when the path has no keys.
  bool Sample(float time, FlyPose* pose, float* fov) const;
  // The same with the lens as the curve has it, past what the game shows (ShownLens) too: for a key put on the curve, which is to run
  // on as it did. No picture's.
  bool OnCurve(float time, FlyPose* pose, float* fov) const;

  // The handles of a value at the key at `index` as the path runs now: its own, and on a side without one what its ease
  // and its neighbours make of it. No reach on a side the path does not fly to: before the first key, after the last, out
  // of a key that holds and into the one after it.
  KeyBend HandlesAt(size_t index, ViewValue value) const;
  // The stretch of a value from the key at `index` to the next; angles go the short way round from that key's own.
  BendSpan SpanAt(size_t index, ViewValue value) const;
  bool BentAfter(size_t index, ViewValue value) const;

 private:
  std::vector<PathKey> keys_;
  float segment_seconds_ = 3.0f;
};

// What the keys of a path have become since it was another.
struct PathChange {
  bool flight = false;   // when, where or how it flies: a key more or less, a time, a place, a look, an ease, a handle
  bool lens = false;     // a key's field of view
  bool roll = false;     // a key's roll
  bool any() const { return flight || lens || roll; }
};
PathChange ChangeOf(const CameraPath& before, const CameraPath& now);

}  // namespace gta6d
