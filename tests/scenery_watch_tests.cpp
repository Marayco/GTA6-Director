// What the film did to the world's own things, and what has to be put right with the playhead at a frame.

#include "check.h"
#include "core/scenery_watch.h"

using namespace gta6d;

namespace {

SceneryThing Thing(uint32_t place, uint32_t which = 0, bool broken = false, bool of_the_map = true, float x = 0) {
  SceneryThing thing;
  thing.number = which << 22 | 4u << 17 | place;
  thing.broken = broken;
  thing.of_the_map = of_the_map;
  thing.at[0] = x;
  thing.axes[0] = thing.axes[4] = thing.axes[8] = 1.0f;
  return thing;
}
void Turned(SceneryThing* thing, float x, float y, float z) {   // order 2: about its forward, then its right, then up
  const float cx = std::cos(x), sx = std::sin(x), cy = std::cos(y), sy = std::sin(y), cz = std::cos(z), sz = std::sin(z);
  const float axes[9] = {cz * cy - sz * sx * sy, sz * cy + cz * sx * sy, -cx * sy, -sz * cx, cz * cx, sx, cz * sy + sz * sx * cy, sz * sy - cz * sx * cy, cx * cy};
  for (int i = 0; i < 9; ++i) thing->axes[i] = axes[i];
}

void Moves() {
  const SceneryThing was = Thing(1, 0, false, true, 10.0f);
  SceneryThing is = was;
  CHECK(!SceneryMoved(was, is));
  is.at[0] = 10.1f;
  CHECK(!SceneryMoved(was, is));
  is.at[0] = 10.3f;
  CHECK(SceneryMoved(was, is));
  is.at[0] = 900.0f;   // the game put it elsewhere
  CHECK(!SceneryMoved(was, is));
  is = was;
  Turned(&is, 0.4f, 0, 0);
  CHECK(SceneryMoved(was, is));
  Turned(&is, 0.02f, 0, 0);
  CHECK(!SceneryMoved(was, is));
  is.at[0] = NAN;
  CHECK(!SceneryMoved(was, is));
}

void Turns() {
  for (const auto& [x, y, z] : {std::tuple{0.0f, 0.0f, 0.0f}, std::tuple{0.3f, -0.4f, 2.5f}, std::tuple{-1.2f, 0.9f, -3.0f}}) {
    SceneryThing thing = Thing(1);
    Turned(&thing, x, y, z);
    float turn[3];
    TurnOfAxes(thing.axes, turn);
    CHECK(std::fabs(turn[0] - x) < 1e-4f && std::fabs(turn[1] - y) < 1e-4f && std::fabs(turn[2] - z) < 1e-4f);
  }
}

// A pump bursts while the film plays, and a part of it flies off.
void Plays() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5), bin = Thing(6);
  keeper.Look({pump, bin}, 0, false, false);
  keeper.Look({pump, bin}, 90, false, true);
  CHECK(keeper.Due(0).empty());
  SceneryThing burst = pump;
  burst.broken = true;
  const SceneryThing part = Thing(7, 0, true, false);
  keeper.Look({burst, bin, part}, 105, false, true);
  CHECK(keeper.Due(105).empty());
  CHECK(keeper.Due(200).empty());       // it stays broken from then on
  CHECK(keeper.Due(91).empty());        // it went just after the last look that saw it whole
  CHECK(keeper.Due(90).size() == 2);    // and is whole there
  CHECK(keeper.Due(0).size() == 2);
  // Stepped back, both are put right, and the second play has it whole and breaks it again.
  for (const SceneryKeeper::Change& change : keeper.Due(0)) {
    CHECK(change.broken);
    CHECK(change.was_seen == (change.number == pump.number));
    keeper.PutRight(change.number);
  }
  CHECK(keeper.Due(0).empty());
  keeper.Look({pump, bin}, 0, false, true);
  CHECK(keeper.Due(0).empty());
  keeper.Look({pump, bin}, 95, false, true);
  keeper.Look({burst, bin}, 110, false, true);
  CHECK(keeper.Due(0).size() == 1);
  CHECK(keeper.Due(111).empty());
  // One the game made anew is whole and not on the list any more; of one that is gone nothing is told.
  keeper.Look({Thing(5, 1), bin}, 120, false, true);
  CHECK(keeper.All().empty());
  keeper.Look({bin}, 121, false, true);
  CHECK(keeper.Due(0).empty());
}

void ByItsBlast() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5, 0, false, true, 100.0f);
  SceneryThing burst = pump;
  burst.broken = true;
  const std::vector<SceneryMark> marks{{95, {500, 0, 0}}, {98, {110, 0, 0}}, {120, {100, 0, 0}}};
  keeper.Look({pump}, 90, false, false, marks);
  keeper.Look({burst}, 105, false, true, marks);
  CHECK(keeper.Due(97.9).size() == 1);   // whole up to the blast near it
  CHECK(keeper.Due(98).empty());
}

void KnockedOver() {
  SceneryKeeper keeper;
  const SceneryThing bin = Thing(6, 0, false, true, 3.0f), phone = Thing(9, 0, false, false, 3.0f);
  keeper.Look({bin, phone}, 0, false, false);
  SceneryThing lies = bin, walks = phone;
  lies.at[0] = 5.0f;
  walks.at[0] = 8.0f;
  keeper.Look({lies, walks}, 15, false, true);
  const std::vector<SceneryKeeper::Change> due = keeper.Due(0);
  CHECK(due.size() == 1);   // what somebody carries about is none of the map's things
  CHECK(due[0].moved && !due[0].broken && due[0].was_seen && due[0].was.at[0] == 3.0f);
  // One the game or somebody else is to keep where it is.
  keeper.Leave(bin.number);
  CHECK(keeper.Due(0).empty());
  lies.at[0] = 9.0f;
  keeper.Look({lies, walks}, 30, false, true);
  CHECK(keeper.Due(0).empty());
}

