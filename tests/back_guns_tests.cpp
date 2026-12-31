#include "core/back_guns.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "core/back_gun_look.h"
#include "core/back_gun_play.h"
#include "core/body_file.h"
#include "core/body_track.h"
#include "core/gun_place.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kRifle = 0x298D4E30, kShotgun = 0x1D073A89, kBackBone = 0xE4C20001;

BackGun Gun(uint32_t weapon = kRifle, bool shown = true) {
  BackGun gun;
  gun.weapon = weapon;
  gun.shown = shown;
  gun.bone = kBackBone;
  gun.offset[0] = 0.1f;
  gun.offset[2] = -0.2f;
  gun.rotation[1] = 0.7f;
  return gun;
}

bool Near(double a, double b, double by = 0.001) { return std::fabs(a - b) < by; }

// What `on` says of each tick, thirty a second, for so many seconds.
template <typename On>
BackGunLog Log(double seconds, const On& on) {
  BackGunLog log;
  for (int k = 0; k <= std::lround(seconds * 30); ++k) log.Add(k / 30.0, on(k / 30.0));
  return log;
}

// Fails if a break is bridged as with what a hand holds: the rifle would hang on the back while it is in the hand.
void DrawnForAMomentItIsNotOnTheBack() {
  const std::vector<BackGunSpan> spans = Log(10, [](double at) {
                                           return at < 3 || at >= 3.5 ? std::vector<BackGun>{Gun()} : std::vector<BackGun>{};
                                         }).Spans(0, 10);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(Near(spans[0].until, 3 - 1 / 30.0) && Near(spans[1].from, 3.5) && Near(spans[1].until, 10));
}

// Fails if what the game shows of it is that of its beginning.
void WhetherItIsShownChanges() {
  const std::vector<BackGunSpan> spans = Log(6, [](double at) { return std::vector<BackGun>{Gun(kRifle, at < 2 || at >= 4)}; }).Spans(0, 6);
  CHECK(spans.size() == 3);
  if (spans.size() != 3) return;
  CHECK(spans[0].gun.shown && !spans[1].gun.shown && spans[2].gun.shown);
  CHECK(Near(spans[0].until, spans[1].from) && Near(spans[1].until, spans[2].from) && Near(spans[1].from, 2) && Near(spans[2].from, 4));
}

// Fails if it hangs as it did in the tick it was put away in, or if each tick on its way is one of its own.
void ItHangsAsItCameToRest() {
  const std::vector<BackGunSpan> spans = Log(5, [](double at) {
                                           BackGun gun = Gun();
                                           gun.offset[1] = at < 1.3 ? static_cast<float>(at) : 1.3f;
                                           return at < 1 ? std::vector<BackGun>{} : std::vector<BackGun>{gun};
                                         }).Spans(0, 5);
  CHECK(spans.size() == 1);
  if (spans.size() == 1) CHECK(Near(spans[0].gun.offset[1], 1.3) && Near(spans[0].from, 1) && Near(spans[0].until, 5));
}

void HungOtherwiseItIsAnother() {
  const std::vector<BackGunSpan> spans = Log(6, [](double at) {
                                           BackGun gun = Gun();
                                           gun.offset[0] += at < 3 ? 0.005f * std::sin(static_cast<float>(at) * 9) : 0.2f;
                                           return std::vector<BackGun>{gun};
                                         }).Spans(0, 6);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(Near(spans[1].gun.offset[0], 0.3) && Near(spans[0].until, spans[1].from));
}

// One that never hangs still leaves room for what comes after it.
void OneThatSwingsLeavesRoom() {
  const std::vector<BackGunSpan> spans = Log(120, [](double at) {
                                           BackGun gun = at < 110 ? Gun() : Gun(kShotgun);
                                           if (at < 110) gun.offset[0] = 0.3f * std::sin(static_cast<float>(at) * 5);
                                           return std::vector<BackGun>{gun};
                                         }).Spans(0, 120);
  CHECK(!spans.empty() && spans.size() <= kMostBackGuns);
  if (!spans.empty()) CHECK(spans.back().gun.weapon == kShotgun && Near(spans.back().from, 110) && Near(spans.back().until, 120));
}

