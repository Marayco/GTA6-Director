#include "core/film_carry.h"

#include <string>
#include <string_view>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// Regression (2026-12-08): every swap of a new build into the game emptied the person's film. The film
// is carried across a swap when there is anything in it, for that game only, and only while fresh.
void AFilmWithAnythingInItIsCarried() {
  Film film;
  film.shots.emplace_back();
  Item camera;
  camera.id = 1;
  camera.kind = ItemKind::Camera;
  film.shots[0].items.push_back(camera);
  CHECK(!FilmWorthCarrying(film));   // a camera without keys: nothing to keep
  film.shots[0].items[0].keys = {0};
  CHECK(FilmWorthCarrying(film));
  film.shots[0].items[0].keys.clear();
  Item actor;
  actor.id = 2;
  actor.kind = ItemKind::Actor;
  film.shots[0].items.push_back(actor);
  CHECK(FilmWorthCarrying(film));
  CHECK(!FilmWorthCarrying(Film{}));
}

// Regression (2026-12-09, found while planning drives): a film of vehicles alone, with no key, clip,
// walk or actor, was not carried across a swap, and its vehicles and their drives were lost with it.
// A film vehicle is something to keep, as an actor is, and so is a drive.
void AFilmOfVehiclesAloneIsCarried() {
  Film film;
  film.shots.emplace_back();
  Item tank;
  tank.id = 1;
  tank.kind = ItemKind::Vehicle;
  tank.kit = "Game/GlacierSP/Gameplay/Hardware/Vehicles/CustomazationAssets/CombatGround/Vehicle_Abrams_SP";
  film.shots[0].items.push_back(tank);
  CHECK(FilmWorthCarrying(film));
  Drive drive;
  drive.points = {{10.0f, 0.0f, 0.0f}};
  film.shots[0].items[0].drives = {drive};
  CHECK(FilmWorthCarrying(film));
  // A drive alone carries the film whatever the item (none but a vehicle has one, but a film is kept
  // rather than lost on a doubt).
  film.shots[0].items[0].kind = ItemKind::World;
  CHECK(FilmWorthCarrying(film));
  film.shots[0].items[0].drives.clear();
  CHECK(!FilmWorthCarrying(film));   // the world alone, without keys: nothing to keep
}

// Regression: a place lit and graded with nobody in it yet, or a film with a player view only, was
// neither carried across a swap nor brought back after a crash.
void AFilmOfLightsAndLooksAloneIsCarried() {
  CHECK(!FilmWorthCarrying(GameFilm()));   // as the editor starts
  Film lit = GameFilm();
  Item light;
  light.id = 3;
  light.kind = ItemKind::Light;
  light.light = LightKind::Own;
  lit.shots[0].items.push_back(light);
  CHECK(FilmWorthCarrying(lit));
  for (int i = 0; i < kLookChannelCount; ++i) {
    Film graded = GameFilm();
    LookKeysOf(graded.shots[0], static_cast<LookChannel>(i)).push_back(LookKey{});
    CHECK(FilmWorthCarrying(graded));
  }
  Film ramped = GameFilm();
  SetSpeedKey(&ramped.shots[0].speed_keys, 30, 0.5f);
  CHECK(FilmWorthCarrying(ramped));
  Film marked = GameFilm();
  marked.shots[0].markers[12] = "the drop";
  CHECK(FilmWorthCarrying(marked));
  Film held = GameFilm();
  held.shots[0].HoldSpan(10, 20);
  CHECK(FilmWorthCarrying(held));
  Film seen = GameFilm();
  seen.shots[0].items[0].played = {PlayedView{}, PlayedView{}};
  CHECK(FilmWorthCarrying(seen));
  Film two = GameFilm();
  two.shots.push_back(two.shots[0]);
  CHECK(FilmWorthCarrying(two));
}

void ItIsTheGamesOwnAndOnlyWhileFresh() {
  CHECK(CarriedFilmName(1234) == "carried-film-1234.json");
  CHECK(CarriedFilmName(1234) != CarriedFilmName(4321));
  CHECK(CarriedFilmName(1234).find(".gta6film") == std::string::npos);   // never among the person's films
  CHECK(CarryIsFresh(1000, 1000));
  CHECK(CarryIsFresh(1000, 1000 + kCarryFreshSeconds));
  CHECK(!CarryIsFresh(1000, 1001 + kCarryFreshSeconds));
  CHECK(!CarryIsFresh(1000, 999));   // written after now: a clock that went back
  CHECK(!CarryIsFresh(0, 10));
  CHECK(CarriedFilmGame(CarriedFilmName(1234)) == 1234 && CarriedFilmGame(CarriedFilmName(1234, "-tankassault")) == 1234);
  CHECK(CarriedFilmGame("kept-film.json") == 0 && CarriedFilmGame("carried-film-.json") == 0 && CarriedFilmGame("") == 0);
}