// The film went back and stands: what goes then is the last of what it did later, and no doing of the frame it stands at.
void AfterStepsBack() {
  SceneryKeeper keeper;
  const SceneryThing lamp = Thing(5);
  SceneryThing burst = lamp;
  burst.broken = true;
  const auto put_right = [&] {
    for (const SceneryKeeper::Change& change : keeper.Due(0)) keeper.PutRight(change.number);
  };
  keeper.Look({lamp}, 0, false, false);
  keeper.Look({lamp}, 1200, false, true);
  keeper.Look({burst}, 0, false, true);      // seen first when the film was back at its start
  CHECK(keeper.Due(0).size() == 1);
  put_right();
  keeper.Look({lamp}, 0, false, true);
  keeper.Look({burst}, 0, false, true);      // and once more while it stood there
  CHECK(keeper.Due(0).size() == 1);
  put_right();
  // At another frame than the first the same.
  keeper.Look({lamp}, 1200, false, true);
  keeper.Look({lamp}, 500, false, true);
  keeper.Look({burst}, 500, false, true);
  CHECK(keeper.Due(500).size() == 1);
  put_right();
  // Paused right after the film came to a frame, what still falls stays as it fell, until the film goes back.
  keeper.Look({lamp}, 510, false, true);
  keeper.Look({burst}, 510, false, true);
  CHECK(keeper.Due(510).empty());
  CHECK(keeper.Due(509).size() == 1);
  put_right();
  // A blast of the film right after a loop is the film's doing.
  const std::vector<SceneryMark> marks{{4, {0, 0, 0}}};
  keeper.Look({lamp}, 1400, false, true, marks);
  keeper.Look({burst}, 10, false, true, marks);
  CHECK(keeper.Due(10).empty());
  CHECK(keeper.Due(3).size() == 1);
  put_right();
  // One that will not stay whole is not mended for ever, but again once the film has run.
  keeper.Look({lamp}, 1200, false, true);
  int mended = 0;
  for (int look = 0; look < 40; ++look) {
    keeper.Look({burst}, 0, false, true);
    mended += static_cast<int>(keeper.Due(0).size());
    put_right();
  }
  CHECK(mended == SceneryKeeper::kMostTries);
  keeper.Look({burst}, 15, false, true);
  CHECK(keeper.Due(15).empty());        // the film has set off: not in its first pictures
  keeper.Look({burst}, 60, false, true);
  CHECK(keeper.Due(60).empty());
  keeper.Look({burst}, 0, false, true);
  CHECK(keeper.Due(0).size() == 1);
}

// One nobody ever saw whole has no more tries than the others; once it was mended it is known as it is then.
void NeverWhole() {
  SceneryKeeper keeper;
  const SceneryThing whole = Thing(5);
  SceneryThing burst = whole;
  burst.broken = true;
  int mended = 0;
  for (int look = 0; look < 40; ++look) {
    keeper.Look({burst}, 0, false, look > 0);
    for (const SceneryKeeper::Change& change : keeper.Due(0)) {
      ++mended;
      keeper.PutRight(change.number);
    }
  }
  CHECK(mended == SceneryKeeper::kMostTries);
  SceneryKeeper other;
  other.Look({burst}, 0, false, false);
  other.PutRight(burst.number);
  other.Look({whole}, 0, false, true);
  other.Look({burst}, 20, false, true);
  CHECK(other.Due(0).size() == 1 && other.Due(0)[0].was_seen);
}

// The game stood for seconds as the film broke something, with the camera on all the time: that is the film's doing.
void AfterAHitch() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  const std::vector<SceneryMark> marks{{300, {0, 0, 0}, true}};
  keeper.Look({pump}, 295, false, false, marks);
  keeper.Look({burst}, 310, false, true, marks);
  CHECK(keeper.Due(310).empty());
  CHECK(keeper.Due(299).size() == 1 && keeper.Due(299)[0].at == 300 && keeper.Due(299)[0].by_film);
}

// The playhead was put far on, and what stands there now knocked something over.
void PutElsewhere() {
  SceneryKeeper keeper;
  const SceneryThing bin = Thing(6);
  SceneryThing lies = bin;
  lies.at[0] = 2.0f;
  keeper.Look({bin}, 0, false, false);
  keeper.Look({lies}, 500, false, true, {}, false);
  CHECK(keeper.Due(499).size() == 1);
  CHECK(keeper.Due(500).empty());
}

// What the person moved in their own game is at home there; what they broke is not.
void InThePersonsGame() {
  SceneryKeeper keeper;
  const SceneryThing gate = Thing(6), pump = Thing(5), fallen = Thing(7);
  SceneryThing open = gate, burst = pump, lies = fallen;
  open.at[0] = 2.0f;
  burst.broken = true;
  lies.at[0] = 1.0f;
  keeper.Look({gate, pump, fallen}, 0, false, false);
  keeper.Look({gate, pump, lies}, 15, false, true);          // the film's doing before that
  keeper.Look({open, burst, lies}, 15, false, false, {}, true, true);
  CHECK(keeper.Due(15).size() == 1 && keeper.Due(15)[0].number == pump.number && !keeper.Due(15)[0].by_film);
  CHECK(keeper.Due(0).size() == 2);
  // From there on the film moves it, and it goes back to where the person had it.
  SceneryThing pushed = open;
  pushed.at[0] = 4.0f;
  keeper.Look({pushed, burst, lies}, 30, false, true);
  const std::vector<SceneryKeeper::Change> due = keeper.Due(0);
  const auto moved = std::find_if(due.begin(), due.end(), [&](const SceneryKeeper::Change& change) { return change.number == gate.number; });
  CHECK(moved != due.end() && moved->was.at[0] == 2.0f);
}