void TwoGunsAreTwo() {
  const std::vector<BackGunSpan> spans = Log(4, [](double at) {
                                           std::vector<BackGun> guns{Gun(kShotgun)};
                                           if (at >= 1) guns.insert(guns.begin(), Gun(kRifle, false));
                                           return guns;
                                         }).Spans(-0.5, 5);
  CHECK(spans.size() == 2);
  if (spans.size() != 2) return;
  CHECK(spans[0].gun.weapon == kShotgun && Near(spans[0].from, -0.5) && Near(spans[0].until, 5));
  CHECK(spans[1].gun.weapon == kRifle && Near(spans[1].from, 1) && !spans[1].gun.shown);
}

void WhatMakesNoSenseIsNotKept() {
  BackGun boneless = Gun(), far_off = Gun(), none = Gun(0);
  boneless.bone = 0;
  far_off.offset[0] = 40;
  BackGunLog log;
  for (int k = 0; k < 30; ++k) log.Add(k / 30.0, {boneless, far_off, none});
  CHECK(log.Spans(0, 1).empty() && BackGunLog().Spans(0, 1).empty());
}

// --- the file ---

std::vector<BackGunSpan> SomeGuns() { return {{Gun(), 0.5, 1.25}, {Gun(kRifle, false), 1.25, 2}, {Gun(kShotgun), 2.5, 3}}; }

BodyFile AFile(const std::vector<HeldSpan>& held, const std::vector<BackGunSpan>& back) {
  BodyFile file;
  file.tracks.resize(2);
  for (size_t t = 0; t < 2; ++t) {
    file.tracks[t].model = 1000 + t;
    BodyWriter writer(&file.tracks[t]);
    BodyLayout layout;
    layout.groups = {{11, 1}};
    for (int i = 0; i < 90; ++i) {
      BodyBone bone;
      bone.turn[0] = std::sin(static_cast<float>(i) * 0.01f);
      bone.turn[3] = std::cos(static_cast<float>(i) * 0.01f);
      bone.turn_is = BodyIs::Value;
      writer.Add(static_cast<double>(t) * 3 + i / 30.0, layout, BodyBone{}, &bone, 1);
    }
    writer.Finish();
  }
  file.tracks[1].held = held;
  file.tracks[1].back = back;
  return file;
}

HeldSpan APhone() {
  HeldSpan phone;
  phone.thing.model = 42;
  phone.thing.bone = 7;
  phone.thing.left = true;
  phone.from = 1;
  phone.until = 2;
  return phone;
}

struct Folder {
  fs::path at = fs::temp_directory_path() / "gta6d-back-guns";
  Folder() { Clear(); }
  ~Folder() { Clear(); }
  void Clear() const {
    std::error_code code;
    fs::remove_all(at, code);
  }
};

uint32_t VersionOf(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  char start[12] = {};
  in.read(start, sizeof start);
  uint32_t is = 0;
  std::memcpy(&is, start + 8, 4);
  return is;
}

void AFileKeepsThem() {
  const Folder folder;
  for (const bool phone : {false, true}) {
    const BodyFile file = AFile(phone ? std::vector<HeldSpan>{APhone()} : std::vector<HeldSpan>{}, SomeGuns());
    std::string id, error;
    BodyFile back;
    CHECK(WriteBodyFile(folder.at, file, &id, &error) && ReadBodyFile(BodyPathIn(folder.at, id), &back, &error));
    CHECK(back.tracks.size() == 2);
    if (back.tracks.size() != 2) return;
    CHECK(back.tracks[0].back.empty() && back.tracks[1].back.size() == 3 && back.tracks[1].held.size() == (phone ? 1u : 0u));
    if (back.tracks[1].back.size() != 3) return;
    const std::vector<BackGunSpan> was = SomeGuns();
    for (size_t i = 0; i < 3; ++i) {
      const BackGunSpan& is = back.tracks[1].back[i];
      CHECK(is.gun.weapon == was[i].gun.weapon && is.gun.shown == was[i].gun.shown && is.gun.bone == was[i].gun.bone);
      CHECK(std::equal(is.gun.offset, is.gun.offset + 3, was[i].gun.offset) && std::equal(is.gun.rotation, is.gun.rotation + 3, was[i].gun.rotation));
      CHECK(is.from == was[i].from && is.until == was[i].until);
    }
    CHECK(BodyIdOf(back) == id);
  }
}

