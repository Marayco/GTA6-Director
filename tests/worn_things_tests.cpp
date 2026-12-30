// What a recording keeps of the things fastened to somebody beside their weapon, on the body and in the other hand, and which of
// it an actor has at a moment of the film (core/worn_things.h).

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "core/body_file.h"
#include "core/body_play.h"
#include "core/chute.h"
#include "core/held_things.h"
#include "core/model_key.h"
#include "core/worn_things.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kRifle = 0x298D4E30u, kPistol = 0x362C337Eu, kPhoneWeapon = 0x8BB05FD7u;
constexpr uint64_t kPhone = 42, kRadio = 43, kBackpack = 44, kCigarette = 45, kGunModel = 46, kPouch = 47;
constexpr uint32_t kRightBone = 0x12345678u, kLeftBone = 0x89ABCDEFu;
constexpr uint32_t kBackBone = 0x11112222u, kHipBone = 0x33334444u, kShoulderBone = 0x55556666u;
constexpr int kFps = 30;
constexpr double kAhead = 3;

bool Listed(uint32_t weapon) { return weapon == kRifle || weapon == kPistol; }

enum class On { Right, Left, Body };
HeldThing Thing(uint64_t model, On where, uint32_t bone = 0) {
  HeldThing thing;
  thing.model = model;
  thing.left = where == On::Left;
  thing.body = where == On::Body;
  thing.bone = bone != 0 ? bone : where == On::Right ? kRightBone : where == On::Left ? kLeftBone : kBackBone;
  thing.offset[1] = 0.05f;
  return thing;
}
FastenedThing Seen(uint64_t model, On where, uint32_t bone = 0) { return {Thing(model, where, bone), false, 0}; }
FastenedThing Gun(uint32_t weapon, On where, uint32_t bone = 0) { return {Thing(kGunModel, where, bone), true, weapon}; }

std::vector<uint64_t> Models(const std::vector<HeldThing>& things) {
  std::vector<uint64_t> out;
  for (const HeldThing& thing : things) out.push_back(thing.model);
  return out;
}
using Which = std::vector<uint64_t>;

GunAnswers InTheRight(uint32_t weapon) {
  GunAnswers has;
  has.right = has.wanted = weapon;
  return has;
}

// What a look at somebody with these weapons and these things keeps.
Which Kept(const GunAnswers& has, const std::vector<FastenedThing>& on_them, bool told = true) {
  return Models(KeptOfALook(on_them, HandsWithAGun(has, Listed), told, Listed));
}

// A guard with a pistol and a radio, a robber with a rifle: the hand without the gun has what it has, and the gun is no thing.
void TestTheOtherHandKeepsItsThing() {
  CHECK((Kept(InTheRight(kPistol), {Gun(kPistol, On::Right), Seen(kRadio, On::Left)}) == Which{kRadio}));
  CHECK((Kept(InTheRight(kRifle), {Gun(kRifle, On::Right)}).empty()));
  // Seen in a recording: a phone in the left hand and the rifle in the right one.
  CHECK((Kept(InTheRight(kRifle), {Gun(kRifle, On::Right), {Thing(kPhone, On::Left), true, kPhoneWeapon}}) == Which{kPhone}));
  CHECK((Kept(InTheRight(kRifle), {Gun(kRifle, On::Right), Seen(kCigarette, On::Right)}).empty()));   // what is with the gun is of the gun
  GunAnswers left;
  left.left = kPistol;
  CHECK((Kept(left, {Gun(kPistol, On::Left), Seen(kCigarette, On::Right), Seen(kRadio, On::Left)}) == Which{kCigarette}));
  // A long gun that hangs at the right hand is in it, and one on the back is not.
  GunAnswers back;
  back.body[kBack] = kRifle;
  CHECK((Kept(back, {Gun(kRifle, On::Body), Seen(kCigarette, On::Right)}) == Which{kCigarette}));
  back.hangs = {0.05f, 0.6f};
  CHECK((Kept(back, {Gun(kRifle, On::Body), Seen(kCigarette, On::Right), Seen(kRadio, On::Left)}) == Which{kRadio}));
}

