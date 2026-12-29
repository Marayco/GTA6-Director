#include "core/thing_notes.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "core/turn_quat.h"

namespace gta6d {
namespace {

float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

std::string Text(const char* format, ...) {
  char text[900];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof text, format, args);
  va_end(args);
  return text;
}

const char* NameOf(ThingDoes does) {
  switch (does) {
    case ThingDoes::SeenFirst: return "seen first";
    case ThingDoes::TakenUp: return "taken up";
    case ThingDoes::LetGo: return "let go";
    case ThingDoes::Goes: return "goes";
    case ThingDoes::Lies: return "lies";
    case ThingDoes::Hidden: return "hidden";
    case ThingDoes::Gone: return "gone";
  }
  return "";
}

const char* NameOf(ThingWho who) { return who == ThingWho::Person ? "the person" : who == ThingWho::OtherLead ? "the other lead" : "somebody"; }

std::string OwnerText(const ThingOwner& owner) {
  switch (owner.is) {
    case ThingOwner::Is::NotAsked: break;
    case ThingOwner::Is::Nobody: return "nobody";
    case ThingOwner::Is::Ours: return "ours";
    case ThingOwner::Is::Script: return Text("script 0x%08X", owner.script);
  }
  return "not asked";
}

// Where somebody had it: what hung on their body was in no hand.
std::string WhereText(const ThingHold& hold) {
  if (hold.hand == ThingHand::None) return Text("on the body of %s", NameOf(hold.who));
  return Text("in the %s hand of %s", hold.hand == ThingHand::Right ? "right" : "left", NameOf(hold.who));
}

// `none`: what is said before "its model came" or "went" where there is no other.
std::string AnswerText(const ThingAnswer& answer, const ThingOwner& owner, const std::string& none) {
  switch (answer.is) {
    case ThingAnswer::Is::Same: return "the same one, never away";
    case ThingAnswer::Is::SameLater: return Text("the same one is there %.0f ms later, %.2f m off", answer.later * 1000.0, answer.off);
    case ThingAnswer::Is::Another:
      return Text("it is %s, and #%08X of its model is there %.0f ms later, %.2f m off (population %u, owner %s; %d of its model within 1.5 m)",
                  answer.hidden ? "hidden" : "gone", answer.number, answer.later * 1000.0, answer.off, answer.population, OwnerText(owner).c_str(),
                  answer.of_its_model);
    case ThingAnswer::Is::SameSoFar: return Text("the same one for the %.2f s it was watched", answer.later);
    case ThingAnswer::Is::NoneSoFar: return none + Text(" within 1.5 m in the %.2f s it was watched", answer.later);
    case ThingAnswer::Is::None: break;
  }
  return none + " within 1.5 m in 3 s";
}

bool ByModel(ThingDoes does) { return does == ThingDoes::SeenFirst || does == ThingDoes::Goes || does == ThingDoes::Lies; }

// How many lines one of these has had.
template <typename Of>
int Told(const std::vector<std::pair<Of, int>>& all, Of of) {
  const auto it = std::find_if(all.begin(), all.end(), [&](const std::pair<Of, int>& one) { return one.first == of; });
  return it == all.end() ? 0 : it->second;
}
template <typename Of>
void CountOne(std::vector<std::pair<Of, int>>* all, Of of) {
  auto it = std::find_if(all->begin(), all->end(), [&](const std::pair<Of, int>& one) { return one.first == of; });
  if (it == all->end()) it = all->insert(it, {of, 0});
  ++it->second;
}

}  // namespace

ThingHangs::On HangsOn(bool fastened, uint32_t on_number) {
  if (!fastened) return ThingHangs::On::Nothing;
  const uint32_t kind = (on_number >> 17) & 0x1F;
  return on_number == 0 ? ThingHangs::On::NoStore : kind == 2 ? ThingHangs::On::Vehicle : kind == 3 ? ThingHangs::On::Person : ThingHangs::On::Object;
}