// Fails if a director before 0.3.0 cannot open the file, takes a gun for a thing or puts one into a hand: it reads version 2, no
// more than kMostHeld of a track, and leaves out what is no UsableHold.
void AnEarlierDirectorPassesOverThem() {
  const Folder folder;
  std::string id, error;
  const std::vector<HeldSpan> held{APhone()};
  CHECK(WriteBodyFile(folder.at, AFile(held, SomeGuns()), &id, &error) && VersionOf(BodyPathIn(folder.at, id)) == 2);
  const std::vector<HeldSpan> read = WithBackGuns(held, SomeGuns());
  CHECK(read.size() == 4 && BodyIdOf(AFile(read, {})) == id);   // to the byte what a writer of held things makes
  for (size_t i = 0; i < read.size(); ++i) CHECK(UsableHold(read[i].thing) == (i == 0) && (i == 0 || read[i].thing.weapon == 0));
  // As many as there may be, and more.
  const std::vector<HeldSpan> full(kMostHeld - 1, APhone());
  CHECK(WithBackGuns(full, SomeGuns()).size() == kMostHeld);
  BodyFile back;
  CHECK(WriteBodyFile(folder.at, AFile(full, SomeGuns()), &id, &error) && ReadBodyFile(BodyPathIn(folder.at, id), &back, &error));
  CHECK(back.tracks.size() == 2 && back.tracks[1].held.size() == kMostHeld - 1 && back.tracks[1].back.size() == 1);
}

// Fails if a recording without any is written otherwise than before.
void WithoutAnyNothingChanges() {
  const Folder folder;
  std::string id, error;
  CHECK(WriteBodyFile(folder.at, AFile({}, {}), &id, &error) && VersionOf(BodyPathIn(folder.at, id)) == 1);
  CHECK(WithBackGuns({APhone()}, {}).size() == 1 && WithBackGuns({}, {}).empty());
}

void DamagedOnesAreLeftOut() {
  const BackGunSpan good{Gun(), 1, 2};
  const HeldSpan as_written = WithBackGuns({}, {good}).front();
  BackGunSpan out;
  CHECK(BackGunOf(as_written, &out) && out.gun.bone == kBackBone);
  const auto damaged = [&](auto how) {
    HeldSpan one = as_written;
    how(&one);
    return !BackGunOf(one, &out) && !UsableHold(one.thing);
  };
  CHECK(damaged([](HeldSpan* one) { one->thing.model &= 0xFFFFFFFFull; }));
  CHECK(damaged([](HeldSpan* one) { one->thing.model &= ~0xFFFFFFFFull; }));
  CHECK(damaged([](HeldSpan* one) { one->thing.offset[1] = NAN; }));
  CHECK(damaged([](HeldSpan* one) { one->until = one->from; }));
  CHECK(damaged([](HeldSpan* one) { one->from = -INFINITY; }));
  CHECK(!BackGunOf(APhone(), &out));
}

void JoinedTracksKeepBoth() {
  BodyFile file = AFile({}, SomeGuns());
  file.tracks[0].back = {{Gun(kShotgun, false), 0.5, 1.5}};
  JoinTracks(&file.tracks, {1, 0});
  CHECK(file.tracks[0].back.empty() && file.tracks[1].back.size() == 4);
  if (file.tracks[1].back.size() == 4) CHECK(!file.tracks[1].back[0].gun.shown && file.tracks[1].back[3].gun.weapon == kShotgun);
  const size_t with = file.tracks[1].bytes();
  file.tracks[1].back.clear();
  CHECK(file.tracks[1].bytes() < with);
}

// --- the look ---

struct Memory {
  std::map<uint64_t, std::vector<uint8_t>> pieces;
  void Room(uint64_t at, size_t size) { pieces[at].assign(size, 0); }
  template <typename T>
  void Put(uint64_t at, T value) {
    auto one = std::prev(pieces.upper_bound(at));
    std::memcpy(one->second.data() + (at - one->first), &value, sizeof value);
  }
  ReadGame Read() const {
    return [this](uint64_t at, void* out, size_t size) {
      auto one = pieces.upper_bound(at);
      if (one == pieces.begin()) return false;
      --one;
      if (at + size > one->first + one->second.size()) return false;
      std::memcpy(out, one->second.data() + (at - one->first), size);
      return true;
    };
  }
};

constexpr uint64_t kGame = 0x140000000, kPerson = 0x5000, kOther = 0x5800, kGunItself = 0x20000 + 5 * 0x100, kWeaponPart = 0x31000, kLink = 0x42000;
constexpr uint64_t kHow = 0x51000 + 3 * 0xD0, kChain = 0x60000, kHider = 0x61000;
// The one object by its two numbers: as a holder has it, its place in the store and which of those that had the place (2), and as it
// has itself, with its kind between the two.
constexpr uint32_t kGunNumber = 5 | 2u << 17, kGunsOwnNumber = 5 | 4u << 17 | 2u << 22;

