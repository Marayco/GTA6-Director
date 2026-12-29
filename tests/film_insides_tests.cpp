// The insides of buildings a film needs: which are kept, let go of and waited for (core/film_insides.h).

#include "core/film_insides.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "check.h"
#include "core/camera_track.h"
#include "core/gun_waits.h"
#include "core/view_cuts.h"

using namespace gta6d;

namespace {

using Is = FilmInsides::Act::Is;
constexpr double kTick = 0.1;
constexpr uint64_t kPlenty = 4ull << 30;
constexpr double kCalm = 1000;   // seconds the game has read nothing for

InsideNow One(int number, bool ready = false) {
  InsideNow one;
  one.number = number * 256 + 1;
  one.name = 1000 + static_cast<uint64_t>(number);
  one.ready = ready;
  return one;
}

// The game, with its insides by number. Told to keep one, it does.
struct Game {
  std::map<int, InsideNow> has;
  FilmInsides film;
  int looks = 0;
  bool pins_hold = true;

  void Put(const InsideNow& one) { has[one.number] = one; }
  InsideNow Look(int number) {
    const auto one = has.find(number);
    return one == has.end() ? InsideNow{} : one->second;
  }
  InsideNow At(int number) { return Look(number * 256 + 1); }
  // Ticks for so long, the camera in the inside `camera` (0: in none) at `moment` of the film. What was told, in order.
  std::vector<FilmInsides::Act> Goes(double seconds, int camera, double moment, uint64_t memory = kPlenty, double calm = kCalm) {
    std::vector<FilmInsides::Act> all;
    for (double t = 0; t < seconds - 1e-9; t += kTick) {
      film.Camera(camera ? At(camera) : InsideNow{}, moment);
      for (const FilmInsides::Act& act : film.Step(kTick, memory, calm, [&](int number) { ++looks; return Look(number); })) {
        if (act.is == Is::Keep) has[act.inside.number].pinned = pins_hold;
        if (act.is == Is::LetGo) has[act.inside.number].pinned = false;
        all.push_back(act);
      }
    }
    return all;
  }
  bool Kept(int number) { return At(number).pinned; }
};

// A look of an export that wants a picture in the inside, which `comes` when it is not ready. No light can be begun.
bool Waits(RoomWait* wait, const InsideNow& now, bool comes, double seconds = kTick, bool due = true) {
  return wait->Waits(now, comes, seconds, due, [] { return false; });
}
bool Waits(RoomWait* wait, const InsideNow& now) { return Waits(wait, now, now.number != 0 && !now.ready); }

int Count(const std::vector<FilmInsides::Act>& acts, Is is, int number = 0) {
  int count = 0;
  for (const FilmInsides::Act& act : acts) count += act.is == is && (number == 0 || act.inside.name == One(number).name);
  return count;
}

// On a PC that loads it in time it is the game's own affair: nothing is told, and once it is there nothing is asked either.
void OneThatComesInTimeCostsNothing() {
  Game game;
  game.Put(One(1));
  CHECK(game.Goes(2.5, 1, 0).empty() && !game.film.CameraWaits() && !game.film.AnyLate());
  game.Put(One(1, true));
  CHECK(game.Goes(0.1, 1, 0).empty());
  game.looks = 0;
  CHECK(game.Goes(60, 1, 5).empty() && game.looks == 0);
  CHECK(!game.film.CameraWaits() && !game.film.AnyLate() && !game.Kept(1));
  CHECK(game.film.End().empty());
}

// People are looked at in turn: how one's inside was at the last look says nothing of it now.
void APersonsInsideIsLookedAtAgainBeforeItIsLate() {
  Game game;
  game.Put(One(2));
  game.film.Person(game.At(2), 0);
  CHECK(game.Goes(1, 0, 0).empty());
  game.Put(One(2, true));
  CHECK(game.Goes(8, 0, 0).empty() && !game.film.AnyLate());
}

void OneThatIsLateIsKeptAndTold() {
  Game game;
  game.Put(One(1));
  const auto acts = game.Goes(5, 1, 0);
  CHECK(acts.size() == 2 && acts[0].is == Is::Late && acts[1].is == Is::Keep && game.Kept(1));
  CHECK(game.film.CameraWaits());
  CHECK(game.Goes(40, 1, 0).empty());   // once
  game.has[One(1).number].ready = true;
  const auto there = game.Goes(1, 1, 0);
  CHECK(there.size() == 1 && there[0].is == Is::Ready && there[0].waited > 44 && there[0].waited < 46);
  CHECK(game.film.CameraWaits() && game.Goes(kRoomCalm, 1, 0).empty() && !game.film.CameraWaits());
  // The camera leaves: it is kept for the rest of the film, and let go of with it.
  CHECK(game.Goes(300, 0, 200).empty() && game.Kept(1));
  const std::vector<InsideNow> ours = game.film.End();
  CHECK(ours.size() == 1 && ours[0].number == One(1).number);
  CHECK(game.film.End().empty() && !game.film.AnyLate());
}

// A game that stands loads nothing: its one long tick is no waiting.
void AGameThatStandsIsNotLate() {
  Game game;
  game.Put(One(1));
  game.film.Person(game.At(1), 0);
  CHECK(game.film.Step(5, kPlenty, kCalm, [&](int number) { return game.Look(number); }).empty());
}

// Three at a time. A fourth takes the place of the one the film needs again last, by where its people and shots are.
void AFourthTakesThePlaceOfTheFurthest() {
  Game game;
  for (int i = 1; i <= 4; ++i) game.Put(One(i));
  game.Goes(4, 1, 10);
  game.Goes(4, 2, 30);
  game.Goes(4, 3, 50);
  game.Goes(4, 1, 58);   // the first is needed again near the end
  game.Goes(2, 0, 58);
  CHECK(game.Kept(1) && game.Kept(2) && game.Kept(3));
  const auto acts = game.Goes(4, 4, 60);
  CHECK(Count(acts, Is::LetGo) == 1 && Count(acts, Is::LetGo, 2) == 1 && Count(acts, Is::Keep, 4) == 1);
  CHECK(game.Kept(1) && !game.Kept(2) && game.Kept(3) && game.Kept(4));
  // It goes before the other comes: never four at a time.
  size_t gone = 0, came = 0;
  for (size_t i = 0; i < acts.size(); ++i) {
    if (acts[i].is == Is::LetGo) gone = i;
    if (acts[i].is == Is::Keep) came = i;
  }
  CHECK(gone < came);
  // Needed again it is kept again, at once: it was late before. The first, needed after the third, is further off in the film.
  const auto again = game.Goes(0.1, 2, 31);
  CHECK(Count(again, Is::Keep, 2) == 1 && Count(again, Is::LetGo) == 1 && Count(again, Is::Late) == 0);
  CHECK(!game.Kept(1) && game.Kept(3));
}

void TheCamerasOwnIsNeverLetGo() {
  Game game;
  for (int i = 1; i <= 4; ++i) game.Put(One(i));
  for (int i = 1; i <= 3; ++i) game.film.Person(game.At(i), 0);
  game.Goes(4, 0, 0);
  CHECK(game.Kept(1) && game.Kept(2) && game.Kept(3));
  for (int round = 0; round < 40; ++round) {
    for (int i = 1; i <= 3; ++i) game.film.Person(game.At(i), 0);
    const auto acts = game.Goes(0.5, 4, 0);
    CHECK(Count(acts, Is::LetGo, 4) == 0);
    CHECK(Count(acts, Is::LetGo) <= 1);
  }
  CHECK(game.Kept(4));
  // All four are needed: they do not take turns.
  CHECK(Count(game.Goes(5, 4, 0), Is::LetGo) == 0);
}

// Short of memory, only the one the camera is in; and not to and fro about the limit.
void WithLittleMemoryOnlyTheCamerasIsKept() {
  Game game;
  for (int i = 1; i <= 2; ++i) game.Put(One(i));
  game.Goes(4, 1, 0);
  game.Goes(4, 2, 1);
  CHECK(game.Kept(1) && game.Kept(2));
  const auto acts = game.Goes(1, 2, 1, 400ull << 20);
  CHECK(Count(acts, Is::LetGo, 1) == 1 && Count(acts, Is::LetGo) == 1 && game.film.little() && game.Kept(2));
  game.film.Person(game.At(1), 1);
  CHECK(game.Goes(1, 2, 1, 550ull << 20).empty() && game.film.little());
  CHECK(Count(game.Goes(1, 2, 1, 650ull << 20), Is::Keep, 1) == 1 && !game.film.little());
}

// One a script of the game's keeps is that script's: it takes no place of ours, and is not let go of.
void TheGamesOwnIsLeftAlone() {
  Game game;
  for (int i = 1; i <= 4; ++i) game.Put(One(i));
  game.has[One(1).number].pinned = true;
  const auto acts = game.Goes(4, 1, 0);
  CHECK(Count(acts, Is::Late, 1) == 1 && Count(acts, Is::Keep) == 0 && game.film.CameraWaits());
  for (int i = 2; i <= 4; ++i) game.Goes(4, i, 0);
  CHECK(game.Kept(1) && game.Kept(2) && game.Kept(3) && game.Kept(4));
  CHECK(Count(game.Goes(2, 0, 100, 100ull << 20), Is::LetGo, 1) == 0 && game.Kept(1));
  CHECK(game.film.End().empty());
}

// Its piece of the map goes with its number, and comes back with another: it is the same one.
void OneThatWentIsKnownAgain() {
  Game game;
  game.Put(One(1));
  game.Goes(4, 1, 0);
  game.has.clear();
  CHECK(game.Goes(4, 0, 0).empty());
  CHECK(game.film.End().empty());   // there is nothing to let go of
  game.Put(One(1));
  game.Goes(4, 1, 0);
  for (int round = 0; round < 6; ++round) {   // however often it goes with its piece
    game.has.clear();
    game.Goes(1, 0, 0);
    InsideNow other = One(1);
    other.number += 1 + round;
    game.Put(other);
    game.film.Person(other, 0);
    const auto acts = game.Goes(0.1, 0, 0);
    CHECK(Count(acts, Is::Late) == 0 && acts.size() == 1 && acts[0].is == Is::Keep && acts[0].inside.number == other.number);
  }
}

// A number the game gave to another inside meanwhile is not taken for the one it was.
void AnotherOneUnderItsNumberIsNotIt() {
  Game game;
  game.Put(One(1));
  game.Goes(4, 1, 0);
  InsideNow other = One(2, true);
  other.number = One(1).number;
  other.pinned = true;
  game.Put(other);
  CHECK(game.Goes(1, 0, 0).empty());
  CHECK(game.film.End().empty());
}

// The game does not keep it, whatever it is told: it is not told again for ever.
void OneThatDoesNotHoldIsLeft() {
  Game game;
  game.pins_hold = false;
  game.Put(One(1));
  CHECK(Count(game.Goes(30, 1, 0), Is::Keep) == FilmInsides::kTries);
}

// The script that kept them ended, and they went with it: they are kept anew by the next, however often that is.
void AnotherScriptKeepsThemAnew() {
  Game game;
  game.Put(One(1));
  game.Goes(4, 1, 0);
  for (int round = 0; round < 5; ++round) {
    game.has[One(1).number].pinned = false;
    game.film.ScriptEnded();
    const auto acts = game.Goes(1, 1, 0);
    CHECK(acts.size() == 1 && acts[0].is == Is::Keep);
  }
  game.film.ScriptEnded();
  CHECK(game.film.End().empty());   // it is not the next one's to let go of
}

// One the game has switched off comes for nobody: it is told once, and neither kept nor waited for.
void OneThatIsOffIsOnlyTold() {
  Game game;
  InsideNow off = One(1);
  off.off = true;
  game.Put(off);
  const auto acts = game.Goes(20, 1, 0);
  CHECK(acts.size() == 1 && acts[0].is == Is::Late && acts[0].inside.off && !game.film.CameraWaits());
  RoomWait wait;
  wait.Begin(false);
  CHECK(!Waits(&wait, off, true) && !wait.owes() && !wait.without());
}

// The next cut goes into it: one that was late before is kept for it, and of one nobody has asked for yet nothing is known.
void ACutToComeAsksForOneThatWasLate() {
  Game game;
  for (int i = 1; i <= 5; ++i) game.Put(One(i));
  for (int k = 0; k < 60; ++k) {
    game.film.Next(game.At(5), 5);
    CHECK(game.Goes(kTick, 0, 0).empty());
  }
  game.Goes(4, 5, 5);
  for (int i = 1; i <= 3; ++i) game.Goes(4, i, 60 + i);
  CHECK(!game.Kept(5));
  game.film.Next(game.At(5), 66);
  CHECK(Count(game.Goes(kTick, 3, 63), Is::Keep, 5) == 1 && game.Kept(3));
}

// The camera of a mission's film recorded on 2026-12-29, about its cut at 386.0 s from the street into the vaults of a bank, 3 km off.
CameraPath IntoTheBank() {
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.played = {{22854.96, {-345.2842f, 3.0351f, -1668.4960f}, 3.0195f, -0.1948f, 0.0022f, 22.52f},
                   {22862.23, {-345.2852f, 3.0341f, -1668.4902f}, 3.0034f, -0.2253f, 0.0003f, 22.52f},
                   {23156.41, {-345.3468f, 2.9418f, -1668.2473f}, 2.8717f, -0.4037f, 0.0791f, 15.36f},
                   {23157.90, {-345.3468f, 2.9418f, -1668.2473f}, 2.8716f, -0.4036f, 0.0790f, 15.36f},
                   {23159.78, {-970.8322f, -24, 1228.4047f}, 2.7053f, 0, 0, 100},
                   {23161.56, {-970.8322f, -24, 1228.4047f}, 2.7053f, 0, 0, 100},
                   {23165.10, {-970.8322f, -24, 1228.4047f}, 2.7053f, 0, 0, 100}};
  return PathOf(camera, 60);
}

// A video asks for the inside of its next cut on the first pass over the film too, where none was late before: the first pass came
// to it cold. It is kept until the camera is in it, however fast it comes, and is not late for that.
void AVideoAsksForTheNextOnTheFirstPassToo() {
  const CameraPath path = IntoTheBank();
  Game game;
  game.Put(One(5));
  CHECK(game.film.LooksAtTheNext(false, true) && game.film.LooksAtTheNext(true, true));
  CHECK(!game.film.LooksAtTheNext(true, false));   // it stands: by what was late before
  float place[3] = {}, cut = 0;
  CHECK(NextFarCut(path, 381, 386, 2, place, &cut) && cut > 385.9f && cut < 386 && place[1] == -24 && place[2] > 1228);
  game.film.Next(game.At(5), cut, true);
  const auto asked = game.Goes(kTick, 0, 381);
  CHECK(asked.size() == 1 && asked[0].is == Is::Keep && game.Kept(5) && !game.film.AnyLate());
  // Five seconds of the film are minutes of making it: it comes in that time, stays, and is there as the camera is.
  for (int k = 0; k < 600; ++k) {
    if (k == 300) game.has[One(5).number].ready = true;
    game.film.Next(game.At(5), cut, true);
    const auto acts = game.Goes(kTick, 0, 382);
    CHECK(Count(acts, Is::Late) == 0 && Count(acts, Is::Keep) == 0 && Count(acts, Is::LetGo) == 0 && game.Kept(5));
  }
  CHECK(game.Goes(20, 5, cut).empty() && game.Kept(5) && !game.film.CameraSeesItCome() && !game.film.AnyLate());
  // The camera leaves: it is the game's own affair again.
  const auto over = game.Goes(5, 0, 401);
  CHECK(over.size() == 1 && over[0].is == Is::LetGo && over[0].ahead && !game.Kept(5) && game.film.End().empty());
}

// Asked for and still not there as the camera is: it is late as any other, and kept for the film.
void OneAskedForInVainIsLate() {
  Game game;
  game.Put(One(5));
  for (int k = 0; k < 100; ++k) {
    game.film.Next(game.At(5), 20, true);
    game.Goes(kTick, 0, 16);
  }
  const auto acts = game.Goes(1, 5, 20);
  CHECK(Count(acts, Is::Late, 5) == 1 && game.film.CameraWaits() && game.Kept(5));
  game.has[One(5).number].ready = true;
  game.Goes(5, 5, 20);
  CHECK(Count(game.Goes(60, 0, 40), Is::LetGo) == 0 && game.Kept(5));
}

// What a film that is played looks at on its way, a cut's inside and that of a door its camera goes in by, every quarter of a second: it
// stays kept in between and is not late for that; and through a street nothing is looked at again or kept.
void AFilmThatIsPlayedAsksAheadToo() {
  Game game;
  game.Put(One(5));
  int kept = 0;
  for (int k = 0; k < 100; ++k) {   // ten seconds: it is there after six
    if (k == 60) game.has[One(5).number].ready = true;
    if (k % 3 == 0) {
      game.film.Next(game.At(5), 20, true);
      game.film.Next(InsideNow{}, 15, true);
    }
    const auto acts = game.Goes(kTick, 0, 10 + k * kTick);
    kept += Count(acts, Is::Keep, 5);
    CHECK(Count(acts, Is::LetGo) == 0 && Count(acts, Is::Late) == 0);
  }
  CHECK(kept == 1 && game.Kept(5));
  CHECK(Count(game.Goes(5, 5, 20), Is::Late) == 0 && !game.film.CameraSeesItCome() && !game.film.AnyLate());
  Game street;
  for (int k = 0; k < 40; ++k) {
    street.film.Next(InsideNow{}, 15, true);
    CHECK(street.Goes(kTick, 0, 10).empty());
  }
  CHECK(street.looks == 0 && street.film.End().empty());
}

// Play is pressed with the view in the street, 3 km from the bank the film's own camera is in: what counts is the bank. Fails when it
// goes by the view, where there is nothing to wait for.
void PlayWaitsForTheInsideOfItsOwnCamera() {
  const CameraPath path = IntoTheBank();
  FlyPose pose;
  float fov = 0;
  CHECK(path.Sample(386.1f, &pose, &fov));
  const auto at = [](const float place[3], bool ready) {   // the one inside there is
    return std::hypot(place[0] + 970, place[1] + 24, place[2] - 1228) < 30 ? One(5, ready) : InsideNow{};
  };
  const float street[3] = {-345.3f, 2.9f, -1668.2f};
  InsideToPlayIn in = ToPlayIn(at(pose.position, false), at(street, false), false);
  CHECK(in.name == One(5).name && in.comes);
  in = ToPlayIn(at(pose.position, true), at(street, true), false);
  CHECK(in.name == One(5).name && !in.comes);
  CHECK(path.Sample(385.0f, &pose, &fov) && ToPlayIn(at(pose.position, false), at(pose.position, false), false).name == 0);
  // The view is in another one that came late: that is not this one's.
  CHECK(!ToPlayIn(One(5, true), One(2, true), true).comes && ToPlayIn(One(5, true), One(5, true), true).comes);
  InsideNow off = One(5);
  off.off = true;
  CHECK(ToPlayIn(off, off, false).name == 0 && !ToPlayIn(off, off, false).comes);
}

// The piece of the map with the bank in it is not in memory while the view is 3 km away: the game has no number for its hall until 0.7 s
// after the view is there, and the hall is in 20 s later. Play stands from its first tick until then. How long it stands, a tenth of a
// second at a time; `reads` is for how long the game goes on reading. `in_the_street`: its camera is not in it, but before its door.
double StandsWithThePieceOut(bool known, double number, double ready, double reads = 1e9, bool in_the_street = false) {
  const float hall[3] = {100, 20, -300};
  PieceToCome piece;
  PlayWaitsForTheScene waits;
  double now = 50;
  for (bool played = true; now < 500; played = false) {
    const double since = now - 50;
    const InsideNow at_known = since < number ? InsideNow{} : One(5, since >= ready), room = in_the_street ? InsideNow{} : at_known;
    if (played) piece.Played(now, known && room.number == 0 ? hall : nullptr);
    CHECK(!known || piece.known() == nullptr || piece.known()[0] == 100);
    ArrivalNow comes;
    comes.room = piece.known() && piece.Comes(room, at_known, since < reads ? 0 : since - reads, now);
    if (const InsideToPlayIn in = ToPlayIn(room, room, false); in.name != 0) {
      comes.inside = in.name;
      comes.room = in.comes;
    }
    if (!waits.Waits(played, comes, true, 7, 0, now)) break;
    now += kTick;
  }
  return now - 50;
}
void PlayWaitsForAnInsideWithoutANumber() {
  const auto about = [](double stood, double seconds) { return stood > seconds - 0.05 && stood < seconds + 0.25; };
  CHECK(about(StandsWithThePieceOut(true, 0.7, 20.7), 20.7));
  CHECK(StandsWithThePieceOut(false, 0.7, 20.7) == 0);         // nothing is known of an inside there: a street plays at once
  CHECK(about(StandsWithThePieceOut(true, 1e9, 1e9), 10));     // it does not come at all
  CHECK(about(StandsWithThePieceOut(true, 1e9, 1e9, 2), 5));   // and all of the place is read
  CHECK(about(StandsWithThePieceOut(true, 1e9, 1e9, 0), 3));
  // The camera is in the street before the bank: with the piece of the map in there is nothing to wait for.
  CHECK(StandsWithThePieceOut(true, 0, 20, 1e9, true) == 0 && about(StandsWithThePieceOut(true, 0.7, 20.7, 1e9, true), 0.7));

  const float hall[3] = {100, 20, -300}, inner[3] = {106, 20, -300}, street[3] = {113, 20, -300};
  InsidesKnown known;
  CHECK(!known.At(hall));
  known.Saw(street, InsideNow{});
  InsideNow off = One(5);
  off.off = true;
  known.Saw(hall, off);
  CHECK(!known.At(hall) && !known.At(street));
  known.Saw(hall, One(5));
  CHECK(known.At(hall) && known.At(inner) && !known.At(street));
  known.Saw(inner, One(5, true));
  CHECK(known.At(street) && known.At(street)[0] == 106 && known.At(hall)[0] == 100);
  for (int i = 0; i < 2000; ++i) {
    const float on[3] = {1000.0f + 5.0f * static_cast<float>(i), 0, 0};
    known.Saw(on, One(6));
  }
  const float late[3] = {1000.0f + 5.0f * 1999.0f, 0, 0}, early[3] = {1000, 0, 0};
  CHECK(known.At(early) && !known.At(late));
}

// A street before a building whose inside belongs to a mission that is over: the game has none there any more. The film stands for it once
// and not at every Play, until there is one after all or another film is open.
void APieceThatDoesNotComeIsWaitedForOnce() {
  const float hall[3] = {100, 20, -300}, beside[3] = {104, 20, -300}, elsewhere[3] = {160, 20, -300};
  PieceToCome piece;
  piece.Played(50, hall);
  CHECK(piece.known() && piece.Comes({}, {}, 0, 52.9) && piece.Comes({}, {}, 2.9, 53.5) && !piece.InVain(hall));
  CHECK(!piece.Comes({}, {}, 3, 54) && !piece.known() && piece.InVain(hall) && piece.InVain(beside) && !piece.InVain(elsewhere));
  piece.Played(60, beside);
  CHECK(!piece.known() && !piece.Comes({}, {}, 0, 60));
  piece.Played(70, elsewhere);
  CHECK(piece.known() && piece.Comes({}, {}, 0, 79.9) && !piece.Comes({}, One(5), 0, 79.95) && !piece.InVain(elsewhere));   // it came
  piece.Played(80, elsewhere);
  piece.Played(85, nullptr);   // played from another place meanwhile
  CHECK(!piece.Comes({}, {}, 9, 99) && !piece.InVain(elsewhere));
  piece.LookAgain([](const float*) { return false; });
  CHECK(piece.InVain(hall));
  piece.LookAgain([&](const float* place) { return place[0] == hall[0]; });
  CHECK(!piece.InVain(hall));
  piece.Played(100, hall);
  CHECK(piece.known() && !piece.Comes({}, {}, 0, 110) && piece.InVain(hall));
  piece.AnotherFilm();
  CHECK(!piece.InVain(hall));
}

// The camera is in a room for two seconds only, ten seconds after Play looks that far ahead: it is asked for once and kept until the
// camera has been there, and goes with it. Fails when it is kept for the moment it was looked at alone.
void WhatIsLookedAtOnceOnTheWayStays() {
  Game game;
  game.Put(One(5));
  int kept = 0, let_go = 0;
  for (int k = 0; k < 300; ++k) {   // thirty seconds of the film, of which it is in the room from 12 to 14
    const double at = k * kTick;
    const auto in = [](double second) { return second >= 12 && second < 14; };
    if (k == 80) game.has[One(5).number].ready = true;
    if (k % 3 == 0) {
      for (const double ahead : {5.0, 10.0}) game.film.Next(in(at + ahead) ? game.At(5) : InsideNow{}, at + ahead, true, ahead);
    }
    const auto acts = game.Goes(kTick, in(at) ? 5 : 0, at);
    kept += Count(acts, Is::Keep, 5);
    let_go += Count(acts, Is::LetGo, 5);
    if (at > 2.5 && at < 13.9) CHECK(game.Kept(5));
  }
  CHECK(kept == 1 && let_go == 1 && game.film.End().empty());
  // At a quarter of the speed the camera is there after four times as long. Fails when seconds of the film count as those of the clock.
  constexpr double kRate = 0.25;
  Game slow;
  slow.Put(One(5));
  kept = let_go = 0;
  for (int k = 0; k < 600; ++k) {
    const double at = k * kTick * kRate;
    const auto in = [](double second) { return second >= 12 && second < 14; };
    if (k == 160) slow.has[One(5).number].ready = true;
    if (k % 3 == 0) {
      for (const double ahead : {5.0, 10.0}) slow.film.Next(in(at + ahead) ? slow.At(5) : InsideNow{}, at + ahead, true, ahead / kRate);
    }
    const auto acts = slow.Goes(kTick, in(at) ? 5 : 0, at);
    kept += Count(acts, Is::Keep, 5);
    let_go += Count(acts, Is::LetGo, 5);
    if (at > 2.5 && at < 13.9) CHECK(slow.Kept(5));
  }
  CHECK(kept == 1 && let_go == 1);
}

// Three are kept at the most, and all of them were late before. The camera is in the third, the others are looked at five and ten seconds
// ahead, and a fourth comes with the next cut, in three: that one is kept, and the one furthest off goes. Fails when one that was late counts as needed now as soon as it is looked at.
void TheNextCutComesBeforeWhatIsFurtherAhead() {
  Game game;
  for (int i = 1; i <= 4; ++i) game.Put(One(i));
  game.Goes(4, 1, 0);
  game.Goes(4, 2, 10);
  game.Goes(4, 3, 59);
  CHECK(game.Kept(1) && game.Kept(2) && game.Kept(3));
  game.has[One(3).number].ready = true;
  for (int k = 0; k < 28; ++k) {   // the camera is in the third from the sixtieth second on
    const double at = 60 + k * kTick;
    if (k % 3 == 0) {
      game.film.Next(game.At(4), 63, true, 63 - at);
      game.film.Next(game.At(2), at + 5, true, 5);
      game.film.Next(game.At(1), at + 10, true, 10);
    }
    CHECK(Count(game.Goes(kTick, 3, at), Is::LetGo, 4) == 0);
    CHECK(game.Kept(4) && game.Kept(3) && game.Kept(2) && !game.Kept(1));
  }
}

// The cut is taken out of the film, or the playhead goes elsewhere: what was asked for goes. One that is there, or switched off, is
// not asked for at all, and with little memory only the camera's own is kept.
void WhatIsAskedForAheadGoesAgain() {
  Game game;
  for (int i = 1; i <= 3; ++i) game.Put(One(i, i == 2));
  game.has[One(3).number].off = true;
  for (int i = 1; i <= 3; ++i) game.film.Next(game.At(i), 20, true);
  const auto acts = game.Goes(0.5, 0, 16);
  CHECK(acts.size() == 1 && acts[0].is == Is::Keep && acts[0].inside.name == One(1).name);
  CHECK(Count(game.Goes(2, 0, 100), Is::LetGo, 1) == 1 && game.film.End().empty());
  game.film.Next(game.At(1), 20, true);
  CHECK(game.Goes(0.5, 0, 16, 100ull << 20).empty() && !game.Kept(1));
}

// An export: not one tick for one that is there.
void AnExportWaitsForOneThatIsNotThere() {
  RoomWait wait;
  wait.Begin(false);
  CHECK(!Waits(&wait, InsideNow{}) && !wait.owes());
  CHECK(!Waits(&wait, One(1, true)) && !wait.owes());
  CHECK(!Waits(&wait, One(2), true, kTick, false) && wait.owes());   // no picture is due yet
  CHECK(Waits(&wait, One(2)) && Waits(&wait, One(2), true, 100 * kTick) && wait.owes());
  CHECK(!Waits(&wait, One(2, true)) && !wait.owes() && !wait.without());
}

double Waited(RoomWait* wait, const InsideNow& one) {
  double waited = 0;
  while (waited < 1000 && Waits(wait, one)) waited += kTick;
  return waited;
}

// The longest time once for each inside of an export, both of its passes together.
void AnExportGivesUpOnce() {
  RoomWait wait;
  wait.Begin(false);
  const double first = Waited(&wait, One(1));
  CHECK(first > 179 && first < 181 && wait.without());
  CHECK(!wait.owes() && Waited(&wait, One(1)) == 0);
  CHECK(!Waits(&wait, InsideNow{}) && Waited(&wait, One(1)) == 0);   // cut away and back, or the pass for its layers
  InsideNow other_number = One(1);
  ++other_number.number;
  CHECK(Waited(&wait, other_number) == 0);
  CHECK(Waited(&wait, One(2)) > 179);   // another one has its own time
  wait.Begin(true);   // the next scene of the same video
  CHECK(!wait.without() && Waited(&wait, One(1)) == 0 && wait.without());
  wait.Begin(true);
  CHECK(!Waits(&wait, One(1, true)) && !wait.without());   // it has come since
  wait.Begin(false);
  CHECK(!wait.without() && Waited(&wait, One(1)) > 179);
}

// One still after the other in a room that does not come: only the first waits, and each says what it is without. Once it was
// seen there it is waited for again.
void StillsOfOneFilmGiveUpOnce() {
  RoomWait wait;
  wait.Begin(true);
  CHECK(Waited(&wait, One(1)) > 179 && wait.without());
  for (int still = 0; still < 5; ++still) {
    wait.Seen(One(1));
    wait.Begin(true);
    CHECK(!wait.without());
    CHECK(!Waits(&wait, One(1), true, kTick, false) && !wait.owes() && wait.without());   // nothing is owed: none is asked for
  }
  wait.Seen(One(1, true));
  wait.Begin(true);
  CHECK(Waited(&wait, One(1)) > 179);
}

// Cut between two insides, each is waited for as long as it takes: the time of one is not the other's, nor that of the last cut.
void ACutBetweenTwoInsides() {
  RoomWait wait;
  wait.Begin(false);
  for (int cut = 0; cut < 6; ++cut) {
    const int number = 1 + cut % 2;
    for (int i = 0; i < 1000; ++i) CHECK(Waits(&wait, One(number)));   // 100 s
    CHECK(!Waits(&wait, One(number, true)));
  }
  CHECK(!wait.without());
  for (int i = 0; i < 1000; ++i) Waits(&wait, One(1));
  CHECK(Waits(&wait, One(2)));
  for (int i = 0; i < 1000; ++i) CHECK(Waits(&wait, One(2)));
  // The same one again, with a cut to the street between: it had come, and went as the camera left.
  wait.Begin(false);
  for (int cut = 0; cut < 20; ++cut) {
    for (int i = 0; i < 1000; ++i) CHECK(Waits(&wait, One(1)));
    CHECK(!Waits(&wait, One(1, true)) && !Waits(&wait, InsideNow{}));
  }
  CHECK(!wait.without());
  // A game that stands for minutes has not waited them.
  wait.Begin(false);
  CHECK(Waits(&wait, One(3), true, 500) && Waits(&wait, One(3), true, 500));
}

// The camera in one that is ready `ready_at` seconds after it came, while the game reads on until `reads_until`; pictures are
// due from `asked` on. When the export waits no longer, and when the editor's line goes; 0 for what never was.
struct Shown {
  double waits = 0, line = 0;
  int lights = 0;
  bool without = false;
};
Shown Watched(double ready_at, double reads_until, double asked = 0, bool light = false) {
  Game game;
  RoomWait wait;
  Shown out;
  for (int k = 0; k < 2500; ++k) {
    const double t = k * kTick;
    game.Put(One(1, t >= ready_at));
    game.Goes(kTick, 1, 0, kPlenty, std::max(0.0, t - reads_until));
    if (t < asked) continue;
    if (t < asked + kTick) wait.Begin(false);
    const auto begins = [&] {
      ++out.lights;
      return light;
    };
    if (wait.Waits(game.At(1), game.film.CameraSeesItCome(), kTick, true, begins)) out.waits = t + kTick;
    if (game.film.CameraWaits()) out.line = t + kTick;
  }
  out.without = wait.without();
  return out;
}
bool About(double is, double wanted) { return std::fabs(is - wanted) < 0.35; }

// The game calls it ready long before it is to be seen: it reads on for the walls and all that stands in it.
void ReadyAloneIsNotThere() {
  const Shown reads_on = Watched(10, 67);   // calm for 3 s at 70
  CHECK(About(reads_on.waits, 70) && About(reads_on.line, 70) && !reads_on.without);
  const Shown quiet = Watched(10, -100);    // what was calm before it was ready says nothing of it
  CHECK(About(quiet.waits, 13) && About(quiet.line, 13));
  // There as the camera comes, it is as any place: no wait of its own and no word, also where the game reads on.
  CHECK(Watched(0, -100).waits == 0 && Watched(0, -100).line == 0 && Watched(0, 67).waits == 0 && Watched(0, 67).line == 0);
  CHECK(Watched(1, -100).line == 0);   // it came in time: nothing is said of it
  // A game that reads for ever: one limit for both, once.
  const Shown never = Watched(10, 1000);
  CHECK(About(never.waits, 180) && never.without && never.lights == 1);
  // An export asked for between the two waits for the rest of it.
  CHECK(About(Watched(10, 67, 30).waits, 70));
}

// Away and back, and it was kept: it is there as the camera comes.
void OneThatWasKeptIsThereAtOnce() {
  Game game;
  game.Put(One(1));
  game.Goes(5, 1, 0);
  game.Put(One(1, true));
  game.Goes(1, 1, 0, kPlenty, 0);
  CHECK(game.film.CameraWaits());
  game.Goes(1, 0, 0, kPlenty, 0);
  game.Goes(1, 1, 0, kPlenty, 0);
  CHECK(!game.film.CameraWaits() && !game.film.CameraSeesItCome());
}

// The picture's light was that of the empty room: it begins anew once as the wait is over, also when it was in vain. How long the
// picture waits for that is seen by the picture (core/light_rest.h), and no time goes for it here.
void ItsLightBeginsAnew() {
  const Shown came = Watched(10, 67, 0, true);
  CHECK(came.lights == 1 && About(came.waits, 70) && !came.without);
  const Shown never = Watched(1000, 1000, 0, true);
  CHECK(never.lights == 1 && About(never.waits, RoomWait::kMost) && never.without);
  CHECK(Watched(10, 67).lights == 1 && Watched(0, -100, 0, true).lights == 0);
  // Not before a picture is asked for: it is begun for that.
  RoomWait wait;
  wait.Begin(false);
  int lights = 0;
  const auto begins = [&] { return ++lights > 0; };
  wait.Waits(One(1), true, kTick, false, begins);
  for (int i = 0; i < 100; ++i) CHECK(!wait.Waits(One(1, true), false, kTick, false, begins) && wait.owes() && lights == 0);
  CHECK(!wait.Waits(One(1, true), false, kTick, true, begins) && lights == 1 && wait.lit() && !wait.owes());
  CHECK(!wait.Waits(One(1, true), false, kTick, true, begins) && !wait.Waits(InsideNow{}, false, kTick, true, begins) && lights == 1);
}

// A picture was taken where nothing was known of an inside yet: it is said at the end.
void OneThatWasNotKnownYetIsMissed() {
  RoomWait wait;
  wait.Begin(false);
  CHECK(!Waits(&wait, InsideNow{}) && !wait.without());
  wait.Missed();
  CHECK(wait.without());
  wait.Begin(true);
  CHECK(!wait.without());
}

// Somebody goes to the floor of a building: its roof is found at once, the floor when its inside is there.
void TheFloorComesBeforeTheRoof() {
  FloorBeforeRoof ground;
  // The ground itself takes ten seconds to come in: the time of the floor begins then.
  for (int i = 0; i < 100; ++i) CHECK(!ground.Roof(i * 0.1, false, false, false));
  CHECK(!ground.Roof(10, true, false, false) && !ground.Roof(11.9, true, false, false) && ground.Roof(12, true, false, false));
  // An inside that is still to come has no floor: not its roof, as long as there is time.
  FloorBeforeRoof inside;
  for (int i = 0; i < 190; ++i) CHECK(!inside.Roof(i * 0.1, true, true, false));
  CHECK(inside.Roof(19, true, true, true) && !inside.Roof(19, false, true, true));
  FloorBeforeRoof came;
  CHECK(!came.Roof(0, true, true, false) && !came.Roof(5, true, false, false) && !came.Roof(6.9, true, false, false));
  CHECK(came.Roof(7, true, false, false));
}

// None here, switched off, still coming and ready are four different things to the log.
void FourWaysAnInsideIsHere() {
  InsideNow off = One(1, true), pinned_off = One(1);
  off.off = pinned_off.off = true;
  CHECK(HowItIsHere({}) == InsideHere::None && HowItIsHere(One(1)) == InsideHere::Comes && HowItIsHere(One(1, true)) == InsideHere::Ready);
  CHECK(HowItIsHere(off) == InsideHere::Off && HowItIsHere(pinned_off) == InsideHere::Off);
  std::set<std::string> texts;
  for (const InsideNow& now : {InsideNow{}, off, One(1), One(1, true)}) texts.insert(InsideHereText(HowItIsHere(now)));
  CHECK(texts.size() == 4);
}

// The camera rests somewhere: one line for it, none for where it only passes, and none again for the same place.
void WhereTheCameraRestsIsToldOnce() {
  InsidesTold told;
  const auto stay = [&](float x, double seconds, const InsideNow& now) {
    int lines = 0;
    const float place[3] = {x, 5, -800};
    for (double at = 0; at < seconds; at += kTick) lines += told.Step(kTick, place, now);
    return lines;
  };
  CHECK(stay(100, 2.5, {}) == 0 && stay(150, 10, {}) == 1);
  CHECK(stay(160, 10, {}) == 0);                 // near the one that was told
  CHECK(stay(160, 10, One(1)) == 1);             // the inside there came in after all
  CHECK(stay(160, 10, One(1, true)) == 0);
  CHECK(stay(200, 10, One(1, true)) == 1);       // the other end of it
  CHECK(stay(150, 10, One(1, true)) == 0 && stay(100, 10, {}) == 1);   // back again, and where it only passed before
  // On its way through a town, 6 m a second: nothing. As slowly as a slider goes it rests.
  int lines = 0;
  float place[3] = {1000, 5, 0};
  for (int i = 0; i < 1000; ++i, place[0] += 6 * static_cast<float>(kTick)) lines += told.Step(kTick, place, One(i / 50));
  CHECK(lines == 0);
  for (int i = 0; i < 60; ++i, place[0] += 0.1f * static_cast<float>(kTick)) lines += told.Step(kTick, place, {});
  CHECK(lines == 1);
  // A game that stood is no rest, and there is an end to it.
  InsidesTold stood;
  for (int i = 0; i < 5; ++i) CHECK(!stood.Step(60, place, {}));
  lines = 0;
  for (int i = 0; i < 300; ++i) lines += stay(5000 + 30.0f * static_cast<float>(i), 4, {});
  CHECK(lines + 5 == static_cast<int>(InsidesTold::kMost));
}

}  // namespace