// The object of a weapon is never one of the things, wherever it is and whatever the game says of the hands; a phone, which is a
// weapon to the game and none of them, is one.
void TestAWeaponIsNoThing() {
  CHECK((Kept({}, {Gun(kRifle, On::Right), Gun(kPistol, On::Left)}).empty()));
  CHECK((Kept({}, {{Thing(kPhone, On::Right), true, kPhoneWeapon}}) == Which{kPhone}));
  CHECK((Kept({}, {Gun(kPistol, On::Body, kHipBone), Gun(0, On::Body), Gun(kPhoneWeapon, On::Body)}).empty()));
  // An unlisted/variant weapon hash on a weapon-hand bone (wh_r / wh_l) is never recorded or played back as a plain prop.
  constexpr uint32_t kVariantWeapon = 0x3841E9AEu;
  CHECK((Kept(InTheRight(kRifle), {Gun(kVariantWeapon, On::Left, kWeaponLeftBone)}).empty()));
  CHECK((Kept({}, {Gun(kVariantWeapon, On::Right, kWeaponRightBone)}).empty()));
  CHECK(!HasTheThing(Thing(kGunModel, On::Left, kWeaponLeftBone), HandsNow{}));
  CHECK(!HasTheThing(Thing(kGunModel, On::Right, kWeaponRightBone), HandsNow{}));
  CHECK(HasTheThing(Thing(kPhone, On::Left, kLeftBone), HandsNow{}));
}

// One the game counts as a weapon, and which could not be read. In the hands of somebody without a weapon it is what it was before
// weapons were told from things: a phone. Beside a weapon it may be another one.
void TestAWeaponThatCouldNotBeRead() {
  CHECK((Kept({}, {{Thing(kPhone, On::Right), true, 0}, Seen(kCigarette, On::Left)}) == Which{kPhone, kCigarette}));
  const FastenedThing beside = {Thing(kPhone, On::Left), true, 0};
  CHECK((Kept(InTheRight(kPistol), {Gun(kPistol, On::Right), beside, Seen(kBackpack, On::Body)}) == Which{kBackpack}));
}

bool Told(const GunAnswers& has, const std::vector<FastenedThing>& on_them, bool told = true) {
  return HandsTold(on_them, HandsWithAGun(has, Listed), told, Listed);
}
FastenedThing WithoutAnId(FastenedThing one) {
  one.thing.bone = 0;
  return one;
}

// On a bone without an id nothing can be fastened again. That leaves open what the hand holds, but only for a thing.
void TestABoneWithoutAnId() {
  CHECK(!Told({}, {WithoutAnId(Seen(kCigarette, On::Right))}) && Told({}, {Seen(kCigarette, On::Right)}) && Told({}, {}));
  CHECK(!Told(InTheRight(kPistol), {WithoutAnId(Seen(kRadio, On::Left))}));
  CHECK(Told(InTheRight(kPistol), {WithoutAnId(Seen(kCigarette, On::Right))}));   // of the gun
  CHECK(Told({}, {WithoutAnId(Seen(kBackpack, On::Body))}));
  CHECK(!Told({}, {WithoutAnId(Seen(kCigarette, On::Right))}, false));
  CHECK(Told(InTheRight(kPistol), {WithoutAnId(Seen(kRadio, On::Left))}, false));
  // A phone in the hand for three seconds, and then a rifle on such a bone, with a radio in the other hand.
  const FastenedThing rifle = WithoutAnId(Gun(kRifle, On::Right));
  HeldLog log;
  for (int k = 0; k <= 100; ++k) {
    const GunAnswers has = k <= 30 ? GunAnswers{} : InTheRight(kRifle);
    const std::vector<FastenedThing> on_them = k <= 30 ? std::vector<FastenedThing>{Seen(kPhone, On::Right)}
                                                       : std::vector<FastenedThing>{rifle, Seen(kRadio, On::Left)};
    if (Told(has, on_them)) log.Add(k / 10.0, KeptOfALook(on_them, HandsWithAGun(has, Listed), true, Listed));
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 10);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(spans[0].thing.model == kPhone && std::fabs(spans[0].until - 3) < 0.01 && spans[1].thing.model == kRadio);
}

