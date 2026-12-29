#include "plugin/thing_notes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>

#include "core/body_channels.h"
#include "core/guarded_call.h"
#include "core/thing_notes.h"
#include "plugin/body_rig.h"
#include "plugin/game.h"
#include "plugin/log.h"
#include "plugin/pools.h"
#include "plugin/props.h"
#include "plugin/scene_props.h"
#include "plugin/scenery.h"
#include "plugin/script_gate.h"
#include "plugin/spawn.h"

namespace gta6d::thing_notes {
namespace {

using natives::Entity;
using Key = std::pair<uint64_t, uint64_t>;

constexpr float kNearALead = 5.0f;        // metres
constexpr size_t kMostNear = 256;
constexpr float kOnThem = 2.0f;           // from somebody's middle: what hangs on them
constexpr float kAtHand = 2.0f;           // from a lead's: what they may take up next
constexpr float kAtAVehicle = 5.0f;       // from a vehicle's middle
constexpr size_t kMostAsked = 8;          // a tick, by their numbers
constexpr size_t kMostAround = 2;         // looks around a place in a tick, beside those over all things
constexpr size_t kMostWatched = 8;        // let go of, at a time
constexpr size_t kMostTakenAtOnce = 4, kMostLay = 4;
constexpr double kCloseLook = 1.0;        // seconds after something at hand went: what the hands have is looked at each tick
constexpr double kLookedLately = 6.0;     // seconds, in which everybody has had their turn
constexpr double kForgotten = 10.0;       // ... after which one that is gone is of no more use
constexpr size_t kMostRigs = 16;
constexpr float kSetBack = 20.0f;         // metres in one tick
constexpr double kSetBackFor = 1.0;
constexpr double kAwayFor = 10.0;         // seconds a lead may be away in between, as while the game loads
constexpr double kNoFaster = 60.0;        // metres a second they get on by themselves meanwhile
constexpr uint32_t kMostReferences = 100, kFreeReferences = 600;

struct Thing {
  ThingStory story;
  Entity known;            // the reference somebody has of it
  bool never = false;      // the Director's own, or a weapon
  bool near_a_lead = false, on_a_vehicle = false, at_a_vehicle = false, moved = false;   // counted
  uint64_t look = 0;       // the last one that had it near
  ThingOwner owner;
};

struct Lead {
  Entity ped;
  uint64_t model = 0;
  float at[3] = {};
  bool other = false;
  uint64_t tick = 0;   // it was seen in
  double second = 0;
};

// What has a place of the game's store, and since when.
struct Place {
  uint32_t number = 0;
  double first = 0;
  uint64_t look = 0;
  size_t kept = 0;   // which one it is of the look
};

struct Watched {
  ThingAfter after;
  uint32_t number = 0;
  uint64_t model = 0;
  float at[3] = {};
  ThingHold hold;
  double seconds = 0;
  bool said = false;
  bool over = false;
};

struct Taken {
  ThingBefore before;
  uint32_t number = 0;
  ThingHold hold;
  double seconds = 0;
  bool said = false;
};

struct Notes {
  bool any = false;                 // a tick of this recording was here
  bool off = false;                 // ... and faulted: a recording goes on without its lines
  double now = 0, seconds = 0;
  uint64_t looked = 0;              // scenery::LookedAt of the last one
  uint64_t look = 0;
  std::unordered_map<uint32_t, Thing> things;
  std::vector<Place> places;
  std::vector<uint32_t> loose;      // those not of the map at the last look, in order
  std::vector<uint32_t> held, at_hand;
  std::vector<uint32_t> answered;   // which one another came of, and which came of another
  bool asks = true;                 // one that is there can be asked after by its number
  size_t turn = 0, who = 0, around = 0;
  double closely_until = -1;
  std::map<Key, double> looked_at;  // when what hangs on somebody was looked at
  std::map<Key, body_rig::Rig> rigs;
  std::vector<Watched> watched;
  std::vector<Taken> taken;
  uint64_t tick = 0;
  std::vector<Lead> leads;
  std::vector<Lead> were;           // each of them where it was last seen
  double set_back_at = -1, set_back_seconds = 0;
  float set_back = 0;
  std::vector<uint32_t> loose_before;
  std::vector<uint64_t> weapons;
  std::vector<pools::Place> vehicles;
  double vehicles_at = -1;
  ThingLines lines;
  ThingCounts counts;
};
Notes g;

Key KeyOf(const Entity& entity) { return {entity.a, entity.b}; }
float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
void FromTheGame(const float at[3], float out[3]) { game::FromGame({at[0], at[1], at[2]}, out); }
bool Has(const std::vector<uint32_t>& numbers, uint32_t number) { return std::find(numbers.begin(), numbers.end(), number) != numbers.end(); }

bool Ours(const Entity& object) {
  if (!object.valid()) return false;
  if (props::Owns(object) || scene_props::ItemOf(object) != 0) return true;
  const std::vector<Entity> made = spawn::Unclaimed();
  return std::find(made.begin(), made.end(), object) != made.end();
}

// The reference of one nobody has asked for yet, none where the game may need those it has left.
Entity ReferenceFor(uint32_t number, pools::Kind kind) {
  const pools::References are = pools::Count();
  if (g.counts.references >= kMostReferences || are.room == 0 || are.used + kFreeReferences >= are.room) return {};
  const Entity entity = pools::ReferenceTo(number, kind);
  if (pools::Count().used > are.used) ++g.counts.references;
  return entity;
}

ThingOwner OwnerOf(const Entity& object) {
  if (!object.valid()) return {};
  if (Ours(object)) return {ThingOwner::Is::Ours, 0};
  if (const int32_t thread = script_gate::OwnerOf(object); thread != 0) return {ThingOwner::Is::Script, script_gate::HashOf(thread)};
  if (script_gate::Nobodys(object)) return {ThingOwner::Is::Nobody, 0};
  return {};   // the game did not say
}
// ... of one that is there; of one that is gone what it was the last time.
const ThingOwner& OwnerOf(Thing& thing) {
  if (thing.story.gone()) return thing.owner;
  if (!thing.known.valid()) thing.known = ReferenceFor(thing.story.is().number, pools::Kind::Objects);
  if (thing.known.valid()) thing.owner = OwnerOf(thing.known);
  return thing.owner;
}

ThingWho WhoIs(const Entity& ped) {
  for (const Lead& lead : g.leads) {
    if (lead.ped == ped) return lead.other ? ThingWho::OtherLead : ThingWho::Person;
  }
  return ThingWho::Somebody;
}

// Which bone of somebody's it is, by its id, and of which hand.
void BoneOf(const Entity& ped, ThingHangs* hangs) {
  if (!ped.valid()) return;
  auto rig = g.rigs.find(KeyOf(ped));
  if (rig == g.rigs.end() || !body_rig::Still(rig->second)) {
    body_rig::Rig read;
    std::string why;
    if (!body_rig::Read(ped, &read, &why)) return;
    if (g.rigs.size() >= kMostRigs) g.rigs.clear();
    rig = g.rigs.insert_or_assign(KeyOf(ped), std::move(read)).first;
  }
  const body_rig::Rig& its = rig->second;
  hangs->bone_id = body_rig::IdOf(its, hangs->bone);
  if (hangs->bone < 0 || static_cast<size_t>(hangs->bone) >= its.hands.size()) return;
  const uint8_t hand = hangs->bone == its.palms[0] ? kRightHand : hangs->bone == its.palms[1] ? kLeftHand : its.hands[static_cast<size_t>(hangs->bone)];
  hangs->hand = hand == kRightHand ? ThingHand::Right : hand == kLeftHand ? ThingHand::Left : ThingHand::None;
}

ThingHangs HangsAs(const pools::Near& one, const ThingHangs& before) {
  ThingHangs hangs;
  hangs.on = HangsOn(one.fastened, one.on_number);
  if (hangs.on == ThingHangs::On::Nothing) return hangs;
  hangs.number = one.on_number;
  hangs.model = one.on_model;
  hangs.bone = one.bone;
  std::copy_n(one.offset, 3, hangs.off);
  std::copy_n(one.turn, 4, hangs.turn);
  if (hangs.on != ThingHangs::On::Person) return hangs;
  hangs.who = WhoIs(one.on);
  if (before.on == hangs.on && before.number == hangs.number && before.bone == hangs.bone && before.bone_id != 0) {
    hangs.bone_id = before.bone_id;
    hangs.hand = before.hand;
  } else {
    BoneOf(one.on, &hangs);
  }
  return hangs;
}

// Of a thing that hangs on nothing: at which vehicle it lies, and where in that one's axes.
void LooseAt(const float at[3], ThingHangs* hangs) {
  if (hangs->on != ThingHangs::On::Nothing) return;
  if (g.vehicles_at != g.now) {
    g.vehicles_at = g.now;
    if (!pools::Known(game::Player()) || !pools::Places(pools::Kind::Vehicles, &g.vehicles, true)) g.vehicles.clear();
  }
  const pools::Place* nearest = nullptr;
  for (const pools::Place& one : g.vehicles) {
    if (Apart(one.at, at) <= kAtAVehicle && (!nearest || Apart(one.at, at) < Apart(nearest->at, at))) nearest = &one;
  }
  if (!nearest) return;
  // Most vehicles about have a reference by now: the recorder asked for it.
  pools::More more;
  const bool known = pools::Ask(nearest->number, &more, pools::Kind::Vehicles) && more.known.valid();
  float turn[3];
  if (!game::Turn(known ? more.known : ReferenceFor(nearest->number, pools::Kind::Vehicles), turn)) return;
  const natives::Vec3 is = game::ToGame(at), of = game::ToGame(nearest->at);
  const float way[3] = {is.x - of.x, is.y - of.y, is.z - of.z};
  hangs->on = ThingHangs::On::Loose;
  hangs->number = nearest->number;
  hangs->model = nearest->model;
  AlongItsAxes(way, turn, hangs->off);
}

double FirstSeen(uint32_t number) {
  const size_t place = number & pools::kPlaceBits;
  return place < g.places.size() && g.places[place].number == number ? g.places[place].first : g.now;
}

bool AroundHere(const float at[3], float within, std::vector<pools::Near>* out) {
  return pools::Around(pools::Kind::Objects, at, within, out, nullptr, kMostNear);
}

const pools::Near* In(const std::vector<pools::Near>& all, uint32_t number) {
  const auto found = std::find_if(all.begin(), all.end(), [&](const pools::Near& one) { return one.number == number; });
  return found == all.end() ? nullptr : &*found;
}

// As it is, with how far it is from the nearest lead.
ThingThere FromALead(ThingThere is) {
  is.away = 0;
  bool any = false;
  for (const Lead& lead : g.leads) {
    const float away = Apart(lead.at, is.at);
    if (any && away >= is.away) continue;
    any = true;
    is.away = away;
    is.other_lead = lead.other;
  }
  return is;
}

void Hold(uint32_t number, bool held) {
  const auto found = std::find(g.held.begin(), g.held.end(), number);
  if (held && found == g.held.end()) g.held.push_back(number);
  if (!held && found != g.held.end()) g.held.erase(found);
}

void SayTaken(const Taken& one, ThingAnswer answer, uint32_t lay) {
  g.answered.push_back(one.number);
  if (lay != 0) g.answered.push_back(lay);
  const auto has = g.things.find(one.number);
  ThingOwner owner;
  if (has != g.things.end()) {
    answer.population = has->second.story.is().population;
    if (one.said && answer.is == ThingAnswer::Is::Another) owner = OwnerOf(has->second);
  }
  answer.number = one.number;
  if (one.said) log::Line("%s", ThingTakenUpText(one.seconds, lay != 0 ? lay : one.number, one.hold, answer, owner).c_str());
}

// A hand got it: the line, and whether it is one that lay there.
void TakenUp(Thing& thing, bool is_new) {
  const ThingThere is = thing.story.is();
  const ThingHold hold = thing.story.hold();
  ++g.counts.taken_up;
  Hold(is.number, true);
  const bool said = g.lines.SayOfAHand(hold.who);
  if (said) log::Line("%s", ThingText(g.seconds, ThingDoes::TakenUp, is, OwnerOf(thing)).c_str());
  std::vector<ThingBefore::Lay> lay;
  for (const auto& [number, other] : g.things) {
    const ThingStory& its = other.story;
    if (!is_new || number == is.number || other.never || its.held() || its.is().model != is.model || Has(g.answered, number)) continue;
    const float off = Apart(its.is().at, is.at);
    if (off <= kThingAround && (!its.gone() || g.now - its.gone_at() <= kThingWatched)) lay.push_back({number, off, its.gone_at()});
  }
  std::sort(lay.begin(), lay.end(), [](const ThingBefore::Lay& a, const ThingBefore::Lay& b) { return a.off < b.off; });
  if (lay.size() > kMostLay) lay.resize(kMostLay);
  Taken one{ThingBefore(g.now, std::move(lay)), is.number, hold, g.seconds, said};
  ThingAnswer answer;
  uint32_t which = 0;
  if (!is_new) SayTaken(one, ThingAnswer{}, 0);
  else if (one.before.Tick(g.now, &answer, &which)) SayTaken(one, answer, which);
  else if (is.away > kNearALead - kThingAround) return;   // what lay around somebody that far off was not looked at
  else if (g.taken.size() < kMostTakenAtOnce) g.taken.push_back(std::move(one));
}

void SayWatched(const Watched& one, const ThingAnswer& answer) {
  using Is = ThingAnswer::Is;
  ++(answer.is == Is::Another ? g.counts.another : answer.is == Is::None ? g.counts.not_again : g.counts.kept);
  if (answer.is == Is::Another) g.answered.push_back(answer.number);
  if (!one.said) return;
  ThingOwner owner;
  if (answer.is == Is::Another) {
    pools::More more;
    const auto it = g.things.find(answer.number);
    if (it != g.things.end()) owner = OwnerOf(it->second);
    else owner = OwnerOf(pools::Ask(answer.number, &more) && more.known.valid() ? more.known : ReferenceFor(answer.number, pools::Kind::Objects));
  }
  log::Line("%s", ThingLetGoText(one.seconds, one.number, one.hold, answer, owner).c_str());
}

// The recording ends, or there are too many: what is known by now. That none came in 3 s is not.
void EndWatched(const Watched& one) {
  if (one.after.there()) SayWatched(one, ThingAnswer{});
  else ++g.counts.not_again;
}

void LetGo(Thing& thing) {
  ThingThere is = thing.story.is();
  const ThingHold hold = thing.story.last_hold();
  ++g.counts.let_go;
  if (!thing.story.held()) Hold(is.number, false);
  if (!thing.story.gone()) LooseAt(is.at, &is.hangs);
  if (is.hangs.on == ThingHangs::On::Loose && !std::exchange(thing.at_a_vehicle, true)) ++g.counts.at_a_vehicle;
  const bool said = g.lines.SayOfAHand(hold.who);
  if (said) log::Line("%s", ThingText(g.seconds, ThingDoes::LetGo, is, OwnerOf(thing)).c_str());
  if (g.watched.size() >= kMostWatched) {
    // Those of others go first, the oldest of them.
    auto out = std::find_if(g.watched.begin(), g.watched.end(), [](const Watched& one) { return one.hold.who == ThingWho::Somebody; });
    if (out == g.watched.end()) out = g.watched.begin();
    EndWatched(*out);
    g.watched.erase(out);
  }
  Watched one{ThingAfter(is.number, g.now), is.number, is.model, {}, hold, g.seconds, said};
  std::copy_n(is.at, 3, one.at);
  g.watched.push_back(std::move(one));
}

void Tell(Thing& thing, const std::vector<ThingDoes>& does, bool is_new) {
  const ThingHangs::On on = thing.story.is().hangs.on;
  if (on == ThingHangs::On::Vehicle && !std::exchange(thing.on_a_vehicle, true)) ++g.counts.on_a_vehicle;
  for (const ThingDoes one : does) {
    if (one == ThingDoes::LetGo) {
      LetGo(thing);
      continue;
    }
    if (one == ThingDoes::TakenUp && on == ThingHangs::On::Person) {
      TakenUp(thing, is_new);
      continue;
    }
    ThingThere is = thing.story.is();
    if (one == ThingDoes::SeenFirst && on == ThingHangs::On::Person) Hold(is.number, true);
    if (one == ThingDoes::Goes && is.of_the_map && !std::exchange(thing.moved, true)) ++g.counts.of_the_map;
    if (one == ThingDoes::Lies) LooseAt(is.at, &is.hangs);
    if (is.hangs.on == ThingHangs::On::Loose && !std::exchange(thing.at_a_vehicle, true)) ++g.counts.at_a_vehicle;
    if (g.lines.Say(one, is.model)) log::Line("%s", ThingText(g.seconds, one, is, OwnerOf(thing)).c_str());
  }
}

bool Counts(const Thing& thing, const ThingThere& is) { return thing.story.was_held() || (!g.leads.empty() && is.away <= kNearALead); }

void Went(uint32_t number) {
  const auto found = g.things.find(number);
  if (found == g.things.end() || found->second.never || found->second.story.gone()) return;
  Thing& thing = found->second;
  const bool at_hand = !thing.story.held() && thing.story.is().away <= kAtHand + 1;
  // By how near it was: the lead may be elsewhere all at once, and that is when things go.
  Tell(thing, thing.story.Gone(g.now, Counts(thing, thing.story.is())), false);
  if (at_hand) g.closely_until = g.now + kCloseLook;
}

// One that is near, or hangs on somebody who is followed. `whole`: found in a look over all things, which has its place.
void See(const pools::Near& one, bool whole) {
  auto found = g.things.find(one.number);
  if (found == g.things.end() && !one.shown) return;
  if (found == g.things.end()) found = g.things.emplace(one.number, Thing{}).first;
  Thing& thing = found->second;
  if (whole && std::exchange(thing.look, g.look) == g.look) return;
  if (one.entity.valid() && !(thing.known == one.entity)) {
    thing.known = one.entity;
    thing.never = thing.never || Ours(one.entity);
  }
  if (uint32_t weapon = 0; !thing.never && ThingIsWeapon(one, &weapon, 0)) {
    thing.never = true;
    Hold(one.number, false);
    const uint64_t which = weapon != 0 ? weapon : one.model;
    if (std::find(g.weapons.begin(), g.weapons.end(), which) == g.weapons.end()) {
      g.weapons.push_back(which);
      if (g.lines.SayOther()) log::Line("%s", ThingWeaponText(g.seconds, one.number, one.model, weapon).c_str());
    }
  }
  if (thing.never) return;
  ThingThere is;
  is.number = one.number;
  is.model = one.model;
  is.population = one.population;
  is.shown = one.shown;
  const size_t place = one.number & pools::kPlaceBits;
  const std::vector<pools::Kept>& last = scenery::LastLook();
  if (whole) {
    if (place >= g.places.size() || g.places[place].number != one.number || g.places[place].look != g.look || g.places[place].kept >= last.size()) return;
    const pools::Kept& kept = last[g.places[place].kept];
    is.state = kept.state;
    FromTheGame(kept.at, is.at);
  } else {
    pools::More more;
    if (!pools::Ask(one.number, &more)) return;
    is.state = more.state;
    FromTheGame(more.at, is.at);
  }
  is.of_the_map = (is.state & pools::kOfTheMap) != 0;
  is.hangs = HangsAs(one, thing.story.is().hangs);
  is = FromALead(is);
  const auto looked = g.looked_at.find(KeyOf(one.on));
  const bool without = is.hangs.on == ThingHangs::On::Person && looked != g.looked_at.end() && g.now - looked->second <= kLookedLately;
  const bool is_new = !thing.story.known() && FirstSeen(one.number) >= g.now - kThingMadeBefore;
  const bool counts = Counts(thing, is) || is.hangs.on == ThingHangs::On::Person;
  if (!is.of_the_map && !g.leads.empty() && is.away <= kNearALead && !std::exchange(thing.near_a_lead, true)) ++g.counts.near_a_lead;
  Tell(thing, thing.story.Look(is, g.now, counts, whole, without), is_new);
  if (thing.story.held()) Hold(one.number, true);   // one of the map too, which is not told of when it is first seen
}

// Of those that are followed by their numbers: whether each hangs where it did. A tick's worth of them.
void AskAfterThem() {
  if (!g.asks) return;
  std::vector<uint32_t> numbers, others;
  for (const uint32_t number : g.held) {
    const auto found = g.things.find(number);
    if (found == g.things.end()) continue;
    (found->second.story.hold().who == ThingWho::Somebody ? others : numbers).push_back(number);
  }
  if (!others.empty()) std::rotate(others.begin(), others.begin() + static_cast<std::ptrdiff_t>(g.turn % others.size()), others.end());
  numbers.insert(numbers.end(), others.begin(), others.end());
  numbers.insert(numbers.end(), g.at_hand.begin(), g.at_hand.end());
  if (numbers.size() > kMostAsked) numbers.resize(kMostAsked);
  ++g.turn;
  std::vector<pools::Near> near_it;
  bool reads = false;
  for (const uint32_t number : numbers) {
    const auto found = g.things.find(number);
    if (found == g.things.end() || found->second.never || found->second.story.gone()) continue;
    Thing& thing = found->second;
    const ThingThere& was = thing.story.is();
    pools::More more;
    const bool there = pools::Ask(number, &more);
    if (there && HangsOn(more.fastened, more.on_number) == was.hangs.on && more.on_number == was.hangs.number) {
      ThingThere is = was;
      is.state = more.state;
      is.shown = (more.flags & 1u) != 0;
      FromTheGame(more.at, is.at);
      is = FromALead(is);
      Tell(thing, thing.story.Look(is, g.now, Counts(thing, is), false), false);
      continue;
    }
    // What was not read is not gone: only a look around a place that can be read says so.
    if (!there && reads) {
      Went(number);
      continue;
    }
    float at[3];
    if (there) FromTheGame(more.at, at);
    else std::copy_n(was.at, 3, at);
    if (!AroundHere(at, kThingAround, &near_it)) continue;
    const pools::Near* is = In(near_it, number);
    if (is && !there) {
      g.asks = false;   // the looks alone will have to do
      return;
    }
    reads = true;
    if (is) See(*is, false);
    else if (!there) Went(number);
  }
}

// What has which place of the store by the look that was just taken.
void TakePlaces() {
  const std::vector<pools::Kept>& all = scenery::LastLook();
  g.loose.clear();
  for (size_t i = 0; i < all.size(); ++i) {
    const pools::Kept& one = all[i];
    const size_t at = one.number & pools::kPlaceBits;
    if (at >= g.places.size()) g.places.resize(at + 1);
    Place& place = g.places[at];
    if (place.number != one.number) place = {one.number, g.look == 1 ? g.now - kThingWatched : g.now, 0, 0};   // at first all were there before
    place.look = g.look;
    place.kept = i;
    if (!(one.state & pools::kOfTheMap)) g.loose.push_back(one.number);
  }
  std::sort(g.loose.begin(), g.loose.end());
}

void Look(const std::vector<body_capture::Seen>& people) {
  ++g.look;
  TakePlaces();
  std::vector<pools::Near> near_it;
  std::vector<Key> looked_at;
  for (const Lead& lead : g.leads) {
    if (!AroundHere(lead.at, kNearALead, &near_it)) return;
    for (const pools::Near& one : near_it) See(one, true);
    looked_at.push_back(KeyOf(lead.ped));
  }
  // What hangs on the others: of those near a lead that was seen with the rest, of the rest one has their turn.
  std::vector<const body_capture::Seen*> far_off;
  for (const body_capture::Seen& one : people) {
    if (one.own || one.close || one.animal || !one.ped.valid()) continue;
    const bool near_a_lead = std::any_of(g.leads.begin(), g.leads.end(), [&](const Lead& lead) { return Apart(lead.at, one.place) <= kNearALead - kOnThem; });
    if (near_a_lead) looked_at.push_back(KeyOf(one.ped));
    else far_off.push_back(&one);
  }
  if (!far_off.empty()) {
    const body_capture::Seen& one = *far_off[g.who++ % far_off.size()];
    if (AroundHere(one.place, kOnThem, &near_it)) {
      for (const pools::Near& it : near_it) {
        if (it.fastened && it.on == one.ped) See(it, true);
      }
      looked_at.push_back(KeyOf(one.ped));
    }
  }
  for (const Key& key : looked_at) g.looked_at[key] = g.now;
  // Those that are near nobody now, by their numbers in the look alone.
  std::vector<uint32_t> went;
  std::vector<std::pair<float, uint32_t>> at_hand;
  const std::vector<pools::Kept>& last = scenery::LastLook();
  for (auto it = g.things.begin(); it != g.things.end();) {
    const uint32_t number = it->first;
    Thing& thing = it->second;
    const size_t at = number & pools::kPlaceBits;
    const Place place = at < g.places.size() ? g.places[at] : Place{};
    const bool there = place.number == number && place.look == g.look;
    if (!there && (thing.never || (thing.story.gone() && g.now - thing.story.gone_at() > kForgotten))) {
      it = g.things.erase(it);
      continue;
    }
    ++it;
    if (thing.never || thing.story.gone() || !thing.story.known()) continue;
    if (thing.look != g.look) {
      if (!there) {
        went.push_back(number);
        continue;
      }
      const pools::Kept& kept = last[place.kept];
      ThingThere is = thing.story.is();
      is.state = kept.state;
      is.shown = (kept.flags & 1u) != 0;
      FromTheGame(kept.at, is.at);
      is = FromALead(is);
      Tell(thing, thing.story.Look(is, g.now, Counts(thing, is), true), false);
    }
    const ThingThere& is = thing.story.is();
    if (!thing.story.held() && is.shown && is.away <= kAtHand) at_hand.emplace_back(is.away + (is.of_the_map ? kNearALead : 0.0f), number);
  }
  for (const uint32_t number : went) Went(number);
  std::sort(at_hand.begin(), at_hand.end());
  g.at_hand.clear();
  for (const auto& one : at_hand) {
    if (g.at_hand.size() < kMostAsked) g.at_hand.push_back(one.second);
  }
}

// The 3 s after something was let go of or taken up, and what the leads' hands have just after something at hand went.
void Follow(bool looked) {
  for (size_t i = 0; i < g.taken.size();) {
    Taken& one = g.taken[i];
    pools::More more;
    for (const uint32_t number : one.before.ToAsk()) {
      const auto found = g.things.find(number);
      if (found != g.things.end() && found->second.story.gone()) {
        one.before.Gone(number, found->second.story.gone_at());
      } else if (g.asks && !pools::Ask(number, &more)) {
        std::vector<pools::Near> near_it;
        if (found != g.things.end() && AroundHere(found->second.story.is().at, kThingAround, &near_it) && !In(near_it, number)) one.before.Gone(number, g.now);
      }
    }
    ThingAnswer answer;
    uint32_t lay = 0;
    if (!one.before.Tick(g.now, &answer, &lay)) {
      ++i;
      continue;
    }
    SayTaken(one, answer, lay);
    g.taken.erase(g.taken.begin() + static_cast<std::ptrdiff_t>(i));
  }
  const size_t closely = g.now <= g.closely_until && !looked ? g.leads.size() : 0;
  const size_t wanted = g.watched.size() + closely;
  if (wanted == 0) return;
  std::vector<pools::Near> near_it;
  const size_t from = g.around;
  for (size_t k = 0; k < std::min(kMostAround, wanted); ++k) {
    const size_t which = (from + k) % wanted;
    ++g.around;
    if (which >= g.watched.size()) {
      if (which - g.watched.size() >= g.leads.size()) continue;
      const Lead lead = g.leads[which - g.watched.size()];
      if (!AroundHere(lead.at, kOnThem, &near_it)) continue;
      for (const pools::Near& one : near_it) {
        if (one.fastened && one.on == lead.ped) See(one, false);
      }
      g.looked_at[KeyOf(lead.ped)] = g.now;
      continue;
    }
    Watched& one = g.watched[which];
    if (!AroundHere(one.at, kThingAround, &near_it)) continue;
    pools::More more;
    const pools::Near* its = In(near_it, one.number);
    const bool asked = pools::Ask(one.number, &more);
    float at[3];
    FromTheGame(more.at, at);
    std::vector<ThingBeside> beside;
    for (const pools::Near& it : near_it) {
      const auto found = g.things.find(it.number);
      if (it.number == one.number || it.model != one.model || !it.shown || (found != g.things.end() && found->second.never)) continue;
      // One that another came of or that came of another is this one no more.
      beside.push_back({it.number, it.population, it.away, Has(g.answered, it.number) ? -1e9 : FirstSeen(it.number)});
    }
    ThingAnswer answer;
    if (one.over || !one.after.Tick(g.now, asked || its, asked ? Apart(at, one.at) : its ? its->away : 0.0f, beside, &answer)) continue;
    SayWatched(one, answer);
    one.over = true;
  }
  g.watched.erase(std::remove_if(g.watched.begin(), g.watched.end(), [](const Watched& one) { return one.over; }), g.watched.end());
}

// Whether a lead is all at once elsewhere, as after another try from a checkpoint. The game may have made them anew for that: then they
// are known by their model. `loose` is of the look before.
void SeeSetBack() {
  float farthest = 0;
  for (const Lead& lead : g.leads) {
    auto was = std::find_if(g.were.begin(), g.were.end(), [&](const Lead& one) { return one.ped == lead.ped; });
    if (was == g.were.end()) was = std::find_if(g.were.begin(), g.were.end(), [&](const Lead& one) { return one.model == lead.model && lead.model != 0; });
    if (was == g.were.end()) {
      g.were.push_back(lead);
      continue;
    }
    const double away = was->tick + 1 == lead.tick ? 0.0 : lead.second - was->second;
    const float metres = Apart(was->at, lead.at);
    if (away <= kAwayFor && metres > kSetBack + kNoFaster * away) farthest = std::max(farthest, metres);
    *was = lead;
  }
  if (farthest <= kSetBack || g.set_back_at >= 0) return;
  g.set_back_at = g.now;
  g.set_back_seconds = g.seconds;
  g.set_back = farthest;
  g.loose_before = g.loose;
}
void SaySetBack() {
  if (g.set_back_at < 0 || g.now - g.set_back_at < kSetBackFor) return;
  size_t gone = 0, came = 0;
  ThingsApart(g.loose_before, g.loose, &gone, &came);
  if (g.lines.SayOther()) log::Line("%s", ThingsSetBackText(g.set_back_seconds, g.set_back, gone, came).c_str());
  g.set_back_at = -1;
}

void OneTick(double now, double seconds, const std::vector<body_capture::Seen>& people) {
  const auto began = std::chrono::steady_clock::now();
  g.any = true;
  g.now = now;
  g.seconds = seconds;
  ++g.tick;
  g.leads.clear();
  for (const body_capture::Seen& one : people) {
    if (!one.ped.valid() || !(one.own || one.close)) continue;
    Lead& lead = g.leads.emplace_back();
    lead.ped = one.ped;
    lead.model = one.model;
    std::copy_n(one.place, 3, lead.at);
    lead.other = !one.own;
    lead.tick = g.tick;
    lead.second = now;
  }
  SeeSetBack();
  AskAfterThem();
  const uint64_t at = scenery::LookedAt();
  const bool looks = at != 0 && at != g.looked;
  if (looks) {
    g.looked = at;
    Look(people);
    SaySetBack();
  }
  Follow(looks);
  g.counts.most_ms = std::max(g.counts.most_ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
}

}  // namespace

void Reset() { g = Notes{}; }

void Tick(double now, double seconds, const std::vector<body_capture::Seen>& people) {
  if (g.off) return;
  if (const uint32_t fault = Guarded([&] { OneTick(now, seconds, people); })) {
    g.off = true;
    log::Line("things: a fault, code %08X, %.2f s in: nothing more is said of them in this recording", fault, seconds);
  }
}

void Ended() {
  if (g.any && !g.off) {
    for (const Watched& one : g.watched) EndWatched(one);
    log::Line("%s", ThingsEndText(g.counts, g.lines.left_out()).c_str());
  }
  g = Notes{};
}

}  // namespace gta6d::thing_notes
