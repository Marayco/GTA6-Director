#include "plugin/wardrobe.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

#include <kinhook/core/memory.hpp>

#include "core/dress.h"
#include "core/gun_strap.h"
#include "core/wardrobe_data.h"
#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/game_lock.h"
#include "plugin/log.h"
#include "plugin/script_tick.h"

namespace gta6d::wardrobe {
namespace {

// Only the build every offset below was read in: the PE header's stamp and the image's size (Kerosene checks both
// before any call by address, src/metaped.cpp check()).
constexpr uint32_t kBuild = 1794606036u;          // Xbox Series 1.0.2.1
constexpr uint32_t kImageSize = 0x0B06D000u;

// The routines, as offsets into the image of build 1.0.2.1, with their first bytes (Kerosene's src/metaped.cpp and
// src/looks.cpp, research/wardrobe/NOTES.md):
//   Resolve     (const ref16*): the CPed of an entity reference (the resolver the ped natives use)
//   Model       (u64 key, u32* number out, u8 skip check): a model's record; reads only
//   LookKey     (u8 key[12] out, u32 model number, u32 index): look `index` of the model as an asset key
//   Resident    (const key*): the key's files are in
//   Request     (key* out, const key*, 0, float pos[4], Delegate*, Delegate*): asks for the files; `out` is the
//               key when the game took the ask
//   Key         BuildItemKey (u8 key[12] out, u32 item, u32 gender, u32 pack): the game's key of a catalog piece for
//               a body; an item it does not know for that body comes back zeroed
//   Meta        (u32 ecs): the ped's MetaPed object, whose component list says what it wears
//   RemoveItem  RemoveMetaPedItem (u32 ecs, u32 item, u32 hide proxy 0): every component of the item off
//   Remove      (CPed*, const Slice*, void* removed out, u8 flags): every component in the categories off. A layer
//               (Vodka 4.3) detours its entry with a jump and five NOPs over its first 10 bytes: the rest is checked
constexpr uint32_t kResolveRva = 0x0526E340, kModelRva = 0x000BF810, kLookKeyRva = 0x05B56080,
                   kResidentRva = 0x019E4DD0, kRequestRva = 0x007A0E80, kKeyRva = 0x01A67930, kMetaRva = 0x00FE83B0,
                   kRemoveItemRva = 0x019E50C0, kRemoveRva = 0x027AB720;
constexpr size_t kRemoveDetoured = 10;
const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48,
                               0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D,
                                0x7C, 0x24, 0x20, 0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0xE8};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8,
                               0x00, 0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00};
const uint8_t kKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44,
                           0x89, 0xC5, 0x89, 0x11, 0x44, 0x89, 0x49, 0x04, 0x66, 0xC7, 0x41, 0x09};
const uint8_t kMetaSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};
const uint8_t kRemoveItemSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28,
                                  0x44, 0x89, 0xC3, 0x89, 0xD6, 0x89, 0xCD, 0xE8};
const uint8_t kRemoveSig[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9, 0x74, 0x48,
                              0x83, 0x7A, 0x08, 0x00, 0x48, 0x89, 0xD7, 0x74, 0x3F, 0x8B, 0xA9, 0x9C, 0x00, 0x00, 0x00};

// A look built again as a whole (Kerosene's metaped::rebuild, from its pull request #159: the game's own mirror):
//   PedPool     *(base + it): the game's pool of peds (element base, element size at +8, flags at +0x28): a ped's
//               slot in it is the handle the build's completion finds the ped by
//   Attach      (CPed*, u32 collection) -> bool: the collection tied to the ped
//   BuildLook   (u32 collection, u8 1, Delegate* built, Delegate* failed) -> bool: built over the next frames; when
//               built the game's own Built puts it on the ped and frees it, Failed frees it
//   Built, Copy20, Failed, Copy4, Nop: the game's own delegate routines for that (0x0384FA70 passes the same)
constexpr uint32_t kPedPoolRva = 0x0ABB6918, kAttachRva = 0x01AD8A60, kBuildLookRva = 0x027993D0,
                   kBuiltRva = 0x0384FD20, kCopy20Rva = 0x02FA9450, kFailedRva = 0x02799220, kCopy4Rva = 0x013B41F0,
                   kNopRva = 0x00004380;
const uint8_t kAttachSig[] = {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00};
const uint8_t kBuildLookSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE};
const uint8_t kBuiltSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B, 0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01,
                             0x00, 0x0F, 0x84, 0xDA, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x15, 0xDB, 0x6B, 0x36, 0x07};
const uint8_t kCopy20Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01};
const uint8_t kFailedSig[] = {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF};
const uint8_t kCopy4Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3};
const uint8_t kNopSig[] = {0xC3};

// The natives, each as Kerosene's own src calls it:
//   Wear        _0x33E80177B03DA5B6 (Ped, key bytes 0-7, key bytes 8-11, TRUE: one piece) -> BOOL: finds the ped
//               again from its reference and puts the loaded piece on (TRUE only says it was queued)
//   NewCollection 0xF3C87E2F9F2FF6B1 () -> a collection; CopyPed 0x01905CE10F8F2159 (Ped, collection) -> BOOL:
//               everything the ped wears copied into it; FreeCollection 0x8D7FC24751107432 (collection)
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull;
constexpr uint64_t kNewCollection = 0xF3C87E2F9F2FF6B1ull, kCopyPed = 0x01905CE10F8F2159ull,
                   kFreeCollection = 0x8D7FC24751107432ull;

// The ped, its model and its MetaPed component list (Kerosene's metaped.cpp, read in build 1.0.2.1).
constexpr uint32_t kModelInfoOff = 0x20;      // CPed -> its model's record
constexpr uint32_t kGenderOff = 0x264;        // model record -> the field the game builds item keys by
constexpr uint32_t kGenderOther = 0xF6A70676u;
constexpr uint32_t kEcsOff = 0x9C;            // CPed -> its ECS handle
constexpr uint32_t kCountOff = 0x160, kBlocksOff = 0x168, kEntrySize = 0x28;   // MetaPed -> its components
// ... and what it was put together from: how many, and where their records are. A piece, a look and a build are each one, and
// the game's own dressing (0x02778520) refuses all three from 24 on (core/dress.h kMostAssets). A record's key begins with
// the piece's or the look's id. Read by the game itself at 0x013FFB60 to tell which look a ped wears.
constexpr uint32_t kAssetsOff = 0x154, kAssetListOff = 0x158, kAssetKeyOff = 0x3E0;
constexpr uint32_t kAssetsPlausible = 64;
constexpr uint32_t kItemOff = 0x50;           // a component's definition -> its item, and its category at +0x54
// ... and the model of the state it is in, 0 for none. A component's entry has that model at +0x18 (where it is kept) and what it is
// put together from at +0x20 (their number at +8); its record the state it was put on in at +4, the one it is in at +8. The game
// draws those that have all of it (0x027BB3B0, 0x03998170); its list has those without a model too (0x027A7840).
constexpr uint32_t kModelKeyOff = 0x10, kPartCountOff = 8;
constexpr uint32_t kRecordScan = 0x20;        // where in a component's record its key may begin
constexpr uint32_t kNoModel = 0x3FFFFF;
constexpr uint32_t kMostComponents = 512;
constexpr uint8_t kRemoveFlags = 0x1D;        // as tested in the game by arcalone (Kerosene issue #13)

// Key bytes 8-11 of a piece made by hand for a body: (gender << 4) | 1, 0x04 as the game's own records have it,
// every LOD, 0xFF.
constexpr uint32_t kHandKeyTail = (0x04u << 8) | (0x0Fu << 16) | (0xFFu << 24);

// Categories by their hashes (Kerosene's src/metaped.cpp tables). The heads; hair strands, which only a hairstyle
// takes the place of; the accessories, which come off any ped (covering clothes only off one with a body under them).
constexpr uint32_t kHeads[] = {0x378AD10Cu, 0xC43CD230u, 0x61326BC9u};
constexpr uint32_t kHairStrands[] = {0x38B84C7Du, 0xCDECC238u, 0x3C31D8BFu};
constexpr uint32_t kAccessories[] = {
    0x9925C067u, 0x1D79B81Cu, 0xF9C3EB12u, 0x119F1244u, 0xFC12C26Eu, 0x6AA98185u, 0x7505EF42u, 0xAD29236Eu,
    0xD06BD5B2u, 0xD49A5421u, 0xBE054C73u, 0x1C1DD8CEu, 0x7A4CDFC3u, 0xBD36AE49u, 0x3599A872u, 0xBCC9A791u,
    0xC721C2ABu, 0x29972BF5u, 0xCDD4AEB5u, 0x1B59D99Eu, 0x589AD0AEu, 0x83258230u, 0x515C25F5u, 0xD252B18Fu,
    0xB8F8D0AEu, 0x2406AF37u, 0x5519B61Au, 0x5FC29285u, 0xFE75E818u, 0xE55253E8u, 0x284F1925u, 0xC9789984u,
    0x357638EAu, 0x7939AA29u, 0x804BC50Du, 0x7B434C9Au, 0xE42FA6F7u, 0x7FE84E9Eu, 0xFA35111Fu, 0x5B72184Au,
    0x1B2AE76Cu, 0x0F334493u, 0x4835F342u, 0x3F7F3587u, 0x35BC0933u, 0x3ABFC3EEu, 0xF833735Au, 0xF463F569u,
    0x3620668Eu, 0x5374A87Eu, 0x98C1C4CEu, 0xAE0CADF3u, 0x2BBA24D3u, 0x71C2EC23u, 0x041E206Du, 0x877A2CF7u,
    0x81332D8Cu, 0x507C807Du, 0x76F0E272u, 0x35C97FE3u, 0x1D59E7C9u, 0x9BD332FBu, 0x2BEF17A5u, 0x3EFBF17Au,
    0xE193801Eu, 0xF6C29CF8u, 0x423D8367u, 0xECA1A362u, 0x95C392B3u, 0x813B3D06u, 0xA0D27180u, 0x874E227Fu,
    0x1C25FCFFu, 0x8D150D40u, 0xB699A081u, 0x5FA93914u, 0xB57E3AA1u, 0x9B20585Au, 0x6A3525F3u, 0xBC87A0F7u,
    0xF8F6EA7Du, 0xB6AA477Fu, 0x36F78B53u, 0x198C9A6Eu, 0xBB96160Du, 0x1ED4D745u, 0x75060BEDu, 0x9899D996u,
    0xA478703Eu, 0x6D7004FEu, 0x3E433B5Fu, 0xEF9F3DC2u, 0x46B0D46Fu, 0x25EDE02Au, 0xBF718B3Au, 0xD2F55047u,
    0x398A31B5u,
};
// The body itself (a man's, a woman's), which the catalog lists among its pieces: never taken off.
constexpr uint32_t kBodyItems[] = {0x28B9713Fu, 0xF31883A7u};

// How long things are waited for (Kerosene's src/wardrobe.cpp; the seconds are real ones, whatever the frame rate).
constexpr double kLoadWait = 6.0;         // one key's files: a catalog piece comes in under a second, one that has not
                                          // in 6 s never does
constexpr double kLoadWaitAll = 10.0;     // every key of a piece with other items to try, together
constexpr double kLoadGrace = 1.5;        // once one key is in, how much longer the better ones are waited for
constexpr double kAskEvery = 1.0;         // a key's files asked for again
constexpr double kResidentEvery = 0.1;
// The look after a change is watched until it has changed and then stood still this long; one that has landed until it
// has stood still this long. Kerosene read it every 0.2 s and waited for two (four) reads alike, 0.4 s (0.6 s) at
// least: each piece took 0.7 s, a piece taken off as long (the latency pass, 2026-12-18). Read now every 0.05 s.
constexpr double kWatchEvery = 0.03;
constexpr double kSettleStillFor = 0.09, kSettleLongest = 3.0;   // a piece lands in one go: 3 identical reads over 90 ms
constexpr int kSettleStillReads = 3;      // and this many reads the same, for a game that draws few frames a second
constexpr double kQuietStillFor = 0.20, kQuietLongest = 3.0;
constexpr size_t kMaxWearBatch = 8;       // max compatible Wear pieces applied together per settle/bake cycle
constexpr double kBuiltEvery = 0.05;      // a look built again lands 0.3 to 3 s later
constexpr int kBuiltPolls = 80;
constexpr double kBuiltWait = 3.0, kBuiltNotBefore = 0.3;
constexpr int kAfterRemoval = 3;          // frames the game is given to take categories or a piece off
// Kit pins (Kerosene's NOTES.md "kit registration"): NPC gear is known to the game only while a kit that defines it is
// in, and asking for look 0 of a ped model whose kit does brings it in.
constexpr double kPinWait = 8.0;          // for one model's kit (the first read is from disk)
constexpr double kPinTotal = 12.0;        // for all of an item's models
constexpr double kPinAskEvery = 1.0, kPinPoll = 0.1;
constexpr double kPinKeep = 3.0;          // a pinned kit is asked for again this often, so the game keeps it
constexpr double kPinIdle = 120.0;        // a pin none of whose pieces was seen on a dressed ped for this long is let go
constexpr double kPinCheck = 10.0;
constexpr double kKitRetry = 60.0;        // a kit that did not come in is not waited for again for this long
constexpr size_t kPinMost = 24, kPinItems = 64;
constexpr double kBringFor = 20.0;        // a piece brought in ahead is held this long
constexpr size_t kBringMost = 24;

const char kFaultNote[] = "The wardrobe faulted and is off until the plugin is loaded again.";

struct Delegate {
  const void* context;
  uint64_t invoke, copy, destroy;
};
static_assert(sizeof(Delegate) == 32, "the game copies a delegate as 32 bytes");
struct Slice {
  const uint32_t* categories;
  uint32_t count;
  uint32_t reserved;
};
static_assert(sizeof(Slice) == 16, "the MetaPed category list's layout");
#pragma pack(push, 4)
struct BuiltContext {
  uint32_t ped_handle, collection;
  uint8_t flag, pad[3];
  uint32_t ref[2];
};
#pragma pack(pop)
static_assert(sizeof(BuiltContext) == 0x14, "0x0384FA70's context: Copy20 copies 0x14 bytes");

using ResolveFn = uint64_t(__fastcall*)(const void*);
using ModelFn = uint64_t(__fastcall*)(uint64_t, uint32_t*, uint8_t);
using LookKeyFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t);
using ResidentFn = uint8_t(__fastcall*)(const uint8_t*);
using RequestFn = void*(__fastcall*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);
using KeyFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t, uint32_t);
using MetaFn = uint64_t(__fastcall*)(uint32_t);
using RemoveItemFn = void(__fastcall*)(uint32_t, uint32_t, uint32_t);
using RemoveFn = void(__fastcall*)(uint64_t, const Slice*, void*, uint8_t);
using AttachFn = uint8_t(__fastcall*)(uint64_t, uint32_t);
using BuildLookFn = uint8_t(__fastcall*)(uint32_t, uint8_t, const Delegate*, const Delegate*);