// Broken far from the film that is open, an empty one for example: left alone by it, and put right by the next that is near.
void NotOfThisFilm() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5), cone = Thing(6);
  SceneryThing burst = pump, over = cone;
  burst.broken = true;
  over.at[0] = 1.0f;
  keeper.Look({pump, cone}, 0, false, false);
  keeper.Look({burst, over}, 0, false, false);
  constexpr uint64_t kFirst = 64, kSecond = 65, kOther = 128;   // two scenes of the film 1, one of the film 2
  CHECK(keeper.Due(0, 1, kFirst).size() == 2);
  keeper.NotOf(pump.number, kFirst);
  keeper.NotOf(cone.number, kFirst);
  CHECK(keeper.Due(0, 1, kFirst).empty());
  keeper.Look({burst, over}, 0, false, true);
  CHECK(keeper.Due(0, 1, kFirst).empty());
  CHECK(keeper.Due(0, 1, kSecond).size() == 1);   // another scene of the same film may be right there
  keeper.AnotherFilm();
  CHECK(keeper.Due(0, 2, kOther).size() == 1 && keeper.Due(0, 2, kOther)[0].number == pump.number);
  // The cone lay where the person's rehearsal left it: a take that knocks it on has it there at its start.
  keeper.TakeBegins(2);
  CHECK(keeper.Due(0, 2).empty());
  keeper.Look({burst, over}, 0.1, true, false);
  SceneryThing on = over;
  on.at[0] = 3.0f;
  keeper.Look({burst, on}, 0.5, true, true);
  keeper.TakeAdded(0, 60);
  CHECK(keeper.Due(0, 2).size() == 1 && keeper.Due(0, 2)[0].was.at[0] == 1.0f && keeper.Due(0, 2)[0].by_film);
}

// What the person broke for the set, before the first take, stays so in that film for good: while other films are shown that have
// nothing to do with it, and when it is there again. Fails if only the last film asked about is known.
void KeptForItsFilm() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({burst}, 0, false, false);
  keeper.NotOf(pump.number, 64);   // the film has nobody yet
  keeper.TakeBegins(1);
  keeper.Look({burst}, 0.1, true, false);
  keeper.TakeAdded(0, 60);
  keeper.Look({burst}, 0, false, false);
  CHECK(keeper.Due(0, 1, 64).empty() && keeper.Due(0, 1, 65).empty());
  // The render queue: an empty film, a copy of this one, and one that is far away.
  keeper.AnotherFilm();
  keeper.NotOf(pump.number, 2 * 64);
  keeper.AnotherFilm();
  CHECK(keeper.Due(0, 1, 3 * 64).empty());            // the copy goes by the film it was made from
  CHECK(keeper.Due(0, 3, 3 * 64).size() == 1);        // another film there has it whole
  keeper.AnotherFilm();
  keeper.NotOf(pump.number, 4 * 64);
  keeper.AnotherFilm();
  CHECK(keeper.Due(0, 1, 64).empty());
  // Whole again, and broken anew by what the film does: that is the film's.
  keeper.PutRight(pump.number);
  keeper.Look({pump}, 0, false, true);
  keeper.Look({burst}, 30, false, true);
  CHECK(keeper.Due(0, 1, 64).size() == 1);
}

// The set is broken, and the film made on it has no take, only people and vehicles put there: it is broken in its video from the
// render queue too, and in the film afterwards. Fails if only a take keeps it for a film.
void KeptWithoutATake() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({burst}, 0, false, false);
  CHECK(keeper.Due(0, 1, 64).size() == 1);
  keeper.NotOf(pump.number, 64, 1);        // the open film, with nobody near it yet
  CHECK(keeper.Due(0, 1, 64).empty());
  keeper.AnotherFilm();
  keeper.NotOf(pump.number, 2 * 64, 0);    // the queue's empty film
  keeper.AnotherFilm();
  CHECK(keeper.Due(0, 1, 3 * 64).empty());
  CHECK(keeper.Due(0, 2, 2 * 64 + 1).size() == 1);   // and that one keeps nothing for good
  keeper.AnotherFilm();
  CHECK(keeper.Due(0, 1, 64).empty());
}

// Several films of one set, each with its take there: it is broken in every one of them. Fails if one film alone is remembered.
void KeptForEachFilm() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({burst}, 0, false, false);
  constexpr uint64_t kFilms = 20;
  for (uint64_t film = 1; film <= kFilms; ++film) {
    keeper.AnotherFilm();
    if (film % 2 == 0) keeper.NotOf(burst.number, (10 + film) * 64, film);   // shown while it was still empty
    keeper.TakeBegins(film);
    keeper.TakeBegins(film);   // and another take
    keeper.Look({burst}, 0.1, true, false);
    keeper.TakeAdded(0, 60);
    keeper.Look({burst}, 0, false, false);
  }
  for (uint64_t film = 1; film <= kFilms; ++film) CHECK(keeper.Due(0, film, 5 * 64).empty());
  CHECK(keeper.Due(0, kFilms + 1, 5 * 64).size() == 1);
}