// Somebody, the seventh of the people, with a gun at place 9 or 10.
Memory Somebody(int place) {
  Memory game;
  game.Room(kPerson, 0x100);
  game.Put<uint32_t>(kPerson + 0x9C, 7 | 3u << 17 | 9u << 22);
  // Their parts: fifty each, of which they have the weapons.
  game.Room(kGame + 0xABBEECC, 4);
  game.Put<uint32_t>(kGame + 0xABBEECC, 50);
  game.Room(kGame + 0xABBEED8, 8);
  game.Put<uint64_t>(kGame + 0xABBEED8, 0x10000);
  game.Room(kGame + 0xABBEEE8, 8);
  game.Put<uint64_t>(kGame + 0xABBEEE8, 0x18000);
  game.Room(0x10000, 1000);
  for (uint64_t i = 0; i < 500; ++i) game.Put<uint16_t>(0x10000 + i * 2, 0xFFFF);
  game.Put<uint16_t>(0x10000 + 2 * (7 * 50 + 0x19), 1);
  game.Room(0x18000, 50 * 16);
  game.Put<uint64_t>(0x18000 + 0x19 * 16, kWeaponPart - 0x400);
  game.Put<uint64_t>(0x18000 + 0x19 * 16 + 8, 0x400);
  game.Put<uint64_t>(0x18000 + 0x0E * 16, 0x90000);
  game.Put<uint64_t>(0x18000 + 0x0E * 16 + 8, 0x10);
  game.Room(kWeaponPart, 0x400);
  game.Put<uint64_t>(kWeaponPart + 0x88 + (place == 9 ? 4 : 5) * 0x28, 0x33000);
  game.Room(0x33000, 0x20);
  game.Put<uint32_t>(0x33000 + 0x18, kGunNumber);
  // The objects.
  game.Room(kGame + 0xABBE2E8, 8);
  game.Put<uint64_t>(kGame + 0xABBE2E8, 0x1000);
  game.Room(0x1000, 0x40);
  game.Put<uint64_t>(0x1000, 0x20000);
  game.Put<uint32_t>(0x1008, 0x100);
  game.Put<uint32_t>(0x100C, 16);
  game.Put<uint64_t>(0x1028, 0x2000);
  game.Put<uint32_t>(0x1030, 0x80000000);
  game.Room(0x2000, 64);
  game.Put<uint32_t>(0x2000 + 5 * 4, 0x80000000 | 2u << 17);
  game.Room(kGunItself, 0x100);
  game.Put<uint32_t>(kGunItself + 0x9C, kGunsOwnNumber);
  // How they are fastened: in the second of eight places for each.
  const uint64_t table = kGame + 0xABBF3B0 + 4 * 0x238;
  game.Room(table, 0x20100);
  game.Put<uint32_t>(table + 0x14, 8);
  game.Put<uint8_t>(table + 1 + 0x38, 2);
  game.Put<uint8_t>(table + 0x1FFFF + 0x38, 0xFF);
  game.Put<uint64_t>(table + 0x20, 0x40000);
  game.Put<uint64_t>(table + 0x30, kLink);
  game.Room(kGame + 0x99AA8D0, 1);
  game.Put<uint8_t>(kGame + 0x99AA8D0, 1);
  game.Room(0x40000, 256);
  game.Put<uint16_t>(0x40000 + 2 * (5 * 8 + 2), 3);
  game.Room(kLink, 8 * 16);
  game.Put<uint64_t>(kLink + 2 * 16, 0x51000);
  game.Put<uint64_t>(kLink + 2 * 16 + 8, 0xD0);
  game.Room(kHow, 0xD0);
  game.Put<uint64_t>(kHow + 0x10, kPerson);
  game.Put<float>(kHow + 0x54, 0.25f);
  game.Put<float>(kHow + 0x6C, 1.0f);
  game.Put<int32_t>(kHow + 0xC0, 513);
  return game;
}

// The second in the chain of what else hides it says `bits`.
void Hidden(Memory* game, uint32_t bits) {
  game->Room(kChain, 0x40);
  game->Room(kHider, 0x40);
  game->Put<uint64_t>(kGunItself + 0x10, kChain);
  game->Put<uint64_t>(kChain, kHider);
  game->Put<uint64_t>(kChain + 8, kChain + 0x20);
  game->Put<uint64_t>(kHider, kGame + 0x1234);
  game->Put<uint64_t>(kChain + 0x20, kHider + 0x20);
  game->Put<uint64_t>(kHider + 0x20, kGame + 0x62E7A30);
  game->Put<uint32_t>(kHider + 0x28, bits);
}