std::mutex g_mutex;                    // the checks, the outcomes, the peds forgotten
std::atomic<int> g_state{0};                   // 0 unchecked, 1 ready, -1 not this build
std::string g_why;
std::atomic<int> g_bake_state{0};
std::string g_bake_why;
uintptr_t g_base = 0;
const char* const kFaulted = "a call into the game faulted: off until the plugin is loaded again";
const char* const kWholeLook = "wardrobe (a whole look built again)";
std::atomic<bool> g_faulted{false};    // a fault in a call switches the wardrobe off (and nothing else)
std::atomic<bool> g_fault_said{false};
std::atomic<bool> g_down{false};       // the plugin is leaving
std::atomic<int> g_pin_count{0};

bool Has(const std::vector<uint32_t>& list, uint32_t value) {
  return std::find(list.begin(), list.end(), value) != list.end();
}
template <size_t N>
bool In(const uint32_t (&table)[N], uint32_t value) {
  return std::find(std::begin(table), std::end(table), value) != std::end(table);
}

std::string Hexes(const std::vector<uint32_t>& list) {
  std::string text;
  char one[16];
  for (uint32_t value : list) {
    std::snprintf(one, sizeof one, "%s%08X", text.empty() ? "" : " ", value);
    text += one;
  }
  return text;
}

double Now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---- The build's routines, checked by their first bytes ----

bool Same(uint32_t rva, const uint8_t* bytes, size_t count) {
  uint8_t now[32] = {};
  return count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count) && std::memcmp(now, bytes, count) == 0;
}

// Says which routine is not as the build has it, and what is there, so a log from a layer that patches the image
// shows where (as Kerosene's sameLogged does).
bool Matches(const char* name, uint32_t rva, const uint8_t* bytes, size_t count) {
  if (Same(rva, bytes, count)) return true;
  uint8_t now[32] = {};
  char want[64] = {}, got[64] = {};
  for (size_t i = 0; i < count && i < 16; ++i) std::snprintf(want + i * 3, 4, "%02X ", static_cast<unsigned>(bytes[i]));
  if (count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count)) {
    for (size_t i = 0; i < count && i < 16; ++i) std::snprintf(got + i * 3, 4, "%02X ", static_cast<unsigned>(now[i]));
  } else {
    std::snprintf(got, sizeof got, "unreadable");
  }
  log::Line("wardrobe: %s at game+0x%X: expected %s, found %s", name, rva, want, got);
  return false;
}

// A layer may detour a routine's entry with a jump and NOPs (Vodka 4.3 does for Remove, Kerosene 0.12.1): the game's
// own callers go through the detour too, and the rest of the routine is still the build's.
bool MatchesOrDetoured(const char* name, uint32_t rva, const uint8_t* bytes, size_t count, size_t prefix) {
  if (Same(rva, bytes, count)) return true;
  uint8_t now[32] = {};
  if (prefix >= 5 && prefix < count && count <= sizeof now && kinhook::memory::ReadSafe(g_base + rva, now, count)) {
    bool nops = true;
    for (size_t i = 5; i < prefix; ++i) nops = nops && now[i] == 0x90;
    if (now[0] == 0xE9 && nops && std::memcmp(now + prefix, bytes + prefix, count - prefix) == 0) {
      log::Line("wardrobe: %s at game+0x%X is detoured by the layer (a jump over its first %zu bytes); the rest matches",
                name, rva, prefix);
      return true;
    }
  }
  return Matches(name, rva, bytes, count);
}

bool Check(std::string* why) {
  // Asked for every ped many times a tick: once it is ready the lock is not needed to say so.
  if (g_state.load() > 0 && !g_down.load() && !g_faulted.load()) return true;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_down.load()) {
    if (why) *why = "the plugin is leaving";
    return false;
  }
  if (g_faulted.load()) {
    log::Off(health::part::kWardrobe, kFaulted);
    if (why) *why = "the wardrobe is off after a fault: load the plugin again";
    return false;
  }
  if (g_state == 0) {
    g_state = -1;
    const game_image::Image& image = game_image::Get();
    g_base = image.base;
    if (!g_base) {
      g_why = "the game's image was not found";
    } else if (image.timestamp != kBuild || image.build_size != kImageSize) {
      g_why = "dressing piece by piece needs the game's build 1.0.2.1";
    } else {
      // Each one checked and said, not only the first that differs.
      bool all = Matches("resolve", kResolveRva, kResolveSig, sizeof kResolveSig);
      all = Matches("model", kModelRva, kModelSig, sizeof kModelSig) && all;
      all = Matches("look key", kLookKeyRva, kLookKeySig, sizeof kLookKeySig) && all;
      all = Matches("resident", kResidentRva, kResidentSig, sizeof kResidentSig) && all;
      all = Matches("request", kRequestRva, kRequestSig, sizeof kRequestSig) && all;
      all = Matches("item key", kKeyRva, kKeySig, sizeof kKeySig) && all;
      all = Matches("metaped", kMetaRva, kMetaSig, sizeof kMetaSig) && all;
      all = Matches("remove item", kRemoveItemRva, kRemoveItemSig, sizeof kRemoveItemSig) && all;
      all = MatchesOrDetoured("remove", kRemoveRva, kRemoveSig, sizeof kRemoveSig, kRemoveDetoured) && all;
      if (!all) {
        g_why = "the game's MetaPed routines are not where build 1.0.2.1 has them";
      } else if (!natives::HandlerOf(kWearNative)) {
        g_why = "the game's native that puts a piece on is not in this build";
      } else {
        g_state = 1;
      }
    }
    if (g_state > 0) log::Line("wardrobe: ready");
    else log::Off(health::part::kWardrobe, g_why);
  }
  if (g_state < 0 && why) *why = g_why;
  return g_state > 0;
}

// A look built again as a whole needs more of the game (asked only when a bake is).
bool CheckBake(std::string* why) {
  if (!Check(why)) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_bake_state == 0) {
    g_bake_state = -1;
    uint64_t pool = 0;
    bool all = Matches("attach", kAttachRva, kAttachSig, sizeof kAttachSig);
    all = Matches("build look", kBuildLookRva, kBuildLookSig, sizeof kBuildLookSig) && all;
    all = Matches("built", kBuiltRva, kBuiltSig, sizeof kBuiltSig) && all;
    all = Matches("copy 20", kCopy20Rva, kCopy20Sig, sizeof kCopy20Sig) && all;
    all = Matches("failed", kFailedRva, kFailedSig, sizeof kFailedSig) && all;
    all = Matches("copy 4", kCopy4Rva, kCopy4Sig, sizeof kCopy4Sig) && all;
    all = Matches("nop", kNopRva, kNopSig, sizeof kNopSig) && all;
    if (!all) {
      g_bake_why = "the game's look building routines are not where build 1.0.2.1 has them";
    } else if (!kinhook::memory::ReadSafe(g_base + kPedPoolRva, &pool, sizeof pool)) {
      g_bake_why = "the game's list of peds could not be read";
    } else if (!natives::HandlerOf(kNewCollection) || !natives::HandlerOf(kCopyPed) ||
               !natives::HandlerOf(kFreeCollection)) {
      g_bake_why = "the game's natives for a look's collection are not in this build";
    } else {
      g_bake_state = 1;
    }
    if (g_bake_state < 0) log::Off(kWholeLook, g_bake_why);
  }
  if (g_bake_state < 0 && why) *why = g_bake_why;
  return g_bake_state > 0;
}

// ---- Calls into the game: one function each, with no C++ object to unwind around the handler ----

uint64_t GuardedResolve(uint64_t a, uint64_t b) {
  alignas(16) uint64_t reference[2] = {a, b};
  __try {
    return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(reference);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return 0;
  }
}
// 1 found, 0 not in the game's list of models, -1 a fault.
int GuardedModel(uint64_t key, uint32_t* number) {
  __try {
    uint32_t n = kNoModel;
    const uint64_t record = reinterpret_cast<ModelFn>(g_base + kModelRva)(key, &n, 1);
    *number = n & kNoModel;
    return record && *number != kNoModel ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return -1;
  }
}
// A fault here is asked again (Kerosene: it can fault right after a model change), so it switches nothing off.
int GuardedLookKey(uint32_t number, uint32_t index, uint8_t* key16) {
  __try {
    std::memset(key16, 0, 16);
    reinterpret_cast<LookKeyFn>(g_base + kLookKeyRva)(key16, number, index);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -1;
  }
}
int GuardedResident(const uint8_t* key16) {
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key16) ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    g_faulted.store(true);
    return -1;
  }
}
// 1 the game took the ask, 0 it did not, -1 a fault.
int GuardedRequest(const uint8_t* key16) {
  alignas(16) uint8_t out[16] = {};
  alignas(16) float place[4] = {};   // read with an aligned load
  alignas(16) Delegate none[2] = {};
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key16, 0, place, &none[0], &none[1]);
    return std::memcmp(out, key16, 12) == 0 ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    g_faulted.store(true);
    return -1;
  }
}
// 1 ran, -1 a fault.
int GuardedKey(uint32_t item, uint32_t gender, uint32_t pack, uint8_t* key16) {
  __try {
    std::memset(key16, 0, 16);
    reinterpret_cast<KeyFn>(g_base + kKeyRva)(key16, item, gender, pack);
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return -1;
  }
}
uint64_t GuardedMeta(uint32_t ecs) {
  __try {
    return reinterpret_cast<MetaFn>(g_base + kMetaRva)(ecs);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_faulted.store(true);
    return 0;
  }
}
bool GuardedRemoveItem(uint32_t ecs, uint32_t item) {
  const LockSeen dressing = game_lock::Look(game_lock::Lock::Dressing);
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    reinterpret_cast<RemoveItemFn>(g_base + kRemoveItemRva)(ecs, item, 0);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    game_lock::GiveBack(dressing, game_lock::Lock::Dressing);
    g_faulted.store(true);
    return false;
  }
}
bool GuardedRemove(uint64_t object, const uint32_t* categories, uint32_t count) {
  const Slice slice = {categories, count, 0};
  const LockSeen dressing = game_lock::Look(game_lock::Lock::Dressing);
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    reinterpret_cast<RemoveFn>(g_base + kRemoveRva)(object, &slice, nullptr, kRemoveFlags);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    game_lock::GiveBack(dressing, game_lock::Lock::Dressing);
    g_faulted.store(true);
    return false;
  }
}
// 1 tied, 0 the game said no, -1 a fault.
int GuardedAttach(uint64_t object, uint32_t collection) {
  const LockSeen dressing = game_lock::Look(game_lock::Lock::Dressing);
  __try {
    return reinterpret_cast<AttachFn>(g_base + kAttachRva)(object, collection) ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(dressing, game_lock::Lock::Dressing);
    g_faulted.store(true);
    return -1;
  }
}
// 1 the build started, 0 the game said no, -1 a fault. The game copies both delegates and their contexts (Copy20
// copies the 0x14 bytes of the built one), so they may live on this stack.
int GuardedBuildLook(uint32_t collection, uint32_t ped_handle) {
  BuiltContext built = {ped_handle, collection, 0, {0, 0, 0}, {0u, 0u}};
  uint32_t failed_context = collection;
  alignas(16) Delegate on_built = {&built, g_base + kBuiltRva, g_base + kCopy20Rva, g_base + kNopRva};
  alignas(16) Delegate on_failed = {&failed_context, g_base + kFailedRva, g_base + kCopy4Rva, g_base + kNopRva};
  const LockSeen dressing = game_lock::Look(game_lock::Lock::Dressing);
  const LockSeen looks = game_lock::Look(game_lock::Lock::Looks);
  __try {
    return reinterpret_cast<BuildLookFn>(g_base + kBuildLookRva)(collection, 1, &on_built, &on_failed) ? 1 : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    game_lock::GiveBack(looks, game_lock::Lock::Looks);
    game_lock::GiveBack(dressing, game_lock::Lock::Dressing);
    g_faulted.store(true);
    return -1;
  }
}

// ---- The ped, read ----

// A piece's 12-byte key: item and pack (bytes 0-7), (gender << 4) | 1, 0x00 or 0x04, the LODs, 0xFF (bytes 8-11).
struct ItemKey {
  uint64_t lo = 0;
  uint32_t hi = 0;
};
uint32_t ItemOf(const ItemKey& key) { return static_cast<uint32_t>(key.lo); }
uint32_t PackOf(const ItemKey& key) { return static_cast<uint32_t>(key.lo >> 32); }
// Every LOD, as the game's own StreamAndEquipItem asks for a piece (key byte 10).
uint32_t AllLods(uint32_t hi) { return (hi & ~0x00FF0000u) | 0x000F0000u; }
void ToBytes(const ItemKey& key, uint8_t* key16) {
  std::memset(key16, 0, 16);
  std::memcpy(key16, &key.lo, 8);
  std::memcpy(key16 + 8, &key.hi, 4);
}

// 1 in, 0 not yet, -1 a fault.
int Resident(const ItemKey& key) {
  alignas(16) uint8_t bytes[16];
  ToBytes(key, bytes);
  return GuardedResident(bytes);
}
// 1 the game took the ask, 0 not, -1 a fault.
int Request(const ItemKey& key) {
  alignas(16) uint8_t bytes[16];
  ToBytes(key, bytes);
  return GuardedRequest(bytes);
}
// The game's key of a catalog piece for a body: 1 built, 0 the game has no version of it for that body, -1 a fault.
int BuildKey(uint32_t item, int gender, uint32_t pack, ItemKey* out) {
  alignas(16) uint8_t key[16];
  if (GuardedKey(item, static_cast<uint32_t>(gender), pack, key) < 0) return -1;
  uint32_t got = 0;
  std::memcpy(&got, key, 4);
  if (got != item) return 0;
  key[10] = 0x0F;   // every LOD (0x02F800E0 does the same)
  std::memcpy(&out->lo, key, 8);
  std::memcpy(&out->hi, key + 8, 4);
  return 1;
}
// Whether the game knows the item for that body now (its key builder does: the catalog, and NPC gear while a kit
// that defines it is in). 1 yes, 0 no, -1 a fault.
int ItemFits(uint32_t item, int gender) {
  ItemKey key;
  return BuildKey(item, gender, 0, &key);
}

uint64_t ModelRecordOf(uint64_t object) {
  uint64_t record = 0;
  if (!object || !kinhook::memory::ReadSafe(object + kModelInfoOff, &record, sizeof record)) return 0;
  return record;
}

// The body as the game builds item keys for it (0x02F800E0's own test): 1 a man's, 0 a woman's, -1 unread.
int GenderOf(uint64_t object) {
  const uint64_t record = ModelRecordOf(object);
  uint32_t field = 0;
  if (!record || !kinhook::memory::ReadSafe(record + kGenderOff, &field, sizeof field)) return -1;
  return field != 0 && field != kGenderOther ? 1 : 0;
}

// The ped's MetaPed object; 0 for none (or a fault: g_faulted says).
uint64_t MetaOf(uint64_t object) {
  uint32_t ecs = 0;
  if (!object || !kinhook::memory::ReadSafe(object + kEcsOff, &ecs, sizeof ecs) || !ecs) return 0;
  return GuardedMeta(ecs);
}