// A take breaks the pump, is watched to its end and thrown away, with the playhead put where it was before: at the end of the film.
// The pump is whole there, for the next take. Fails if it is only whole before the frame it broke at.
void ATakeThrownAway() {
  SceneryKeeper keeper;
  const SceneryThing old = Thing(3, 0, true), pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({old, pump}, 0, false, false);
  keeper.TakeBegins(1);
  keeper.Look({old, pump}, 0.1, true, false);
  keeper.Look({old, burst}, 3, true, true);
  keeper.TakeAdded(0, 60);
  CHECK(keeper.Due(600, 1).empty());
  keeper.TakeTakenBack();
  CHECK(keeper.Due(600, 1).size() == 1 && keeper.Due(600, 1)[0].number == pump.number);   // not what the person had broken
}

// The film's own blast at 200 broke a pump. An actor's take begins at 250, knocks a bin over at once and breaks a second pump, and
// is thrown away: those two are whole again, and the first is burst as the film has it. The recorder's clock runs since the plugin
// came in, and not since the take began. Fails if all of them are made whole, or those since the film's frame of that clock's 0.
void AnActorsTakeThrownAway() {
  SceneryKeeper keeper;
  const SceneryThing first = Thing(5), second = Thing(6), bin = Thing(7);
  SceneryThing first_burst = first, second_burst = second, lies = bin;
  first_burst.broken = second_burst.broken = true;
  lies.at[0] += 2.0f;
  const std::vector<SceneryMark> marks = {{200, {first.at[0], first.at[1], first.at[2]}, true}};
  keeper.Look({first, second, bin}, 190, false, false, marks);
  keeper.Look({first_burst, second, bin}, 205, false, true, marks);
  CHECK(keeper.Due(199, 1).size() == 1 && keeper.Due(200, 1).empty());
  keeper.Look({first_burst, second, bin}, 238, false, true, marks);
  keeper.TakeBegins(1);
  keeper.Look({first_burst, second, bin}, 5000, true, false);
  keeper.Look({first_burst, second_burst, bin}, 5001, true, true);
  keeper.TakeAdded(250 - 5000.0 * 60, 60);
  // The bin fell as the film with the take in it was played.
  keeper.Look({first_burst, second_burst, bin}, 238, false, false, marks);
  keeper.Look({first_burst, second_burst, lies}, 253, false, true, marks);
  CHECK(keeper.Due(250, 1).size() == 1 && keeper.Due(238, 1).size() == 2);
  keeper.TakeTakenBack();
  const auto due = keeper.Due(250, 1);
  CHECK(due.size() == 2 && std::none_of(due.begin(), due.end(), [&](const auto& one) { return one.number == first.number; }));
  CHECK(keeper.Due(199, 1).size() == 3);
}

// Paused at 250, right after the film's own blast at 240 broke a pump, and what fell down there before an actor's take began stays
// down once that take is thrown away, also when the take's first half second is left out of the film: the person was not at the
// actor's place yet. What the take did is whole, whether it is dated by a mark, at its very first frame, or by the look before; and
// what bursts again as the film stands at the take's first frame, or once more after Discard, however near to the blast at 240.
// Fails with some frames of room before the take, if what is found at its first frame is never its doing, if a mark alone tells
// whose doing it was, and if the first look after Discard asks for marks before the playhead.
void ATakeRightAfterTheBlast() {
  const struct { double clock, left_out; float away; } kTakes[] = {{0, 0, 300}, {612.3456, 0, 300}, {5000.1, 0, 20}, {86399.987, 0, 20},
                                                                   {5000.1, 0.5, 300}};
  for (const auto& [clock, left_out, away] : kTakes) {
    SceneryKeeper keeper;
    const SceneryThing pump = Thing(5), sign = Thing(6), near_it = Thing(7);
    const SceneryThing other = Thing(8, 0, false, true, away), bin = Thing(9, 0, false, true, 600.0f);
    const auto gone = [](SceneryThing thing, bool broken) {
      thing.broken = broken;
      if (!broken) thing.at[0] += 2.0f;
      return thing;
    };
    const SceneryThing burst = gone(pump, true), down = gone(sign, false), near_burst = gone(near_it, true), other_burst = gone(other, true),
                       lies = gone(bin, false);
    std::vector<SceneryMark> marks = {{240, {pump.at[0], pump.at[1], pump.at[2]}, true}};
    keeper.Look({pump, sign, near_it, other, bin}, 235, false, false, marks);
    keeper.Look({burst, sign, near_it, other, bin}, 249, false, true, marks);
    keeper.Look({burst, sign, near_burst, other, bin}, 250, false, true, marks);          // from the fire at the first pump
    keeper.Look({burst, down, near_burst, other, bin}, 250, false, true, marks, false);   // while the film stands there
    keeper.TakeBegins(1);
    keeper.Look({burst, down, near_burst, other, bin}, clock, true, false);
    keeper.Look({burst, down, near_burst, other, bin}, clock + left_out, true, true);
    keeper.Look({burst, down, near_burst, other_burst, bin}, clock + left_out + 0.25, true, true);
    keeper.TakeAdded(250 - (clock + left_out) * 60, 60);
    marks.push_back({250, {other.at[0], other.at[1], other.at[2]}, true});
    // It will not stay whole at once.
    keeper.Look({burst, down, near_burst, other_burst, bin}, 250, false, false, marks);
    CHECK(keeper.Due(250, 1).size() == 1 && keeper.Due(250, 1)[0].number == other.number);
    keeper.PutRight(other.number);
    SceneryKeeper stands = keeper;
    stands.Look({burst, down, near_burst, other_burst, bin}, 250, false, true, marks, false);
    stands.TakeTakenBack();
    CHECK(stands.Due(250, 1).size() == 1 && stands.Due(250, 1)[0].number == other.number);
    // The film is played with the take in it.
    keeper.Look({burst, down, near_burst, other, bin}, 249.5, false, true, marks);
    keeper.Look({burst, down, near_burst, other_burst, lies}, 253, false, true, marks);
    CHECK(keeper.Due(249.4, 1).size() == 3 && keeper.Due(250, 1).empty());
    keeper.TakeTakenBack();
    const auto due = keeper.Due(250, 1);
    CHECK(due.size() == 2 && due[0].number + due[1].number == other.number + bin.number);
    // The fire at them is not out yet as they are put right.
    marks.pop_back();
    for (const SceneryKeeper::Change& change : due) keeper.PutRight(change.number);
    for (int look = 0; look < 2; ++look) {
      keeper.Look({burst, down, near_burst, other_burst, lies}, 250, false, true, marks, false);
      CHECK(keeper.Due(250, 1).size() == 2);
      for (const SceneryKeeper::Change& change : keeper.Due(250, 1)) keeper.PutRight(change.number);
    }
  }
}

