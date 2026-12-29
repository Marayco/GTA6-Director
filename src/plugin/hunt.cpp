#include "plugin/hunt.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <string>
#include <utility>

#include "core/kept_hunt.h"
#include "core/model_key.h"
#include "plugin/cast_list.h"
#include "plugin/heat.h"
#include "plugin/keys.h"
#include "plugin/log.h"
#include "plugin/natives.h"
#include "plugin/script_tick.h"

namespace gta6d::hunt {
namespace {

using natives::Args;
using natives::Call;

// As Kerosene's Never Wanted calls them (src/player.cpp). Each handler in game 1.0.2.1 reads the arguments named here: a ped
// is two cells, the value after it the third.
constexpr uint64_t kGetPlayerWantedLevel = 0xF6740262543ACD06ull;          // (ped)
constexpr uint64_t kClearPlayerWantedLevel = 0x6D738559B1B46693ull;        // (ped)
constexpr uint64_t kGetMaxWantedLevel = 0x1D4867B52FB3052Eull;             // ()
constexpr uint64_t kSetMaxWantedLevel = 0x11DC91E6D75B42D3ull;             // (stars): above 6 is 6, and the score's cap goes with it
constexpr uint64_t kSetMaxWantedScore = 0xEA51341D15921F32ull;             // (score)
constexpr uint64_t kSetDisablePlayerWantedLevel = 0xC6E004E4798B2EC7ull;   // (ped, bool): a bit of the ped's
// With fewer stars than asked for (game+0x2367480 compares the level at +0x5F2C) it reports a crime at the ped that makes up
// what the score lacks. The game counts it a moment later. With more it can lower the score to that of the stars asked for:
// so it is called only where there are too few. As Kerosene's Set Wanted Level.
constexpr uint64_t kSetPlayerWantedLevel = 0x88C97E5E37D82C5Full;          // (ped, stars)
constexpr int kSixStarScore = 20000;   // the score's cap the game itself sets for the sixth star
constexpr uint64_t kSetEveryoneIgnorePlayer = 0x76DA47ADCB9CF589ull;       // (ped, bool): kept with the script that calls
constexpr uint64_t kSetPoliceIgnorePlayer = 0x3CDC5451252F7504ull;         // (ped, bool): the same
constexpr uint64_t kIsPedInCombat = 0x9959D871B7A60E03ull;                 // (ped, with whom)
constexpr uint64_t kRemoveTarget = 0xC2735C01B8F8163Dull;                  // (ped, whom)
constexpr uint64_t kClearPedTasks = 0xE9500D321E10C3EDull;                 // (ped, false, false)
constexpr uint64_t kTaskCombatPed = 0xF8453B7B0E991B7Bull;                 // (ped, target, 0, 16, 0, 0)

constexpr int kSettleTicks = 3;          // from the camera's going to the stars
constexpr double kStarsComeWithin = 3;   // seconds; after that they are asked for once more
constexpr double kAlone = 20;            // seconds without a tick of the camera or the recorder until all is given back

enum class Due { None, Soon, Recording };

// All of the script thread's alone.
bool g_held = false;
int g_cap = 0;             // the game's own, while held
game::Entity g_flagged;    // the ped that was told it cannot be wanted
KeptHunt g_kept;
Due g_due = Due::None;     // when g_kept is given back
int g_due_ticks = 0;
KeptHunt g_given;          // given back in the last seconds
double g_given_for = 0;
bool g_given_again = false;
bool g_ignore = false;     // this recording is one with Settings::ignore_while_recording
game::Entity g_ignored;    // the ped people were told to ignore
double g_alone = 0;

std::atomic<bool> g_forget{false};
std::atomic<bool> g_say_held{false}, g_say_ignored{false};
std::atomic<int> g_say_stars{0}, g_say_fighters{0};

void Tell() {
  g_say_held.store(g_held);
  g_say_ignored.store(g_ignored.valid());
  g_say_stars.store(g_kept.stars);
  g_say_fighters.store(static_cast<int>(g_kept.fighters.size()));
}

KeptHunt::Ped Of(const game::Entity& entity) { return {entity.a, entity.b}; }
int Stars(const game::Entity& player) {
  return player.valid() ? std::clamp(Call(kGetPlayerWantedLevel, Args().E(player)).Int(), 0, 6) : 0;
}
bool Fights(const game::Entity& ped, const game::Entity& player) { return Call(kIsPedInCombat, Args().E(ped).E(player)).Bool(); }

void TakeForget() {
  if (!g_forget.exchange(false)) return;
  if (g_kept.any()) log::Line("police: the %d stars that were kept are forgotten", g_kept.stars);
  g_kept = g_given = {};
  g_due = Due::None;
}

void Ignore(const game::Entity& player, bool on) {
  if (!game::Exists(player)) return;
  Call(kSetEveryoneIgnorePlayer, Args().E(player).B(on));
  Call(kSetPoliceIgnorePlayer, Args().E(player).B(on));
}
void IgnoreOnly(const game::Entity& player) {
  if (g_ignored != player) {
    if (g_ignored.valid()) Ignore(g_ignored, false);
    g_ignored = player;
    log::Line("police: people %s the character", player.valid() ? "ignore" : "no longer ignore");
  }
  if (player.valid()) Ignore(player, true);
}

void Flag(const game::Entity& player) {
  if (g_flagged != player && game::Exists(g_flagged)) Call(kSetDisablePlayerWantedLevel, Args().E(g_flagged).B(false));
  g_flagged = player;
  if (player.valid()) Call(kSetDisablePlayerWantedLevel, Args().E(player).B(true));
}

KeptHunt HuntNow(const game::Entity& player) {
  KeptHunt now;
  if (!player.valid() || !game::Where(player, now.place, nullptr)) return now;
  now.whose = Of(player);
  now.stars = Stars(player);
  for (const game::Entity& ped : Fighters(player)) now.fighters.push_back(Of(ped));
  return now;
}

// The game's own cap and police back. What is kept is due after it, also when the hold was let go of before.
void Release(Due due) {
  IgnoreOnly({});
  if (g_held) {
    const game::Entity player = game::Player();
    Flag({});
    if (player.valid()) Call(kSetDisablePlayerWantedLevel, Args().E(player).B(false));
    Call(kSetMaxWantedLevel, Args().I(CapToGiveBack(g_cap)));
    heat::Cancel();
    g_held = false;
    g_due = Due::None;
  }
  if (!g_kept.any()) due = Due::None;
  if (std::exchange(g_due, due) != due) g_due_ticks = 0;
}

void Raise(const game::Entity& player, int stars) {
  if (stars == 6) {
    Call(kSetMaxWantedLevel, Args().I(6));
    Call(kSetMaxWantedScore, Args().I(kSixStarScore));
  }
  Call(kSetPlayerWantedLevel, Args().E(player).I(stars));
}

const std::string& GroupOf(uint64_t model) {
  static const std::map<uint64_t, std::string> groups = [] {
    std::map<uint64_t, std::string> out;
    for (const cast_list::Kind& kind : cast_list::All()) out.emplace(ModelKey(kind.model), kind.category);
    return out;
  }();
  static const std::string none;
  const auto found = groups.find(model);
  return found == groups.end() ? none : found->second;
}

void Give() {
  const game::Entity player = game::Player();
  float place[3] = {};
  if (!player.valid() || !game::Where(player, place, nullptr)) return;   // a later tick
  const bool recording = std::exchange(g_due, Due::None) == Due::Recording;
  if (!HuntGoesOn(g_kept, Of(player), place, game::Down(player))) {
    log::Line("police: the %d stars from before are not given back: the character %s", g_kept.stars,
              g_kept.whose == Of(player) ? "is elsewhere or down" : "is another");
    if (!recording) g_kept = {};   // after a recording it may be back where it was
    return;
  }
  g_given = std::exchange(g_kept, {});
  g_given_for = 0;
  g_given_again = false;
  if (Stars(player) < g_given.stars) Raise(player, g_given.stars);
  int told = 0;
  for (const KeptHunt::Ped& one : g_given.fighters) {
    const game::Entity ped{one.a, one.b};
    if (!game::Exists(ped) || game::Down(ped) || Fights(ped, player) || !ToldToFightAgain(GroupOf(game::ModelOf(ped)), g_given.stars)) continue;
    Call(kTaskCombatPed, Args().E(ped).E(player).U(0).I(16).I(0).I(0));
    ++told;
  }
  log::Line("police: %d stars given back%s, %d of the %zu who fought the character told to go on", g_given.stars,
            recording ? " for the recording" : "", told, g_given.fighters.size());
}

// The stars that were given back are there within a moment, or are asked for once more.
void SeeThemCome(double seconds) {
  if (!g_given.whose.someone()) return;
  const game::Entity player = game::Player();
  if (!(g_given.whose == Of(player)) || game::Down(player)) {
    g_given = {};
    return;
  }
  g_given_for += seconds;
  if (g_given_for < kStarsComeWithin) return;
  const int stars = Stars(player);
  if (stars < g_given.stars && !std::exchange(g_given_again, true)) {
    Raise(player, g_given.stars);
    g_given_for = 0;
    return;
  }
  if (g_given.stars > 0) log::Line("police: the character has %d stars of the %d given back", stars, g_given.stars);
  g_given = {};
}

// Nobody goes on after a character that died, whether or not its ped is the same after it.
void LookForDeath() {
  if (!g_kept.any()) return;
  const game::Entity player = game::Player();
  if (!(g_kept.whose == Of(player)) || !game::Down(player)) return;
  log::Line("police: the character is down: the %d stars that were kept are forgotten", g_kept.stars);
  g_kept = {};
  g_due = Due::None;
}

void Step(float passed) {
  const double seconds = std::clamp(static_cast<double>(passed), 0.0, 0.1);
  TakeForget();
  LookForDeath();
  // Held, or kept for a recording: only while there is a camera or a recorder.
  if (!g_held && (!g_kept.any() || g_due == Due::Soon)) {
    g_alone = 0;
  } else if ((g_alone += seconds) > kAlone) {
    log::Line("police: neither the camera nor the recorder has run for %.0f s: let go of", kAlone);
    g_alone = 0;
    Release(Due::Soon);
  }
  if (g_due == Due::Soon && ++g_due_ticks >= kSettleTicks) Give();
  if (!g_held) SeeThemCome(seconds);
  Tell();
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "police"); }

std::vector<game::Entity> Fighters(const game::Entity& player) {
  std::vector<game::Entity> nearby, out;
  if (!player.valid() || !game::Nearby(player, false, &nearby)) return out;
  for (const game::Entity& ped : nearby) {
    if (!(ped == player) && game::Exists(ped) && !game::IsPlayer(ped) && Fights(ped, player)) out.push_back(ped);
  }
  return out;
}

bool IsPolice(uint64_t model) { return IsPoliceGroup(GroupOf(model)); }

void KeepAway() {
  TakeForget();
  g_alone = 0;
  const game::Entity player = game::Player();
  if (!g_held) {
    g_kept = KeepHunt(g_kept, g_given, HuntNow(player), game::Down(player));
    g_given = {};
    g_due = Due::None;
    g_cap = Call(kGetMaxWantedLevel).Int();
    g_held = true;
    log::Line("police: the character is wanted by nobody while the camera is on (the game's cap was %d; %d stars and %zu who fight are kept)",
              g_cap, g_kept.stars, g_kept.fighters.size());
    heat::ClearAsync();
    Tell();
  }
  Call(kSetMaxWantedLevel, Args().I(0));
  if (!player.valid()) return;
  const int stars = Stars(player);
  // The first tick with this character: there was none yet, or the person is another now, with stars of its own.
  if (g_flagged != player && stars > 0 && !(g_kept.whose == Of(player))) g_kept = KeepHunt(g_kept, {}, HuntNow(player), game::Down(player));
  Flag(player);
  if (stars > 0) {
    Call(kClearPlayerWantedLevel, Args().E(player));
    log::Line("police: %d stars taken away", stars);
    heat::ClearAsync();
  }
}

void LetGo(bool for_a_recording) {
  // Held on: the recorder's ticks go on with it (WhileRecording).
  if (for_a_recording && keys::Get().ignore_while_recording) {
    g_ignore = true;
    return;
  }
  g_ignore = false;
  Release(for_a_recording ? Due::Recording : Due::Soon);
  Tell();
}

void LetGoNow() {
  TakeForget();
  LetGo(false);
  if (g_kept.any()) Give();
  Tell();
}

void WhileRecording(const game::Entity& player) {
  g_alone = 0;
  if (!g_ignore) {
    if (g_due == Due::Recording && ++g_due_ticks >= kSettleTicks) Give();
    return;
  }
  KeepAway();
  IgnoreOnly(player);
  if (!player.valid()) return;
  for (const game::Entity& ped : Fighters(player)) {
    if (game::Limp(ped) || game::Down(ped)) continue;   // a fall or a death is not cut short
    Call(kRemoveTarget, Args().E(ped).E(player));
    Call(kClearPedTasks, Args().E(ped).B(false).B(false));
  }
}

void RecordingEnded() {
  g_ignore = false;
  IgnoreOnly({});
  Tell();
}

void Forget() { g_forget.store(true); }

State Get() {
  State state;
  state.held = g_say_held.load();
  state.ignored = g_say_ignored.load();
  if (!g_forget.load()) {
    state.stars = g_say_stars.load();
    state.fighters = g_say_fighters.load();
  }
  return state;
}

void Left(LeftGame* left) {
  left->wanted_cap = g_held ? std::clamp(g_cap, 0, kHighestCap) : -1;
  left->ignored = g_ignored.valid();
  if (g_kept.stars <= 0 || g_forget.load()) return;
  left->stars = g_kept.stars;
  std::memcpy(left->stars_at, g_kept.place, sizeof left->stars_at);
}

void GiveBackLeft(const LeftGame& left) {
  const game::Entity player = game::Player();
  if (left.ignored) Ignore(player, false);
  if (left.stars > 0 && player.valid()) {
    g_kept = {};
    g_kept.stars = left.stars;
    g_kept.whose = Of(player);
    std::memcpy(g_kept.place, left.stars_at, sizeof g_kept.place);
  }
  if (left.wanted_cap >= 0) {
    g_held = true;
    g_cap = left.wanted_cap;
  }
  Release(Due::Soon);
  Tell();
}

}  // namespace gta6d::hunt