// One component of the ped's look.
struct Component {
  uint32_t category = 0;
  uint32_t item = 0;
  uint64_t definition = 0;   // where its definition is (two different pieces never share one at a time)
  uint64_t model_key = 0, model = 0, parts = 0;   // whether it is drawn (ShownOf); the last two are where the game keeps them
  uint32_t asked = 0, state = 0;                  // the state it was put on in, the one it is in
  bool keyed = false;
  uint64_t key_lo = 0;
  uint32_t key_hi = 0;
};

// The component list: count at +0x160, blocks of three entries from +0x168, an entry's definition at +0 and its record
// (which holds the piece's key once it is worn) at +8. False when any of it cannot be read.
bool ReadComponents(uint64_t meta, std::vector<Component>* out) {
  out->clear();
  uint32_t count = 0;
  if (!kinhook::memory::ReadSafe(meta + kCountOff, &count, sizeof count) || count > kMostComponents) return false;
  out->reserve(count);
  uint64_t block = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (i % 3 == 0 && !kinhook::memory::ReadSafe(meta + kBlocksOff + static_cast<uint64_t>(i / 3) * 8, &block, sizeof block)) {
      return false;
    }
    uint64_t entry[5] = {};   // the definition, the record, (which asset), the model, its parts
    if (!block || !kinhook::memory::ReadSafe(block + static_cast<uint64_t>(i % 3) * kEntrySize, entry, sizeof entry)) {
      return false;
    }
    uint8_t definition[kItemOff - kModelKeyOff + 8] = {};   // its model ... its item, its category
    if (!entry[0] || !kinhook::memory::ReadSafe(entry[0] + kModelKeyOff, definition, sizeof definition)) return false;
    uint32_t named[2] = {};
    std::memcpy(named, definition + (kItemOff - kModelKeyOff), sizeof named);
    Component component;
    component.definition = entry[0];
    std::memcpy(&component.model_key, definition, sizeof component.model_key);
    component.model = entry[3];
    component.parts = entry[4];
    component.item = named[0];
    component.category = named[1];
    // Its key, from its record once checked: its item first, the 0xFF that ends every key.
    uint8_t record[kRecordScan + 12];
    if (component.item && entry[1] && kinhook::memory::ReadSafe(entry[1], record, sizeof record)) {
      std::memcpy(&component.asked, record + 4, sizeof component.asked);
      std::memcpy(&component.state, record + 8, sizeof component.state);
      for (uint32_t at = 0; at <= kRecordScan; at += 4) {
        uint32_t item = 0;
        std::memcpy(&item, record + at, 4);
        if (item != component.item || record[at + 11] != 0xFF) continue;
        std::memcpy(&component.key_lo, record + at, 8);
        std::memcpy(&component.key_hi, record + at + 8, 4);
        component.keyed = true;
        break;
      }
    }
    out->push_back(component);
  }
  return true;
}

// What the ped (its CPed) wears, component by component.
bool LookOf(uint64_t object, std::vector<Component>* out, std::string* why) {
  out->clear();
  const uint64_t meta = MetaOf(object);
  if (!meta) {
    if (why) *why = g_faulted.load() ? "reading the ped faulted" : object ? "it has no MetaPed look" : "the game has no ped there";
    return false;
  }
  if (!ReadComponents(meta, out)) {
    out->clear();
    if (why) *why = "its component list could not be read";
    return false;
  }
  return true;
}

// What the game counts on the ped; 0 when it cannot be read or is no such number.
int AssetsOf(uint64_t object) {
  const uint64_t meta = MetaOf(object);
  uint32_t count = 0;
  if (!meta || !kinhook::memory::ReadSafe(meta + kAssetsOff, &count, sizeof count) || count > kAssetsPlausible) return 0;
  return static_cast<int>(count);
}

// What of a look that was just read is drawn, piece by piece.
std::vector<PieceShown> ShownOf(const std::vector<Component>& look) {
  std::vector<PieceShown> out;
  for (const Component& c : look) {
    uint64_t model = 0;
    uint32_t parts = 0;
    PieceShown part{c.item, c.asked, c.state, Drawn::Yes, IsCoveringCategory(c.category)};
    if (!c.model_key) part.drawn = Drawn::NoModelInState;
    else if (!c.model || !kinhook::memory::ReadSafe(c.model, &model, sizeof model) || !model) part.drawn = Drawn::ModelNotIn;
    else if (!c.parts || !kinhook::memory::ReadSafe(c.parts + kPartCountOff, &parts, sizeof parts) || !parts) part.drawn = Drawn::NoParts;
    AddPart(part, &out);
  }
  LeaveOutStraps(&out);
  return out;
}

// Whether the look changed: by category and definition, in any order (Kerosene's metaped::differs).
bool Differs(const std::vector<Component>& a, const std::vector<Component>& b) {
  if (a.size() != b.size()) return true;
  const auto pairs = [](const std::vector<Component>& look) {
    std::vector<std::pair<uint32_t, uint64_t>> out;
    out.reserve(look.size());
    for (const Component& c : look) out.emplace_back(c.category, c.definition);
    std::sort(out.begin(), out.end());
    return out;
  };
  return pairs(a) != pairs(b);
}

// The pieces of a look, one each (alt and proxy copies of a piece are components with the same item), without the strap of a gun
// or a bag on the back.
std::vector<Worn> PiecesOf(const std::vector<Component>& look) {
  std::vector<Worn> out;
  for (const Component& c : look) {
    Worn* piece = nullptr;
    for (Worn& w : out) {
      if (w.item == c.item) {
        piece = &w;
        break;
      }
    }
    if (!piece) {
      out.emplace_back();
      piece = &out.back();
      piece->item = c.item;
      piece->category = c.category;
    }
    if (!Has(piece->categories, c.category)) piece->categories.push_back(c.category);
    if (piece->state == piece->asked) {
      piece->asked = c.asked;
      piece->state = c.state;
    }
    if (!piece->keyed && c.keyed) {
      piece->keyed = true;
      piece->key_lo = c.key_lo;
      piece->key_hi = c.key_hi;
    }
  }
  LeaveOutStraps(&out);
  return out;
}

std::vector<uint32_t> CategoriesOfItem(const std::vector<Component>& look, uint32_t item) {
  std::vector<uint32_t> out;
  for (const Component& c : look) {
    if (c.item == item && !Has(out, c.category)) out.push_back(c.category);
  }
  return out;
}

bool IsHairPlace(uint32_t category) { return IsHairCategory(category) || In(kHairStrands, category); }
bool IsAccessory(uint32_t category) { return In(kAccessories, category); }

// The ped's slot in the game's pool of peds, as 0x0384FA70 works it out: the handle the build's completion finds it by.
bool PoolHandle(uint64_t object, uint32_t* handle) {
  uint64_t pool = 0, first = 0, flags = 0;
  uint32_t size = 0;
  if (!kinhook::memory::ReadSafe(g_base + kPedPoolRva, &pool, sizeof pool) || !pool ||
      !kinhook::memory::ReadSafe(pool, &first, sizeof first) || !kinhook::memory::ReadSafe(pool + 8, &size, sizeof size) ||
      !kinhook::memory::ReadSafe(pool + 0x28, &flags, sizeof flags)) {
    return false;
  }
  if (!first || !size || !flags || object < first) return false;
  const uint32_t index = static_cast<uint32_t>((object - first) / size) & 0x1FFFFu;
  uint32_t flag = 0;
  if (!kinhook::memory::ReadSafe(flags + static_cast<uint64_t>(index) * 4, &flag, sizeof flag)) return false;
  *handle = (flag & 0xFFFE0000u) | index;
  return true;
}

// ---- Kit pins ----

// A kit held in: asked for again every few seconds while a piece it was pinned for is on a ped this dressed.
struct Pin {
  uint64_t model = 0;
  double used = 0, next_ask = 0;
  std::vector<uint32_t> items;   // the pieces it was pinned for (the newest)
};
std::vector<Pin> g_pins;   // script thread only
double g_pin_check_at = 0;

// Look 0 of the model asked for, as a ped of it would (its key's +4 is the model's kit, so the game streams and
// registers the kit: Kerosene's gamePin). 1 asked, 0 no such model or look, -1 a fault.
int AskForKit(uint64_t model, std::string* why) {
  uint32_t number = 0;
  const int found = GuardedModel(model, &number);
  if (found < 0) return -1;
  if (!found) {
    if (why) *why = "that model is not in the game's list of models";
    return 0;
  }
  alignas(16) uint8_t key[16] = {};
  int got = -1;
  for (int i = 0; i < 3 && got < 0; ++i) got = GuardedLookKey(number, 0, key);
  uint32_t id = 0;
  if (got > 0) std::memcpy(&id, key, 4);
  if (!id) {
    if (why) *why = "that model has no look of its own";
    return 0;
  }
  const int taken = GuardedRequest(key);
  if (taken < 0) return -1;
  if (!taken) {
    if (why) *why = "the game would not load its look";
    return 0;
  }
  return 1;
}

void KeepPin(uint64_t model, uint32_t item, double now) {
  for (Pin& pin : g_pins) {
    if (pin.model != model) continue;
    pin.used = now;
    if (!Has(pin.items, item)) pin.items.push_back(item);
    if (pin.items.size() > kPinItems) pin.items.erase(pin.items.begin());
    return;
  }
  if (g_pins.size() >= kPinMost) {
    g_pins.erase(std::min_element(g_pins.begin(), g_pins.end(), [](const Pin& a, const Pin& b) { return a.used < b.used; }));
  }
  Pin pin;
  pin.model = model;
  pin.used = now;
  pin.next_ask = now + kPinKeep;
  pin.items.push_back(item);
  g_pins.push_back(pin);
  g_pin_count.store(static_cast<int>(g_pins.size()));
}

// A piece the game knows already: because a pinned kit defines it, and that pin is kept for it too, or because its kit
// came in some other way (Bring), and nothing holds that yet.
void NotePinned(const std::vector<uint64_t>& models, uint32_t item, double now) {
  for (uint64_t model : models) {
    for (const Pin& pin : g_pins) {
      if (pin.model == model) return KeepPin(model, item, now);
    }
  }
  if (!models.empty()) KeepPin(models.front(), item, now);
}

// The models whose kit makes the item known, as the ask lists them for that item (the piece's own or one of its
// alts: each has kits of its own, Kerosene's kitPins); none when it lists no kit for it.
const std::vector<uint64_t>& PinsOf(const PieceAsk& ask, uint32_t item) {
  static const std::vector<uint64_t> none;
  for (const auto& listed : ask.pins) {
    if (listed.first == item) return listed.second;
  }
  return none;
}

// ---- Jobs ----

using PedKey = std::pair<uint64_t, uint64_t>;
PedKey KeyOf(const natives::Entity& ped) { return {ped.a, ped.b}; }

enum class Kind : uint8_t { Wear, Remove, Bake };
enum class Stage : uint8_t {
  Begin,
  Kits,          // Wear: the kits that make its NPC gear known brought in
  Load,          // Wear: its keys' files asked for until they are in
  Try,           // Wear: the next key that is in
  Put,           // Wear: the wear native, after the categories it takes the place of came off
  Settle,        // Wear: the look watched
  Replace,       // Wear: the pieces it took the place of taken off
  Resettle,      // Wear: the look watched again
  Off,           // Remove: the look watched after the item came off
  OffByCategory, // Remove: after its categories came off
  QuietBefore,   // Bake: the last change landed
  Landing,       // Bake: the look built again lands
  QuietAfter,    // Bake: and is still
};

// One key a piece may go on by: its own item's, or another item's that holds the same look.
struct Try {
  ItemKey key;
  int mode = 2;          // 2 waited for, 1 asked for once (it did not load earlier this session), 0 out
  bool loaded = false;   // its files are in (this round of loading)
  bool refused = false;  // the game turned its ask away, or its kit did not come in
  bool ever_in = false;
  bool no_kit = false;
  bool kit_late = false;  // its kit is listed but did not come in in time (it may later): not one the game has none of
};

struct Watch {
  std::vector<Component> from, last;
  bool changed = false;
  int still = 0, polls = 0;
  double began = 0;      // when the watch began
  double moved = 0;      // when the look was last seen to change (began until it does)
  int changes = 0;       // reads that differed from the one before
};

struct Job {
  Kind kind = Kind::Wear;
  natives::Entity ped;
  uint64_t model_record = 0;   // its model's record when it was asked: the same ped at every step
  uint64_t object = 0;         // its CPed, found again at each step
  Stage stage = Stage::Begin;
  double began = 0;
  double next = 0;             // not before then
  int frames = 0;              // frames to let pass first
  Watch watch;
  std::vector<Component> before;
  std::vector<Component> at_first;   // Wear: the look before anything came off for it
  JobNow result;
  // Wear
  PieceAsk ask;
  int gender = -1;
  std::vector<Try> tries;
  size_t at = 0;               // the try (or kit) being seen to
  size_t key = 0;              // the try being worn
  int remembered = 0;          // tries that did not load earlier this session
  double started = 0;          // when loading began (kits not counted: kit_seconds)
  bool pinning = false;
  size_t pin = 0;              // the try's item's model being asked
  double kit_began = 0, model_began = 0, next_pin = 0, kit_seconds = 0;
  int pin_asks = 0;
  uint64_t pin_asked = 0;      // the model last asked for the try's item's kit (0: none yet)
  std::vector<uint64_t> pins_failed;   // the try's item's models that did not bring its kit in
  std::string kit_note;
  std::vector<uint32_t> other_pack;    // the asked item worn in another pack: off before it goes on
  bool other_off = false;
  double load_began = 0, limit = 0, total_limit = 0, next_ask = 0, first_in = -1;
  bool first = true, timed_out = false;
  int asks = 0;
  bool off_done = false, any_loaded = false, any_taken = false, shows = false;
  size_t tried = 0;
  std::vector<uint32_t> off, into, replaced;
  std::vector<uint32_t> displaced;   // what the game itself took off as it went on (counted with replaced)
  // Remove
  uint32_t item = 0;
  std::vector<uint32_t> categories;
  bool by_category = false;
  // Bake
  std::vector<uint32_t> pieces_before;
  double bake_began = 0;
  bool landed = false;
  // Batching: non-zero when consecutive compatible Wear jobs for the same ped share loading/settle/replace passes.
  uint64_t batch_id = 0;
};

std::vector<Job> g_jobs;   // script thread only
uint64_t g_batch_ids = 0;  // script thread only
// The peds this dressed, and the pieces it put on them: a kit pin is kept while one of its pieces is on one.
struct Dressed {
  natives::Entity ped;
  std::vector<uint32_t> added;
  ShownPieces shown;   // which of its pieces were drawn as its last job ended
};
std::map<PedKey, Dressed> g_dressed;   // script thread only
// Per session (Kerosene's wardrobe.cpp): the other item a piece showed by, keys that did not load, kits that did not
// come in.
std::map<std::pair<uint32_t, uint32_t>, uint32_t> g_kit_worked;              // (item, pack) -> the item that showed
std::set<std::pair<uint64_t, uint32_t>> g_never_loaded;                      // keys
// A kit that did not come in: when, why, and whether its time ran out (late: it may come in when asked again) rather
// than no kit being listed for the item at all.
struct KitMiss {
  double when = 0;
  std::string why;
  bool late = false;
};
std::map<std::pair<uint32_t, int>, KitMiss> g_kit_failed;                    // (item, gender)