// The film's own blast at 240 only knocked a crate over, and an actor's take from 250 on makes it burst where it lies. Thrown away
// at once, or after the film was played with the take in it, the crate is whole and stands: the film never broke it. A pump the film
// broke stays burst, at the very frame the take begins at too. Fails if a thing goes only by when it first changed.
void ATakeBurstsWhatLayThere() {
  for (const bool played : {false, true}) {
    SceneryKeeper keeper;
    const SceneryThing pump = Thing(5), crate = Thing(6);
    SceneryThing burst = pump, lies = crate, in_parts = crate;
    burst.broken = in_parts.broken = true;
    lies.at[0] = in_parts.at[0] = 2.0f;
    const double goes_up = played ? 248 : 250;   // played, only the frame tells it from the take's
    std::vector<SceneryMark> marks = {{240, {0, 0, 0}, true}, {goes_up, {0, 0, 0}, true}};
    keeper.Look({pump, crate}, 235, false, false, marks);
    keeper.Look({pump, lies}, 245, false, true, marks);
    keeper.Look({burst, lies}, 250, false, true, marks);
    CHECK(keeper.Due(239, 1).size() == 2 && keeper.Due(250, 1).empty());
    keeper.TakeBegins(1);
    keeper.Look({burst, lies}, 5000, true, false);
    keeper.Look({burst, in_parts}, 5001, true, true);
    keeper.TakeAdded(250 - 5000.0 * 60, 60);
    marks.push_back({300, {0, 0, 0}, true});
    keeper.Look({burst, in_parts}, 250, false, false, marks);
    if (played) {
      for (const SceneryKeeper::Change& change : keeper.Due(0, 1)) keeper.PutRight(change.number);
      keeper.Look({pump, crate}, 0, false, true, marks);
      keeper.Look({pump, lies}, 245, false, true, marks);
      keeper.Look({burst, lies}, 255, false, true, marks);
      keeper.Look({burst, in_parts}, 305, false, true, marks);
    }
    CHECK(keeper.Due(250, 1).empty());
    keeper.TakeTakenBack();
    const auto due = keeper.Due(250, 1);
    CHECK(due.size() == 1 && due[0].number == crate.number && due[0].was_seen && due[0].was.at[0] == 0);
  }
}

// A take of the person's has its second 0 before the film's first frame, and what broke in that time is dated before every frame.
// Thrown away it is whole all the same. Fails if the take is taken to begin at the first frame.
void ATakeFromBeforeTheFilm() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({pump}, 0, true, false);
  keeper.Look({burst}, 0.2, true, true);
  keeper.TakeAdded(-60, 60);
  CHECK(keeper.Due(0, 1).empty());
  keeper.TakeTakenBack();
  CHECK(keeper.Due(600, 1).size() == 1);
}

// Thrown away, and the pump bursts again right after it was put right, for the fire at it is not out yet: it is put right again,
// four times in all, wherever the playhead stands, and it is not how the person has the place. Fails if the next look dates it
// as nobody's doing, or as done at the playhead.
void ItBreaksAgainAfterDiscard() {
  for (const double playhead : {0.0, 250.0}) {
    SceneryKeeper keeper;
    const SceneryThing pump = Thing(5);
    SceneryThing burst = pump;
    burst.broken = true;
    keeper.Look({pump}, 0, false, false);
    keeper.TakeBegins(1);
    keeper.Look({pump}, 0, true, false);
    keeper.Look({burst}, 1, true, true);
    keeper.TakeAdded(playhead, 60);
    keeper.Look({burst}, playhead, false, false);
    keeper.TakeTakenBack();
    for (int again = 0; again < SceneryKeeper::kMostTries; ++again) {
      const auto due = keeper.Due(playhead, 1);
      CHECK(due.size() == 1 && due[0].at == SceneryKeeper::kUndone);
      keeper.PutRight(pump.number);
      keeper.Look({burst}, playhead, false, true, {}, false);
    }
    CHECK(keeper.Due(playhead, 1).empty());   // some will not stay whole
    CHECK(keeper.All().size() == 1 && keeper.All()[0].at == SceneryKeeper::kUndone);
  }
}

