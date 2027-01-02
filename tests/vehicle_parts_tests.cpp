#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/vehicle_parts.h"

using namespace gta6d;

namespace {

constexpr uint32_t kPrimaryPaint = 0xFDB508CBu;
constexpr uint32_t kSecondaryPaint = 0x96853611u;
constexpr uint32_t kRoof = 0xBC96A7E5u;

const Item* Find(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

size_t IndexOf(uint32_t slot) {
  const std::vector<LookSlot>& slots = LookSlots();
  for (size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].slot == slot) return i;
  }
  return slots.size();
}

// The slots are those of a look: none twice, the paints among them, none of how it drives.
void TestTheSlotsAreThoseOfALook() {
  const std::vector<LookSlot>& slots = LookSlots();
  CHECK(slots.size() == 168);
  CHECK(LookSlotName(0x3B15E7E2u) && std::string(LookSlotName(0x3B15E7E2u)) == "Roof Light Bar");
  CHECK(LookSlotName(0x1B69FD33u) && std::string(LookSlotName(0x1B69FD33u)) == "Aux Sirens");
  CHECK(LookSlotName(0x2964C66Au) && std::string(LookSlotName(0x2964C66Au)) == "Emergency Lights");
  std::set<uint32_t> seen;
  for (const LookSlot& one : slots) {
    CHECK(seen.insert(one.slot).second);
    CHECK(one.name && one.name[0]);
  }
  CHECK(LookSlotName(kPrimaryPaint) && std::string(LookSlotName(kPrimaryPaint)) == "Primary Paint");
  CHECK(LookSlotName(kSecondaryPaint) != nullptr);
  CHECK(LookSlotName(kRoof) && std::string(LookSlotName(kRoof)) == "Roof");
  CHECK(LookSlotName(0x12345678u) == nullptr);
  // Engine, brakes, transmission, suspension, engine tune (Kerosene's Performance group) are not slots of a look.
  for (uint32_t slot : {0x1324C9DAu, 0x3A25339Au, 0x03BC4FB4u, 0xE6DE018Fu, 0xFB1F80FFu}) CHECK(LookSlotName(slot) == nullptr);
  // Nor are damage scale, spec level, rental and wear lock (its Advanced group), which keeps only dirt and wear.
  CHECK(LookSlotName(0x18824E6Bu) && LookSlotName(0x75939B79u) && LookSlotName(0x4240F27Eu) && LookSlotName(0x6333473Du));
  for (uint32_t slot : {0xEEBEF1A2u, 0xF634926Du, 0x3BE4D2CCu, 0x5F826643u}) CHECK(LookSlotName(slot) == nullptr);
  // The performance slots (engine, brakes, transmission, suspension) are left out: a film keeps how a vehicle
  // looks, not what it was tuned to.
  for (const LookSlot& one : slots) {
    const std::string name = one.name;
    CHECK(name != "Engine" && name != "Brakes" && name != "Transmission" && name != "Suspension" && name != "Turbo");
  }
}

// What the game answers: an item, nothing (0), or the slot itself when it cannot say (Kerosene).
void TestAnAnswerIsAPartOnlyWhenItIsAnItem() {
  CHECK(KnownPart(kPrimaryPaint, 0xD03471E1u));
  CHECK(!KnownPart(kPrimaryPaint, 0));
  CHECK(!KnownPart(kPrimaryPaint, kPrimaryPaint));
  CHECK(!KnownPart(kPrimaryPaint, 0xFFFFFFFFu));   // the vehicle has gone: a look of such parts would go into the film
}

void TestTheLookReadIsItsParts() {
  std::vector<uint32_t> answers(LookSlots().size(), 0);
  answers[IndexOf(kPrimaryPaint)] = 0xD03471E1u;
  answers[IndexOf(kSecondaryPaint)] = kSecondaryPaint;   // the slot back: unknown, no part
  answers[IndexOf(kRoof)] = 0x11111111u;
  const std::vector<VehiclePart> look = LookOf(answers);
  CHECK(look.size() == 2);
  CHECK(look.size() == 2 && look[0].slot == kPrimaryPaint && look[0].item == 0xD03471E1u);
  CHECK(look.size() == 2 && look[1].slot == kRoof && look[1].item == 0x11111111u);
  // Fewer answers than slots: the rest are not read.
  CHECK(LookOf({}).empty());
  CHECK(LookOf({0xD03471E1u}).size() == (LookSlots()[0].slot == 0xD03471E1u ? 0u : 1u));
}