bool ThingStory::LetGo(double now) {
  if (!held_) return false;
  held_ = false;
  last_hold_ = hold_;
  last_hold_.until = now;
  goes_ = true;
  measured_ = false;
  return true;
}

void ThingStory::Away(double now, bool out_of_a_hand) {
  if (away_since_ >= 0) return;
  away_since_ = now;
  out_of_a_hand_ = out_of_a_hand;
}

bool ThingStory::MayHaveLain(double now) const {
  if (!known_ || held_) return false;
  return away_since_ < 0 || now - away_since_ <= (out_of_a_hand_ ? kThingMadeBefore : kThingWatched);
}

std::vector<ThingDoes> ThingStory::Look(const ThingThere& is, double now, bool counts, bool whole, bool without) {
  using On = ThingHangs::On;
  std::vector<ThingDoes> does;
  const ThingHangs was = is_.hangs;
  const bool first = !known_, back = gone(), had = held_;
  const bool on_one = is.hangs.on == On::Person;
  const bool hung = known_ && !back && was.on != On::Nothing;
  const bool same_one = had && on_one && was.number == is.hangs.number;
  const bool hides = same_one && is_.shown && !is.shown && shifts_ < kMostShifts;
  const bool has = on_one && (is.shown || (same_one && !hides));
  // Off the body into a hand of the same one, or out of the hand onto the body: by another bone, and by what both are, for a bone that
  // could not be read is in no hand either.
  const bool shifts = same_one && has && was.bone != is.hangs.bone && was.bone_id != 0 && is.hangs.bone_id != 0 &&
                      (hold_.hand == ThingHand::None) != (is.hangs.hand == ThingHand::None);
  const bool into_a_hand = shifts && is.hangs.hand != ThingHand::None;
  const bool told = !shifts || shifts_ < kMostShifts;
  if (hides || (shifts && told)) ++shifts_;
  const bool same = same_one && has && !shifts;
  if (!same && LetGo(now) && !into_a_hand && told) does.push_back(ThingDoes::LetGo);
  if (has) {
    if (!same) {
      hold_ = {is.hangs.who, is.hangs.hand, now, now};
      if (shifts ? into_a_hand && told : !first || without) does.push_back(ThingDoes::TakenUp);
    }
    hold_.who = is.hangs.who;
    if (is.hangs.bone_id != 0) hold_.hand = is.hangs.hand;   // else as it was known before
    held_ = was_held_ = true;
    goes_ = measured_ = false;
  } else if (counts && !first && !hung && !on_one && is.hangs.on != On::Nothing) {
    does.push_back(ThingDoes::TakenUp);   // by a vehicle or another thing: a hand that put it there has let go
  }
  if (first && !is.of_the_map && does.empty()) does.push_back(ThingDoes::SeenFirst);
  if (counts && !first && is_.shown && !is.shown && !hidden_) {
    hidden_ = true;   // once: some are shown and hidden all the time
    does.push_back(ThingDoes::Hidden);
  }
  if (whole && !on_one) {
    if (!measured_ || back) {
      measured_ = true;
      std::memcpy(still_at_, is.at, sizeof still_at_);
      still_since_ = now;
    } else {
      if (!goes_ && is.hangs.on == On::Nothing && Apart(look_at_, is.at) > kGoes) {
        goes_ = true;
        if (counts) does.push_back(ThingDoes::Goes);
      }
      if (Apart(still_at_, is.at) > kLies) {
        std::memcpy(still_at_, is.at, sizeof still_at_);
        still_since_ = now;
      } else if (goes_ && now - still_since_ >= kLiesFor) {
        goes_ = false;
        if (counts && !is.of_the_map) does.push_back(ThingDoes::Lies);
      }
    }
    std::memcpy(look_at_, is.at, sizeof look_at_);
  }
  if (is.shown) away_since_ = -1;
  else Away(now, had);
  is_ = is;
  known_ = true;
  gone_ = -1;
  return does;
}

