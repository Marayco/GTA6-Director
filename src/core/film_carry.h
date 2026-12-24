#pragma once

// A film kept across a swap of the plugin in the same game (a new build loaded, the old one let go):
// the plugin that goes writes the film it holds in Documents\GTA6 Director (not among the films: it is
// no film of the person's), named after the game's process, and the one that comes opens it if it is
// fresh (a swap emptied the film every time).
// Nothing here touches a file; plugin/director.cpp does.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"

namespace gta6d {

// A film with anything in it: a key, a clip, a walk, a drive, a player view, an actor, a vehicle or a light;
// keys of its look or its speed, a marker, a freeze, or a second shot. An empty one is not carried.
bool FilmWorthCarrying(const Film& film);

// The file's name for the game's process `pid` ("carried-film-1234.json"): another game, or the stand-in
// the tests run, never opens this one's. `map` is the map's own part of the name (core/map_load.h
// MapFileSuffix, "-tankassault"; empty for the Prologue): a film is carried within one map only.
std::string CarriedFilmName(uint32_t pid, std::string_view map = {});

// The game a carried film's file is of ("carried-film-1234.json": 1234); 0 for any other name.
uint32_t CarriedFilmGame(std::string_view name);

// Seconds a carried film stays fresh: a swap takes a few; a film written when the game was left and
// found the next time it is started is not opened. One written since the game with this number was started
// (`game_started`; 0 when that is not known) is this very game's, and is fresh however long the person
// played on without the director.
inline constexpr int64_t kCarryFreshSeconds = 15 * 60;
bool CarryIsFresh(int64_t written, int64_t now, int64_t game_started = 0);
// Whether a carried film that lies there goes, unopened: another game's, which has ended, and stale. This
// game's own is for CarryIsFresh to say, and one of a game that still runs waits for the director to come back.
bool CarryGoes(uint32_t game, uint32_t self, bool game_running, int64_t written, int64_t now);

// Which soldier of the game each actor had: the film names none for one of the level's own soldiers
// (Item::kit empty), and the game keeps its soldiers across a swap, so the next plugin gives them back.
struct CarriedLease {
  int item = 0;
  uint64_t soldier = 0;
  // For a soldier the director made (0 and empty for one of the level's): his server half, the spawner
  // that built him, and the kind and kit he was made of, so that the next plugin knows him as its own
  // and the one that goes leaves him standing (regression, 2026-12-08: it took them away as it left).
  uint64_t server = 0;
  uint64_t spawner = 0;
  uint64_t kind = 0;
  std::string kit;
  bool Made() const { return server != 0 && spawner != 0; }
};

// The file: "written <seconds>", then "leases <item>=0x<soldier> ..." when there are any, then a line
// "made <item> 0x<server> 0x<spawner> 0x<kind> <kit>" for each soldier the director made, then the
// film's own text.
std::string CarryText(int64_t written, const std::vector<CarriedLease>& leases, std::string_view film_text);
// False when `text` is no such file. A lease that cannot be read is passed over.
bool ReadCarryText(std::string_view text, int64_t* written, std::vector<CarriedLease>* leases, std::string_view* film_text);

// Whether a kept film found now becomes the film. Always when the film in hand is empty; and when the
// film in hand is one kept earlier (`taken` its written time, 0 when none was) that nobody has changed
// since, a film kept as late or later replaces it (regression, 2026-12-08: two swaps close together, the
// new copy opened the file the swap before had left, then passed over the one written as the old copy
// left).
bool TakeCarry(bool film_empty, int64_t taken, bool untouched, int64_t written);

// Gives each lease by `give` (true: the actor has his soldier now) and returns those it could not
// give, to be tried again: right after a swap the new copy may not see the level's soldiers yet
// (regression, 2026-12-08: "0 of 1 actors with their soldiers" a second after a swap, the soldier
// there all along).
std::vector<CarriedLease> GiveLeases(const std::vector<CarriedLease>& leases, const std::function<bool(const CarriedLease&)>& give);

// A swap loads the new plugin before the old one leaves, and the old one writes its film only as it
// leaves: with `load` and `unload` as two steps, that is often a minute or more later. The plugin that
// came looks for a film kept for it twice a second for as long as it lives (a look is one check that a
// file is there), and the actors of a film it took wait for the soldiers they had for
// kLeaseWaitSeconds from the take, in that film only. Regression, 2026-12-09 (the rm24 -> rm25 swap
// that left no actors and no walk): both were counted from the plugin's own start, two minutes and
// 15 s, so a film written later was never opened, and one written after 15 s lost its soldiers at once.
inline constexpr double kCarryLookSeconds = 0.5;
inline constexpr double kLeaseWaitSeconds = 15.0;
class CarryWatch {
 public:
  void Came(double now) { looked_ = now; }
  // Whether to look now; true counts as a look.
  bool Look(double now);
  // A kept film was opened at `now` as the document `serial`.
  void Taken(double now, uint64_t serial) {
    taken_at_ = now;
    serial_ = serial;
    taken_ = true;
  }
  // Whether the carried actors still wait for their soldiers in the document `serial`: not in another
  // film opened since (its actors may have the same numbers).
  bool LeasesWait(double now, uint64_t serial) const {
    return taken_ && serial == serial_ && now - taken_at_ <= kLeaseWaitSeconds;
  }