int main() {
  FourWaysAnInsideIsHere();
  WhereTheCameraRestsIsToldOnce();
  OneThatComesInTimeCostsNothing();
  APersonsInsideIsLookedAtAgainBeforeItIsLate();
  OneThatIsLateIsKeptAndTold();
  AGameThatStandsIsNotLate();
  AFourthTakesThePlaceOfTheFurthest();
  TheCamerasOwnIsNeverLetGo();
  WithLittleMemoryOnlyTheCamerasIsKept();
  TheGamesOwnIsLeftAlone();
  OneThatWentIsKnownAgain();
  AnotherOneUnderItsNumberIsNotIt();
  OneThatDoesNotHoldIsLeft();
  AnotherScriptKeepsThemAnew();
  OneThatIsOffIsOnlyTold();
  ACutToComeAsksForOneThatWasLate();
  AVideoAsksForTheNextOnTheFirstPassToo();
  OneAskedForInVainIsLate();
  AFilmThatIsPlayedAsksAheadToo();
  PlayWaitsForTheInsideOfItsOwnCamera();
  PlayWaitsForAnInsideWithoutANumber();
  APieceThatDoesNotComeIsWaitedForOnce();
  WhatIsLookedAtOnceOnTheWayStays();
  TheNextCutComesBeforeWhatIsFurtherAhead();
  WhatIsAskedForAheadGoesAgain();
  AnExportWaitsForOneThatIsNotThere();
  AnExportGivesUpOnce();
  StillsOfOneFilmGiveUpOnce();
  ACutBetweenTwoInsides();
  ReadyAloneIsNotThere();
  OneThatWasKeptIsThereAtOnce();
  ItsLightBeginsAnew();
  OneThatWasNotKnownYetIsMissed();
  TheFloorComesBeforeTheRoof();
  return test::Finish("film_insides_tests");
}