// A man with a backpack, a guard with a radio on the shoulder, a policeman with a pistol in the holster.
void TestWhatHangsOnTheBody() {
  CHECK((Kept({}, {Seen(kBackpack, On::Body)}) == Which{kBackpack}));
  CHECK((Kept(InTheRight(kPistol), {Gun(kPistol, On::Right), Seen(kRadio, On::Body, kShoulderBone)}) == Which{kRadio}));
  CHECK((Kept({}, {Gun(kPistol, On::Body, kHipBone)}).empty()));
  // One whose bone has no id could be fastened to nothing later. The canopy the film makes itself.
  FastenedThing nowhere = Seen(kBackpack, On::Body);
  nowhere.thing.bone = 0;
  CHECK((Kept({}, {nowhere, Seen(ModelKey(kChuteCanopyModel), On::Body)}).empty()));
  FastenedThing far_off = Seen(kBackpack, On::Body);
  far_off.thing.offset[2] = 4;
  CHECK((Kept({}, {far_off}).empty()));
}

// Where the game does not say which object is a weapon, it is as before there were things on the body.
void TestWhereWeaponsCannotBeTold() {
  CHECK((Kept(InTheRight(kPistol), {Seen(kGunModel, On::Right), Seen(kRadio, On::Left), Seen(kBackpack, On::Body)}, false).empty()));
  CHECK((Kept({}, {Seen(kCigarette, On::Right), Seen(kPhone, On::Left), Seen(kBackpack, On::Body)}, false) == Which{kCigarette, kPhone}));
}

void TestNoMoreThanSixTheHandsFirst() {
  std::vector<FastenedThing> on_them;
  for (uint64_t k = 0; k < 8; ++k) on_them.push_back(Seen(100 + k, On::Body));
  on_them.push_back(Seen(kPhone, On::Left));
  on_them.push_back(Seen(kCigarette, On::Right));
  const Which first = Kept({}, on_them);
  CHECK(first.size() == kMostOnSomebody && kMostOnSomebody == 6);
  CHECK((Which(first.begin(), first.begin() + 2) == Which{kPhone, kCigarette}));
  // The same ones when the game has them in another order.
  std::reverse(on_them.begin(), on_them.end());
  Which again = Kept({}, on_them), sorted = first;
  std::sort(again.begin(), again.end());
  std::sort(sorted.begin(), sorted.end());
  CHECK(again == sorted);
}

// Tracks by their number, as a film has them by the file.
struct Tracks {
  std::vector<BodyTrack> all;
  BodyTrackFor For() const {
    return [this](const BodyUse& use) {
      const auto track = static_cast<size_t>(use.track);
      return track < all.size() ? &all[track] : nullptr;
    };
  }
};
// A stretch of the film from one second to another, at `at` of its track.
BodySpan Span(double from, double until, double at, int track = 0, int walk = 0) {
  BodySpan span;
  span.from = from * kFps;
  span.until = until * kFps;
  span.at = at;
  span.walk = walk;
  span.use.file = "0123456789abcdef";
  span.use.track = track;
  return span;
}
BodyTrack TrackWith(const std::vector<HeldSpan>& held) {
  BodyTrack track;
  track.held = held;
  return track;
}

Which Worn(const std::vector<BodySpan>& spans, const Tracks& tracks, double second, bool now = true) {
  Which out;
  for (const ThingNow& one : WornInTheFilm(spans, tracks.For(), second * kFps, kFps, kAhead)) {
    if ((one.in <= 0) == now) out.push_back(one.thing->model);
  }
  return out;
}
Which Held(const std::vector<BodySpan>& spans, const Tracks& tracks, double second, const HandsNow& hands = {}) {
  Which out;
  for (const ThingNow& one : HeldInTheFilm(spans, tracks.For(), second * kFps, kFps, kAhead)) {
    if (one.in <= 0 && HasTheThing(*one.thing, hands)) out.push_back(one.thing->model);
  }
  return out;
}