// Regression: ejected, played on for twenty minutes and attached again, all in one game: the carried
// film was deleted as stale before it was looked at.
void TheGamesOwnFilmWaitsForItHoweverLong() {
  const int64_t started = 500, written = 1000, back = written + 20 * 60;
  CHECK(!CarryIsFresh(written, back));             // of a game nobody knows the start of
  CHECK(CarryIsFresh(written, back, started));
  CHECK(!CarryIsFresh(400, back, started));        // before this game was started: another's with the same number
  CHECK(CarryIsFresh(written, written - 5, started));   // a clock put back meanwhile
  CHECK(!CarryIsFresh(0, back, started));
  CHECK(!CarryGoes(7, 7, false, written, back));   // the clean-up never takes this game's
  CHECK(!CarryGoes(8, 7, true, written, back));    // nor that of another game that still runs
  CHECK(CarryGoes(8, 7, false, written, back));
  CHECK(!CarryGoes(8, 7, false, written, written + kCarryFreshSeconds));
}

// Regression (2026-12-08): after a swap the film came back but an actor played by one of the level's
// own soldiers had none: the film names no soldier for him (a soldier lives only as long as the
// game). The plugin that goes writes which soldier each actor had, beside the film.
void WhoPlayedWhomGoesAlong() {
  const std::string text = CarryText(1700, {{3, 0xD03869160ull}, {7, 0x1234ull}}, "{\"film\": 1}");
  int64_t written = 0;
  std::vector<CarriedLease> leases;
  std::string_view film;
  CHECK(ReadCarryText(text, &written, &leases, &film));
  CHECK(written == 1700);
  CHECK(leases.size() == 2 && leases[0].item == 3 && leases[0].soldier == 0xD03869160ull && leases[1].item == 7 &&
        leases[1].soldier == 0x1234ull);
  CHECK(film == "{\"film\": 1}");
  // Without actors there is no line of them; a file written before there was one still reads.
  CHECK(ReadCarryText(CarryText(1800, {}, "{}"), &written, &leases, &film) && written == 1800 && leases.empty() && film == "{}");
  CHECK(ReadCarryText("written 1900\n{\"old\": 1}", &written, &leases, &film) && written == 1900 && leases.empty() &&
        film == "{\"old\": 1}");
  // What is no carried film is refused.
  CHECK(!ReadCarryText("{\"film\": 1}", &written, &leases, &film));
  CHECK(!ReadCarryText("written soon\n{}", &written, &leases, &film));
  CHECK(!ReadCarryText("", &written, &leases, &film));
  // A line of actors that cannot be read loses its actors, not the film.
  CHECK(ReadCarryText("written 5\nleases 3=zz 4=0x10\n{}", &written, &leases, &film) && leases.size() == 1 &&
        leases[0].item == 4 && leases[0].soldier == 0x10 && film == "{}");
}

// Regression (2026-12-08): two swaps close together. The new copy opened the file the swap before had
// left lying, then passed over the one the old copy wrote as it left, so the actor it had cast was lost.
void TheLatestKeptFilmWins() {
  CHECK(TakeCarry(true, 0, true, 100));        // nothing in hand: any kept film
  CHECK(!TakeCarry(false, 0, true, 100));      // the person's own film is never replaced
  CHECK(TakeCarry(false, 100, true, 120));     // a kept one, untouched, and a later one comes
  CHECK(TakeCarry(false, 100, true, 100));     // written in the same second: still the later file
  CHECK(!TakeCarry(false, 120, true, 100));    // an older one does not replace it
  CHECK(!TakeCarry(false, 100, false, 120));   // changed since it was opened: it is the person's now
}

// Regression (2026-12-08): a second after a swap the new copy could not yet see the soldier an
// actor had, and the lease was dropped for good. What cannot be given is kept to try again.
void ALeaseNotGivenIsKept() {
  const std::vector<CarriedLease> leases{{3, 0x30}, {4, 0x40}};
  int asked = 0;
  std::vector<CarriedLease> left = GiveLeases(leases, [&](const CarriedLease& lease) {
    ++asked;
    return lease.item == 3;
  });
  CHECK(asked == 2);
  CHECK(left.size() == 1 && left[0].item == 4 && left[0].soldier == 0x40);
  left = GiveLeases(left, [](const CarriedLease&) { return true; });
  CHECK(left.empty());
}