// Pieces brought in before they are put on (Bring).
struct Coming {
  PieceAsk ask;
  int gender = 0;
  double until = 0, next = 0;
};
std::vector<Coming> g_coming;      // script thread only

std::map<PedKey, JobNow> g_now;    // under g_mutex
std::vector<PedKey> g_forgotten;   // under g_mutex: taken by the script thread
uint64_t g_serial = 0;             // under g_mutex

const char* NameOf(Kind kind) {
  switch (kind) {
    case Kind::Wear: return "wear";
    case Kind::Remove: return "remove";
    case Kind::Bake: return "bake";
  }
  return "job";
}

bool Failed(Job& job, const std::string& note) {
  // A failed swap may have already taken the old clothing off the actor.
  if (job.kind == Kind::Wear && !job.off.empty()) job.result.replaced = job.off;
  job.result.ok = false;
  job.result.note = note;
  return true;
}

// A guarded call faulted: the wardrobe is off for the rest of the session, and every job ends.
bool Faulted(Job& job, const char* what) {
  g_faulted.store(true);
  if (!g_fault_said.exchange(true)) {
    log::Line("wardrobe: %s faulted: the wardrobe is off until the plugin is loaded again", what);
  }
  return Failed(job, kFaultNote);
}

// Before anything comes off for it: the game takes nothing more onto a ped that counts this many.
bool TooMany(Job& job) {
  job.result.assets_before = job.result.assets = AssetsOf(job.object);
  return job.result.assets >= kMostAssets;
}
bool FinishFull(Job& job) {
  job.result.full = true;
  return Failed(job, TooManyPieces(job.result.assets));
}

double LoadingFor(const Job& job, double now) { return now - job.started - job.kit_seconds; }

uint64_t SameObject(const Job& job) {
  if (!game::Exists(job.ped)) return 0;
  const uint64_t object = GuardedResolve(job.ped.a, job.ped.b);
  return object && ModelRecordOf(object) == job.model_record ? object : 0;
}

void BeginWatch(Job& job, const std::vector<Component>& from, double now) {
  job.watch.from = from;
  job.watch.last = from;
  job.watch.changed = false;
  job.watch.still = 0;
  job.watch.polls = 0;
  job.watch.began = job.watch.moved = now;
  job.watch.changes = 0;
  job.next = now + kWatchEvery;
}

void SayWatched(const Job& job, const char* what, double now) {
  const Watch& watch = job.watch;
  log::Line("wardrobe: %s on ped %llX: the look changed %d time(s), the last %.2f s in; over after %.2f s (%d reads)", what,
            static_cast<unsigned long long>(job.ped.b), watch.changes, watch.moved - watch.began, now - watch.began, watch.polls);
}

// Kerosene's settle, by the clock: the look read until it has changed and then stood still for kSettleStillFor, 3 s at
// most. True when it is over (watch.changed says whether it changed; watch.last is the look last read).
bool Settled(Job& job, double now) {
  Watch& watch = job.watch;
  std::vector<Component> look;
  if (!LookOf(job.object, &look, nullptr)) return true;
  if (Differs(watch.from, look)) watch.changed = true;
  if (Differs(watch.last, look)) {
    watch.moved = now;
    watch.still = 0;
    ++watch.changes;
  } else {
    ++watch.still;
  }
  watch.last = look;
  ++watch.polls;
  if ((watch.changed && watch.still >= kSettleStillReads && now - watch.moved >= kSettleStillFor) || now - watch.began >= kSettleLongest) {
    SayWatched(job, "settle", now);
    return true;
  }
  job.next = now + kWatchEvery;
  return false;
}

// A look that has landed: the same for four looks 0.15 s apart, 3 s at most. False at once when it cannot be read.
bool BeginQuiet(Job& job, double now) {
  job.watch.still = 0;
  job.watch.polls = 0;
  job.watch.began = job.watch.moved = now;
  job.watch.changes = 0;
  if (!LookOf(job.object, &job.watch.last, nullptr)) return false;
  job.next = now + kWatchEvery;
  return true;
}
bool Quiet(Job& job, double now) {
  Watch& watch = job.watch;
  std::vector<Component> look;
  if (!LookOf(job.object, &look, nullptr)) return true;
  if (Differs(watch.last, look)) {
    watch.moved = now;
    ++watch.changes;
  }
  watch.last = look;
  ++watch.polls;
  if (now - watch.moved >= kQuietStillFor || now - watch.began >= kQuietLongest) {
    SayWatched(job, "quiet", now);
    return true;
  }
  job.next = now + kWatchEvery;
  return false;
}

// Which of the pieces in the look just read are drawn: said in the log are those that went into another state since they were
// looked at last, or that are drawn no more or again. `when`: "after the bake".
constexpr char kSinceLastJob[] = "since its last job";
void SeeShown(Dressed* dressed, const std::vector<Component>& look, const std::string& when) {
  std::vector<std::string> said;
  for (const ShownPieces::Change& change : dressed->shown.See(ShownOf(look))) said.push_back(ChangeSaid(change));
  for (const std::string& line : InLines(said)) {
    log::Line("wardrobe: ped %llX %s: %s", static_cast<unsigned long long>(dressed->ped.b), when.c_str(), line.c_str());
  }
}

// ... of a job's ped, as the job begins and as it ends.
void SeeShown(const Job& job, const std::string& when) {
  std::vector<Component> look;
  if (g_faulted.load() || !job.object || !LookOf(job.object, &look, nullptr)) return;
  Dressed& dressed = g_dressed[KeyOf(job.ped)];
  dressed.ped = job.ped;
  SeeShown(&dressed, look, when);
}

// ---- Wear: Kerosene's wearOnPed, a frame at a time ----

bool StartLoad(Job& job, double now);
bool TryNext(Job& job, double now);

bool BeginWear(Job& job, double now) {
  if (game::Down(job.ped)) return Failed(job, "The ped is dead.");
  job.gender = GenderOf(job.object);
  if (job.gender < 0) return Failed(job, "Its body could not be read.");
  const DressPiece& piece = job.ask.piece;
  // The key for this body: a catalog piece's is the game's; NPC gear's is made the way the game makes one, as the key
  // builder only knows the gear while a kit that defines it is in.
  ItemKey key;
  if (job.ask.catalog) {
    const int built = BuildKey(piece.item, job.gender, piece.pack == kDefaultPack ? 0 : piece.pack, &key);
    if (built < 0) return Faulted(job, "the item key");
    if (built == 0) {
      job.result.never = true;
      log::Line("wardrobe: %08X on ped %llX: no key for gender %d", piece.item, static_cast<unsigned long long>(job.ped.b),
                job.gender);
      return Failed(job, "The game has no such piece for this body.");
    }
  } else {
    key.lo = piece.item | (static_cast<uint64_t>(piece.pack ? piece.pack : kDefaultPack) << 32);
    key.hi = static_cast<uint32_t>((job.gender << 4) | 1) | kHandKeyTail;
  }
  // The items it may go on by: its own and the others that hold its look (Kerosene 0.12.0: a tag variant with no
  // record of its own never loads, and a family's top item loads and shows nothing), the one that showed last time
  // first. A story or kit-table piece tries its alts (the record holders) before its own item, which has no record
  // to load by; an NPC kit piece its own item first (Kerosene's wearOnPed).
  std::vector<uint32_t> items;
  if (!job.ask.alts_first) items.push_back(piece.item);
  for (uint32_t alt : job.ask.alts) {
    if (alt && !Has(items, alt)) items.push_back(alt);
  }
  if (!Has(items, piece.item)) items.push_back(piece.item);
  const auto worked = g_kit_worked.find(std::make_pair(piece.item, piece.pack));
  if (worked != g_kit_worked.end() && Has(items, worked->second)) {
    items.erase(std::remove(items.begin(), items.end(), worked->second), items.end());
    items.insert(items.begin(), worked->second);
  }
  for (uint32_t item : items) {
    Try attempt;
    if (item == piece.item) {
      attempt.key = key;
    } else if (job.ask.catalog) {
      const int built = BuildKey(item, job.gender, PackOf(key) == kDefaultPack ? 0 : PackOf(key), &attempt.key);
      if (built < 0) return Faulted(job, "the item key");
      if (built == 0) continue;
    } else {
      attempt.key.lo = item | (key.lo & 0xFFFFFFFF00000000ull);
      attempt.key.hi = key.hi;
    }
    attempt.key.hi = AllLods(attempt.key.hi);
    if (!job.ask.catalog && !job.ask.afresh && g_never_loaded.count(std::make_pair(attempt.key.lo, attempt.key.hi))) {
      attempt.mode = 1;
      ++job.remembered;
    }
    job.tries.push_back(attempt);
  }
  // Already on: wearing it again changes nothing, which read as a piece that shows nothing. A component whose record
  // carries its key says its pack too: the same item in another pack (another colour or style of the garment) is not
  // the piece asked for, so it comes off before that one goes on (TryNext). One with no key read is taken as the
  // piece, as before.
  std::vector<Component> look;
  if (LookOf(job.object, &look, nullptr)) {
    job.at_first = look;
    for (const Try& attempt : job.tries) {
      const uint32_t item = ItemOf(attempt.key);
      bool on = false, keyed = false, same_pack = false;
      uint32_t worn_pack = 0;
      for (const Component& c : look) {
        if (c.item != item) continue;
        on = true;
        if (!c.keyed) continue;
        keyed = true;
        worn_pack = static_cast<uint32_t>(c.key_lo >> 32);
        same_pack = same_pack || worn_pack == PackOf(attempt.key);
      }
      if (!on) continue;
      if (keyed && !same_pack) {
        if (!Has(job.other_pack, item)) job.other_pack.push_back(item);
        log::Line("wardrobe: %08X on ped %llX: item %08X is worn in pack %08X: it comes off for pack %08X", piece.item,
                  static_cast<unsigned long long>(job.ped.b), item, worn_pack, PackOf(attempt.key));
        continue;
      }
      if (job.ask.again) break;
      job.result.ok = true;
      job.result.worn = DressPiece{item, piece.pack};
      job.result.into = CategoriesOfItem(look, item);
      job.result.note = "It was on already.";
      log::Line("wardrobe: %08X on ped %llX: already on (item %08X)", piece.item, static_cast<unsigned long long>(job.ped.b),
                item);
      return true;
    }
  }
  if (TooMany(job)) return FinishFull(job);
  job.started = now;
  job.total_limit = job.tries.size() > 1 ? kLoadWaitAll : kLoadWait;
  job.at = 0;
  if (job.ask.catalog) return StartLoad(job, now);
  job.stage = Stage::Kits;
  return false;
}

// `late`: the try's kit is listed and its time ran out (it may come in when asked again), not that none is listed.
void KitFailed(Job& job, Try& attempt, bool late, double now) {
  attempt.mode = 0;
  attempt.refused = attempt.no_kit = true;
  attempt.kit_late = late;
  const std::pair<uint32_t, int> id{ItemOf(attempt.key), static_cast<int>((attempt.key.hi & 0xFFu) >> 4)};
  for (auto failed = g_kit_failed.begin(); failed != g_kit_failed.end();) {
    failed = now - failed->second.when >= kKitRetry ? g_kit_failed.erase(failed) : std::next(failed);
  }
  KitMiss& miss = g_kit_failed[id];
  miss.when = now;
  miss.why = job.kit_note;
  miss.late = late;
}

// Whether the game knows the try's item for the body now; when it does, the kit last asked for (the one that brought
// it in) is pinned for it. 1 known, 0 not yet, -1 a fault.
int KitIn(Job& job, uint32_t item, int gender, double now) {
  const int fits = ItemFits(item, gender);
  if (fits == 1 && job.pin_asked) {
    KeepPin(job.pin_asked, item, now);
    log::Line("wardrobe: kit for %08X: brought in by model %016llX's kit, %.1f s after its first kit was asked for", item,
              static_cast<unsigned long long>(job.pin_asked), now - job.kit_began);
  }
  return fits;
}

// The kit of each try that the game does not know for this body, brought in by asking for look 0 of a ped model whose
// kit defines that try's item (its own models, as Kerosene's ensureKit asks per key: an alt's kits are often not the
// piece's): every second, up to 8 s a model and 12 s an item. The time it takes is not counted in the loading's.
bool Kits(Job& job, double now) {
  while (job.at < job.tries.size()) {
    Try& attempt = job.tries[job.at];
    const uint32_t item = ItemOf(attempt.key);
    const int gender = static_cast<int>((attempt.key.hi & 0xFFu) >> 4);
    const std::vector<uint64_t>& pins = PinsOf(job.ask, item);
    if (!job.pinning) {
      if (!attempt.mode) {
        ++job.at;
        continue;
      }
      const int in = Resident(attempt.key);
      if (in < 0) return Faulted(job, "the loader");
      const int fits = in == 1 ? 1 : ItemFits(item, gender);
      if (fits < 0) return Faulted(job, "the item key");
      if (fits == 1) {
        NotePinned(pins, item, now);
        g_kit_failed.erase(std::make_pair(item, gender));
        ++job.at;
        continue;
      }
      const auto failed = g_kit_failed.find(std::make_pair(item, gender));
      if (!job.ask.afresh && failed != g_kit_failed.end() && now - failed->second.when < kKitRetry) {
        job.kit_note = failed->second.why;
        attempt.mode = 0;
        attempt.refused = attempt.no_kit = true;
        attempt.kit_late = failed->second.late;
        ++job.at;
        continue;
      }
      if (pins.empty()) {
        job.kit_note = "no NPC kit the game has defines it for this body";
        log::Line("wardrobe: kit for %08X: the game does not know it for gender %d and no kit to bring in is listed", item,
                  gender);
        KitFailed(job, attempt, false, now);
        ++job.at;
        continue;
      }
      // A model that did not bring one item's kit in may still define another's: each try asks its own models afresh.
      job.pinning = true;
      job.pin = 0;
      job.kit_began = job.model_began = now;
      job.next_pin = 0;
      job.pin_asks = 0;
      job.pin_asked = 0;
      job.pins_failed.clear();
    }
    bool known = false;
    while (job.pin < pins.size()) {
      // Looked at before any window is: the script thread may have stood (a notice, a far trip) while the kit came in,
      // and an answer that comes late is still an answer.
      if (job.pin_asked) {
        const int fits = KitIn(job, item, gender, now);
        if (fits < 0) return Faulted(job, "the item key");
        if (fits == 1) {
          known = true;
          break;
        }
      }
      if (now - job.kit_began >= kPinTotal) break;
      const uint64_t model = pins[job.pin];
      const bool tried_here = std::find(job.pins_failed.begin(), job.pins_failed.end(), model) != job.pins_failed.end();
      if (tried_here || now - job.model_began >= kPinWait) {
        if (!tried_here) {
          log::Line("wardrobe: kit for %08X: model %016llX's kit did not bring it in (%d asks, %.1f s)", item,
                    static_cast<unsigned long long>(model), job.pin_asks, now - job.model_began);
          job.pins_failed.push_back(model);
        }
        ++job.pin;
        job.model_began = now;
        job.next_pin = 0;
        job.pin_asks = 0;
        continue;
      }
      if (now >= job.next_pin) {
        std::string why;
        const int asked = AskForKit(model, &why);
        if (asked < 0) return Faulted(job, "the kit's ask");
        if (asked == 0) {
          log::Line("wardrobe: kit for %08X: model %016llX: %s", item, static_cast<unsigned long long>(model), why.c_str());
          job.pins_failed.push_back(model);
          continue;
        }
        ++job.pin_asks;
        job.pin_asked = model;
        job.next_pin = now + kPinAskEvery;
      }
      const int fits = ItemFits(item, gender);
      if (fits < 0) return Faulted(job, "the item key");
      if (fits == 1) {
        KeepPin(model, item, now);
        log::Line("wardrobe: kit for %08X: brought in by model %016llX's kit in %.1f s (%d asks)", item,
                  static_cast<unsigned long long>(model), now - job.model_began, job.pin_asks);
        known = true;
        break;
      }
      job.next = now + kPinPoll;
      return false;
    }
    // Once more before it is given up, for the same reason: the windows may have run out while the scripts stood.
    if (!known && job.pin_asked) {
      const int fits = KitIn(job, item, gender, now);
      if (fits < 0) return Faulted(job, "the item key");
      known = fits == 1;
    }
    job.kit_seconds += now - job.kit_began;
    job.pinning = false;
    if (known) {
      g_kit_failed.erase(std::make_pair(item, gender));
    } else {
      // Late when a model was asked for and its time ran out; when none of them could even be asked (not in the
      // game's list of models, no look of its own) it is not coming later either.
      job.kit_note = "the NPC kit it comes from did not load";
      KitFailed(job, attempt, job.pin_asked != 0, now);
    }
    ++job.at;
  }
  return StartLoad(job, now);
}