// Making a vehicle look as it did: what differs comes off and goes on, the rest stays.
void TestTheChangesMakeTheLook() {
  const std::vector<VehiclePart> wanted = {{kPrimaryPaint, 0xA1u}, {kRoof, 0xB2u}};
  CHECK(PartChanges(wanted, wanted).empty());
  const std::vector<VehiclePart> now = {{kPrimaryPaint, 0xC3u}, {kSecondaryPaint, 0xD4u}};
  const std::vector<PartChange> changes = PartChanges(wanted, now);
  CHECK(changes.size() == 3);
  bool paint = false, roof = false, second = false;
  for (const PartChange& change : changes) {
    if (change.slot == kPrimaryPaint) paint = change.remove == 0xC3u && change.fit == 0xA1u;
    if (change.slot == kRoof) roof = change.remove == 0 && change.fit == 0xB2u;
    // Wanted empty: what is there comes off.
    if (change.slot == kSecondaryPaint) second = change.remove == 0xD4u && change.fit == 0;
  }
  CHECK(paint && roof && second);
  // A slot that is no slot of a look is never touched.
  CHECK(PartChanges({{0x12345678u, 0xE5u}}, {}).empty());
}

// The look is saved with the film and read back; what is not two whole numbers from 1 to 2^32-1 goes, and of
// two parts in one slot the later wins.
void TestASavedFilmKeepsTheLook() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  if (Item* edit = doc.EditItem(car, "look")) edit->parts = {{kPrimaryPaint, 0xD03471E1u}, {kRoof, 0xFFFFFFFFu}};
  Film read;
  std::string error;
  const std::string text = FilmToText(doc.film());
  CHECK(FilmFromText(text, &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id == car) {
      CHECK(item.parts.size() == 2);
      CHECK(item.parts.size() == 2 && item.parts[0].slot == kPrimaryPaint && item.parts[0].item == 0xD03471E1u);
      CHECK(item.parts.size() == 2 && item.parts[1].item == 0xFFFFFFFFu);
    }
    if (item.id == ann) CHECK(item.parts.empty());
  }
  // A vehicle without a look writes none.
  Document plain(GameFilm());
  plain.AddItem(ItemKind::Vehicle, "Speedo");
  CHECK(FilmToText(plain.film()).find("\"parts\"") == std::string::npos);

  std::string bad = text;
  const std::string good = "[" + std::to_string(kPrimaryPaint) + ", " + std::to_string(0xD03471E1u) + "]";
  const size_t at = bad.find(good);
  CHECK(at != std::string::npos);
  if (at != std::string::npos) {
    bad.replace(at, good.size(), good + ",[" + std::to_string(kPrimaryPaint) + ",7],[0,5],[5,4294967296],[1.5,2],[9],\"x\"");
  }
  CHECK(FilmFromText(bad, &read, &error));
  for (const Item& item : read.shots[0].items) {
    if (item.id != car) continue;
    CHECK(item.parts.size() == 2);
    CHECK(!item.parts.empty() && item.parts[0].slot == kPrimaryPaint && item.parts[0].item == 7);
  }
}

// The look the game gave a vehicle is learnt, not edited: it is in every step to undo and redo, no step is
// made for it, and the film counts as changed.
void TestALearntLookStaysThroughUndo() {
  Document doc(GameFilm());
  const int car = doc.AddItem(ItemKind::Vehicle, "Banshee");
  if (Item* edit = doc.EditItem(car, "Move")) edit->position[0] = 4.0f;
  doc.MarkSaved();
  const bool could_undo = doc.CanUndo();
  CHECK(doc.AmendItem(car, [](Item* item) { item->parts = {{kPrimaryPaint, 0xA1u}}; }));
  CHECK(doc.dirty());
  CHECK(doc.CanUndo() == could_undo);
  CHECK(Find(doc, car) && Find(doc, car)->parts.size() == 1);
  CHECK(doc.Undo());
  CHECK(Find(doc, car) && Find(doc, car)->position[0] != 4.0f && Find(doc, car)->parts.size() == 1);
  CHECK(doc.Redo());
  CHECK(Find(doc, car) && Find(doc, car)->position[0] == 4.0f && Find(doc, car)->parts.size() == 1);
  CHECK(!doc.AmendItem(999, [](Item*) {}));
  // Another version of the vehicle is another model: the amend is told each item as it is, and leaves one of
  // another kit as it is.
  if (Item* edit = doc.EditItem(car, "Change vehicle version")) {
    edit->kit = "other";
    edit->parts.clear();
  }
  CHECK(doc.AmendItem(car, [](Item* item) {
    if (item->kit == "other" && item->parts.empty()) item->parts = {{kRoof, 0xB2u}};
  }));
  CHECK(Find(doc, car) && Find(doc, car)->parts.size() == 1 && Find(doc, car)->parts[0].slot == kRoof);
  CHECK(doc.Undo());
  CHECK(Find(doc, car) && Find(doc, car)->parts.size() == 1 && Find(doc, car)->parts[0].slot == kPrimaryPaint);
}

}  // namespace

int main() {
  TestTheSlotsAreThoseOfALook();
  TestAnAnswerIsAPartOnlyWhenItIsAnItem();
  TestTheLookReadIsItsParts();
  TestTheChangesMakeTheLook();
  TestASavedFilmKeepsTheLook();
  TestALearntLookStaysThroughUndo();
  return test::Finish("vehicle_parts_tests");
}