// Regression (2026-12-08, a swap of rm28 for rm29): the plugin that went took the soldiers it had made
// away as it left, after it had written who played whom, so the next one found none and made new ones
// (and the allocator gave one of them the address an old one had had). A soldier the director made goes
// along now with his server half, his spawner, his kind and his kit, so the next plugin knows him as its
// own: it pairs his halves by the record, and takes him away when it leaves for good.
void ASoldierTheDirectorMadeGoesAlongAsHis() {
  CarriedLease made;
  made.item = 5;
  made.soldier = 0xDC7E85540ull;
  made.server = 0xDC7F61470ull;
  made.spawner = 0xD8C3E1240ull;
  made.kind = 0xD0B61D570ull;
  made.kit = "Squad Recon M01";
  CarriedLease level;
  level.item = 6;
  level.soldier = 0xD03869160ull;
  const std::string text = CarryText(2000, {made, level}, "{\"film\": 2}");
  int64_t written = 0;
  std::vector<CarriedLease> leases;
  std::string_view film;
  CHECK(ReadCarryText(text, &written, &leases, &film));
  CHECK(written == 2000 && film == "{\"film\": 2}");
  CHECK(leases.size() == 2);
  if (leases.size() != 2) return;
  CHECK(leases[0].item == 5 && leases[0].soldier == 0xDC7E85540ull && leases[0].server == 0xDC7F61470ull &&
        leases[0].spawner == 0xD8C3E1240ull && leases[0].kind == 0xD0B61D570ull && leases[0].kit == "Squad Recon M01");
  CHECK(leases[1].item == 6 && leases[1].soldier == 0xD03869160ull && leases[1].server == 0 && leases[1].kit.empty());
  CHECK(leases[0].Made() && !leases[1].Made());
  // A line of a made soldier that cannot be read leaves the lease as one of the level's, not the film.
  CHECK(ReadCarryText("written 5\nleases 3=0x30\nmade 3 0xzz 0x1 0x2 Kit\n{}", &written, &leases, &film) &&
        leases.size() == 1 && leases[0].soldier == 0x30 && !leases[0].Made() && film == "{}");
  // One for an actor the leases do not name is passed over.
  CHECK(ReadCarryText("written 5\nleases 3=0x30\nmade 9 0x1 0x2 0x3 Kit\n{}", &written, &leases, &film) &&
        leases.size() == 1 && !leases[0].Made() && film == "{}");
}

// Regression (2026-12-08): the game crashed and the person's film (two walking actors, four camera
// keys) was lost: it lived only in the plugin, written out only on a clean swap. The film is kept on
// disk as one works, and the plugin that comes into the next game brings it back.
void AFilmKeptOnDiskComesBackAfterACrash() {
  CHECK(std::string(kKeptFilmName).find(".gta6film") == std::string::npos);   // never among the person's films
  // The file: when it was written, which game wrote it, the film.
  const std::string text = KeptText(1700, 48268, "{\"film\": 1}");
  int64_t written = 0;
  uint32_t game = 0;
  std::string_view film;
  CHECK(ReadKeptText(text, &written, &game, &film) && written == 1700 && game == 48268 && film == "{\"film\": 1}");
  CHECK(ReadKeptText("written 5\r\ngame 7\r\n{}", &written, &game, &film) && written == 5 && game == 7 && film == "{}");
  CHECK(!ReadKeptText("{}", &written, &game, &film));
  CHECK(!ReadKeptText("written 5\n{}", &written, &game, &film));   // no game: not one of these
  CHECK(!ReadKeptText("written 5\ngame x\n{}", &written, &game, &film));

  KeptFilmFound found;
  found.film_empty = true;
  found.writer = 48268;
  found.self = 72048;
  found.writer_running = false;
  found.written = 1000;
  found.now = 1000 + 60;
  found.worth = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);   // the game that wrote it crashed a minute ago: it comes back
  KeptFilmFound other = found;
  other.writer_running = true;  // its game still runs: it goes on with it
  CHECK(FateOfKeptFilm(other) == KeptFate::Leave);
  other = found;
  other.worth = false;          // an empty film kept (File > New, then the game closed)
  CHECK(FateOfKeptFilm(other) == KeptFate::Leave);
  other = found;
  other.now = found.written + kKeptFreshSeconds;
  CHECK(FateOfKeptFilm(other) == KeptFate::Open);   // the next day still
}