// The playhead stands at 0, is clicked to 500, where a film's car lies in a bin, and Play is pressed at once: the bin was knocked
// over at 500 and not right after 0. Around it the looks of plugin/scenery.cpp: one a second at rest, four as it plays.
void ClickedAndPlayed() {
  for (const int waits : {0, 1, 20, 90}) {   // ticks from the click to Play
    SceneryKeeper keeper;
    SceneryPace pace;
    const SceneryThing bin = Thing(6);
    SceneryThing lies = bin;
    lies.at[0] = 2.0f;
    double frame = 0;
    int looked = 0, now = 0;
    const auto tick = [&](bool goes_on) {
      const bool turns = pace.Turns(goes_on, frame);
      if (turns || now - looked >= (goes_on ? 15 : 60) || now == 0) {
        keeper.Look({frame >= 480 && now > 101 ? lies : bin}, frame, false, now != 0, {}, pace.ran());
        pace.Looked();
        looked = now;
      }
      ++now;
    };
    for (int i = 0; i < 40; ++i) tick(false);
    // It plays there, is stopped, and goes back, before the click.
    for (int i = 0; i < 30; ++i) tick(true), ++frame;
    for (int i = 0; i < 31; ++i) tick(false);
    frame = 500;
    for (int i = 0; i < waits; ++i) tick(false);
    for (int i = 0; i < 40; ++i) tick(true), ++frame;
    tick(false);
    const std::vector<SceneryKeeper::Change> due = keeper.Due(100);
    CHECK(due.size() == 1 && due[0].at >= 500 && due[0].at <= 502);
  }
}

// It plays, and is sent on to 500 without a stop (the play of the cinematic, of a part of it): the same. Fails if only setting off
// and stopping have a look of their own.
void SentOnAsItPlays() {
  for (const int from : {3, 16, 29, 60}) {
    SceneryKeeper keeper;
    SceneryPace pace;
    const SceneryThing bin = Thing(6);
    SceneryThing lies = bin;
    lies.at[0] = 2.0f;
    double frame = 0;
    int looked = 0;
    for (int now = 0; now < from + 60; ++now, ++frame) {
      if (now == from) frame = 500;
      const bool turns = pace.Turns(now > 0, frame);
      if (!turns && now - looked < 15 && now != 0) continue;
      keeper.Look({frame >= 480 ? lies : bin}, frame, false, now != 0, {}, pace.ran());
      pace.Looked();
      looked = now;
    }
    const std::vector<SceneryKeeper::Change> due = keeper.Due(100);
    CHECK(due.size() == 1 && due[0].at >= 500 && due[0].at <= 502);
  }
}

void Bodies() {
  constexpr double kStill = PlaceBodies::kStill, kMost = PlaceBodies::kMost;
  PlaceBodies place;
  CHECK(place.here());           // before a look nothing is waited for
  place.Look(10, 49, 0);
  CHECK(!place.here());
  place.Look(20, 56, 3);         // what is carried about has one before
  CHECK(!place.here());
  place.Look(21, 56, 56);
  CHECK(!place.here());          // more may be on their way
  place.Look(21 + kStill, 57, 56);
  CHECK(place.here());
  place.Look(30, 7, 0);          // out in the fields
  CHECK(place.here());
  place.Look(40, 80, 10);
  CHECK(!place.here());
  place.Look(40 + kMost - 1, 80, 10);
  CHECK(!place.here());
  place.Look(40 + kMost, 80, 10);
  CHECK(place.here());           // not for ever
  place.Look(190, 80, 80);
  place.Look(190 + kStill, 80, 80);
  CHECK(place.here());
  place.Look(195, 80, 0);
  CHECK(!place.here());          // another place is waited for anew
  // Put into another place that has some of its things already: not by what the last one had.
  PlaceBodies jump;
  jump.Look(0, 80, 80);
  jump.Look(kStill, 80, 80);
  CHECK(jump.here());
  jump.Look(kStill + 1, 60, 40, true);
  CHECK(!jump.here());
  jump.Look(2 * kStill + 1, 60, 40);
  CHECK(jump.here());
}

// The bodies come in steps, as they were seen to on 2026-12-28 (seconds after the jump, of 797), and so do the things.
void BodiesInSteps() {
  constexpr double kStill = PlaceBodies::kStill, kMost = PlaceBodies::kMost;
  PlaceBodies place;
  const struct { double at; int things, solid; } kSeen[] = {{16.7, 18, 6}, {18.3, 32, 6}, {19.7, 101, 6}, {20.4, 797, 7}, {20.8, 797, 27}, {23.2, 797, 130},
                                                            {23.5, 797, 172}, {26.3, 797, 172}, {30.8, 797, 172}, {30.9, 797, 413}, {31.5, 797, 413}, {31.7, 797, 768}};
  for (const auto& one : kSeen) {
    place.Look(one.at, one.things, one.solid);
    CHECK(!place.here());        // half of them is not all of them, and few of them for long are not either
  }
  place.Look(31.7 + kStill, 799, 770);   // a thing or two are always coming by
  CHECK(place.here());
  place.Look(36, 797, 500);
  CHECK(place.here());           // flying on through it
  place.Look(37, 797, 100);
  CHECK(!place.here());
  // A part of the place, all of it solid, and then the rest of it.
  PlaceBodies part;
  part.Look(10, 91, 54);
  part.Look(11, 91, 90);
  part.Look(11 + kStill - 0.1, 91, 90);
  CHECK(!part.here());
  part.Look(11 + kStill, 91, 90);
  CHECK(part.here());
  part.Look(20, 311, 92);
  CHECK(!part.here());
  // With little memory free they take minutes: as long as more of them come they are waited for.
  PlaceBodies slow;
  for (int i = 0; i <= 20; ++i) {
    slow.Look(100 + 10 * i, 924, 4 + 10 * i);
    CHECK(!slow.here());
  }
  slow.Look(300 + kMost - 1, 924, 150);   // fewer are no more of them
  CHECK(!slow.here());
  slow.Look(300 + kMost, 924, 190);
  CHECK(slow.here());
  // Through one place after the other: the second has fewer things, and is no worse waited for.
  PlaceBodies drive;
  drive.Look(1, 1000, 900);
  drive.Look(1 + kStill, 1000, 900);
  CHECK(drive.here());
  drive.Look(10, 600, 100);
  CHECK(!drive.here());
  for (int i = 0; i < 5; ++i) drive.Look(40 + 30 * i, 600, 120 + 20 * i);
  CHECK(!drive.here());
}