void TheGunIsFoundWhereItHangs() {
  for (const int place : {9, 10}) {
    std::vector<GunHangs> guns;
    CHECK(GunsThatHang(kGame, kPerson, Somebody(place).Read(), &guns) && guns.size() == 1);
    if (guns.size() != 1) continue;
    CHECK(guns[0].place == place && guns[0].bone == 513 && guns[0].offset[1] == 0.25f && guns[0].turn[3] == 1.0f && guns[0].shown);
  }
}

// Fails if it is told by whether the object is drawn: the director hides people by other bits.
void OnlyTheCodeForWeaponsSaysWhetherItIsShown() {
  const auto shown = [](uint32_t bits) {
    Memory game = Somebody(9);
    Hidden(&game, bits);
    std::vector<GunHangs> guns;
    return GunsThatHang(kGame, kPerson, game.Read(), &guns) && guns.size() == 1 ? guns[0].shown ? 1 : 0 : -1;
  };
  CHECK(shown(0xFFFFFFFF) == 1 && shown(0xFFFFFFEF) == 0 && shown(0xFFFFFFF3) == 1 && shown(0) == 0);
}

void WhoHasNoneHasNone() {
  std::vector<GunHangs> guns(1);
  Memory no_part = Somebody(9);
  no_part.Put<uint16_t>(0x10000 + 2 * (7 * 50 + 0x19), 0xFFFF);
  CHECK(GunsThatHang(kGame, kPerson, no_part.Read(), &guns) && guns.empty());
  Memory empty = Somebody(9);
  empty.Put<uint64_t>(kWeaponPart + 0x88 + 4 * 0x28, 0);
  CHECK(GunsThatHang(kGame, kPerson, empty.Read(), &guns) && guns.empty());
  Memory another = Somebody(9);   // its place in the store is another's by now
  another.Put<uint32_t>(kGunItself + 0x9C, kGunsOwnNumber + (1u << 22));
  CHECK(GunsThatHang(kGame, kPerson, another.Read(), &guns) && guns.empty());
  Memory loose = Somebody(9);
  loose.Put<uint16_t>(0x40000 + 2 * (5 * 8 + 2), 0xFFFF);
  CHECK(GunsThatHang(kGame, kPerson, loose.Read(), &guns) && guns.empty());
  Memory on_another = Somebody(9);
  on_another.Put<uint64_t>(kHow + 0x10, kOther);
  CHECK(GunsThatHang(kGame, kPerson, on_another.Read(), &guns) && guns.empty());
}

// Fails if what cannot be read counts as an empty back.
void WhatCannotBeReadIsNoAnswer() {
  std::vector<GunHangs> guns;
  for (const uint64_t piece : {kPerson, kWeaponPart, kGunItself, kHow, kGame + 0xABBEED8, kGame + 0xABBE2E8, kLink, uint64_t{0x33000}}) {
    Memory game = Somebody(9);
    game.pieces.erase(piece);
    CHECK(!GunsThatHang(kGame, kPerson, game.Read(), &guns) && guns.empty());
  }
  Memory round = Somebody(9);   // a chain without an end
  Hidden(&round, 0xFFFFFFFF);
  round.Put<uint64_t>(kChain + 8, kChain);
  CHECK(!GunsThatHang(kGame, kPerson, round.Read(), &guns) && guns.empty());
  Memory no_turn = Somebody(9);
  no_turn.Put<float>(kHow + 0x6C, 0.0f);
  CHECK(!GunsThatHang(kGame, kPerson, no_turn.Read(), &guns));
  Memory no_person = Somebody(9);
  no_person.Put<uint32_t>(kPerson + 0x9C, 7 | 4u << 17);
  CHECK(!GunsThatHang(kGame, kPerson, no_person.Read(), &guns) && !GunsThatHang(0, kPerson, Somebody(9).Read(), &guns) &&
        !GunsThatHang(kGame, 0, Somebody(9).Read(), &guns));
}