// Regression: a kept film that was not opened was written over by the first change of the empty one, and
// nobody was told: over a day old, of a number Windows had given to another program, or not readable at that moment.
void AKeptFilmNotOpenedIsSetAside() {
  KeptFilmFound found;
  found.film_empty = true;
  found.writer = 48268;
  found.self = 72048;
  found.written = 100000;
  found.now = found.written + 60;
  found.worth = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);
  KeptFilmFound other = found;
  other.now = found.written + kKeptFreshSeconds + 1;   // from Friday, found on Sunday
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
  other.now = found.written - 1;                       // written after now: a clock that went back
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
  other = found;
  other.film_empty = false;                            // the person has a film in hand already (or a swap carried one)
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
  other = found;
  other.readable = false;                              // held by another program, damaged, or a newer director's
  other.worth = false;
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
  other.writer_running = true;
  CHECK(FateOfKeptFilm(other) == KeptFate::Leave);
  // The number is another program's now: it was started after the film was written.
  CHECK(!WriterStillRuns(0, 1000) && WriterStillRuns(900, 1000) && WriterStillRuns(1000, 1000) && !WriterStillRuns(1001, 1000));
  CHECK(RecoveredFilmName("2026-12-24", 1) == "Recovered 2026-12-24" && RecoveredFilmName("2026-12-24", 3) == "Recovered 2026-12-24 (3)");
  CHECK(UnreadFilmName("2026-12-24", 1) == "kept-film-unread-2026-12-24.json");
}

// Regression: back in the same game with nothing carried, the one copy left was refused, as this game's
// own, and written over.
void AGamesOwnKeptFilmComesBackWhenNothingWasCarried() {
  KeptFilmFound found;
  found.film_empty = true;
  found.writer = found.self = 72048;
  found.written = 100000;
  found.now = found.written + 3 * kKeptFreshSeconds;   // however long it was
  found.worth = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);
  found.tried = true;                                  // the game did not close: nothing is held against it
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);
  found.film_empty = false;                            // a swap carried it: that is this one, as late or later
  CHECK(FateOfKeptFilm(found) == KeptFate::Leave);
  found.film_empty = true;
  found.worth = false;                                 // the person had emptied it
  CHECK(FateOfKeptFilm(found) == KeptFate::Leave);
}

// Regression: a film that closes the game as its people are made came back at every start and closed it
// again. It comes back once.
void AFilmThatClosesTheGameComesBackOnce() {
  KeptFilmFound found;
  found.film_empty = true;
  found.writer = 48268;
  found.self = 72048;
  found.written = 1000;
  found.now = 1060;
  found.worth = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);
  found.tried = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::SetAside);
  CHECK(kFilmTriedSeconds >= 30.0 && kFilmTriedSeconds <= 120.0);
}

// Each map has its own film (2026-12-14: the Prologue's film came up in Tank Assault after a map load,
// its vehicles made at the Prologue's coordinates, and was written back over the kept one from there).
void EachMapKeepsItsOwnFilm() {
  CHECK(KeptFilmName("") == std::string(kKeptFilmName));
  CHECK(KeptFilmName("-tankassault") == "kept-film-tankassault.json");
  CHECK(CarriedFilmName(1234, "") == CarriedFilmName(1234));
  CHECK(CarriedFilmName(1234, "-tankassault") == "carried-film-1234-tankassault.json");
  // The stale ones are found by how the name starts and ends, whatever the map.
  CHECK(CarriedFilmName(1234, "-tankassault").rfind("carried-film-", 0) == 0);
}

// A director that leaves for another map keeps its film as nobody's (`unload map`): the director that
// comes into that map again opens it, in the same game too, where no swap carries a film.
void AFilmKeptOnLeavingAMapIsNobodys() {
  KeptFilmFound found;
  found.film_empty = true;
  found.writer = kKeptByNobody;
  found.self = 3196;
  found.writer_running = true;   // whatever is asked about "process 0"
  found.written = 1000;
  found.now = 1000 + 60;
  found.worth = true;
  CHECK(FateOfKeptFilm(found) == KeptFate::Open);
  KeptFilmFound other = found;
  other.film_empty = false;      // a film in hand stays
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
  other = found;
  other.worth = false;
  CHECK(FateOfKeptFilm(other) == KeptFate::Leave);
  other = found;
  other.now = found.written + kKeptFreshSeconds + 1;
  CHECK(FateOfKeptFilm(other) == KeptFate::SetAside);
}