// The station goes up in a take: the first play already has it whole, and it goes up at that moment of the film.
void Take() {
  SceneryKeeper keeper;
  const SceneryThing old = Thing(3, 0, true), pump = Thing(5);
  keeper.Look({old, pump}, 0, false, false);
  keeper.TakeBegins(7);
  keeper.Look({old, pump}, 20.0, true, false);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({old, burst}, 30.25, true, true);
  CHECK(keeper.Due(0, 7).empty());   // not while it is recorded
  keeper.TakeAdded(-19.0 * 60, 60);
  CHECK(keeper.Due(0, 7).size() == 1);
  CHECK(keeper.Due(0, 7)[0].number == pump.number);   // what was broken before is how the person had the place
  CHECK(keeper.Due(59, 7).size() == 1);
  CHECK(keeper.Due(61, 7).empty());
  // What went in the moment before it ended is nobody's, and never of the film's start.
  SceneryKeeper late;
  late.Look({pump}, 1, true, true);
  late.TakeAdded(0, 60);
  late.Look({burst}, 0, false, false);
  CHECK(late.Due(1e6).size() == 1);
  CHECK(late.Due(0)[0].at == SceneryKeeper::kUnknown);
  // A take that is not kept is undone, whatever the frame.
  SceneryKeeper lost;
  lost.Look({pump}, 1, true, false);
  lost.Look({burst}, 2, true, true);
  lost.TakeLost();
  CHECK(lost.Due(1e6).size() == 1);
  CHECK(lost.Due(0)[0].at == SceneryKeeper::kUndone);
}

void Films() {
  SceneryKeeper keeper;
  const SceneryThing pump = Thing(5);
  SceneryThing burst = pump;
  burst.broken = true;
  keeper.Look({pump}, 0, false, false);
  keeper.Look({burst}, 15, false, true);
  CHECK(keeper.Due(500).empty());
  keeper.AnotherFilm();
  CHECK(keeper.Due(500).size() == 1);
  // Broken while nobody looked: nobody's.
  SceneryKeeper other;
  other.Look({pump}, 0, false, false);
  other.Look({burst}, 15, false, false);
  CHECK(other.Due(500).size() == 1 && other.Due(500)[0].at == SceneryKeeper::kUnknown);
  other.AnotherFilm();
  CHECK(other.Due(500)[0].at == SceneryKeeper::kUnknown);
}

void Rewinds() {
  SceneryRewind rewind;
  const std::vector<SceneryMark> marks{{10, {}, true}, {50, {}}, {100, {}, true}, {200, {}, true}};   // the second a bullet
  CHECK(rewind.Step(1, 20, false, marks).empty());
  CHECK(rewind.Step(1, 20, true, marks).size() == 2);   // shown for the first time: of the take, or of another film
  CHECK(rewind.Step(1, 20, true, marks).empty());
  CHECK(rewind.Step(1, 150, true, marks).empty());
  CHECK(rewind.Step(1, 120, true, marks).empty());    // back over nothing
  CHECK(rewind.Step(1, 150, true, marks).empty());
  CHECK(rewind.Step(1, 40, false, marks).empty());    // still dragged
  CHECK(rewind.Step(1, 40, true, marks).size() == 1);
  CHECK(rewind.Step(1, 40, true, marks).empty());
  CHECK(rewind.Step(1, 300, true, marks).empty());
  CHECK(rewind.Step(1, 0, true, marks).size() == 3);
  CHECK(rewind.Step(1, 300, true, marks).empty());
  CHECK(rewind.Step(2, 0, true, marks).size() == 3);  // another film
}