 private:
  double looked_ = 0, taken_at_ = 0;
  uint64_t serial_ = 0;
  bool taken_ = false;
};

// A film kept on disk while one works, for after a crash (regression, 2026-12-08: the game crashed and
// the person's film was lost; it lived only in the plugin). The game's plugin writes it a moment after
// each change, in Documents\GTA6 Director (not among the films); the plugin that comes into the next
// game opens it when the game that wrote it is gone. A swap is the carry's (above), not this.
inline constexpr std::string_view kKeptFilmName = "kept-film.json";
// Each map keeps its own: the name with the map's part in it ("kept-film-tankassault.json"; the
// Prologue's, with an empty part, is kKeptFilmName).
std::string KeptFilmName(std::string_view map);
// The game a film is kept as when its director leaves for another map (`unload map`): nobody's, so
// the director that comes into that map again opens it, in the very game that wrote it too. (A swap
// within a map is the carry's; there the kept film is opened only when nothing was carried.)
inline constexpr uint32_t kKeptByNobody = 0;
// A day: a game that crashed in the evening and is started the next morning brings the film back. An older one is
// put among the person's films (KeptFate::SetAside).
inline constexpr int64_t kKeptFreshSeconds = 24 * 60 * 60;
// Seconds between a change and its writing: a drag that changes the film every frame is written
// every few seconds, and a crash loses at most that.
inline constexpr double kKeepEverySeconds = 2.0;
// Seconds until a film that could not be written is tried again, changed since or not, and how many tries in a
// row have to fail before the person is told: a virus scanner holds a file for a moment.
inline constexpr double kKeepAgainSeconds = 6.0;
inline constexpr int kKeepFailuresTold = 2;
// A film that came back is on trial for this long from the moment the director's camera is on, when its people are
// made. Should the game close before that, the film may be what closed it, and it is not opened a third time.
inline constexpr double kFilmTriedSeconds = 60.0;

// "written <seconds>", "game <pid>", then the film's own text.
std::string KeptText(int64_t written, uint32_t game, std::string_view film_text);
// False when `text` is no such file.
bool ReadKeptText(std::string_view text, int64_t* written, uint32_t* game, std::string_view* film_text);

// Whether the game that wrote a film still runs: Windows gives a number again to any other program, which then
// was started (`started`, seconds since 1970; 0: nothing runs with that number) after the film was written.
bool WriterStillRuns(int64_t started, int64_t written);

struct KeptFilmFound {
  bool film_empty = false;       // the film in hand has nothing in it (and no swap carried one)
  uint32_t writer = 0;           // the game that wrote the kept film
  uint32_t self = 0;             // this game
  bool writer_running = false;   // that game still runs
  int64_t written = 0, now = 0;
  bool worth = false;            // the kept film has anything in it
  bool readable = true;          // this director can read it whole
  bool tried = false;            // it came back once already, and the game closed while it was on trial
};
// What becomes of a kept film. Open: it is the film. SetAside: it is not, and it goes out of the way of the next
// one, among the person's films, for the file is written over with the first change. Leave: there is nothing in it
// to lose, or it is another's (a game that still runs) or what a swap carried already.
enum class KeptFate { Open, SetAside, Leave };
KeptFate FateOfKeptFilm(const KeptFilmFound& found);

// The name of a film that was set aside, among the person's films: "Recovered 2026-12-24", the second of that
// day "Recovered 2026-12-24 (2)".
std::string RecoveredFilmName(std::string_view date, int nth);
// And of a kept file that cannot be read at all, beside it: "kept-film-unread-2026-12-24.json".
std::string UnreadFilmName(std::string_view date, int nth);

// Whether the film is written now: it changed since it was last written (or since this plugin came,
// so a plugin just come in does not write its empty film over the kept one), and the last write was
// at least kKeepEverySeconds ago; or the last write failed (`failed`), kKeepAgainSeconds ago.
bool KeepFilmNow(bool changed, double seconds_since_write, bool failed = false);

}  // namespace gta6d
