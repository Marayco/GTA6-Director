#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/vehicle_parts.h"
#include "core/vehicle_shop.h"

using namespace gta6d;

namespace {

constexpr uint32_t kPrimaryPaint = 0xFDB508CBu;
constexpr uint32_t kSecondaryPaint = 0x96853611u;
constexpr uint32_t kRims = 0x975AC445u;
constexpr uint32_t kRoof = 0xBC96A7E5u;

ShopPart Paint(uint32_t item, uint8_t r, uint8_t g, uint8_t b, std::string name = {}) {
  ShopPart part;
  part.item = item;
  part.colour = true;
  part.r = r;
  part.g = g;
  part.b = b;
  part.name = std::move(name);
  return part;
}

ShopPart Thing(uint32_t item, std::string name = {}) {
  ShopPart part;
  part.item = item;
  part.name = std::move(name);
  return part;
}

// Every slot of a look has its mod shop's group; the paints are in Paint and the rims in Wheels.
void TestEverySlotHasAGroup() {
  int in_group[kLookGroups] = {};
  for (const LookSlot& one : LookSlots()) {
    const int group = static_cast<int>(one.group);
    CHECK(group >= 0 && group < kLookGroups);
    if (group >= 0 && group < kLookGroups) ++in_group[group];
  }
  CHECK(FindLookSlot(kPrimaryPaint) && FindLookSlot(kPrimaryPaint)->group == LookGroup::Paint);
  CHECK(FindLookSlot(kRims) && FindLookSlot(kRims)->group == LookGroup::Wheels);
  CHECK(FindLookSlot(kRoof) != nullptr);
  CHECK(FindLookSlot(0x1324C9DAu) == nullptr);   // the engine: how it drives, no look
  for (int group = 0; group < kLookGroups; ++group) {
    CHECK(in_group[group] > 0);
    CHECK(std::string(LookGroupName(static_cast<LookGroup>(group))).size() > 0);
  }
}

// The names file: P lines only, the game's markup gone, a bad line passed over.
void TestTheNamesAreReadAndCleaned() {
  PartNames names;
  names.Load(
      "# a header\n"
      "S|975AC445|Wheels & Tires|Rims\r\n"
      "P|00022AE1|Poly\r\n"
      "P|1C4C9000|Multispoke 10~case_lower~s~case_end~ SUV Rims\n"
      "P|zz|Broken\n"
      "P||Empty\n"
      "P|0011C240|Modern Side Steps");
  CHECK(names.size() == 3);
  CHECK(names.Find(0x00022AE1u) && *names.Find(0x00022AE1u) == "Poly");
  CHECK(names.Find(0x1C4C9000u) && *names.Find(0x1C4C9000u) == "Multispoke 10s SUV Rims");
  CHECK(names.Find(0x0011C240u) && *names.Find(0x0011C240u) == "Modern Side Steps");
  CHECK(names.Find(0x975AC445u) == nullptr);
  CHECK(CleanPartName("  Two ~s~  Spaces ") == "Two Spaces");
}

// A colour said in words, the way the paint grid's tooltip says it.
void TestColoursInWords() {
  CHECK(ColourWords(0, 0, 0) == "Black");
  CHECK(ColourWords(250, 250, 250) == "White");
  CHECK(ColourWords(170, 172, 175) == "Silver");
  CHECK(ColourWords(200, 20, 20) == "Red");
  CHECK(ColourWords(110, 15, 15) == "Dark Red");
  CHECK(ColourWords(20, 75, 225) == "Blue");
  CHECK(ColourWords(90, 50, 20) == "Brown");
  CHECK(ColourHex(139, 30, 30) == "#8B1E1E");
}

// A paint named only by its number in a list is called by its colour; a named one by its name; a part with no name by
// its slot and place.
void TestWhatAPartIsCalled() {
  CHECK(PartLabel(Paint(1, 139, 30, 30, "Paint 57"), kPrimaryPaint, 0) == "Dark Red #8B1E1E");
  CHECK(PartLabel(Paint(1, 139, 30, 30), kPrimaryPaint, 0) == "Dark Red #8B1E1E");
  CHECK(PartLabel(Paint(1, 46, 139, 87, "Jade"), kPrimaryPaint, 0) == "Jade");
  CHECK(PartLabel(Thing(7, "Ducktail Spoiler"), kRoof, 2) == "Ducktail Spoiler");
  CHECK(PartLabel(Thing(7), kRims, 2) == "Rims 3");
  CHECK(PartLabel(Thing(0), kRims, 0) == "None");
  ShopSlot rims;
  rims.slot = kRims;
  rims.parts = {Thing(5, "Poly"), Thing(6)};
  CHECK(PartLabelIn(&rims, 6) == "Rims 2");
  CHECK(PartLabelIn(&rims, 0) == "None");
  CHECK(PartLabelIn(&rims, 0xABCDu) == "Its own");
  CHECK(PartLabelIn(nullptr, 5) == "Its own");
}

// A part changed in a look: the slot's part replaced, put in, or taken out; the others as they were, in LookSlots'
// order; a part in a slot that is no slot of a look kept.
void TestAPartChangedInALook() {
  const std::vector<VehiclePart> look = {{kPrimaryPaint, 0x11u}, {kRoof, 0x22u}, {0x12345678u, 0x33u}};
  std::vector<VehiclePart> changed = WithPart(look, kPrimaryPaint, 0x44u);
  CHECK(PartIn(changed, kPrimaryPaint) == 0x44u);
  CHECK(PartIn(changed, kRoof) == 0x22u);
  CHECK(PartIn(changed, 0x12345678u) == 0x33u);
  CHECK(changed.size() == 3);
  changed = WithPart(look, kSecondaryPaint, 0x55u);
  CHECK(changed.size() == 4);
  CHECK(PartIn(changed, kSecondaryPaint) == 0x55u);
  // Primary comes before secondary in LookSlots: the order is LookSlots', not the order of asking.
  CHECK(!changed.empty() && changed[0].slot == kPrimaryPaint);
  changed = WithPart(look, kRoof, 0);
  CHECK(changed.size() == 2);
  CHECK(PartIn(changed, kRoof) == 0);
  CHECK(WithPart(look, kPrimaryPaint, 0x11u) == look);
  // An empty look takes its first part.
  CHECK(WithPart({}, kRims, 0x99u).size() == 1);
  CHECK(WithPart({}, kRims, 0).empty());
}

// The paints in the colour wheel's order, greys first; the nearest paint to a colour is the one a person would pick.
void TestPaintsByColour() {
  std::vector<ShopPart> parts = {Paint(1, 20, 75, 225), Paint(2, 250, 250, 250), Paint(3, 200, 20, 20), Thing(4),
                                 Paint(5, 10, 10, 10), Paint(6, 110, 225, 40), Paint(7, 110, 15, 15)};
  ShopSlot slot;
  slot.slot = kPrimaryPaint;
  slot.parts = parts;
  CHECK(!ColourSlot(slot));
  SortByColour(&parts);
  CHECK(parts.size() == 7);
  CHECK(parts[0].item == 5);   // black
  CHECK(parts[1].item == 2);   // white
  CHECK(parts[2].item == 7);   // dark red before red
  CHECK(parts[3].item == 3);
  CHECK(parts[4].item == 6);   // green
  CHECK(parts[5].item == 1);   // blue
  CHECK(parts[6].item == 4);   // no colour last
  const ShopPart* near = NearestColour(parts, 230, 30, 30);
  CHECK(near && near->item == 3);
  near = NearestColour(parts, 30, 60, 200);
  CHECK(near && near->item == 1);
  CHECK(NearestColour({Thing(1)}, 0, 0, 0) == nullptr);
  slot.parts = {Paint(1, 1, 2, 3), Paint(2, 4, 5, 6)};
  CHECK(ColourSlot(slot));
  slot.parts.clear();
  CHECK(!ColourSlot(slot));
}

// The search in a slot's list: every word, by name, by colour words, case not counted.
void TestSearchingAList() {
  CHECK(PartMatches(Thing(1, "Ducktail Spoiler"), kRoof, 0, ""));
  CHECK(PartMatches(Thing(1, "Ducktail Spoiler"), kRoof, 0, "duck SPOIL"));
  CHECK(!PartMatches(Thing(1, "Ducktail Spoiler"), kRoof, 0, "duck wing"));
  CHECK(PartMatches(Paint(1, 200, 20, 20, "Paint 3"), kPrimaryPaint, 0, "red"));
  CHECK(PartMatches(Paint(1, 46, 139, 87, "Jade"), kPrimaryPaint, 0, "green"));
  CHECK(PartMatches(Thing(1), kRims, 4, "rims 5"));
}

}  // namespace

int main() {
  TestEverySlotHasAGroup();
  TestTheNamesAreReadAndCleaned();
  TestColoursInWords();
  TestWhatAPartIsCalled();
  TestAPartChangedInALook();
  TestPaintsByColour();
  TestSearchingAList();
  return test::Finish("vehicle_shop_tests");
}