// What burnt as the film played is put out too where the film no longer has it: its cue moved, its take dropped, another film.
void NoLongerInTheFilm() {
  const SceneryMark cue{100, {0, 0, 0}, true}, moved{200, {80, 0, 0}, true}, bullet{90, {5, 0, 0}, false}, beside{300, {20, 0, 0}, true};
  const auto played = [&](SceneryRewind* rewind, const std::vector<SceneryMark>& marks) {
    rewind->Step(1, 0, true, marks, false);
    for (double frame = 0; frame <= 150; frame += 2) CHECK(rewind->Step(1, frame, true, marks, true).empty());
  };
  SceneryRewind other;
  played(&other, {bullet, cue});
  const std::vector<SceneryMark> out = other.Step(2, 0, true, {}, false);
  CHECK(out.size() == 1 && out[0].at[0] == 0);
  CHECK(other.Step(2, 0, true, {}, false).empty());   // once
  SceneryRewind later;
  played(&later, {cue});
  CHECK(later.Step(1, 150, false, {moved}, false).empty());   // while it is dragged
  CHECK(later.Step(1, 150, true, {moved}, false).size() == 1);
  // The same film opened again, standing past it: it burns there still.
  SceneryRewind same;
  played(&same, {cue});
  CHECK(same.Step(2, 150, true, {cue}, false).empty());
  CHECK(same.Step(2, 50, true, {cue}, false).size() >= 1);
  // Its car goes another way by a little: the same fire.
  SceneryRewind nudged;
  played(&nudged, {cue});
  CHECK(nudged.Step(1, 150, true, {{101, {0.5f, 0, 0}, true}}, false).empty());
  // The film's own fire next to it is not put out with it, until the film goes back over that.
  SceneryRewind near_it;
  played(&near_it, {cue});
  CHECK(near_it.Step(1, 350, true, {beside}, false).empty());
  CHECK(near_it.Step(1, 250, true, {beside}, false).size() == 2);
  // Scrubbed over, or put past it: nothing burnt there.
  SceneryRewind scrubbed;
  scrubbed.Step(1, 0, true, {cue}, false);
  for (double frame = 0; frame <= 150; frame += 2) scrubbed.Step(1, frame, false, {cue}, false);
  CHECK(scrubbed.Step(1, 150, true, {cue}, false).empty());
  scrubbed.Step(1, 400, true, {cue}, false);
  CHECK(scrubbed.Step(1, 401, true, {}, true).empty() && scrubbed.Step(1, 402, true, {}, true).empty());
  // A take is added while it burns; it is dropped with the take after it.
  SceneryRewind take;
  played(&take, {cue});
  take.TakeAdded();
  CHECK(take.Step(1, 0, true, {}, false).size() == 1);
  // The person had the game to themselves meanwhile.
  SceneryRewind persons;
  played(&persons, {cue});
  persons.Persons();
  CHECK(persons.Step(1, 150, true, {}, false).empty());
  // The cue is at the very first frame of a video, where the film stood until it began: it burnt, and is put out for the next film.
  // Fails if only what comes after the frame it stood at counts.
  for (const double first : {0.0, 100.0}) {
    const std::vector<SceneryMark> at_first{{first, {3, 0, 0}, true}};
    SceneryRewind video;
    for (int i = 0; i < 5; ++i) video.Step(1, first, true, at_first, false);
    for (int i = 0; i < 5; ++i) video.Step(1, first + i, true, at_first, true);
    CHECK(video.Step(2, 0, true, {}, false).size() == 1);
    SceneryRewind at_once;   // shown and played in one tick
    for (int i = 0; i < 5; ++i) at_once.Step(1, first, true, at_first, true);
    CHECK(at_once.Step(2, 0, true, {}, false).size() == 1);
    SceneryRewind stood;     // and it never went up where the film only stood
    for (int i = 0; i < 5; ++i) stood.Step(1, first, true, at_first, false);
    CHECK(stood.Step(2, 0, true, {}, false).empty());
  }
  // It plays round and round: once each time, and none is left.
  SceneryRewind loop;
  for (int round = 0; round < 4; ++round) {
    for (double frame = 80; frame < 140; frame += 3) {
      const size_t cleared = loop.Step(1, frame, true, {cue}, true).size();
      CHECK(frame == 80 ? cleared >= 1 : cleared == 0);
    }
  }
}

// Fires go once more where the film went back over a blast, until nothing burns there, and never the film's own.
void ClearsAgain() {
  constexpr double kQuiet = SceneryClearing::kQuiet;
  const auto burning = [](const SceneryMark&) { return true; };
  const auto out = [](const SceneryMark&) { return false; };
  const std::vector<SceneryMark> places{{100, {0, 0, 0}, true}, {101, {2, 0, 0}, true}, {200, {90, 0, 0}, true}};
  CHECK(SceneryClearing::Apart(places, SceneryClearing::kApart).size() == 2);
  SceneryClearing clearing;
  clearing.Cleared(places, 10);
  CHECK(clearing.size() == 2);
  CHECK(clearing.Again(11, 0, places, burning).size() == 2);
  CHECK(clearing.Again(40, 0, places, burning).size() == 2);         // as long as it burns: the world stands
  CHECK(clearing.Again(40 + kQuiet, 0, places, out).size() == 2);
  CHECK(clearing.Again(40.1 + kQuiet, 0, places, out).empty());
  CHECK(clearing.size() == 0);
  // The film goes past the first blast again: what burns there from now on is to be seen.
  clearing.Cleared(places, 50);
  CHECK(clearing.Again(51, 99, places, burning).size() == 2);
  const std::vector<SceneryMark> left = clearing.Again(52, 101, places, burning);
  CHECK(left.size() == 1 && left[0].at[0] == 90.0f);
  CHECK(clearing.Again(53, 200, places, burning).empty());
}

}  // namespace

int main() {
  Moves();
  Turns();
  Plays();
  ByItsBlast();
  KnockedOver();
  AfterStepsBack();
  NeverWhole();
  AfterAHitch();
  PutElsewhere();
  InThePersonsGame();
  NotOfThisFilm();
  KeptForItsFilm();
  KeptWithoutATake();
  KeptForEachFilm();
  ATakeThrownAway();
  AnActorsTakeThrownAway();
  ATakeRightAfterTheBlast();
  ATakeBurstsWhatLayThere();
  ATakeFromBeforeTheFilm();
  ItBreaksAgainAfterDiscard();
  ClickedAndPlayed();
  SentOnAsItPlays();
  Bodies();
  BodiesInSteps();
  Take();
  Films();
  Rewinds();
  NoLongerInTheFilm();
  ClearsAgain();
  return test::Finish("scenery_watch_tests");
}