void WhoGoesWithThePersonIsKnown() {
  Memory game = Somebody(9);
  CHECK(!GoesWithThePerson(kGame, kPerson, game.Read()));
  game.Put<uint16_t>(0x10000 + 2 * (7 * 50 + 0x0E), 0);
  CHECK(GoesWithThePerson(kGame, kPerson, game.Read()) && !GoesWithThePerson(kGame, 0, game.Read()));
}

// --- the film ---

BodySpan Stretch(double from, double until, double at) {
  BodySpan span;
  span.from = from;
  span.until = until;
  span.at = at;
  span.use.file = "0123456789abcdef";
  return span;
}

void TheFilmHasItWhenTheRecordingShowedIt() {
  BodyTrack track;
  track.back = {{Gun(), 10, 12}, {Gun(kRifle, false), 12, 14}, {Gun(kShotgun), 20, 21}};
  const BodyTrackFor track_for = [&](const BodyUse&) { return &track; };
  const std::vector<BodySpan> spans{Stretch(300, 600, 8)};   // from the track's second 8 to 18
  const auto at = [&](double frame) { return BackGunAt(spans, track_for, frame, 30, 3); };
  CHECK(!at(100).gun);
  const BackGunNow soon = at(300);
  CHECK(soon.gun && soon.gun->weapon == kRifle && Near(soon.in, 2));
  CHECK(at(270).gun && Near(at(270).in, 3) && !at(269).gun);
  CHECK(at(360).gun && at(360).in <= 0 && at(420).gun && at(420).in <= 0);
  CHECK(!at(422).gun && !at(450).gun);   // there and hidden
  CHECK(!at(590).gun && !at(700).gun);   // the shotgun came after this take
  CHECK(!BackGunAt({}, track_for, 0, 30, 3).gun);
  CHECK(!BackGunAt(spans, [](const BodyUse&) { return nullptr; }, 360, 30, 3).gun);
}

// Fails if it comes and goes with the takes.
void BetweenTwoTakesItStays() {
  BodyTrack track;
  track.back = {{Gun(), 0, 5}, {Gun(kShotgun), 30, 40}};
  const BodyTrackFor track_for = [&](const BodyUse&) { return &track; };
  const std::vector<BodySpan> spans{Stretch(100, 160, 1), Stretch(400, 460, 30)};
  const auto at = [&](double frame) { return BackGunAt(spans, track_for, frame, 30, 3); };
  for (const double frame : {0.0, 99.0, 130.0, 160.0, 250.0, 399.0}) CHECK(at(frame).gun && at(frame).gun->weapon == kRifle && at(frame).in <= 0);
  for (const double frame : {400.0, 459.0, 2000.0}) CHECK(at(frame).gun && at(frame).gun->weapon == kShotgun && at(frame).in <= 0);
  BodyTrack later;
  later.back = {{Gun(), 30, 40}};
  const BackGunNow next = BackGunAt(spans, [&](const BodyUse&) { return &later; }, 340, 30, 3);
  CHECK(next.gun && Near(next.in, 2));
}

// As it was read in the game (2026-12-28): the rifle left the back at 33.73 and was in the hand at 34.06. An actor's hand is told
// then, and has it a moment later. Fails if it is gone from the back meanwhile.
void OneThatIsDrawnStaysUntilTheHandCanHaveIt() {
  const BackGunLog log = Log(60, [](double at) { return at >= 28.36 && at < 33.73 ? std::vector<BackGun>{Gun()} : std::vector<BackGun>{}; });
  BodyTrack track;
  track.back = log.Spans(0, 60);
  std::vector<GunSample> ticks;
  for (int k = 0; k <= 60 * 30; ++k) {
    GunSample tick;
    tick.seconds = k / 30.0;
    tick.weapon = kRifle;
    tick.place = tick.seconds >= 28.62 && tick.seconds < 34.06 ? kOnTheBack : kAtTheRightHand;
    ticks.push_back(tick);
  }
  const Gunplay gun = GunplayOf(ticks, 30, {});
  CHECK(gun.held.size() == 3 && gun.held[2].frame == 1022);
  const BodyTrackFor track_for = [&](const BodyUse&) { return &track; };
  const std::vector<BodySpan> spans{Stretch(0, 1800, 0)};
  const auto at = [&](double seconds, const Gunplay* by) { return BackGunAt(spans, track_for, seconds * 30, 30, 3, by); };
  CHECK(at(33.6, &gun).gun && !at(33.6, &gun).drawn);
  for (const double seconds : {33.8, 34.0, 34.06, 34.3, 34.6}) {
    const BackGunNow now = at(seconds, &gun);
    CHECK(now.gun && now.gun->weapon == kRifle && now.in <= 0 && now.drawn);
  }
  CHECK(!at(34.8, &gun).gun && !at(40, &gun).gun);   // the game did not bring it
  CHECK(!at(33.9, nullptr).gun);
  // Not one the hand never had, had later, had in the left, or has let go of again.
  Gunplay other = gun;
  other.held.pop_back();
  CHECK(!at(33.9, &other).gun);
  other = gun;
  other.held[2].weapon = kShotgun;
  CHECK(!at(33.9, &other).gun);
  other = gun;
  other.held[2].frame = 1035;
  CHECK(!at(33.9, &other).gun);
  other = gun;
  other.held[2].place = kAtTheLeftHand;
  CHECK(!at(33.9, &other).gun);
  other = gun;
  other.held.push_back({1026, 0, kAtTheRightHand});
  CHECK(at(34.1, &other).gun && !at(34.3, &other).gun);
  // One the game hid on the back meanwhile is not shown, and one that is there now goes before it.
  track.back.push_back({Gun(kRifle, false), 33.75, 33.9});
  CHECK(!at(33.85, &gun).gun);
  track.back.back() = {Gun(kShotgun), 33.8, 40};
  CHECK(at(33.9, &gun).gun->weapon == kShotgun && !at(33.9, &gun).drawn);
  // One that comes later does not: it is still to be seen.
  track.back.back() = {Gun(kShotgun), 35, 40};
  CHECK(at(33.9, &gun).gun->weapon == kRifle && at(34.8, &gun).gun->weapon == kShotgun);
}