std::vector<ThingDoes> ThingStory::Gone(double now, bool counts) {
  if (!known_ || gone()) return {};
  const bool had = LetGo(now);
  Away(now, had);
  is_.hangs = {};
  gone_ = now;
  if (had) return {ThingDoes::LetGo};
  if (counts) return {ThingDoes::Gone};
  return {};
}

bool ThingAfter::Tick(double now, bool there, float off, const std::vector<ThingBeside>& beside, ThingAnswer* answer) {
  *answer = {};
  if (there && gone_ >= 0) {
    answer->is = ThingAnswer::Is::SameLater;
    answer->later = now - gone_;
    answer->off = off;
    return true;
  }
  if (!there && gone_ < 0) gone_ = now;
  const ThingBeside* nearest = nullptr;
  double came = 0;
  for (const ThingBeside& one : beside) {
    if (one.number == number_) continue;
    ++answer->of_its_model;
    auto seen = std::find_if(seen_.begin(), seen_.end(), [&](const ThingBeside& before) { return before.number == one.number; });
    if (seen == seen_.end()) seen = seen_.insert(seen_.end(), one);
    // One that was there long before the hand let go lay beside it.
    if (gone_ < 0 || seen->first < let_go_ - kThingMadeBefore || (nearest && nearest->off <= one.off)) continue;
    nearest = &one;
    came = seen->first;
  }
  if (nearest) {
    answer->is = ThingAnswer::Is::Another;
    answer->number = nearest->number;
    answer->population = nearest->population;
    answer->later = came - gone_;
    answer->off = nearest->off;
    return true;
  }
  answer->is = gone_ < 0 ? ThingAnswer::Is::Same : ThingAnswer::Is::None;
  return now - let_go_ >= kThingWatched;
}

ThingAnswer ThingAfter::Cut(double now) const {
  ThingAnswer answer;
  answer.is = away() ? ThingAnswer::Is::NoneSoFar : ThingAnswer::Is::SameSoFar;
  answer.later = now - let_go_;
  return answer;
}

ThingAnswer ThingAfter::UpAgain() const {
  ThingAnswer answer;
  answer.is = ThingAnswer::Is::SameSoFar;
  answer.later = gone_ - let_go_;
  return answer;
}

std::vector<uint32_t> ThingBefore::All() const {
  std::vector<uint32_t> numbers;
  for (const Lay& one : lay_) numbers.push_back(one.number);
  return numbers;
}

std::vector<uint32_t> ThingBefore::ToAsk() const {
  std::vector<uint32_t> numbers;
  for (const Lay& one : lay_) {
    if (one.gone < 0) numbers.push_back(one.number);
  }
  return numbers;
}

void ThingBefore::Gone(uint32_t number, double now, bool hidden) {
  for (Lay& one : lay_) {
    if (one.number != number || one.gone >= 0) continue;
    one.gone = now;
    one.hidden = hidden;
  }
}

void ThingBefore::Not(uint32_t number) {
  lay_.erase(std::remove_if(lay_.begin(), lay_.end(), [&](const Lay& one) { return one.number == number; }), lay_.end());
}

bool ThingBefore::Tick(double now, ThingAnswer* answer, uint32_t* lay) const {
  *answer = {};
  *lay = 0;
  const Lay* nearest = nullptr;   // in time, and where two went at once by its place
  const auto apart = [&](const Lay& one) { return std::fabs(taken_ - one.gone); };
  answer->of_its_model = 1;   // the new one itself
  for (const Lay& one : lay_) {
    if (one.gone < 0) ++answer->of_its_model;
    else if (!nearest || apart(one) < apart(*nearest) || (apart(one) == apart(*nearest) && one.off < nearest->off)) nearest = &one;
  }
  if (nearest && (apart(*nearest) <= kThingMadeBefore || now - taken_ >= kThingWatched)) {
    answer->is = ThingAnswer::Is::Another;
    answer->hidden = nearest->hidden;
    answer->later = taken_ - nearest->gone;
    answer->off = nearest->off;
    *lay = nearest->number;
    return true;
  }
  answer->is = ThingAnswer::Is::None;
  return now - taken_ >= kThingWatched;
}