// From the recorder to the film: somebody with a pistol, a radio in the left hand and a backpack.
void TestAllTheWay() {
  HeldLog log;
  for (int k = 0; k <= 100; ++k) {
    std::vector<FastenedThing> on_them = {Gun(kPistol, On::Right), Gun(kPistol, On::Body, kHipBone), Seen(kBackpack, On::Body)};
    if (k >= 40 && k <= 80) on_them.push_back(Seen(kRadio, On::Left));
    log.Add(k / 10.0, KeptOfALook(on_them, HandsWithAGun(InTheRight(kPistol), Listed), true, Listed));
  }
  BodyFile file;
  file.tracks.resize(1);
  BodyWriter writer(&file.tracks[0]);
  BodyLayout layout;
  layout.groups = {{11, 1}};
  for (int i = 0; i <= 300; ++i) {
    BodyBone bone;
    bone.turn[3] = 1;
    bone.turn_is = BodyIs::Value;
    writer.Add(i / 30.0, layout, BodyBone{}, &bone, 1);
  }
  writer.Finish();
  file.tracks[0].held = log.Spans(0, 10);
  CHECK(file.tracks[0].held.size() == 2);

  const fs::path folder = fs::temp_directory_path() / "gta6d-worn-things";
  std::error_code code;
  fs::remove_all(folder, code);
  std::string id, error;
  Tracks tracks;
  BodyFile back;
  CHECK(WriteBodyFile(folder, file, &id, &error) && ReadBodyFile(BodyPathIn(folder, id), &back, &error) && back.tracks.size() == 1);
  tracks.all = back.tracks;
  fs::remove_all(folder, code);
  if (tracks.all.size() != 1 || tracks.all[0].held.size() != 2) return;
  CHECK(tracks.all[0].held[0].thing.body && !tracks.all[0].held[0].thing.left && tracks.all[0].held[0].thing.model == kBackpack);
  CHECK(!tracks.all[0].held[1].thing.body && tracks.all[0].held[1].thing.left && tracks.all[0].held[1].thing.model == kRadio);
  CHECK(BodyIdOf(back) == id);

  HandsNow armed;
  armed.taken_right = true;
  const std::vector<BodySpan> spans = {Span(0, 10, 0)};
  CHECK((Worn(spans, tracks, 6) == Which{kBackpack} && Held(spans, tracks, 6, armed) == Which{kRadio}));
  CHECK((Worn(spans, tracks, 2) == Which{kBackpack} && Held(spans, tracks, 2, armed).empty()));
}

// Only the hand that has the weapon, or a prop the film gave it, has no room for a recorded thing.
void TestWhoseHandsAreTaken() {
  HandsNow right, left;
  right.taken_right = true;
  left.taken_left = true;
  const HeldThing in_the_right = Thing(kPhone, On::Right), in_the_left = Thing(kRadio, On::Left), worn = Thing(kBackpack, On::Body);
  CHECK(HasTheThing(in_the_right, {}) && HasTheThing(in_the_left, {}) && HasTheThing(worn, {}));
  CHECK(!HasTheThing(in_the_right, right) && HasTheThing(in_the_left, right) && HasTheThing(worn, right));
  CHECK(HasTheThing(in_the_right, left) && !HasTheThing(in_the_left, left) && HasTheThing(worn, left));
  HeldThing pistol;
  pistol.weapon = kPistol;
  CHECK(!HasTheThing(pistol, {}));   // an actor is given that
}

void TestTheFilmsOwnChute() {
  HandsNow falls;
  falls.chute = true;
  const HeldThing bag = Thing(ModelKey(kChuteBagModel), On::Body);
  CHECK(HasTheThing(bag, {}) && !HasTheThing(bag, falls) && HasTheThing(Thing(kBackpack, On::Body), falls));
}