// The pose at the end of a fall holds, and so does what hung on them.
void OneWhoFellKeepsIt() {
  BodyTrack track;
  track.back = {{Gun(), 0, 5}};
  BodySpan falls = Stretch(0, 3000, 0);
  falls.falls = true;
  falls.last = 4;
  CHECK(BackGunAt({falls}, [&](const BodyUse&) { return &track; }, 2000, 30, 3).gun);
  BodySpan holds = Stretch(0, 3000, 6);
  holds.holds = true;
  track.back = {{Gun(), 7, 9}};
  CHECK(!BackGunAt({holds}, [&](const BodyUse&) { return &track; }, 30, 30, 3).gun);
}

void OnlyWhoHasOneIsLookedAt() {
  BodyTrack track;
  Item actor;
  actor.walks.resize(1);
  const BodyTrackFor track_for = [&](const BodyUse&) { return &track; };
  track.back = {{Gun(), 0, 5}};
  CHECK(!HasABackGun(actor, track_for));
  actor.walks[0].body.file = "0123456789abcdef";
  CHECK(HasABackGun(actor, track_for));
  actor.walks[0].body.on = false;
  CHECK(!HasABackGun(actor, track_for));
  actor.seat_body.file = "0123456789abcdef";
  CHECK(HasABackGun(actor, track_for));
  track.back[0].gun.shown = false;
  CHECK(!HasABackGun(actor, track_for));
}

// --- a film from before one was found ---

constexpr uint32_t kP90 = 0x78F78BAD, kPistol = 0x218CBD7D, kSticky = 0x25EAE03C;
bool Long(uint32_t weapon) { return weapon == kRifle || weapon == kShotgun || weapon == kP90; }
struct Listed {
  Gunplay gun;
  uint32_t At(double frame) const {
    const ListedBackGun now = BackGunOfTheList(gun, frame, 60, 0, &Long);
    return now.drawn ? 0 : now.gun.weapon;
  }
};

// Lucia's P90 of the tester's test5: on the back from the start, in the hand from 2.92 s on. It has to be there before that, and stays
// until the hand can have it. Fails if it goes on hanging there while she has it, or if one that knows nothing makes one up.
void TheListOfAnOldFilmHasTheGunOnTheBack() {
  Listed film;
  film.gun.held = {{0, kP90, kOnTheBack}, {175, kP90, kAtTheRightHand}, {6860, 0, 0}};
  const auto at = [&](double frame) { return BackGunOfTheList(film.gun, frame, 60, 3, &Long); };
  for (const double frame : {0.0, 60.0, 174.0}) {
    const ListedBackGun now = at(frame);
    CHECK(now.gun.weapon == kP90 && now.gun.shown && now.gun.bone == kBackGunBone && now.in <= 0 && !now.drawn);
  }
  CHECK(at(180).gun.weapon == kP90 && at(180).drawn && at(235).drawn);
  CHECK(at(236).gun.weapon == 0 && at(3000).gun.weapon == 0 && at(9000).gun.weapon == 0);
  film.gun.held.push_back({7200, kP90, kOnTheBack});
  CHECK(at(7000).gun.weapon == 0 && Near(at(7020).in, 3) && at(7020).gun.weapon == kP90 && at(7200).in <= 0);   // made ahead
  CHECK(BackGunOfTheList({}, 0, 60, 3, &Long).gun.weapon == 0);
  Gunplay pistol;
  pistol.held = {{0, kPistol, kOnTheBack}};
  CHECK(BackGunOfTheList(pistol, 10, 60, 3, &Long).gun.weapon == 0);
}