// One round of loading (Kerosene's loadBest): every key still in the running asked for together, best first.
bool StartLoad(Job& job, double now) {
  job.stage = Stage::Load;
  job.load_began = now;
  job.next_ask = 0;
  job.first_in = -1;
  job.first = true;
  job.timed_out = false;
  for (Try& attempt : job.tries) attempt.loaded = false;
  job.limit = std::max(0.1, job.total_limit - LoadingFor(job, now));
  job.next = 0;
  return false;
}

// Over as soon as the best key that can still come is in, 1.5 s after any key is in, when the game refused them all,
// or when the time is up.
bool Load(Job& job, double now) {
  for (Try& attempt : job.tries) {
    if (!attempt.mode || attempt.loaded || attempt.refused) continue;
    const int in = Resident(attempt.key);
    if (in < 0) return Faulted(job, "the loader");
    if (in == 1) attempt.loaded = true;
  }
  size_t best = job.tries.size();
  bool any = false, waiting = false;
  for (size_t i = 0; i < job.tries.size(); ++i) {
    const Try& attempt = job.tries[i];
    if (!attempt.mode || attempt.refused || (!attempt.loaded && attempt.mode == 1 && !job.first)) continue;
    any = any || attempt.loaded;
    if (best == job.tries.size()) best = i;
    waiting = waiting || (!attempt.loaded && attempt.mode == 2);
  }
  if (any && job.first_in < 0) job.first_in = now;
  bool over = false;
  if (best < job.tries.size() && job.tries[best].loaded) {
    over = true;
  } else if (!job.first && !waiting) {
    over = true;
  } else if (any && now - job.first_in >= kLoadGrace) {
    over = true;
  } else if (now - job.load_began >= job.limit) {
    job.timed_out = true;
    over = true;
  }
  if (over) {
    job.stage = Stage::Try;
    job.at = 0;
    if (job.batch_id != 0) return false;   // wait at the batch barrier before modifying the ped
    return TryNext(job, now);
  }
  if (now >= job.next_ask) {
    for (Try& attempt : job.tries) {
      if (!attempt.mode || attempt.loaded || attempt.refused || (attempt.mode != 2 && !job.first)) continue;
      const int taken = Request(attempt.key);
      if (taken < 0) return Faulted(job, "the loader");
      if (!taken) attempt.refused = true;
    }
    ++job.asks;
    job.next_ask = now + kAskEvery;
  }
  job.first = false;
  job.next = now + kResidentEvery;
  return false;
}

// The categories the piece takes the place of on this ped, as Kerosene's coveredBy: hair for a hairstyle,
// accessories always, covering clothes only over a body; never the body. None for a piece that stacks (a ring, a
// chain, a tattoo): it goes on beside the others in its category.
std::vector<uint32_t> CoveredOnPed(const Job& job, const std::vector<Component>& look) {
  if (job.ask.stacks) return {};
  std::vector<uint32_t> on, off;
  for (const Component& c : look) on.push_back(c.category);
  const bool body = job.ask.body || HasBodyLayers(on);
  for (uint32_t category : job.ask.covers) {
    if (!Has(on, category) || Has(off, category)) continue;
    const bool hair = IsHairPlace(category);
    if (!hair && IsBodyCategory(category)) continue;
    if (hair || IsAccessory(category) || (body && IsCoveringCategory(category))) off.push_back(category);
  }
  return off;
}

void NoteLoads(Job& job, double now) {
  if (job.ask.catalog) return;
  const bool late = LoadingFor(job, now) >= job.total_limit;
  for (const Try& attempt : job.tries) {
    const std::pair<uint64_t, uint32_t> id{attempt.key.lo, attempt.key.hi};
    if (attempt.ever_in) {
      g_never_loaded.erase(id);
    } else if (!attempt.no_kit && (attempt.mode == 1 || job.timed_out || late)) {
      g_never_loaded.insert(id);
    }
  }
}

bool FinishUnworn(Job& job, double now) {
  NoteLoads(job, now);
  job.result.worn = job.ask.piece;
  const unsigned long long ped = job.ped.b;
  if (!job.any_loaded) {
    std::string keys;
    for (const Try& attempt : job.tries) {
      if (attempt.ever_in) continue;
      char one[24];
      std::snprintf(one, sizeof one, "%s%016llX", keys.empty() ? "" : " ", static_cast<unsigned long long>(attempt.key.lo));
      keys += one;
    }
    log::Line("wardrobe: %08X on ped %llX: not loaded after %.1f s (%d requests; %zu keys: %s)%s%s", job.ask.piece.item, ped,
              now - job.started, job.asks, job.tries.size(), keys.c_str(), job.kit_note.empty() ? "" : ": ",
              job.kit_note.c_str());
    // Out for good only when the game turned every key's ask away or has no kit listed for its item. A key that was
    // waited for (now or earlier this session) and did not come, or a kit whose time ran out, may come when asked
    // again later: the world streaming, the ped far from the camera.
    bool for_good = true;
    for (const Try& attempt : job.tries) for_good = for_good && attempt.refused && !attempt.kit_late;
    job.result.never = for_good;
    job.result.unloaded = !for_good;
    if (!job.kit_note.empty()) return Failed(job, "The game did not load it (" + job.kit_note + ").");
    if (job.remembered > 0 && job.remembered == static_cast<int>(job.tries.size())) {
      return Failed(job, "The game did not load it earlier, so it is not waited for again.");
    }
    return Failed(job, "The game did not load it.");
  }
  if (!job.any_taken) {
    log::Line("wardrobe: %08X on ped %llX: the game would not put any of its %zu loaded keys on", job.ask.piece.item, ped,
              job.tried);
    // The look may have grown while its files came in.
    if (TooMany(job)) return FinishFull(job);
    return Failed(job, "The game would not put it on.");
  }
  log::Line("wardrobe: %08X on ped %llX: none of its %zu loaded items changed anything on screen", job.ask.piece.item, ped,
            job.tried);
  job.result.never = true;
  return Failed(job, "It was put on, but nothing changed on screen (it may not fit this body).");
}

// Every loaded key tried and none worn: another round of loading while keys are still worth waiting for.
bool AfterTries(Job& job, double now) {
  if (!job.ask.catalog && !job.timed_out) {
    bool wait_more = false;
    for (const Try& attempt : job.tries) wait_more = wait_more || attempt.mode == 2;
    if (wait_more && LoadingFor(job, now) < job.total_limit) return StartLoad(job, now);
  }
  return FinishUnworn(job, now);
}

bool TryNext(Job& job, double now) {
  while (job.at < job.tries.size()) {
    Try& attempt = job.tries[job.at];
    if (!attempt.loaded || !attempt.mode) {
      ++job.at;
      continue;
    }
    // Once, before anything else comes off and only now that a key is in (so a piece that never loads leaves the old
    // one on): the asked item worn in another pack (BeginWear) comes off by its item, and the game is given three
    // frames for it before the categories are read. This try is seen to again after them.
    if (!job.other_off && !job.other_pack.empty()) {
      job.other_off = true;
      uint32_t ecs = 0;
      if (kinhook::memory::ReadSafe(job.object + kEcsOff, &ecs, sizeof ecs) && ecs) {
        for (uint32_t item : job.other_pack) {
          if (!GuardedRemoveItem(ecs, item)) return Faulted(job, "the piece removal");
        }
        job.frames = kAfterRemoval;
        job.next = 0;
        return false;
      }
    }
    attempt.mode = 0;   // tried
    attempt.ever_in = true;
    job.any_loaded = true;
    ++job.tried;
    job.key = job.at;
    job.stage = Stage::Put;
    // Once: the categories it takes the place of come off, and the game is given three frames for it.
    if (!job.off_done) {
      job.off_done = true;
      std::vector<Component> look;
      if (LookOf(job.object, &look, nullptr)) job.off = CoveredOnPed(job, look);
      if (!job.off.empty()) {
        if (!GuardedRemove(job.object, job.off.data(), static_cast<uint32_t>(job.off.size()))) {
          return Faulted(job, "the category removal");
        }
        job.frames = kAfterRemoval;
      }
    }
    job.next = 0;
    return false;
  }
  return AfterTries(job, now);
}

bool Put(Job& job, double now) {
  const Try& attempt = job.tries[job.key];
  LookOf(job.object, &job.before, nullptr);
  const natives::Result taken =
      natives::Call(kWearNative, natives::Args().E(job.ped).U(attempt.key.lo).U(attempt.key.hi).B(true));
  if (!taken.ok) return Faulted(job, "the wear native");
  if (!taken.Bool()) {
    log::Line("wardrobe: %08X on ped %llX: the game refused it (key %016llX %08X, gender %d, %d assets on)", job.ask.piece.item,
              static_cast<unsigned long long>(job.ped.b), static_cast<unsigned long long>(attempt.key.lo), attempt.key.hi,
              job.gender, AssetsOf(job.object));
    ++job.at;
    job.stage = Stage::Try;
    job.next = 0;
    return false;
  }
  job.any_taken = true;
  BeginWatch(job, job.before, now);
  job.stage = Stage::Settle;
  return false;
}

bool FinishWorn(Job& job, double now);

// What it takes the place of, now that it is on: the other pieces in the categories it went into (a new hair colour
// the old one, a hat the hat, a bag the bag; Kerosene: without this colours and accessories piled up and the first
// kept showing). Covering clothes only come off a ped with a body under them; the body never.
bool Replace(Job& job, double now) {
  const uint32_t worn_item = ItemOf(job.tries[job.key].key);
  std::vector<Component> look;
  if (LookOf(job.object, &look, nullptr)) {
    std::vector<uint32_t> on;
    for (const Component& c : look) {
      on.push_back(c.category);
      if (c.item == worn_item && !Has(job.into, c.category)) job.into.push_back(c.category);
    }
    const bool body = job.ask.body || HasBodyLayers(on);
    // The game's own wear can put it in another piece's place: a vest went into the hoodie's category and the hoodie
    // was gone from the look, which kept its 21 components. That piece went for this one as much as those below.
    for (const Component& b : job.before) {
      if (!b.item || b.item == worn_item || In(kBodyItems, b.item) || IsBodyCategory(b.category)) continue;
      const bool still = std::any_of(look.begin(), look.end(), [&](const Component& c) { return c.item == b.item; });
      if (!still && !Has(job.displaced, b.item)) job.displaced.push_back(b.item);
    }
    // A piece that stacks goes on beside the others in its categories: none of them is taken off for it (what the
    // game itself took off is still counted, above). One the wardrobe does not know may be hair: nobody wears two.
    for (const Component& c : look) {
      if (job.ask.stacks && !(job.ask.raw && IsHairPlace(c.category))) continue;
      if (!c.item || c.item == worn_item || In(kBodyItems, c.item) || IsBodyCategory(c.category)) continue;
      if (!Has(job.into, c.category) || (IsCoveringCategory(c.category) && !body)) continue;
      if (!Has(job.replaced, c.item)) job.replaced.push_back(c.item);
    }
    if (!job.replaced.empty()) {
      uint32_t ecs = 0;
      if (!kinhook::memory::ReadSafe(job.object + kEcsOff, &ecs, sizeof ecs) || !ecs) {
        job.replaced.clear();   // nothing was taken off
        return FinishWorn(job, now);
      }
      for (uint32_t item : job.replaced) {
        if (!GuardedRemoveItem(ecs, item)) return Faulted(job, "the piece removal");
      }
      const std::vector<Component> worn_look = job.watch.last;   // the look with the piece on, before these came off
      BeginWatch(job, worn_look, now);
      job.stage = Stage::Resettle;
      return false;
    }
  }
  return FinishWorn(job, now);
}

bool FinishWorn(Job& job, double now) {
  NoteLoads(job, now);
  const ItemKey& key = job.tries[job.key].key;
  const uint32_t worn_item = ItemOf(key);
  const DressPiece& piece = job.ask.piece;
  if (!job.ask.catalog && job.shows) {
    if (worn_item != piece.item) {
      g_kit_worked[std::make_pair(piece.item, piece.pack)] = worn_item;
    } else {
      g_kit_worked.erase(std::make_pair(piece.item, piece.pack));
    }
  }
  job.result.assets = AssetsOf(job.object);
  log::Line("wardrobe: %08X on ped %llX: key %016llX %08X gender %d, loaded in %.2f s (%d requests), took off [%s], went into "
            "[%s], replaced [%s], displaced [%s], look %zu -> %zu components, %d -> %d assets, %s",
            piece.item, static_cast<unsigned long long>(job.ped.b), static_cast<unsigned long long>(key.lo), key.hi,
            job.gender, LoadingFor(job, now), job.asks, Hexes(job.off).c_str(), Hexes(job.into).c_str(),
            Hexes(job.replaced).c_str(), Hexes(job.displaced).c_str(), job.before.size(), job.watch.last.size(),
            job.result.assets_before, job.result.assets, job.shows ? "changed" : "UNCHANGED");
  for (uint32_t item : job.displaced) {
    if (!Has(job.replaced, item)) job.replaced.push_back(item);
  }
  // The asked item that was worn in another pack came off for this one, but it is the piece the director asked for,
  // not one this took the place of.
  for (uint32_t item : job.other_pack) {
    job.replaced.erase(std::remove(job.replaced.begin(), job.replaced.end(), item), job.replaced.end());
  }
  job.result.into = job.into;
  job.result.replaced = job.replaced;
  const std::vector<Worn> now_on = PiecesOf(job.watch.last);
  for (const Worn& was : PiecesOf(job.at_first)) {
    if (!was.item || In(kBodyItems, was.item) ||
        std::all_of(was.categories.begin(), was.categories.end(), [](uint32_t c) { return IsBodyCategory(c); })) {
      continue;
    }
    const uint32_t pack = was.keyed ? static_cast<uint32_t>(was.key_lo >> 32) : kDefaultPack;
    const bool still = std::any_of(now_on.begin(), now_on.end(), [&](const Worn& on) {
      return on.item == was.item && (!was.keyed || !on.keyed || static_cast<uint32_t>(on.key_lo >> 32) == pack);
    });
    if (!still) job.result.gone.push_back(DressPiece{was.item, pack});
  }
  // What this ped wears of this wardrobe's doing, for the kit pins.
  Dressed& dressed = g_dressed[KeyOf(job.ped)];
  dressed.ped = job.ped;
  for (const std::vector<uint32_t>* gone : {&job.replaced, &job.other_pack}) {
    for (uint32_t item : *gone) {
      dressed.added.erase(std::remove(dressed.added.begin(), dressed.added.end(), item), dressed.added.end());
    }
  }
  if (!job.shows) {
    job.result.never = true;
    return Failed(job, "It was put on, but nothing changed on screen (it may not fit this body).");
  }
  if (!Has(dressed.added, worn_item)) dressed.added.push_back(worn_item);
  job.result.worn = DressPiece{worn_item, PackOf(key)};
  job.result.ok = true;
  job.result.covering = std::any_of(job.into.begin(), job.into.end(), [](uint32_t c) { return IsCoveringCategory(c); });
  job.result.note = "It went on.";
  return true;
}