// Somebody with a phone in the hand and a bag on the back dies at 5 s of the film. Their recorded fall ends at 7 s of the track,
// and the phone is out of the hand 0.6 s after the death.
void TestTheDead() {
  Tracks tracks;
  tracks.all = {TrackWith({{Thing(kPhone, On::Right), 0, 5.6}, {Thing(kBackpack, On::Body), 0, 7}}),
                TrackWith({{Thing(kPhone, On::Right), 0, 7}, {Thing(kBackpack, On::Body), 0, 7}})};
  std::vector<BodySpan> spans = {Span(0, 5, 0)};
  HandsNow alive, dead, falls;
  dead.dead = falls.dead = falls.falls = true;
  // Without a recorded fall the hand lets go as they die, and the bag stays where it is.
  const HeldThing phone = Thing(kPhone, On::Right), bag = Thing(kBackpack, On::Body);
  CHECK(!HasTheThing(phone, dead) && HasTheThing(phone, falls) && HasTheThing(bag, dead) && HasTheThing(bag, falls));
  CHECK((Held(spans, tracks, 4.9, alive) == Which{kPhone} && Held(spans, tracks, 5.1, dead).empty()));
  for (const double second : {4.9, 5.0, 5.1, 6.0, 60.0}) CHECK((Worn(spans, tracks, second) == Which{kBackpack}));
  // With it, it is as it was recorded.
  spans[0].until = 1e9;
  spans[0].falls = true;
  spans[0].last = 7;
  CHECK((Held(spans, tracks, 5.5, falls) == Which{kPhone}));
  CHECK((Held(spans, tracks, 5.8, falls).empty() && Held(spans, tracks, 60, falls).empty()));
  CHECK((Held(spans, tracks, 4.0, alive) == Which{kPhone}));   // back before it
  for (const double second : {4.9, 5.1, 6.9, 7.5, 600.0}) CHECK((Worn(spans, tracks, second) == Which{kBackpack}));
  // What they still have in the hand as they lie is there for as long as they lie.
  spans[0].use.track = 1;
  CHECK((Held(spans, tracks, 6.9, falls) == Which{kPhone} && Held(spans, tracks, 600, falls) == Which{kPhone}));
}

// What hangs on somebody does not go with a hole between two takes, nor with the last one's end.
void TestWhatIsWornStays() {
  Tracks tracks;
  // A backpack all along, a radio from the track's second 4 to 6, a pouch from 12 on.
  tracks.all = {TrackWith({{Thing(kBackpack, On::Body), 0, 20},
                           {Thing(kRadio, On::Body), 4, 6},
                           {Thing(kPouch, On::Body), 12, 20},
                           {Thing(kPhone, On::Left), 0, 20}})};
  // The film's seconds 2 to 7 are the track's 0 to 5, a hole up to 10, a seat from there to 15 at the track's 8 to 13.
  const std::vector<BodySpan> spans = {Span(2, 7, 0), Span(10, 15, 8, 0, -1)};
  CHECK((Worn(spans, tracks, 0) == Which{kBackpack}));              // before the first take
  CHECK((Worn(spans, tracks, 3) == Which{kBackpack} && Worn(spans, tracks, 3, false) == Which{kRadio}));   // made before it is seen
  CHECK((Worn(spans, tracks, 6.5) == Which{kBackpack, kRadio}));
  CHECK((Worn(spans, tracks, 8) == Which{kBackpack, kRadio}));      // in the hole, as at its beginning
  CHECK((Worn(spans, tracks, 8.5, false).empty()));                 // nothing new comes at its end
  CHECK((Worn(spans, tracks, 10.5) == Which{kBackpack} && Worn(spans, tracks, 11.5, false) == Which{kPouch}));
  CHECK((Worn(spans, tracks, 14.5) == Which{kBackpack, kPouch} && Worn(spans, tracks, 99) == Which{kBackpack, kPouch}));
  // The hand's thing goes with the take, as it did.
  CHECK((Held(spans, tracks, 6.5) == Which{kPhone} && Held(spans, tracks, 8).empty() && Held(spans, tracks, 99).empty()));
  // One that is on for the first time in the take to come.
  tracks.all.push_back(TrackWith({{Thing(kPouch, On::Body), 0, 20}}));
  const std::vector<BodySpan> two = {Span(0, 5, 0), Span(8, 12, 0, 1)};
  CHECK((Worn(two, tracks, 6) == Which{kBackpack, kRadio} && Worn(two, tracks, 6, false) == Which{kPouch} && Worn(two, tracks, 4, false).empty()));
  CHECK((Worn({}, tracks, 1).empty()));
}

