// Whether a piece somebody wears is drawn (core/piece_shown.h): shoes that are on by the game's list and not to be seen.

#include "core/piece_shown.h"

#include <string>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kBase = 0x44E21C90, kOff = 0x1A2B3C4D;
constexpr uint32_t kHeels = 0x81E911FA, kUnderwear = 0x41102F7B, kInk = 0xFB5899C7, kFeet = 0x500;

PieceShown Heels(uint32_t state = kBase, Drawn drawn = Drawn::Yes) { return {kHeels, kBase, state, drawn, true}; }
// A tattoo has no model of its own, whatever happens to the rest.
const PieceShown kTattoo{kInk, kBase, kBase, Drawn::NoModelInState, false};

void ShoesABakeHides() {
  ShownPieces her;
  CHECK(!her.any());
  CHECK(her.See({Heels(), kTattoo}).empty() && her.any());
  CHECK(her.NotDrawn().empty());   // the tattoo is not one that is missing
  const auto changes = her.See({Heels(kOff, Drawn::NoModelInState), kTattoo});
  CHECK(changes.size() == 1 && changes[0].was.state == kBase && changes[0].is.item == kHeels && changes[0].is.state == kOff);
  const std::vector<PieceShown> hidden = her.NotDrawn();
  CHECK(hidden.size() == 1 && hidden[0].item == kHeels);
  CHECK(StateSaid(hidden[0]) == "in state 1A2B3C4D (put on in 44E21C90), not drawn: that state has no model");
  // Still so: nothing new to say, and hidden all the same.
  CHECK(her.See({Heels(kOff, Drawn::NoModelInState), kTattoo}).empty() && her.NotDrawn().size() == 1);
  CHECK(her.See({Heels(), kTattoo}).size() == 1 && her.NotDrawn().empty());
}

void WhatShouldBeSeen() {
  ShownPieces one;
  // Clothes never drawn are missing from the first look on; a hat only once it was there to see.
  const PieceShown hat{0xC1, kBase, kBase, Drawn::ModelNotIn, false};
  one.See({Heels(kBase, Drawn::ModelNotIn), hat});
  CHECK(one.NotDrawn().size() == 1 && one.NotDrawn()[0].item == kHeels);
  PieceShown seen = hat;
  seen.drawn = Drawn::Yes;
  one.See({seen});
  one.See({hat});
  CHECK(one.NotDrawn().size() == 1 && one.NotDrawn()[0].item == hat.item);
  // Taken off, it is not worn at all.
  CHECK(one.See({kTattoo}).empty() && one.NotDrawn().empty());
}

void APieceOfSeveralParts() {
  std::vector<PieceShown> pieces;
  AddPart({kHeels, kBase, kBase, Drawn::NoParts, false}, &pieces);
  AddPart(Heels(), &pieces);
  AddPart({kFeet, kBase, kOff, Drawn::Yes, false}, &pieces);
  CHECK(pieces.size() == 2 && pieces[0].drawn == Drawn::Yes && pieces[0].covering && pieces[0].state == kBase);
  AddPart(Heels(kOff, Drawn::NoModelInState), &pieces);
  CHECK(pieces.size() == 2 && pieces[0].drawn == Drawn::Yes && pieces[0].state == kOff);
}

void StatesForTheLog() {
  const std::vector<PieceShown> worn = {Heels(), {kUnderwear, kOff, kOff, Drawn::Yes, true}, {kFeet, 0, 0, Drawn::Yes, false},
                                        {kInk, kBase, kOff, Drawn::Yes, false}};
  CHECK(OtherStates(worn, kBase) == "41102F7B 1A2B3C4D>1A2B3C4D, FB5899C7 44E21C90>1A2B3C4D");
  CHECK(OtherStates(std::vector<PieceShown>{Heels()}, kBase).empty());
}

}  // namespace

int main() {
  ShoesABakeHides();
  WhatShouldBeSeen();
  APieceOfSeveralParts();
  StatesForTheLog();
  return test::Finish("piece_shown_tests");
}