bool AdvanceWear(Job& job, double now) {
  switch (job.stage) {
    case Stage::Begin:
      return BeginWear(job, now);
    case Stage::Kits:
      return Kits(job, now);
    case Stage::Load:
      return Load(job, now);
    case Stage::Try:
      return TryNext(job, now);
    case Stage::Put:
      return Put(job, now);
    case Stage::Settle: {
      if (!Settled(job, now)) return false;
      job.shows = job.watch.changed;
      bool more = false;   // another key to try: in, or still coming
      for (const Try& attempt : job.tries) {
        more = more || (attempt.mode != 0 && (attempt.loaded || (attempt.mode == 2 && !job.timed_out)));
      }
      if (job.shows || !more) {
        job.stage = Stage::Replace;
        return Replace(job, now);
      }
      // Taken, and nothing to see: off again (it changed nothing, so that changes nothing either), the next item.
      const ItemKey& key = job.tries[job.key].key;
      log::Line("wardrobe: %08X on ped %llX: key %016llX %08X taken but nothing changed: trying its next item",
                job.ask.piece.item, static_cast<unsigned long long>(job.ped.b), static_cast<unsigned long long>(key.lo), key.hi);
      uint32_t ecs = 0;
      if (kinhook::memory::ReadSafe(job.object + kEcsOff, &ecs, sizeof ecs) && ecs && !GuardedRemoveItem(ecs, ItemOf(key))) {
        return Faulted(job, "the piece removal");
      }
      job.frames = kAfterRemoval;
      ++job.at;
      job.stage = Stage::Try;
      job.next = 0;
      return false;
    }
    case Stage::Replace:
      return Replace(job, now);
    case Stage::Resettle:
      if (!Settled(job, now)) return false;
      job.shows = job.watch.changed || job.shows;
      return FinishWorn(job, now);
    default:
      return Failed(job, "The wardrobe lost its place.");
  }
}

// ---- Remove: Kerosene's takeOffPed ----

bool FinishRemove(Job& job, bool gone) {
  Dressed& dressed = g_dressed[KeyOf(job.ped)];
  dressed.ped = job.ped;
  dressed.added.erase(std::remove(dressed.added.begin(), dressed.added.end(), job.item), dressed.added.end());
  job.result.assets = AssetsOf(job.object);
  log::Line("wardrobe: took %08X off ped %llX %s: look %zu -> %zu components, %d -> %d assets, %s", job.item,
            static_cast<unsigned long long>(job.ped.b), job.by_category ? "by its category" : "by its item", job.before.size(),
            job.watch.last.size(), job.result.assets_before, job.result.assets, gone ? "changed" : "unchanged");
  if (!gone) return Failed(job, "The game keeps it on.");
  job.result.ok = true;
  job.result.note = "It came off.";
  return true;
}

bool AdvanceRemove(Job& job, double now) {
  switch (job.stage) {
    case Stage::Begin: {
      std::string why;
      if (!LookOf(job.object, &job.before, &why)) return Failed(job, "What it wears could not be read: " + why + ".");
      job.categories = CategoriesOfItem(job.before, job.item);
      if (job.categories.empty()) {
        job.result.ok = true;
        job.result.note = "It was not worn.";
        return true;
      }
      const bool body = In(kBodyItems, job.item) ||
                        std::all_of(job.categories.begin(), job.categories.end(), [](uint32_t c) { return IsBodyCategory(c); });
      if (body) return Failed(job, "It is part of the person, and never comes off.");
      // A ped's own hair often has no key of its own: taken off, it would leave the ped bald (Kerosene).
      if (std::any_of(job.categories.begin(), job.categories.end(), [](uint32_t c) { return IsHairCategory(c); })) {
        return Failed(job, "Hair is only ever changed for another hairstyle.");
      }
      uint32_t ecs = 0;
      if (!kinhook::memory::ReadSafe(job.object + kEcsOff, &ecs, sizeof ecs) || !ecs) {
        return Failed(job, "The ped's MetaPed look could not be found.");
      }
      job.result.assets_before = AssetsOf(job.object);
      if (!GuardedRemoveItem(ecs, job.item)) return Faulted(job, "the piece removal");
      BeginWatch(job, job.before, now);
      job.stage = Stage::Off;
      return false;
    }
    case Stage::Off: {
      if (!Settled(job, now)) return false;
      if (job.watch.changed) return FinishRemove(job, true);
      // The game kept it: by its categories, those no other piece is in (never the body's, never hair).
      std::vector<Component> look;
      LookOf(job.object, &look, nullptr);
      std::vector<uint32_t> off;
      for (uint32_t category : job.categories) {
        if (IsBodyCategory(category) || IsHairPlace(category)) continue;
        if (!IsCoveringCategory(category) && !IsAccessory(category)) continue;
        const bool others = std::any_of(look.begin(), look.end(), [&](const Component& c) {
          return c.category == category && c.item != job.item;
        });
        if (!others) off.push_back(category);
      }
      if (off.empty()) return FinishRemove(job, false);
      if (!GuardedRemove(job.object, off.data(), static_cast<uint32_t>(off.size()))) return Faulted(job, "the category removal");
      job.by_category = true;
      const std::vector<Component> from = job.before;
      BeginWatch(job, from, now);
      job.stage = Stage::OffByCategory;
      return false;
    }
    case Stage::OffByCategory:
      if (!Settled(job, now)) return false;
      return FinishRemove(job, job.watch.changed);
    default:
      return Failed(job, "The wardrobe lost its place.");
  }
}

// ---- Bake: Kerosene's metaped::rebuild and wearlook bake ----

std::vector<uint32_t> PieceItems(const std::vector<Component>& look) {
  std::vector<uint32_t> out;
  for (const Component& c : look) {
    if (c.item && !IsBodyCategory(c.category) && !Has(out, c.item)) out.push_back(c.item);
  }
  return out;
}

// The look the ped wears now copied into a collection of the game's, tied to the ped and built as a whole; the game's
// own completion puts it on and frees the collection.
bool Rebuild(Job& job, double now) {
  uint32_t handle = 0;
  if (!PoolHandle(job.object, &handle)) return Failed(job, "Its place in the game's list of peds could not be read.");
  const natives::Result made = natives::Call(kNewCollection);
  if (!made.ok) return Faulted(job, "the collection native");
  const uint32_t collection = static_cast<uint32_t>(made.cells[0]);
  if (!collection || (collection & 0xFFFFu) == 0xFFFFu) return Failed(job, "The game gave no collection to build the look in.");
  const natives::Args freed = natives::Args().I(static_cast<int32_t>(collection));
  const natives::Result copied = natives::Call(kCopyPed, natives::Args().E(job.ped).I(static_cast<int32_t>(collection)));
  if (!copied.ok) return Faulted(job, "the native that copies a ped's look");
  if (!copied.Bool()) {
    natives::Call(kFreeCollection, freed);
    return Failed(job, "The game would not copy what it wears.");
  }
  const int tied = GuardedAttach(job.object, collection);
  if (tied < 0) return Faulted(job, "the look's attach");
  if (!tied) {
    natives::Call(kFreeCollection, freed);
    return Failed(job, "The game would not tie the look to it.");
  }
  const int started = GuardedBuildLook(collection, handle);
  if (started < 0) return Faulted(job, "the look's build");
  if (!started) return Failed(job, "The game did not start the build.");
  job.bake_began = now;
  job.watch.polls = 0;
  job.stage = Stage::Landing;
  job.next = now + kBuiltEvery;
  return false;
}

bool FinishBake(Job& job) {
  std::vector<Component> look;
  if (!LookOf(job.object, &look, nullptr)) return Failed(job, "Its look could not be read after the build.");
  const std::vector<uint32_t> after = PieceItems(look);
  std::vector<uint32_t> gone;
  for (uint32_t item : job.pieces_before) {
    if (!Has(after, item)) gone.push_back(item);
  }
  const bool head = std::any_of(look.begin(), look.end(), [](const Component& c) { return In(kHeads, c.category); });
  job.result.assets = AssetsOf(job.object);
  log::Line("wardrobe: ped %llX: the look built again as a whole: %zu pieces before, %zu after, %zu -> %zu components, %d -> %d "
            "assets%s%s%s", static_cast<unsigned long long>(job.ped.b), job.pieces_before.size(), after.size(), job.before.size(),
            look.size(), job.result.assets_before, job.result.assets, gone.empty() ? "" : ", gone: ", Hexes(gone).c_str(),
            head ? "" : ", NO HEAD");
  if (!head) return Failed(job, "The build left the look without a head.");
  if (!gone.empty()) return Failed(job, "The build dropped pieces of the look.");
  job.result.ok = true;
  job.result.landed = job.landed;
  job.result.note = job.landed ? "The look was built again as a whole." : "The look built again did not come onto the ped.";
  return true;
}

bool AdvanceBake(Job& job, double now) {
  switch (job.stage) {
    case Stage::Begin: {
      std::string why;
      if (!CheckBake(&why)) return Failed(job, "The look cannot be built again here: " + why + ".");
      if (!LookOf(job.object, &job.before, &why)) return Failed(job, "What it wears could not be read: " + why + ".");
      // The game would build it and then not put it on: three seconds for nothing, and nothing lost by not asking.
      if (TooMany(job)) return FinishFull(job);
      job.pieces_before = PieceItems(job.before);
      job.stage = Stage::QuietBefore;
      if (BeginQuiet(job, now)) return false;
      return Rebuild(job, now);
    }
    case Stage::QuietBefore:
      if (!Quiet(job, now)) return false;
      return Rebuild(job, now);
    case Stage::Landing: {
      std::vector<Component> look;
      ++job.watch.polls;
      const double since = now - job.bake_began;
      // The new look differs, or the ped counts less than it did: all of it is one then.
      const int assets = AssetsOf(job.object);
      const bool fewer = assets > 0 && assets < job.result.assets_before;
      job.landed = LookOf(job.object, &look, nullptr) && (Differs(job.before, look) || fewer) && since > kBuiltNotBefore;
      if (!job.landed && job.watch.polls < kBuiltPolls && since < kBuiltWait) {
        job.next = now + kBuiltEvery;
        return false;
      }
      log::Line("wardrobe: bake on ped %llX: %s after %.2f s (%d reads)", static_cast<unsigned long long>(job.ped.b),
                job.landed ? "the built look landed" : "no new look seen", since, job.watch.polls);
      job.stage = Stage::QuietAfter;
      if (BeginQuiet(job, now)) return false;
      return FinishBake(job);
    }
    case Stage::QuietAfter:
      if (!Quiet(job, now)) return false;
      return FinishBake(job);
    default:
      return Failed(job, "The wardrobe lost its place.");
  }
}

// One step of a job. True when it is over (its result filled in).
bool Advance(Job& job, double now) {
  if (g_faulted.load()) return Failed(job, kFaultNote);
  if (job.frames > 0) {
    --job.frames;
    return false;
  }
  if (now < job.next) return false;
  job.object = SameObject(job);
  if (!job.object) return Failed(job, g_faulted.load() ? kFaultNote : "The ped is gone.");
  if (job.stage == Stage::Begin) SeeShown(job, kSinceLastJob);
  switch (job.kind) {
    case Kind::Wear: return AdvanceWear(job, now);
    case Kind::Remove: return AdvanceRemove(job, now);
    case Kind::Bake: return AdvanceBake(job, now);
  }
  return Failed(job, "The wardrobe lost its place.");
}

// The job's result, for Of; `more` another job for the same ped waits.
void Publish(Job& job, bool more, double now) {
  job.result.busy = more;
  job.result.seconds = now - job.began;
  const uint32_t item = job.kind == Kind::Wear ? job.ask.piece.item : job.item;
  log::Line("wardrobe: %s %08X on ped %llX: %s %s (%.2f s)", NameOf(job.kind), item, static_cast<unsigned long long>(job.ped.b),
            job.result.ok ? "done:" : "not done:", job.result.note.c_str(), job.result.seconds);
  SeeShown(job, std::string("after the ") + NameOf(job.kind));
  std::lock_guard<std::mutex> lock(g_mutex);
  JobNow& now_of = g_now[KeyOf(job.ped)];
  job.result.serial = ++g_serial;
  now_of = job.result;
}

// The peds Forget was told of since the last step: their jobs and what is known of them go.
void TakeForgotten() {
  std::vector<PedKey> gone;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    gone.swap(g_forgotten);
  }
  for (const PedKey& key : gone) {
    g_jobs.erase(std::remove_if(g_jobs.begin(), g_jobs.end(), [&key](const Job& job) { return KeyOf(job.ped) == key; }),
                 g_jobs.end());
    g_dressed.erase(key);
  }
}

// The pinned kits asked for again, so the game keeps them in. A model the game no longer has is let go.
void KeepPins(double now) {
  for (size_t i = 0; i < g_pins.size();) {
    Pin& pin = g_pins[i];
    if (now < pin.next_ask) {
      ++i;
      continue;
    }
    pin.next_ask = now + kPinKeep;
    std::string why;
    const int asked = AskForKit(pin.model, &why);
    if (asked > 0) {
      ++i;
      continue;
    }
    log::Line("wardrobe: kit pin for model %016llX let go: %s", static_cast<unsigned long long>(pin.model),
              asked < 0 ? "the game's loader faulted" : why.c_str());
    if (asked < 0) {
      g_pins.clear();
      break;
    }
    g_pins.erase(g_pins.begin() + static_cast<ptrdiff_t>(i));
  }
  g_pin_count.store(static_cast<int>(g_pins.size()));
}