// The film has somebody die at 5 s of a take in which they lived: they took a bag off at 6 s of it and put a cap on at 7. What was on
// them as they died stays on them, and nothing else comes.
void TestDeadInTheFilmAlone() {
  Tracks tracks;
  tracks.all = {TrackWith({{Thing(kBackpack, On::Body), 0, 6}, {Thing(kPouch, On::Body), 7, 20}, {Thing(kRadio, On::Body), 1, 3}})};
  std::vector<BodySpan> spans = {Span(0, 10, 0), Span(12, 20, 12, 0, 1)};
  Item actor;
  actor.kind = ItemKind::Actor;
  const auto worn = [&](double second, bool now = true) {
    Which out;
    const int dies = DiesInTheFilmAlone(actor, spans, second * kFps);
    for (const ThingNow& one : WornInTheFilm(spans, tracks.For(), second * kFps, kFps, kAhead, dies)) {
      if ((one.in <= 0) == now) out.push_back(one.thing->model);
    }
    return out;
  };
  // Who lives.
  CHECK((worn(4.5) == Which{kBackpack} && worn(4.5, false) == Which{kPouch} && worn(6.5).empty() && worn(8) == Which{kPouch}));
  actor.dies_at = 5 * kFps;
  for (const double second : {4.5, 5.0, 5.5, 6.5, 8.0, 11.0, 15.0, 600.0}) {
    CHECK((worn(second) == Which{kBackpack} && worn(second, false).empty()));
  }
  CHECK((worn(2) == Which{kBackpack, kRadio}));   // back before it
  actor.dies_at = 0;
  CHECK((worn(8) == Which{kBackpack} && worn(8, false).empty()));   // dead from the first frame on
  // A recorded fall says it itself.
  actor.dies_at = 5 * kFps;
  spans = {Span(0, 1e6, 0)};
  spans[0].falls = true;
  spans[0].last = 8;
  CHECK((worn(5.5) == Which{kBackpack} && worn(6.5).empty() && worn(600) == Which{kPouch}));
  // A death they perform from 4 s on, and are up again for a walk at 15 s.
  actor.dies_at = -1;
  spans = {Span(0, 20, 0)};
  Clip death;
  death.label = "Performances/Deaths/Shot in the chest";
  death.start = 4 * kFps;
  death.length = 2 * kFps;
  actor.clips = {death};
  CHECK((worn(3) == Which{kBackpack, kRadio} && worn(6.5) == Which{kBackpack} && worn(8) == Which{kBackpack}));
  CHECK((worn(16) == Which{kBackpack}));
  actor.walks.resize(1);
  actor.walks[0].start = 15 * kFps;
  CHECK((worn(14) == Which{kBackpack} && worn(16) == Which{kPouch}));
}

// What the film took out is not the game's own in the moment it is still there, on whom it was.
void TestJustTakenOut() {
  const GameReference bag = {1, 2}, other = {1, 3}, ped = {7, 0}, another = {8, 0}, none = {};
  GoneLately gone;
  CHECK(!gone.Has(bag, kBackpack, ped));
  gone.Add(bag, kBackpack, ped);
  CHECK(gone.Has(bag, kBackpack, ped) && !gone.Has(other, kBackpack, ped));
  CHECK(gone.Has(none, kBackpack, ped) && !gone.Has(none, kRadio, ped) && !gone.Has(none, kBackpack, another));
  for (int k = 0; k < 30; ++k) gone.Tick();
  CHECK(gone.Has(bag, kBackpack, ped));
  for (int k = 0; k < 60; ++k) gone.Tick();
  CHECK(!gone.Has(bag, kBackpack, ped) && !gone.Has(none, kBackpack, ped));
}

void TestWhoWearsAnything() {
  Tracks tracks;
  tracks.all = {TrackWith({{Thing(kPhone, On::Left), 0, 20}}), TrackWith({{Thing(kBackpack, On::Body), 0, 20}})};
  Item actor;
  actor.kind = ItemKind::Actor;
  actor.walks.resize(1);
  actor.walks[0].body.file = "0123456789abcdef";
  CHECK(!WearsAnything(actor, tracks.For()));
  actor.walks[0].body.track = 1;
  CHECK(WearsAnything(actor, tracks.For()));
  actor.walks[0].body.on = false;   // the take is walked again by the game
  CHECK(!WearsAnything(actor, tracks.For()));
  actor.seat_body = actor.walks[0].body;
  actor.seat_body.on = true;
  CHECK(WearsAnything(actor, tracks.For()));
}

