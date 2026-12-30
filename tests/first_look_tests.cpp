// The look an actor keeps (core/first_look.h), and which look a ped wears (core/look_worn.h).

#include "core/first_look.h"

#include <algorithm>
#include <set>

#include "check.h"
#include "core/look_worn.h"

using namespace gta6d;

namespace {

// As the film chooses for one actor after another of a model with `count` looks, `street` seen before the first of them.
std::vector<int> Chosen(int actors, int count, const std::vector<int>& street, int first_id = 1, std::vector<int> used = {}) {
  std::vector<int> looks;
  for (int i = 0; i < actors; ++i) {
    looks.push_back(FirstLook(count, street, used, -1, static_cast<uint32_t>(first_id + i)));
    used.push_back(looks.back());
  }
  return looks;
}
size_t Different(const std::vector<int>& looks) { return std::set<int>(looks.begin(), looks.end()).size(); }

// The one look of the model the street wore is everybody's: people of one uniform are alike.
void TheStreetsOnlyLookIsKept() {
  CHECK(FirstLook(4, {2}, {}, -1, 7) == 2);
  CHECK(FirstLook(272, {25}, {}, 3, 1) == 25);
  CHECK(Chosen(6, 9, {3}) == std::vector<int>(6, 3));
}

// The people of a bank, 7 of one model with 8 looks seen on the street: no two alike, and every look one of those seen.
void NoTwinsAmongThoseSeen() {
  const std::vector<int> street = {0, 1, 2, 4, 5, 6, 7, 8};
  for (int first = 1; first < 200; ++first) {
    const std::vector<int> looks = Chosen(7, 9, street, first);
    CHECK(Different(looks) == 7);
    for (const int look : looks) CHECK(std::find(street.begin(), street.end(), look) != street.end());
  }
}

// Nothing seen: ten officers of a model with 19 looks are ten different ones, and so when the only look in memory is one the
// film brought itself.
void NobodySeen() {
  CHECK(Different(Chosen(10, 19, {})) == 10);
  StreetLooks street;
  const uint64_t officer = 77;
  street.See(officer, {});
  CHECK(street.Of(officer).empty());
  street.Gave(officer, 14);
  street.See(officer, {14});   // another film: the last one's look is still in memory
  CHECK(street.Of(officer).empty());
  const int next = FirstLook(19, street.Of(officer), {14}, -1, 22);
  CHECK(next >= 0 && next < 19 && next != 14);
  // Gone from memory and in it again: the street's own.
  street.See(officer, {2});
  street.See(officer, {14, 2});
  CHECK(street.Of(officer) == (std::vector<int>{14, 2}));
  CHECK(street.Of(78).empty());
}

// More of them than the street wore: the rest get looks nobody has, and with every look taken the fewest twins.
void MoreThanWereSeen() {
  const std::vector<int> looks = Chosen(8, 10, {3, 7});
  CHECK(Different(looks) == 8);
  CHECK(std::set<int>(looks.begin(), looks.begin() + 2) == (std::set<int>{3, 7}));
  const std::vector<int> crowd = Chosen(12, 5, {});
  for (int look = 0; look < 5; ++look) {
    const auto times = std::count(crowd.begin(), crowd.end(), look);
    CHECK(times == 2 || times == 3);
  }
  // Those a recording read count as taken.
  CHECK(Different(Chosen(3, 5, {}, 1, {0, 1})) == 3);
  for (const int look : Chosen(3, 5, {}, 1, {0, 1})) CHECK(look > 1);
}

// The same film opened again comes out the same. A ped keeps the look it was made in, when that is as good.
void TheSameEachTime() {
  CHECK(Chosen(9, 19, {1, 4, 6}, 20) == Chosen(9, 19, {1, 4, 6}, 20));
  CHECK(FirstLook(19, {}, {1, 2}, 9, 5) == 9);
  CHECK(FirstLook(19, {}, {1, 9}, 9, 5) != 9);
  CHECK(FirstLook(19, {4, 6}, {}, 9, 5) != 9);
}

// Lucia and Jason keep the look the game made them in, in the first film of a session and in every one after it: with nothing
// of theirs in memory but what the film before gave them, any of their 272 and 232 would be as good to the rest of the rule.
void TheLeadsKeepTheirOwn() {
  const uint64_t lucia = ModelKey(kLuciaModel), jason = ModelKey(kJasonModel);
  StreetLooks street;
  for (int film = 0; film < 5; ++film) {
    street.See(lucia, film == 0 ? std::vector<int>{} : std::vector<int>{0});
    CHECK(street.Of(lucia).empty());
    for (const int id : {4, 5, 39}) {
      CHECK(LookToKeep(lucia, 272, street, {}, 0, false, id) == 0);
      CHECK(LookToKeep(jason, 232, street, {}, 0, false, id) == 0);
    }
    street.Gave(lucia, 0);
  }
  // Not known what it was made in: the first. And neither the street nor another of them in the film changes it.
  CHECK(LookToKeep(lucia, 272, street, {}, -1, false, 4) == 0);
  CHECK(LookToKeep(lucia, 272, street, {}, 400, false, 4) == 0);
  street.See(lucia, {25});
  CHECK(LookToKeep(lucia, 272, street, {0}, 0, false, 4) == 0);
  CHECK(LookToKeep(lucia, 272, street, {}, 3, false, 4) == 3);
  CHECK(LookToKeep(lucia, 0, street, {}, 0, false, 4) == -1);
}

// Everybody else: the street's looks first; the look their ped was made in where that is as good, so that nobody is seen to
// change a second after they came; and one added by hand has nothing to do with the street.
void NobodyChangesForNothing() {
  const uint64_t officer = 77;
  StreetLooks street;
  street.See(officer, {});
  CHECK(LookToKeep(officer, 19, street, {1, 2}, 9, false, 5) == 9);
  CHECK(LookToKeep(officer, 19, street, {1, 9}, 9, false, 5) != 9);
  CHECK(LookToKeep(officer, 19, street, {1, 9}, 9, true, 5) != 9);
  street.See(officer, {4, 6});
  CHECK(LookToKeep(officer, 19, street, {}, 6, false, 5) == 6);
  const int seen = LookToKeep(officer, 19, street, {}, 9, false, 5);
  CHECK(seen == 4 || seen == 6);
  CHECK(LookToKeep(officer, 19, street, {}, 9, true, 5) == 9);
  street.See(officer, {4});
  CHECK(LookToKeep(officer, 19, street, {4, 4}, 9, false, 5) == 4);
}

// Whether somebody chose the look an actor has, or the film gave it by itself.
void WhoChoseTheLook() {
  Item actor;
  CHECK(!LookChosen(actor));
  GiveLook(&actor, 25);
  CHECK(actor.outfit == 25 && !LookChosen(actor));
  actor.outfit = 3;
  CHECK(LookChosen(actor));
  GiveLook(&actor, 8);
  CHECK(actor.outfit == 8 && !LookChosen(actor));
}

void AModelWithoutLooks() {
  CHECK(FirstLook(0, {}, {}, -1, 1) == -1);
  CHECK(FirstLook(-1, {0}, {}, -1, 1) == -1);
  CHECK(FirstLook(1, {}, {0, 0}, -1, 99) == 0);
  for (uint32_t seed = 0; seed < 20; ++seed) {   // looks out of the model's range are not taken
    const int look = FirstLook(3, {9, -1}, {7, -2}, 12, seed);
    CHECK(look >= 0 && look < 3);
  }
}

// Whose looks count as taken: other actors of the model, however it is written.
void WhoseLooksAreTaken() {
  Shot shot;
  const auto add = [&](int id, const char* kit, int outfit) {
    Item item;
    item.id = id;
    item.kind = ItemKind::Actor;
    item.kit = kit;
    item.outfit = outfit;
    shot.items.push_back(item);
  };
  add(1, "s_m_y_cop_00", 0);
  add(2, "s_m_y_cop_00", 5);
  add(3, "s_m_y_cop_01", 6);
  add(4, "s_m_y_cop_00", 0);
  add(5, "s_m_y_cop_00", 5);
  CHECK(LooksInUse(shot, shot.items[0]) == (std::vector<int>{4, 4}));
  CHECK(LooksInUse(shot, shot.items[1]) == (std::vector<int>{4}));
  CHECK(LooksInUse(shot, shot.items[2]).empty());
}

// Which of its model's looks a ped wears, by the key of the first record it is made of.
void TheLookAPedWears() {
  const std::vector<uint32_t> ids = {0xA1, 0xB2, 0xC3, 0xD4};
  const uint32_t filed = 0x5150;
  LookSeen seen = LookSeen::Unread;
  CHECK(LookWorn({0xA1, filed, kLookAsset}, ids, filed, &seen) == 0 && seen == LookSeen::Listed);
  CHECK(LookWorn({0xD4, filed, kLookAsset}, ids, filed, &seen) == 3 && seen == LookSeen::Listed);
  CHECK(LookWorn({0xEE, filed, kLookAsset}, ids, filed, &seen) == -1 && seen == LookSeen::NotListed);
  // The same number filed under another model's looks, and one that is no look at all.
  CHECK(LookWorn({0xB2, filed + 1, kLookAsset}, ids, filed, &seen) == -1 && seen == LookSeen::NotListed);
  CHECK(LookWorn({0xB2, filed, 1}, ids, filed, &seen) == -1 && seen == LookSeen::NotListed);
  // Built again as a whole: it names no look, whatever its number.
  CHECK(LookWorn({0xB2, filed, kBuiltAsset}, ids, filed, &seen) == -1 && seen == LookSeen::Built);
  CHECK(LookWorn({}, ids, filed, &seen) == -1);
  CHECK(LookWorn({0xB2, 0, kLookAsset}, ids, 0, &seen) == -1);   // a model with no looks
}

// Who of a story's cutscene names no look: six times is all anybody is asked, but for one of the story while they are read by
// pieces, who is asked on, more slowly, and whose pieces are read where what the game said is no look.
void AskedForTheLookAgain() {
  int asked = 0;
  double last = 0;
  for (double now = 0; now < 60; now += 0.1) {
    if (!LookReadAgain(asked, false) || (asked > 0 && now < last)) continue;
    last = now + LookReadAgainIn(asked++, false);
  }
  CHECK(asked == 6);
  asked = 0;
  for (double now = 0; now < 60; now += 0.1) {
    if (!LookReadAgain(asked, true) || (asked > 0 && now < last)) continue;
    last = now + LookReadAgainIn(asked++, true);
  }
  CHECK(asked >= 30 && asked <= 36);
  CHECK(PiecesReadToo(LookSeen::Built, true) && PiecesReadToo(LookSeen::NotListed, true));
  CHECK(!PiecesReadToo(LookSeen::Listed, true) && !PiecesReadToo(LookSeen::Unread, true));
  CHECK(!PiecesReadToo(LookSeen::Built, false));
  CHECK(kStoryPeopleByPieces);   // story/cutscene cast clothes read by pieces (core/look_worn.h)
  CHECK(WhyNoLook(LookSeen::Built) != WhyNoLook(LookSeen::NotListed) && WhyNoLook(LookSeen::Unread) != WhyNoLook(LookSeen::Built));
}

}  // namespace

int main() {
  TheStreetsOnlyLookIsKept();
  NoTwinsAmongThoseSeen();
  NobodySeen();
  MoreThanWereSeen();
  TheSameEachTime();
  TheLeadsKeepTheirOwn();
  NobodyChangesForNothing();
  WhoChoseTheLook();
  AModelWithoutLooks();
  WhoseLooksAreTaken();
  TheLookAPedWears();
  AskedForTheLookAgain();
  return test::Finish("first_look_tests");
}