ThingAnswer ThingBefore::Cut(double now) const {
  ThingAnswer answer;
  answer.is = ThingAnswer::Is::NoneSoFar;
  answer.later = now - taken_;
  return answer;
}

bool ThingLines::Has(ThingDoes does, uint64_t model) const {
  return Room() && !(ByModel(does) && Told(of_a_model_, model) >= kOfAModel);
}

bool ThingLines::Say(ThingDoes does, uint64_t model) {
  if (!Has(does, model)) {
    ++left_out_;
    return false;
  }
  ++any_;
  if (ByModel(does)) CountOne(&of_a_model_, model);
  return true;
}

bool ThingLines::SayOfOneLetGo(ThingDoes does, uint64_t model, uint32_t number) {
  if (Has(does, model) || any_ + hands_ >= kMost || lying_ >= kForLying || Told(of_one_, number) >= kOfOneLying) return Say(does, model);
  ++hands_;
  ++lying_;
  CountOne(&of_one_, number);
  return true;
}

bool ThingLines::HaveForAHand(ThingWho who) const {
  return any_ + hands_ + 2 <= kMost && (who != ThingWho::Somebody || hands_of_others_ + 2 <= kForHands - kForLeads - kForLying);
}

bool ThingLines::SayOfAHand(ThingWho who) {
  if (!HaveForAHand(who)) {
    left_out_ += 2;
    return false;
  }
  hands_ += 2;
  if (who == ThingWho::Somebody) hands_of_others_ += 2;
  return true;
}

bool ThingLines::SayOther() {
  if (!Room()) {
    ++left_out_;
    return false;
  }
  ++any_;
  return true;
}

bool ThingWalks::Now(double now, bool walked, bool away, bool just) {
  ++ticks_;
  if (!just && ((!away && ticks_ < kApart) || (walked && now - last_ < kWaits))) return false;
  ticks_ = 0;
  last_ = now;
  return true;
}

void AlongItsAxes(const float way[3], const float turn[3], float out[3]) {
  const TurnQuat its = TurnQuatOf(turn);
  const TurnQuat along = TurnQuat{-its.x, -its.y, -its.z, its.w} * TurnQuat{way[0], way[1], way[2], 0} * its;
  out[0] = static_cast<float>(along.x);
  out[1] = static_cast<float>(along.y);
  out[2] = static_cast<float>(along.z);
}

void ThingsApart(const std::vector<uint32_t>& before, const std::vector<uint32_t>& after, size_t* gone, size_t* came) {
  *gone = static_cast<size_t>(std::count_if(before.begin(), before.end(), [&](uint32_t one) { return !std::binary_search(after.begin(), after.end(), one); }));
  *came = static_cast<size_t>(std::count_if(after.begin(), after.end(), [&](uint32_t one) { return !std::binary_search(before.begin(), before.end(), one); }));
}

