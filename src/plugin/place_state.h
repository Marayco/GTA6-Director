#pragma once

// Reads how the game has the insides of buildings switched, for the film of a recording and for the log (core/place_state.h), of
// Xbox Series 1.0.2.1. Nothing is switched here.
//
//   game+0x9DF7928   how many blocks the table of the groups of map pieces has, game+0x9DF7930 where it is
//
// It is only read where the code round it is as known, and never again once it was three times what it cannot be. What a tick does of
// it stays under a tenth of a millisecond.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "core/place_state.h"
#include "plugin/body_capture.h"

namespace gta6d::place_state {

// Its step of every frame. Before script_tick::Install.
void Init();

// A recording begins, and is over: what was kept of it until then, null when nothing could be read. From any thread; `now` and
// below on the recorder's clock.
void Begin();
std::shared_ptr<const PlaceRecord> End(double now);
// Each tick of it, on the script thread: where the picture is taken from (null: not known), and the people of it.
void WhileRecording(double now, const float* picture, const std::vector<body_capture::Seen>& people);

// A film is open and its place has come: the log says how the game stands against its recordings. On the script thread.
void FilmIsOpen(std::vector<WorldPlace> places);

// One look at all of it, a part after the other over several ticks. On the script thread.
class Look {
 public:
  // `pieces`: those of the map whose groups are wanted, in order.
  explicit Look(std::vector<uint32_t> pieces) : pieces_(std::move(pieces)) {}
  // As many parts as fit into `ms`, one at least. True once it has been through.
  bool Step(double ms);
  bool done() const { return part_ == Part::Done; }

  std::vector<MapGroup> groups;    // as MapGroupsOf has them; empty: not read
  std::vector<uint64_t> holders;   // the keys of those that hold one of the pieces, in order
  double longest_ms = 0;           // the longest of its ticks

  size_t on() const;               // of the groups
  size_t off() const;              // ... those the game has in the table all the same

 private:
  enum class Part { Table, Pieces, Done };
  void Next();
  void ReadTheTable();
  void ReadPieces();

  Part part_ = Part::Table;
  std::vector<uint32_t> pieces_;
  std::vector<uint8_t> table_;
  size_t at_ = 0;   // how far the part is
};

}  // namespace gta6d::place_state