// Every 10 s while a kit is pinned: a pin is kept while one of its pieces is on a ped this dressed (what was put on it,
// when the ped cannot be read); one not needed for two minutes is let go, so the game can drop that kit again.
void PinsInUse(double now) {
  if (g_pins.empty() || now < g_pin_check_at) return;
  g_pin_check_at = now + kPinCheck;
  std::vector<uint32_t> on;
  for (auto it = g_dressed.begin(); it != g_dressed.end();) {
    if (!game::Exists(it->second.ped)) {
      it = g_dressed.erase(it);
      continue;
    }
    std::vector<Component> look;
    if (LookOf(GuardedResolve(it->second.ped.a, it->second.ped.b), &look, nullptr)) {
      for (const Component& c : look) {
        if (c.item) on.push_back(c.item);
      }
    } else {
      on.insert(on.end(), it->second.added.begin(), it->second.added.end());
    }
    ++it;
  }
  std::sort(on.begin(), on.end());
  for (size_t i = 0; i < g_pins.size();) {
    Pin& pin = g_pins[i];
    const bool worn = std::any_of(pin.items.begin(), pin.items.end(),
                                  [&on](uint32_t item) { return std::binary_search(on.begin(), on.end(), item); });
    if (worn) pin.used = now;
    if (now - pin.used < kPinIdle) {
      ++i;
      continue;
    }
    log::Line("wardrobe: kit pin for model %016llX let go: none of its %zu pieces worn for %.0f s",
              static_cast<unsigned long long>(pin.model), pin.items.size(), now - pin.used);
    g_pins.erase(g_pins.begin() + static_cast<ptrdiff_t>(i));
  }
  g_pin_count.store(static_cast<int>(g_pins.size()));
}

// One ask for each piece brought in ahead, over and over until its time is up: what nobody uses yet, the game lets go.
void BringAhead(double now) {
  for (size_t i = 0; i < g_coming.size() && !g_faulted.load();) {
    Coming& one = g_coming[i];
    if (now >= one.until) {
      g_coming.erase(g_coming.begin() + static_cast<ptrdiff_t>(i));
      continue;
    }
    ++i;
    if (now < one.next) continue;
    one.next = now + kAskEvery;
    const DressPiece& piece = one.ask.piece;
    // The item it will go on by, as BeginWear puts them.
    uint32_t item = one.ask.alts_first && !one.ask.alts.empty() ? one.ask.alts.front() : piece.item;
    const auto worked = g_kit_worked.find(std::make_pair(piece.item, piece.pack));
    if (worked != g_kit_worked.end()) item = worked->second;
    ItemKey key;
    if (one.ask.catalog) {
      if (BuildKey(item, one.gender, piece.pack == kDefaultPack ? 0 : piece.pack, &key) != 1) continue;
    } else {
      const int fits = ItemFits(item, one.gender);
      if (fits < 0) return;
      if (fits == 0) {   // its kit first
        const std::vector<uint64_t>& pins = PinsOf(one.ask, item);
        if (pins.empty()) continue;
        if (AskForKit(pins.front(), nullptr) < 0) return;
        one.next = now + kPinPoll * 3;
        continue;
      }
      key.lo = item | (static_cast<uint64_t>(piece.pack ? piece.pack : kDefaultPack) << 32);
      key.hi = static_cast<uint32_t>((one.gender << 4) | 1) | kHandKeyTail;
    }
    key.hi = AllLods(key.hi);
    if (Request(key) < 0) return;
  }
}

bool SharesItem(const PieceAsk& a, const PieceAsk& b) {
  const auto has_in = [](const PieceAsk& ask, uint32_t item) {
    return item != 0 && (ask.piece.item == item || Has(ask.alts, item));
  };
  if (has_in(b, a.piece.item)) return true;
  for (uint32_t alt : a.alts) {
    if (has_in(b, alt)) return true;
  }
  return false;
}

// Two queued Wear jobs for the same ped can share streaming, removal, equip and settle passes only when both are
// listed, non-retry pieces with disjoint item/alt sets and non-overlapping covered categories.
bool CanBatchWear(const Job& a, const Job& b) {
  if (a.kind != Kind::Wear || b.kind != Kind::Wear) return false;
  if (a.ask.raw || b.ask.raw || a.ask.again || b.ask.again) return false;
  if (!a.ask.stacks && a.ask.covers.empty()) return false;
  if (!b.ask.stacks && b.ask.covers.empty()) return false;
  if (SharesItem(a.ask, b.ask)) return false;
  if (!a.ask.stacks || !b.ask.stacks) {
    for (uint32_t c : a.ask.covers) {
      if (Has(b.ask.covers, c)) return false;
    }
  }
  return true;
}

bool ItemShownInLook(const std::vector<Component>& before, const std::vector<Component>& after, uint32_t item) {
  std::vector<std::pair<uint32_t, uint64_t>> pre, post;
  for (const Component& c : before) {
    if (c.item == item) pre.emplace_back(c.category, c.definition);
  }
  for (const Component& c : after) {
    if (c.item == item) post.emplace_back(c.category, c.definition);
  }
  if (post.empty()) return false;
  std::sort(pre.begin(), pre.end());
  std::sort(post.begin(), post.end());
  return pre != post;
}

void PublishAndEraseBatch(const PedKey& ped_key, const std::vector<size_t>& finished, double now) {
  if (finished.empty()) return;
  size_t total_for_ped = 0;
  for (const Job& job : g_jobs) {
    if (KeyOf(job.ped) == ped_key) ++total_for_ped;
  }
  const size_t remaining_after = total_for_ped > finished.size() ? total_for_ped - finished.size() : 0;
  for (size_t k = 0; k < finished.size(); ++k) {
    const bool more = remaining_after > 0 || (k + 1 < finished.size());
    Publish(g_jobs[finished[k]], more, now);
  }
  for (size_t k = finished.size(); k-- > 0;) {
    g_jobs.erase(g_jobs.begin() + static_cast<ptrdiff_t>(finished[k]));
  }
}

void DetachAll(const std::vector<size_t>& members) {
  for (size_t idx : members) g_jobs[idx].batch_id = 0;
}

// Advances a batch of compatible Wear jobs for `ped_key`. Returns true if the batch handled this tick,
// or false if the batch dissolved down to a single job that should be advanced normally.
bool StepWearBatch(const PedKey& ped_key, uint64_t batch_id, double now) {
  std::vector<size_t> members;
  for (size_t i = 0; i < g_jobs.size(); ++i) {
    if (g_jobs[i].batch_id == batch_id && KeyOf(g_jobs[i].ped) == ped_key) members.push_back(i);
  }
  if (members.size() < 2) {
    DetachAll(members);
    return false;
  }
  if (g_faulted.load()) {
    for (size_t idx : members) Failed(g_jobs[idx], kFaultNote);
    PublishAndEraseBatch(ped_key, members, now);
    return true;
  }
  const uint64_t object = SameObject(g_jobs[members[0]]);
  if (!object) {
    const char* why = g_faulted.load() ? kFaultNote : "The ped is gone.";
    for (size_t idx : members) Failed(g_jobs[idx], why);
    PublishAndEraseBatch(ped_key, members, now);
    return true;
  }
  for (size_t idx : members) g_jobs[idx].object = object;

  // Phase 1: run Begin -> Kits -> Load concurrently for all batch members until all reach Stage::Try.
  bool any_loading = false;
  for (size_t idx : members) {
    const Stage st = g_jobs[idx].stage;
    if (st == Stage::Begin || st == Stage::Kits || st == Stage::Load) any_loading = true;
  }
  if (any_loading) {
    std::vector<size_t> done;
    for (size_t idx : members) {
      Job& job = g_jobs[idx];
      if (job.stage != Stage::Begin && job.stage != Stage::Kits && job.stage != Stage::Load) continue;
      if (job.frames > 0) {
        --job.frames;
        continue;
      }
      if (now < job.next) continue;
      if (job.stage == Stage::Begin) SeeShown(job, kSinceLastJob);
      if (AdvanceWear(job, now)) done.push_back(idx);
      if (g_faulted.load()) break;
    }
    if (g_faulted.load()) {
      for (size_t idx : members) {
        if (std::find(done.begin(), done.end(), idx) == done.end()) Failed(g_jobs[idx], kFaultNote);
      }
      PublishAndEraseBatch(ped_key, members, now);
      return true;
    }
    if (!done.empty()) PublishAndEraseBatch(ped_key, done, now);
    return true;
  }

  Job& leader = g_jobs[members[0]];
  if (leader.frames > 0) {
    --leader.frames;
    return true;
  }
  if (now < leader.next) return true;

  // Phase 2: all members have loaded and reached Stage::Try -> batch removals once and equip together.
  if (leader.stage == Stage::Try) {
    const int assets = AssetsOf(object);
    const int headroom = kMostAssets - assets;
    if (headroom < 2) {
      DetachAll(members);
      return false;
    }
    if (static_cast<int>(members.size()) > headroom) {
      for (size_t k = static_cast<size_t>(headroom); k < members.size(); ++k) g_jobs[members[k]].batch_id = 0;
      members.resize(static_cast<size_t>(headroom));
    }

    std::vector<size_t> ready;
    for (size_t idx : members) {
      Job& job = g_jobs[idx];
      while (job.at < job.tries.size() && (!job.tries[job.at].loaded || !job.tries[job.at].mode)) ++job.at;
      if (job.at < job.tries.size()) {
        ready.push_back(idx);
      } else {
        // No loaded key right now: detach so it runs AfterTries / retry / FinishUnworn via the single-job path.
        job.batch_id = 0;
      }
    }
    if (ready.size() < 2) {
      DetachAll(ready);
      return false;
    }

    // Shared other-pack item removal pass (once for the whole batch).
    bool removed_other = false;
    uint32_t ecs = 0;
    for (size_t idx : ready) {
      Job& job = g_jobs[idx];
      if (job.other_off || job.other_pack.empty()) continue;
      if (!ecs && (!kinhook::memory::ReadSafe(object + kEcsOff, &ecs, sizeof ecs) || !ecs)) break;
      job.other_off = true;
      for (uint32_t item : job.other_pack) {
        if (!GuardedRemoveItem(ecs, item)) {
          Faulted(job, "the piece removal");
          for (size_t m : ready) {
            if (m != idx) Failed(g_jobs[m], kFaultNote);
          }
          PublishAndEraseBatch(ped_key, ready, now);
          return true;
        }
      }
      removed_other = true;
    }
    if (removed_other) {
      g_jobs[ready[0]].frames = kAfterRemoval;
      g_jobs[ready[0]].next = 0;
      return true;
    }

    // Shared covered-category removal pass (once for the whole batch).
    std::vector<Component> look;
    const bool has_look = LookOf(object, &look, nullptr);
    std::vector<uint32_t> all_off;
    for (size_t idx : ready) {
      Job& job = g_jobs[idx];
      Try& attempt = job.tries[job.at];
      attempt.mode = 0;
      attempt.ever_in = true;
      job.any_loaded = true;
      ++job.tried;
      job.key = job.at;
      job.stage = Stage::Put;
      if (!job.off_done) {
        job.off_done = true;
        if (has_look) job.off = CoveredOnPed(job, look);
        for (uint32_t cat : job.off) {
          if (!Has(all_off, cat)) all_off.push_back(cat);
        }
      }
    }
    if (!all_off.empty()) {
      if (!GuardedRemove(object, all_off.data(), static_cast<uint32_t>(all_off.size()))) {
        Faulted(g_jobs[ready[0]], "the category removal");
        for (size_t k = 1; k < ready.size(); ++k) Failed(g_jobs[ready[k]], kFaultNote);
        PublishAndEraseBatch(ped_key, ready, now);
        return true;
      }
      g_jobs[ready[0]].frames = kAfterRemoval;
    }
    g_jobs[ready[0]].next = 0;
    return true;
  }

  // Phase 3: equip every ready piece in the batch together and start one shared settle watch.
  if (leader.stage == Stage::Put) {
    std::vector<Component> look_before;
    LookOf(object, &look_before, nullptr);
    std::vector<size_t> settling;
    for (size_t idx : members) {
      Job& job = g_jobs[idx];
      const Try& attempt = job.tries[job.key];
      job.before = look_before;
      const natives::Result taken =
          natives::Call(kWearNative, natives::Args().E(job.ped).U(attempt.key.lo).U(attempt.key.hi).B(true));
      if (!taken.ok) {
        Faulted(job, "the wear native");
        for (size_t m : members) {
          if (m != idx) Failed(g_jobs[m], kFaultNote);
        }
        PublishAndEraseBatch(ped_key, members, now);
        return true;
      }
      if (!taken.Bool()) {
        log::Line("wardrobe: %08X on ped %llX: the game refused it in batch (key %016llX %08X, gender %d, %d assets on)",
                  job.ask.piece.item, static_cast<unsigned long long>(job.ped.b),
                  static_cast<unsigned long long>(attempt.key.lo), attempt.key.hi, job.gender, AssetsOf(object));
        job.batch_id = 0;
        ++job.at;
        job.stage = Stage::Try;
        job.next = 0;
        continue;
      }
      job.any_taken = true;
      job.stage = Stage::Settle;
      settling.push_back(idx);
    }
    if (settling.size() == 1) {
      g_jobs[settling[0]].batch_id = 0;
      BeginWatch(g_jobs[settling[0]], look_before, now);
    } else if (settling.size() >= 2) {
      BeginWatch(g_jobs[settling[0]], look_before, now);
      log::Line("wardrobe: batched %zu compatible pieces onto ped %llX", settling.size(),
                static_cast<unsigned long long>(leader.ped.b));
    }
    return true;
  }

  // Phase 4: one settle watch for the entire batch, per-piece verification, and one batched replacement pass.
  if (leader.stage == Stage::Settle) {
    if (!Settled(leader, now)) return true;
    const Watch settled_watch = leader.watch;
    const std::vector<Component>& look_after = settled_watch.last;
    std::vector<uint32_t> batch_worn;
    batch_worn.reserve(members.size());
    for (size_t idx : members) batch_worn.push_back(ItemOf(g_jobs[idx].tries[g_jobs[idx].key].key));

    std::vector<size_t> replacing;
    uint32_t ecs = 0;
    for (size_t idx : members) {
      Job& job = g_jobs[idx];
      job.watch = settled_watch;
      const ItemKey& key = job.tries[job.key].key;
      const uint32_t worn_item = ItemOf(key);
      job.shows = ItemShownInLook(job.before, look_after, worn_item);
      bool more_tries = false;
      for (const Try& attempt : job.tries) {
        more_tries = more_tries || (attempt.mode != 0 && (attempt.loaded || (attempt.mode == 2 && !job.timed_out)));
      }
      if (!job.shows && more_tries) {
        // Fallback: detach this piece so it tries its next alt individually.
        log::Line("wardrobe: %08X on ped %llX: key %016llX %08X taken in batch but nothing changed: trying its next item",
                  job.ask.piece.item, static_cast<unsigned long long>(job.ped.b), static_cast<unsigned long long>(key.lo),
                  key.hi);
        if (!ecs) kinhook::memory::ReadSafe(object + kEcsOff, &ecs, sizeof ecs);
        if (ecs && !GuardedRemoveItem(ecs, worn_item)) {
          Faulted(job, "the piece removal");
          for (size_t m : members) {
            if (m != idx) Failed(g_jobs[m], kFaultNote);
          }
          PublishAndEraseBatch(ped_key, members, now);
          return true;
        }
        job.batch_id = 0;
        job.frames = kAfterRemoval;
        ++job.at;
        job.stage = Stage::Try;
        job.next = 0;
        continue;
      }
      job.stage = Stage::Replace;
      replacing.push_back(idx);
    }

    if (replacing.empty()) return true;

    std::vector<Component> current_look;
    const bool has_current = LookOf(object, &current_look, nullptr);
    std::vector<uint32_t> on_cats;
    if (has_current) {
      on_cats.reserve(current_look.size());
      for (const Component& c : current_look) on_cats.push_back(c.category);
    }
    const bool has_body_layers = has_current && HasBodyLayers(on_cats);
    std::vector<uint32_t> all_replaced;
    if (has_current) {
      for (size_t idx : replacing) {
        Job& job = g_jobs[idx];
        const uint32_t worn_item = ItemOf(job.tries[job.key].key);
        for (const Component& c : current_look) {
          if (c.item == worn_item && !Has(job.into, c.category)) job.into.push_back(c.category);
        }
        const bool body = job.ask.body || has_body_layers;
        for (const Component& b : job.before) {
          if (!b.item || b.item == worn_item || Has(batch_worn, b.item) || In(kBodyItems, b.item) || IsBodyCategory(b.category)) continue;
          const bool still = std::any_of(current_look.begin(), current_look.end(), [&](const Component& c) { return c.item == b.item; });
          if (!still && !Has(job.displaced, b.item)) job.displaced.push_back(b.item);
        }
        for (const Component& c : current_look) {
          if (job.ask.stacks && !(job.ask.raw && IsHairPlace(c.category))) continue;
          if (!c.item || c.item == worn_item || Has(batch_worn, c.item) || In(kBodyItems, c.item) || IsBodyCategory(c.category)) continue;
          if (!Has(job.into, c.category) || (IsCoveringCategory(c.category) && !body)) continue;
          if (!Has(job.replaced, c.item)) job.replaced.push_back(c.item);
          if (!Has(all_replaced, c.item)) all_replaced.push_back(c.item);
        }
      }
    }

    if (!all_replaced.empty()) {
      if (!ecs) kinhook::memory::ReadSafe(object + kEcsOff, &ecs, sizeof ecs);
      if (ecs) {
        for (uint32_t item : all_replaced) {
          if (!GuardedRemoveItem(ecs, item)) {
            Faulted(g_jobs[replacing[0]], "the piece removal");
            for (size_t k = 1; k < replacing.size(); ++k) Failed(g_jobs[replacing[k]], kFaultNote);
            PublishAndEraseBatch(ped_key, replacing, now);
            return true;
          }
        }
        BeginWatch(g_jobs[replacing[0]], look_after, now);
        for (size_t idx : replacing) g_jobs[idx].stage = Stage::Resettle;
        if (replacing.size() == 1) g_jobs[replacing[0]].batch_id = 0;
        return true;
      }
      for (size_t idx : replacing) g_jobs[idx].replaced.clear();
    }

    for (size_t idx : replacing) FinishWorn(g_jobs[idx], now);
    PublishAndEraseBatch(ped_key, replacing, now);
    return true;
  }

  // Phase 5: one resettle watch after batched replacements, then finish & publish all members.
  if (leader.stage == Stage::Resettle) {
    if (!Settled(leader, now)) return true;
    const Watch resettled = leader.watch;
    for (size_t idx : members) {
      Job& job = g_jobs[idx];
      job.watch = resettled;
      job.shows = job.shows || ItemShownInLook(job.before, resettled.last, ItemOf(job.tries[job.key].key));
      FinishWorn(job, now);
    }
    PublishAndEraseBatch(ped_key, members, now);
    return true;
  }

  DetachAll(members);
  return false;
}