std::string ThingHangsText(const ThingHangs& hangs) {
  using On = ThingHangs::On;
  const float* off = hangs.off;
  const float* turn = hangs.turn;
  const unsigned long long model = hangs.model;
  switch (hangs.on) {
    case On::Nothing: break;
    case On::Person:
      return Text("on person 0x%016llX (%s), bone %d, id 0x%08X, off it (%.3f, %.3f, %.3f), turned (%.3f, %.3f, %.3f, %.3f)", model, NameOf(hangs.who),
                  hangs.bone, hangs.bone_id, off[0], off[1], off[2], turn[0], turn[1], turn[2], turn[3]);
    case On::Vehicle:
      return Text("on vehicle #%08X 0x%016llX, bone %d, off it (%.3f, %.3f, %.3f), turned (%.3f, %.3f, %.3f, %.3f)", hangs.number, model, hangs.bone,
                  off[0], off[1], off[2], turn[0], turn[1], turn[2], turn[3]);
    case On::Object:
      return Text("on object #%08X 0x%016llX, bone %d, off it (%.3f, %.3f, %.3f)", hangs.number, model, hangs.bone, off[0], off[1], off[2]);
    case On::NoStore: return Text("on something that is in no store, bone %d, off it (%.3f, %.3f, %.3f)", hangs.bone, off[0], off[1], off[2]);
    case On::Loose:
      return Text("loose, (%.2f, %.2f, %.2f) from the middle of vehicle #%08X 0x%016llX", off[0], off[1], off[2], hangs.number, model);
  }
  return "on nothing";
}

std::string ThingText(double seconds, ThingDoes does, const ThingThere& is, const ThingOwner& owner) {
  return Text("things: %.2f s: %s #%08X 0x%016llX at (%.2f, %.2f, %.2f), %.1f m from %s, state 0x%03X, population %u, owner %s, %s", seconds, NameOf(does),
              is.number, static_cast<unsigned long long>(is.model), is.at[0], is.at[1], is.at[2], is.away,
              NameOf(is.other_lead ? ThingWho::OtherLead : ThingWho::Person), is.state, is.population, OwnerText(owner).c_str(),
              ThingHangsText(is.hangs).c_str());
}

std::string ThingLetGoText(double seconds, uint32_t number, const ThingHold& hold, const ThingAnswer& answer, const ThingOwner& owner) {
  std::string what = AnswerText(answer, owner, answer.hidden ? "it is hidden and none of its model came" : "it is gone and none of its model came");
  if (answer.is == ThingAnswer::Is::Another) what += ", " + ThingHangsText(answer.hangs);
  return Text("things: %.2f s: #%08X let go after %.2f s %s: %s", seconds, number, hold.until - hold.since, WhereText(hold).c_str(), what.c_str());
}

std::string ThingTakenUpText(double seconds, uint32_t number, const ThingHold& hold, const ThingAnswer& answer, const ThingOwner& owner) {
  return Text("things: %.2f s: #%08X taken up %s: %s", seconds, number, WhereText(hold).c_str(),
              AnswerText(answer, owner, answer.before ? "it was in the game before, hidden or elsewhere, and none of its model went" :
                                                        "it is new and none of its model went").c_str());
}

std::string ThingsSetBackText(double seconds, float metres, size_t gone, size_t came) {
  return Text("things: %.2f s: the leads were set back %.0f m; %zu things gone within 1 s, %zu new", seconds, metres, gone, came);
}

std::string ThingWeaponText(double seconds, uint32_t number, uint64_t model, uint32_t weapon) {
  return Text("things: %.2f s: #%08X 0x%016llX is the weapon 0x%08X", seconds, number, static_cast<unsigned long long>(model), weapon);
}

std::string ThingsEndText(const ThingCounts& counts, size_t left_out) {
  return Text("things: %zu loose ones were near a lead, %zu taken up, %zu let go: %zu kept their number, %zu came back as another, %zu were not seen again, "
              "%zu not watched for 3 s; %zu fastened to a vehicle, %zu loose at one; %zu of the map moved; %zu lines left out; a look took %.2f ms at most, "
              "all of them %.0f ms in %.0f s, %u references made",
              counts.near_a_lead, counts.taken_up, counts.let_go, counts.kept, counts.another, counts.not_again, counts.cut, counts.on_a_vehicle,
              counts.at_a_vehicle, counts.of_the_map, left_out, counts.most_ms, counts.all_ms, counts.seconds, counts.references);
}

}  // namespace gta6d
