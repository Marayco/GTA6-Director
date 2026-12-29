#include "plugin/insides.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include <kinhook/core/memory.hpp>

#include "plugin/game.h"
#include "plugin/game_image.h"
#include "plugin/log.h"
#include "plugin/natives.h"

namespace gta6d::insides {
namespace {

using kinhook::memory::ReadSafe;

constexpr uint64_t kAtCoords = 0xA3B96F8F322C9361;   // GET_INTERIOR_AT_COORDS
constexpr uint64_t kOfTheView = 0x0EDA39AA4375D7E0;   // GET_INTERIOR_FROM_PRIMARY_VIEW
constexpr uint64_t kPin = 0x4097FE9742C2CC15, kUnpin = 0x7EB09FAAF802E5F4;

constexpr uint32_t kStore = 0x9E576C8, kPieces = 0xA024310;
constexpr uint32_t kNoPiece = 0x3FFFFF, kMostRoom = 0x100000;
constexpr uint16_t kRefused = 0xA000, kByNearness = 0x1FF;
constexpr uint16_t kPieceBits = 0x180, kPieceOff = 0x80;
constexpr uint8_t kAsked = 0x10, kHidden = 0x08, kAllThere = 4;

// Where the game asks whether one is ready: mov rax, [kStore]; the state of the number's index; cmp byte ptr [rdx+rcx+0xC1], 3.
// And where it looks at a piece's bits: lea rcx, [0xA024230], which are 0xE0 further on.
struct Code {
  uint32_t rva;
  uint8_t is[12];
};
constexpr Code kCode[] = {{0x3EA0550, {0x48, 0x8B, 0x05, 0x71, 0x71, 0xFB, 0x05, 0x89, 0xF1, 0xC1, 0xE9, 0x08}},
                          {0x3EA0586, {0x80, 0xBC, 0x0A, 0xC1, 0x00, 0x00, 0x00, 0x03, 0x77, 0x02, 0x31, 0xC0}},
                          {0x4DED188, {0x48, 0x8D, 0x0D, 0xA1, 0x70, 0x23, 0x05, 0x89, 0xD3, 0xE8, 0x4A, 0x00}},
                          {0x4DED1A4, {0x48, 0x8B, 0x40, 0x18, 0x89, 0xF1, 0x0F, 0xB7, 0x04, 0x48, 0x25, 0x80}}};

// Where the game puts one more set to an inside's: mov r14, [rdi+0x100]; mov r15d, [rdi+0xFC]; and into 0x18 bytes at the end.
// And what it built of one: mov rax, [rdi+0xC8]; and mov [rcx+0xC8], rdx.
constexpr Code kSetsCode[] = {{0x1670637, {0x4C, 0x8B, 0xB7, 0x00, 0x01, 0x00, 0x00, 0xEB, 0x75, 0x48, 0x8B, 0x87}},
                              {0x16706B5, {0x44, 0x8B, 0xBF, 0xFC, 0x00, 0x00, 0x00, 0x4C, 0x89, 0xF2, 0x41, 0x89}},
                              {0x1670745, {0x44, 0x89, 0xF8, 0x48, 0x8D, 0x04, 0x40, 0x41, 0x89, 0x34, 0xC6, 0x41}},
                              {0x1670640, {0x48, 0x8B, 0x87, 0xC8, 0x00, 0x00, 0x00, 0x41, 0xBC, 0xC8, 0x00, 0x00}},
                              {0x4E2C30, {0x48, 0x89, 0x91, 0xC8, 0x00, 0x00, 0x00, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC}}};
constexpr uint32_t kMostSets = 64;
struct Set {
  uint32_t hash, limit;
  uint8_t how, rest[7];
  uint64_t more;
};
static_assert(sizeof(Set) == 0x18 && offsetof(Set, more) == 0x10);
constexpr uint32_t kNoLimit = 0x7FFF;
constexpr uint8_t kToCome = 0x10, kToGo = 0x20;

template <size_t kCount>
bool Same(const Code (&code)[kCount]) {
  bool same = true;
  for (const Code& one : code) {
    uint8_t is[sizeof one.is] = {};
    same = same && ReadSafe(game_image::Get().base + one.rva, is, sizeof is) && std::memcmp(is, one.is, sizeof is) == 0;
  }
  return same;
}

bool Known() {
  static const bool known = [] {
    const bool same = Same(kCode);
    if (!same) log::Line("insides: the game's insides of buildings are not where they are known to be: none is kept or waited for");
    return same;
  }();
  return known;
}

struct Store {
  uintptr_t first;
  uint32_t size, room;
  uint8_t used[0x18];
  uintptr_t states;
  uint32_t mask;
};
static_assert(offsetof(Store, states) == 0x28 && offsetof(Store, mask) == 0x30);

// One of them from +0x90 to its name.
struct Record {
  float middle[3], reach;
  uint32_t piece, other_piece;
  uint8_t between[8];
  uint16_t marks;
  uint8_t asks[14];
  uint8_t looked, there, looks, asker, flags;
  uint8_t rest[3];
  uintptr_t built;
  uint8_t rest_too[0x28];
  uint32_t sets_room, sets;
  uintptr_t sets_at;
  uint8_t more[8];
  uint64_t name;
};
static_assert(offsetof(Record, marks) == 0x20 && offsetof(Record, asks) == 0x22 && offsetof(Record, there) == 0x31);
static_assert(offsetof(Record, built) == 0x38 && offsetof(Record, flags) == 0x34 && offsetof(Record, name) == 0x80);
static_assert(offsetof(Record, sets_room) == 0x68 && offsetof(Record, sets) == 0x6C && offsetof(Record, sets_at) == 0x70);

bool Read(int number, Record* out, bool* piece_off) {
  const uint32_t handle = static_cast<uint32_t>(number), index = handle >> 8;
  uintptr_t at = 0;
  Store store{};
  uint32_t state = 0;
  if (handle == 0 || !Known()) return false;
  if (!ReadSafe(game_image::Get().base + kStore, &at, sizeof at) || !at || !ReadSafe(at, &store, sizeof store)) return false;
  if (!store.first || !store.states || store.size < 0x118 || store.room > kMostRoom || index >= store.room) return false;
  if (!ReadSafe(store.states + index * 4ull, &state, sizeof state)) return false;
  if ((~state & store.mask) != 0 || ((state ^ (handle << 24)) & 0x7F000000u) != 0) return false;   // gone, or another one's
  if (!ReadSafe(store.first + static_cast<uintptr_t>(index) * store.size + 0x90, out, sizeof *out)) return false;
  const uint32_t piece = out->piece & kNoPiece;
  uintptr_t pieces = 0;
  uint16_t bits = 0;
  *piece_off = piece != kNoPiece && ReadSafe(game_image::Get().base + kPieces, &pieces, sizeof pieces) && pieces &&
               ReadSafe(pieces + piece * 2ull, &bits, sizeof bits) && (bits & kPieceBits) == kPieceOff;
  return true;
}

}  // namespace

InsideNow Look(int number) {
  InsideNow now;
  Record one{};
  bool piece_off = false;
  if (!Read(number, &one, &piece_off)) return now;
  now.number = number;
  // Two of one kind have one name, and their places.
  now.name = one.name;
  for (const float at : one.middle) now.name = (now.name ^ static_cast<uint64_t>(std::llround(at))) * 0x100000001B3ull;
  now.ready = one.there >= kAllThere;
  now.pinned = one.asks[4] == kAsked;
  now.off = (one.marks & kRefused) != 0 || piece_off || (!now.pinned && ((one.flags & kHidden) != 0 || (one.marks & kByNearness) == 0));
  return now;
}

static bool Furniture(const Record& one, std::vector<FurnitureOn>* out) {
  static const bool sets_known = Same(kSetsCode);
  Set sets[kMostSets];
  out->clear();
  if (!sets_known || one.sets > one.sets_room || one.sets > kMostSets || (one.sets != 0 && one.sets_at == 0)) return false;
  if (one.sets != 0 && !ReadSafe(one.sets_at, sets, one.sets * sizeof(Set))) return false;
  for (uint32_t i = 0; i < one.sets; ++i) {
    const Set& set = sets[i];
    if ((set.how & kToGo) == 0) out->push_back({set.hash, static_cast<uint8_t>(set.how & ~kToCome), set.limit == kNoLimit && set.more == 0});
  }
  return true;
}
bool FurnitureOf(int number, std::vector<FurnitureOn>* out, bool* built) {
  Record one{};
  bool piece_off = false;
  out->clear();
  if (!Read(number, &one, &piece_off) || !Furniture(one, out)) return false;
  if (built) *built = one.built != 0;
  return true;
}

InsideNow At(const float place[3]) {
  if (!Known()) return {};
  const natives::Result found = natives::Call(kAtCoords, natives::Args().V(game::ToGame(place)));
  return found.ok ? Look(found.Int()) : InsideNow{};
}

bool Readable() { return Known(); }
bool See(int number, InsideSeen* out) {
  Record one{};
  bool piece_off = false;
  *out = InsideSeen{};
  if (!Read(number, &one, &piece_off)) return false;
  out->name = one.name;
  game::FromGame({one.middle[0], one.middle[1], one.middle[2]}, out->middle);
  out->reach = one.reach;
  if (const uint32_t piece = one.piece & kNoPiece; piece != kNoPiece) out->piece = static_cast<int>(piece);
  out->state = one.there;
  out->off = Look(number).off;
  std::vector<FurnitureOn> sets;
  out->furniture_read = Furniture(one, &sets) && one.built != 0;
  for (const FurnitureOn& set : sets) out->sets.push_back(set.set);
  std::sort(out->sets.begin(), out->sets.end());
  return true;
}

InsideNow OfTheView() {
  if (!Known()) return {};
  const natives::Result found = natives::Call(kOfTheView);
  return found.ok ? Look(found.Int()) : InsideNow{};
}
bool MarksOf(int number, Marks* out) {
  Record one{};
  if (!Read(number, &one, &out->piece_off)) return false;
  out->marks = one.marks;
  out->hidden = (one.flags & kHidden) != 0;
  out->pinned = one.asks[4] == kAsked;
  return true;
}

void Pin(int number) {
  if (Look(number).number != 0) natives::Call(kPin, natives::Args().I(number));
}
void LetGo(int number) {
  if (Look(number).number != 0) natives::Call(kUnpin, natives::Args().I(number));
}

std::string Said(int number, const float place[3]) {
  Record one{};
  bool piece_off = false;
  if (!Read(number, &one, &piece_off)) return std::to_string(number) + " (gone)";
  float middle[3] = {};
  game::FromGame({one.middle[0], one.middle[1], one.middle[2]}, middle);
  char said[200];
  std::snprintf(said, sizeof said, "%d (%016llx, state %d, marks 0x%04x%s%s, its middle %.0f m away)", number,
                static_cast<unsigned long long>(one.name), one.there, one.marks, piece_off ? ", its piece of the map switched off" : "",
                (one.flags & kHidden) != 0 ? ", hidden" : "",
                std::hypot(middle[0] - place[0], middle[1] - place[1], middle[2] - place[2]));
  return said;
}

}  // namespace gta6d::insides