// Sixty people with two things each along a street, a metre apart, and the camera goes down it.
void TestNoMoreThanThereIsRoomFor() {
  std::vector<std::string> keys;
  for (int person = 0; person < 60; ++person) {
    for (int k = 0; k < 2; ++k) keys.push_back(std::to_string(person) + "/" + std::to_string(k));
  }
  WornShare share;
  std::vector<bool> before;
  int changes = 0;
  for (int tick = 0; tick <= 600; ++tick) {
    const float camera = 0.05f * static_cast<float>(tick) + 0.3f * std::sin(static_cast<float>(tick));   // it shakes
    std::vector<float> away;
    for (int person = 0; person < 60; ++person) {
      for (int k = 0; k < 2; ++k) away.push_back(std::fabs(static_cast<float>(person) - camera) + (person == 30 ? kWornOutOfSight : 0.0f));
    }
    const std::vector<bool> has = share.Of(keys, away);
    CHECK(std::count(has.begin(), has.end(), true) == kMostWorn);
    CHECK(!has[60] && !has[61]);   // one who is not shown
    const size_t nearest = 2 * static_cast<size_t>(std::clamp(std::lround(camera), 0l, 59l));
    if (nearest != 60) CHECK(has[nearest] && has[nearest + 1]);
    for (size_t i = 0; i < before.size(); ++i) changes += before[i] != has[i] ? 1 : 0;
    before = has;
  }
  // Each comes once and goes once at the most: none is made and taken away again as the camera shakes.
  CHECK(changes <= 2 * 120);
  // With fewer than there is room for, everybody has theirs, the ones out of sight too.
  WornShare few;
  const std::vector<bool> all = few.Of({"a", "b"}, {5.0f, kWornOutOfSight});
  CHECK(all[0] && all[1] && few.Of({}, {}).empty());
}

// A track has room for so many: a bag that swings leaves the hands theirs, and what is on the back all along stays too.
void TestTheRoomOfATrack() {
  HeldLog log;
  for (int k = 0; k < 4000; ++k) {
    std::vector<HeldThing> now = {Thing(kBackpack, On::Body), Thing(1000 + static_cast<uint64_t>(k / 10), On::Body, kHipBone)};
    if (k % 20 < 10) now.push_back(Thing(kPhone, On::Left, kLeftBone + static_cast<uint32_t>(k / 20)));
    log.Add(k / 10.0, now);
  }
  const std::vector<HeldSpan> spans = log.Spans(0, 400);
  const auto count = [&](auto what) {
    size_t of_them = 0;
    for (const HeldSpan& span : spans) of_them += what(span.thing) ? 1 : 0;
    return of_them;
  };
  CHECK(spans.size() <= kMostHeld);
  CHECK(count([](const HeldThing& thing) { return !thing.body; }) == 200);
  CHECK(count([](const HeldThing& thing) { return thing.model == kBackpack; }) == 1);
  CHECK(count([](const HeldThing& thing) { return thing.body; }) == kMostHeld - 200);
  CHECK(std::is_sorted(spans.begin(), spans.end(), [](const HeldSpan& a, const HeldSpan& b) { return a.from < b.from; }));
  // Never more than kMostWornHeld, though there is room.
  std::vector<HeldSpan> worn(100, {Thing(kPouch, On::Body), 0, 1});
  worn[70].until = 9;
  CutToRoom(&worn);
  CHECK(worn.size() == kMostWornHeld && std::count_if(worn.begin(), worn.end(), [](const HeldSpan& span) { return span.until == 9; }) == 1);
}

// The same thing on the back and then in the hand is two, one after the other.
void TestTakenOffTheBack() {
  HeldLog log;
  for (int k = 0; k <= 100; ++k) log.Add(k / 10.0, {Thing(kBackpack, k < 50 ? On::Body : On::Right)});
  const std::vector<HeldSpan> spans = log.Spans(0, 10);
  CHECK(spans.size() == 2);
  if (spans.size() == 2) CHECK(spans[0].thing.body && spans[0].until < 5 && !spans[1].thing.body && std::fabs(spans[1].from - 5) < 0.01);
  HeldThing on_the_body = Thing(kBackpack, On::Body);
  on_the_body.bone = kRightBone;
  CHECK(!SameHold(on_the_body, Thing(kBackpack, On::Right)));
}

