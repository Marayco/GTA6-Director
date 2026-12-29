// The strap of a gun on a lead's back (core/gun_strap.h): no clothes of theirs, neither in what is read of them nor in a film.

#include "core/gun_strap.h"

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"
#include "core/clothes_watch.h"
#include "core/film.h"
#include "core/film_io.h"

using namespace gta6d;

namespace {

constexpr uint32_t kLucias = 0xB991AF9E, kJasons = 0xC23382AA;
const SeenPiece kTee{0x601, kDefaultPack}, kJeans{0x604, kDefaultPack}, kMask{0xAC5C6AB0, kDefaultPack};

// What is read of somebody as the plugin reads it (plugin/wardrobe.cpp PiecesOf), and then as the recorder keeps it.
ClothesChange ReadIn(WornSets* seen, double second, std::vector<SeenPiece> pieces, int look = 0) {
  LeaveOutGunStraps(&pieces);
  return seen->Read(second, pieces, look);
}

// A recording of 2026-12-29: the rifle was on her back as it began, she had something else in the hand from 36.30 s on, and it was
// there again from 50.43 s on. The game says no pack of a strap that is worn.
void NobodyChangesForAGun() {
  for (const uint32_t strap : {kLucias, kJasons}) {
    const std::vector<SeenPiece> clothes = {kTee, kJeans}, with = {kTee, {strap, 0}, kJeans};
    WornSets seen;
    CHECK(!ReadIn(&seen, 0, with).any());
    CHECK(!ReadIn(&seen, 36.30, clothes).any());
    CHECK(!ReadIn(&seen, 50.43, with).any());
    CHECK(!ReadIn(&seen, 65.40, {kTee, kJeans, {strap, 0x8792206E}}).any());
    CHECK(seen.sets.size() == 1 && seen.times.size() == 1 && seen.times.back().until == 65.40);
    CHECK(seen.sets[0].size() == 2 && !ClothesChanged(seen.sets[0], clothes).any());

    // What they do change into is told, and that alone.
    const ClothesChange masked = ReadIn(&seen, 66.40, {kTee, kJeans, kMask});
    CHECK(masked.on.size() == 1 && masked.on[0].item == kMask.item && masked.off.empty());
    CHECK(!ReadIn(&seen, 67.40, {{strap, 0}, kTee, kJeans, kMask}).any());
    CHECK(seen.sets.size() == 2);
  }
}

// The time in a set of clothes is not shared out between that with a strap and that without one: the set worn longest is the film's.
void TheLongestOnStaysThat() {
  WornSets seen;
  ReadIn(&seen, 0, {kTee, kJeans});
  ReadIn(&seen, 30, {kTee, kJeans, {kLucias, 0}});
  ReadIn(&seen, 60, {kTee, kJeans, kMask});
  std::vector<ClothesSet> sets;
  for (const WornSets::Since& since : seen.times) sets.push_back({since.second, seen.sets[static_cast<size_t>(since.set)]});
  std::vector<double> worn;
  CHECK(FilmsClothes(sets, {{0, 0}}, 0, 100, &worn) == 0);
  CHECK(worn == (std::vector<double>{60, 40}));
}

Film WithClothes(const std::vector<DressPiece>& dress, const std::vector<DressPart>& parts) {
  Film film = GameFilm();
  Item actor;
  actor.id = 5;
  actor.kind = ItemKind::Actor;
  actor.name = "Lucia";
  actor.kit = "player_story000_00";
  actor.outfit = 1;
  actor.dress = dress;
  actor.dress_parts = parts;
  actor.undress = {0x700};
  film.shots[0].items.push_back(actor);
  return film;
}

// A film that was saved with a strap among somebody's clothes is read without it, and saved again as one that never had any.
void AFilmHasNone() {
  const std::vector<DressPiece> dress = {{0x601}, {0x604}};
  const std::vector<DressPart> parts = {{0x601, 7}};
  const std::string plain = FilmToText(WithClothes(dress, parts));
  const std::vector<std::vector<DressPiece>> saved = {
      {{0x601}, {kLucias}, {0x604}}, {{0x601}, {0x604}, {kJasons, 0x8792206E}}, {{kLucias}, {0x601}, {0x604}, {kJasons}}};
  for (const std::vector<DressPiece>& one : saved) {
    const std::string text = FilmToText(WithClothes(one, {{0x601, 7}, {kLucias, 8}, {kJasons, 9}}));
    Film film;
    std::string error;
    CHECK(text != plain && FilmFromText(text, &film, &error));
    if (film.shots.empty() || film.shots[0].items.empty()) continue;
    const Item& actor = film.shots[0].items.back();
    CHECK(actor.dress == dress && actor.dress_parts == parts && actor.undress == std::vector<uint32_t>{0x700});
    CHECK(FilmToText(film) == plain);
  }
  // Nothing but a strap: their look as it is.
  Film film;
  std::string error;
  CHECK(FilmFromText(FilmToText(WithClothes({{kLucias}}, {{kLucias, 8}})), &film, &error));
  CHECK(!film.shots.empty() && film.shots[0].items.back().dress.empty() && film.shots[0].items.back().dress_parts.empty());
}

}  // namespace

int main() {
  NobodyChangesForAGun();
  TheLongestOnStaysThat();
  AFilmHasNone();
  return test::Finish("gun_strap_tests");
}