void Step(float) {
  if (g_down.load()) {
    g_coming.clear();
    g_jobs.clear();
    g_pins.clear();
    g_dressed.clear();
    return;
  }
  TakeForgotten();
  const double now = Now();
  // The first job (or compatible Wear batch) of each ped goes on; later conflicting jobs for the same ped wait.
  std::vector<PedKey> stepped;
  for (size_t i = 0; i < g_jobs.size();) {
    const PedKey key = KeyOf(g_jobs[i].ped);
    if (std::find(stepped.begin(), stepped.end(), key) != stepped.end()) {
      ++i;
      continue;
    }
    stepped.push_back(key);
    // Form a batch when consecutive compatible Wear jobs are queued for the same ped at Stage::Begin.
    if (g_jobs[i].batch_id == 0 && g_jobs[i].kind == Kind::Wear && g_jobs[i].stage == Stage::Begin &&
        !g_jobs[i].ask.raw && !g_jobs[i].ask.again && (g_jobs[i].ask.stacks || !g_jobs[i].ask.covers.empty())) {
      std::vector<size_t> group = {i};
      for (size_t j = i + 1; j < g_jobs.size() && group.size() < kMaxWearBatch; ++j) {
        if (KeyOf(g_jobs[j].ped) != key) continue;
        if (g_jobs[j].kind != Kind::Wear || g_jobs[j].stage != Stage::Begin || g_jobs[j].batch_id != 0) break;
        const bool compatible = std::all_of(group.begin(), group.end(), [&](size_t g) {
          return CanBatchWear(g_jobs[g], g_jobs[j]);
        });
        if (!compatible) break;
        group.push_back(j);
      }
      if (group.size() >= 2) {
        const uint64_t bid = ++g_batch_ids;
        for (size_t g : group) g_jobs[g].batch_id = bid;
      }
    }
    if (g_jobs[i].batch_id != 0) {
      const uint64_t bid = g_jobs[i].batch_id;
      if (StepWearBatch(key, bid, now)) {
        // Indices may have shrunk if batch members finished; restart scan safely (stepped skips already-handled peds).
        i = 0;
        continue;
      }
    }
    if (!Advance(g_jobs[i], now)) {
      ++i;
      continue;
    }
    const bool more =
        std::count_if(g_jobs.begin(), g_jobs.end(), [&key](const Job& job) { return KeyOf(job.ped) == key; }) > 1;
    Publish(g_jobs[i], more, now);
    g_jobs.erase(g_jobs.begin() + static_cast<ptrdiff_t>(i));
  }
  if (g_faulted.load()) {
    if (!g_pins.empty()) log::Line("wardrobe: %zu kit pins let go after the fault", g_pins.size());
    g_pins.clear();
    g_pin_count.store(0);
    return;
  }
  BringAhead(now);
  KeepPins(now);
  PinsInUse(now);
}

// A job asked for: the ped found, its model noted. False, with why, when it cannot even be asked.
bool Queue(Job job, std::string* error) {
  std::string why;
  if (!Check(&why)) {
    if (error) *error = why;
    return false;
  }
  if (!script_tick::OnThread()) {
    if (error) *error = "the wardrobe is only asked on the game's script thread";
    return false;
  }
  if (!game::Exists(job.ped)) {
    if (error) *error = "no ped";
    return false;
  }
  const uint64_t object = GuardedResolve(job.ped.a, job.ped.b);
  if (!object) {
    if (error) *error = g_faulted.load() ? "reading the ped faulted" : "the game has no ped there";
    return false;
  }
  job.model_record = ModelRecordOf(object);
  job.began = Now();
  job.result.worn = job.ask.piece;
  TakeForgotten();
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_now[KeyOf(job.ped)].busy = true;
  }
  g_jobs.push_back(std::move(job));
  return true;
}

}  // namespace

void Init() { script_tick::AddFrame(&Step, "wardrobe"); }

void Shutdown() {
  g_down.store(true);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_now.clear();
    g_forgotten.clear();
  }
  g_pin_count.store(0);
  // The jobs and the pins are the script thread's: cleared here when this is it, else by its next step.
  if (script_tick::OnThread()) {
    g_jobs.clear();
    g_pins.clear();
    g_dressed.clear();
  }
}

bool Ready(std::string* why) { return Check(why); }

uint64_t ObjectOf(const natives::Entity& ped) {
  if (!ped.valid() || !Check(nullptr)) return 0;
  return GuardedResolve(ped.a, ped.b);
}

bool Read(const natives::Entity& ped, std::vector<Worn>* worn, std::string* why) {
  worn->clear();
  if (!Check(why)) return false;
  if (!script_tick::OnThread()) {
    if (why) *why = "the wardrobe is only read on the game's script thread";
    return false;
  }
  if (!game::Exists(ped)) {
    if (why) *why = "no ped";
    return false;
  }
  std::vector<Component> look;
  if (!LookOf(GuardedResolve(ped.a, ped.b), &look, why)) return false;
  // Right after the game made a ped its list is empty for a moment: its look is not built yet.
  if (look.empty()) {
    if (why) *why = "its look is not built yet";
    return false;
  }
  *worn = PiecesOf(look);
  return true;
}

bool NotDrawn(const natives::Entity& ped, std::vector<PieceShown>* pieces) {
  pieces->clear();
  if (!Check(nullptr) || !script_tick::OnThread() || !game::Exists(ped)) return false;
  const auto known = g_dressed.find(KeyOf(ped));
  std::vector<Component> look;
  if (known == g_dressed.end() || !LookOf(GuardedResolve(ped.a, ped.b), &look, nullptr)) return false;
  SeeShown(&known->second, look, kSinceLastJob);
  *pieces = known->second.shown.NotDrawn();
  return true;
}

int Assets(const natives::Entity& ped) {
  if (!Check(nullptr) || !script_tick::OnThread() || !game::Exists(ped)) return 0;
  return AssetsOf(GuardedResolve(ped.a, ped.b));
}

bool FirstAsset(const natives::Entity& ped, AssetKey* key) {
  *key = AssetKey();
  if (!Check(nullptr) || !script_tick::OnThread() || !game::Exists(ped)) return false;
  const uint64_t object = GuardedResolve(ped.a, ped.b);
  const uint64_t meta = MetaOf(object);
  uint64_t list = 0, record = 0;
  uint32_t read[3] = {};
  if (!meta || AssetsOf(object) <= 0 || !kinhook::memory::ReadSafe(meta + kAssetListOff, &list, sizeof list) || !list ||
      !kinhook::memory::ReadSafe(list, &record, sizeof record) || !record ||
      !kinhook::memory::ReadSafe(record + kAssetKeyOff, read, sizeof read)) {
    return false;
  }
  key->id = read[0];
  key->filed = read[1];
  key->type = static_cast<uint8_t>(read[2] & 0x0Fu);
  return true;
}

std::vector<uint32_t> CategoriesOf(const std::vector<Worn>& worn) {
  std::vector<uint32_t> out;
  for (const Worn& piece : worn) {
    for (uint32_t category : piece.categories) {
      if (!Has(out, category)) out.push_back(category);
    }
  }
  return out;
}

bool IsAccessoryCategory(uint32_t category) { return IsAccessory(category); }

int Gender(const natives::Entity& ped) {
  if (!Check(nullptr) || !script_tick::OnThread() || !game::Exists(ped)) return -1;
  return GenderOf(GuardedResolve(ped.a, ped.b));
}

bool Wear(const natives::Entity& ped, const PieceAsk& ask, std::string* error) {
  if (!ask.piece.item) {
    if (error) *error = "no piece";
    return false;
  }
  Job job;
  job.kind = Kind::Wear;
  job.ped = ped;
  job.ask = ask;
  return Queue(std::move(job), error);
}

void Bring(const natives::Entity& ped, const PieceAsk& ask) {
  if (!ask.piece.item || !Check(nullptr) || !script_tick::OnThread() || !game::Exists(ped)) return;
  const int gender = GenderOf(GuardedResolve(ped.a, ped.b));
  if (gender < 0) return;
  const double until = Now() + kBringFor;
  for (Coming& one : g_coming) {
    if (one.gender != gender || !(one.ask.piece == ask.piece)) continue;
    one.until = until;
    return;
  }
  if (g_coming.size() >= kBringMost) g_coming.erase(g_coming.begin());
  Coming one;
  one.ask = ask;
  one.gender = gender;
  one.until = until;
  g_coming.push_back(std::move(one));
}

bool Remove(const natives::Entity& ped, uint32_t item, std::string* error) {
  if (!item) {
    if (error) *error = "no piece";
    return false;
  }
  Job job;
  job.kind = Kind::Remove;
  job.ped = ped;
  job.item = item;
  job.ask.piece = DressPiece{item, kDefaultPack};
  return Queue(std::move(job), error);
}

bool Bake(const natives::Entity& ped, std::string* error) {
  if (!CheckBake(error)) return false;
  Job job;
  job.kind = Kind::Bake;
  job.ped = ped;
  job.ask.piece = DressPiece{0, kDefaultPack};
  return Queue(std::move(job), error);
}

JobNow Of(const natives::Entity& ped) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto found = g_now.find(KeyOf(ped));
  return found == g_now.end() ? JobNow() : found->second;
}

void Forget(const natives::Entity& ped) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_now.erase(KeyOf(ped));
  g_forgotten.push_back(KeyOf(ped));
}

bool Places(const natives::Entity& ped, uint64_t* object, uint64_t* meta) {
  *object = GuardedResolve(ped.a, ped.b);
  *meta = MetaOf(*object);
  return *object && *meta;
}

int Pins() { return g_pin_count.load(); }

health::Part Health() {
  const bool faulted = g_faulted.load();
  health::Part part{health::part::kWardrobe, faulted ? health::Is::Off : health::Checked(g_state)};
  if (faulted) part.why = kFaulted;
  else if (part.is == health::Is::Off) part.why = log::WhyOff(part.name);
  else if (g_bake_state < 0) part.why = "a whole look cannot be built again: " + log::WhyOff(kWholeLook);
  part.routines = {{"resolve", kResolveRva, kResolveSig, sizeof kResolveSig},
                   {"model", kModelRva, kModelSig, sizeof kModelSig},
                   {"look key", kLookKeyRva, kLookKeySig, sizeof kLookKeySig},
                   {"resident", kResidentRva, kResidentSig, sizeof kResidentSig},
                   {"request", kRequestRva, kRequestSig, sizeof kRequestSig},
                   {"item key", kKeyRva, kKeySig, sizeof kKeySig},
                   {"metaped", kMetaRva, kMetaSig, sizeof kMetaSig},
                   {"remove item", kRemoveItemRva, kRemoveItemSig, sizeof kRemoveItemSig},
                   {"remove", kRemoveRva, kRemoveSig, sizeof kRemoveSig, kRemoveDetoured},
                   {"attach", kAttachRva, kAttachSig, sizeof kAttachSig},
                   {"build look", kBuildLookRva, kBuildLookSig, sizeof kBuildLookSig},
                   {"built", kBuiltRva, kBuiltSig, sizeof kBuiltSig},
                   {"copy 20", kCopy20Rva, kCopy20Sig, sizeof kCopy20Sig},
                   {"failed", kFailedRva, kFailedSig, sizeof kFailedSig},
                   {"copy 4", kCopy4Rva, kCopy4Sig, sizeof kCopy4Sig},
                   {"nop", kNopRva, kNopSig, sizeof kNopSig}};
  return part;
}

}  // namespace gta6d::wardrobe