// Somebody shifts the bag on their back, takes it into the hand and into the other one: at every picture of the film they have it,
// and have it once.
void TestABagIsThereAllAlong() {
  HeldLog log;
  for (int k = 0; k <= 40; ++k) {
    HeldThing bag = Thing(kBackpack, k < 20 ? On::Body : k < 30 ? On::Right : On::Left);
    if (k >= 10 && k < 20) bag.bone = kShoulderBone;
    log.Add(k / 4.0, {bag});
  }
  Tracks tracks;
  tracks.all = {TrackWith(log.Spans(0, 10))};
  CHECK(tracks.all[0].held.size() == 4);
  const std::vector<BodySpan> spans = {Span(0, 10, 0)};
  int wrong = 0;
  for (int picture = 0; picture < 10 * kFps; ++picture) {
    const double second = static_cast<double>(picture) / kFps;
    Which has = Worn(spans, tracks, second);
    for (const uint64_t model : Held(spans, tracks, second)) has.push_back(model);
    wrong += has == Which{kBackpack} ? 0 : 1;
  }
  CHECK(wrong == 0);
}

// Something in the hand that swings, or is taken otherwise again and again, takes no place from the bag on the back: that is asked for
// at every picture. The next ones of the hand are asked for seconds ahead, each on its own.
void TestWhatSwingsLeavesTheBag() {
  for (const double apart : {0.05, 0.25, 0.3, 0.6}) {
    for (const double by : {0.03, 0.2}) {
      HeldLog log;
      for (int k = 0; k * apart <= 20; ++k) {
        HeldThing phone = Thing(kPhone, On::Right);
        phone.offset[0] += static_cast<float>(by * std::sin(k * apart / 0.9 * 6.283185307));
        log.Add(k * apart, {phone, Thing(kBackpack, On::Body)});
      }
      Tracks tracks;
      tracks.all = {TrackWith(log.Spans(0, 20))};
      // One that swings widely is not held, however often they are looked at.
      if (by > 0.1) CHECK(tracks.all[0].held.size() == 1);
      const std::vector<BodySpan> spans = {Span(0, 20, 0)};
      int without = 0;
      for (int picture = 0; picture < 20 * kFps; ++picture) {
        // As the director asks: what the hands have and will have, and then what hangs on the body.
        size_t has = std::min(kMostOnSomebody, HeldInTheFilm(spans, tracks.For(), picture, kFps, kAhead).size());
        bool bag = false;
        for (const ThingNow& one : WornInTheFilm(spans, tracks.For(), picture, kFps, kAhead)) {
          if (!RoomOnThem(has, one.in <= 0)) continue;
          ++has;
          bag = bag || (one.in <= 0 && one.thing->model == kBackpack);
        }
        without += bag ? 0 : 1;
      }
      CHECK(without == 0);
    }
  }
  CHECK(RoomOnThem(0, false) && RoomOnThem(kMostOnSomebody - 1, false) && !RoomOnThem(kMostOnSomebody, false) && RoomOnThem(kMostOnSomebody, true));
}

}  // namespace

int main() {
  TestTheOtherHandKeepsItsThing();
  TestAWeaponIsNoThing();
  TestAWeaponThatCouldNotBeRead();
  TestABoneWithoutAnId();
  TestWhatHangsOnTheBody();
  TestWhereWeaponsCannotBeTold();
  TestNoMoreThanSixTheHandsFirst();
  TestAllTheWay();
  TestWhoseHandsAreTaken();
  TestTheFilmsOwnChute();
  TestTheDead();
  TestWhatIsWornStays();
  TestDeadInTheFilmAlone();
  TestJustTakenOut();
  TestWhoWearsAnything();
  TestNoMoreThanThereIsRoomFor();
  TestTheRoomOfATrack();
  TestTakenOffTheBack();
  TestABagIsThereAllAlong();
  TestWhatSwingsLeavesTheBag();
  return test::Finish("worn_things_tests");
}