// It is written a moment after a change, not on every frame of a drag, and only once the film changed
// in this plugin's hands (a plugin just come in does not write its empty film over the kept one).
void AFilmIsKeptAMomentAfterAChange() {
  CHECK(!KeepFilmNow(false, 100.0));
  CHECK(!KeepFilmNow(true, kKeepEverySeconds - 0.01));
  CHECK(KeepFilmNow(true, kKeepEverySeconds));
  CHECK(kKeepEverySeconds <= 3.0);   // a crash loses at most a few seconds of work
  // Regression: one that failed was not tried again before the next change.
  CHECK(!KeepFilmNow(false, kKeepAgainSeconds - 0.01, true) && KeepFilmNow(false, kKeepAgainSeconds, true));
  CHECK(KeepFilmNow(true, kKeepEverySeconds, true));   // a change is written as soon as ever
}

// Regression (2026-12-09, the audit of open item (a): a swap from rm24 to rm25 left no actors and no
// walk): the new copy looked for the film the old one kept for only two minutes from its own start,
// and its actors waited for their soldiers 15 s from that start too. A swap is a `load`, then an
// `unload` as a step of its own, often over a minute later: a film written after two minutes was never
// opened (and nothing said so), and one written after 15 s had its actors' soldiers given up at once.
void TheCarryIsLookedForAsLongAsThePluginLives() {
  CarryWatch watch;
  watch.Came(1000.0);   // it looks as it comes (CarryFilmIn), then
  CHECK(!watch.Look(1000.0 + kCarryLookSeconds / 2));   // twice a second, not every frame
  CHECK(watch.Look(1000.0 + kCarryLookSeconds));
  CHECK(!watch.Look(1000.0 + kCarryLookSeconds * 1.5));
  CHECK(watch.Look(1000.0 + kCarryLookSeconds * 2));
  CHECK(watch.Look(1000.0 + 125.0));                    // past the old two minutes
  CHECK(watch.Look(1000.0 + 3600.0));                   // and an hour on
}

void CarriedActorsWaitForTheirSoldiersFromTheTake() {
  CarryWatch watch;
  watch.Came(1000.0);
  CHECK(!watch.LeasesWait(1000.0, 7));   // nothing taken: no actor waits
  // The old copy left 125 s after this one came; its film opened as document 7.
  watch.Taken(1125.0, 7);
  CHECK(watch.LeasesWait(1125.0, 7));
  CHECK(watch.LeasesWait(1125.0 + kLeaseWaitSeconds, 7));
  CHECK(!watch.LeasesWait(1125.0 + kLeaseWaitSeconds + 0.1, 7));
  CHECK(kLeaseWaitSeconds >= 15.0);
  // Another film opened since (File > New, Open, `film clear`): the carried soldiers are not its actors',
  // though its actors may have the same numbers.
  CHECK(!watch.LeasesWait(1126.0, 8));
  // A second carry taken later waits again from its own take.
  watch.Taken(1200.0, 9);
  CHECK(watch.LeasesWait(1210.0, 9));
  CHECK(!watch.LeasesWait(1210.0, 7));
}

}  // namespace

int main() {
  AFilmKeptOnDiskComesBackAfterACrash();
  AKeptFilmNotOpenedIsSetAside();
  AGamesOwnKeptFilmComesBackWhenNothingWasCarried();
  AFilmThatClosesTheGameComesBackOnce();
  EachMapKeepsItsOwnFilm();
  AFilmKeptOnLeavingAMapIsNobodys();
  AFilmIsKeptAMomentAfterAChange();
  AFilmWithAnythingInItIsCarried();
  AFilmOfVehiclesAloneIsCarried();
  AFilmOfLightsAndLooksAloneIsCarried();
  TheGamesOwnFilmWaitsForItHoweverLong();
  ItIsTheGamesOwnAndOnlyWhileFresh();
  WhoPlayedWhomGoesAlong();
  TheLatestKeptFilmWins();
  ALeaseNotGivenIsKept();
  ASoldierTheDirectorMadeGoesAlongAsHis();
  TheCarryIsLookedForAsLongAsThePluginLives();
  CarriedActorsWaitForTheirSoldiersFromTheTake();
  return test::Finish("film_carry_tests");
}