// Jason of test4 throws three bombs out of a stack: the list has the rifle in the hand, the bomb, and the rifle at the back for a
// frame between them. Fails if the rifle comes and goes with that.
void WhileTheHandHasAnotherItStaysOnTheBack() {
  Listed film;
  film.gun.held = {{0, 0, 0},         {100, kRifle, 0},   {400, kSticky, 0},  {524, kRifle, 9},  {525, kSticky, 9}, {542, kSticky, 0},
                   {609, kRifle, 9},  {611, kSticky, 9},  {628, kSticky, 0},  {700, kRifle, 9},  {760, kRifle, 0},  {900, kPistol, 0}};
  for (const double frame : {400.0, 450.0, 524.0, 530.0, 600.0, 610.0, 620.0, 680.0, 759.0}) CHECK(film.At(frame) == kRifle);
  for (const double frame : {50.0, 200.0, 399.0, 760.0, 850.0}) CHECK(film.At(frame) == 0);
  CHECK(film.At(950) == 0);   // they never have it again: it may be anywhere
  film.gun.held = {{0, kShotgun, 9}, {100, 0, 0}, {200, kPistol, 0}, {300, kShotgun, 0}};
  CHECK(film.At(50) == kShotgun && film.At(150) == 0 && film.At(250) == 0);   // it was seen that nothing hung there
}

void OneThatWasFoundIsNotMadeUp() {
  BodyTrack track;
  Item actor;
  actor.walks.resize(1);
  actor.walks[0].body.file = "0123456789abcdef";
  const BodyTrackFor track_for = [&](const BodyUse&) { return &track; };
  CHECK(!KnowsBackGuns(actor, track_for));
  track.back = {{Gun(kRifle, false), 0, 5}};
  CHECK(KnowsBackGuns(actor, track_for) && !HasABackGun(actor, track_for));
}

// Fails if one who comes takes it from one who has it.
void NoMoreThanTwelveAndWhoHasOneKeepsIt() {
  BackGunRoom room;
  for (int actor = 10; actor < 22; ++actor) CHECK(room.For(actor));
  CHECK(!room.For(22) && room.For(10));
  room.EndTick();
  CHECK(!room.For(1));
  for (int actor = 11; actor < 22; ++actor) CHECK(room.For(actor));
  room.EndTick();
  CHECK(room.For(1) && !room.For(2) && room.For(11));
}

}  // namespace

int main() {
  DrawnForAMomentItIsNotOnTheBack();
  WhetherItIsShownChanges();
  ItHangsAsItCameToRest();
  HungOtherwiseItIsAnother();
  OneThatSwingsLeavesRoom();
  TwoGunsAreTwo();
  WhatMakesNoSenseIsNotKept();
  AFileKeepsThem();
  AnEarlierDirectorPassesOverThem();
  WithoutAnyNothingChanges();
  DamagedOnesAreLeftOut();
  JoinedTracksKeepBoth();
  TheGunIsFoundWhereItHangs();
  OnlyTheCodeForWeaponsSaysWhetherItIsShown();
  WhoHasNoneHasNone();
  WhatCannotBeReadIsNoAnswer();
  WhoGoesWithThePersonIsKnown();
  TheFilmHasItWhenTheRecordingShowedIt();
  BetweenTwoTakesItStays();
  OneThatIsDrawnStaysUntilTheHandCanHaveIt();
  OneWhoFellKeepsIt();
  OnlyWhoHasOneIsLookedAt();
  TheListOfAnOldFilmHasTheGunOnTheBack();
  WhileTheHandHasAnotherItStaysOnTheBack();
  OneThatWasFoundIsNotMadeUp();
  NoMoreThanTwelveAndWhoHasOneKeepsIt();
  return test::Finish("back_guns_tests");
}
