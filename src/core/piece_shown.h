#pragma once

// Whether the game draws a piece somebody wears (GTA VI). To the game a piece has several states, each with a model of its own or
// with none; "base" is the one a piece is put on in. Built together with others (a look, or all that is on built again as a whole)
// one piece may have another go into another of its states, and the model of that one is drawn, or nothing. On its own a piece
// stays as it was put on. The game's list of what somebody wears has all of them, drawn or not: so somebody could have shoes on
// by that list and stand there barefoot (seen 2026-12-29). Read in build 1.0.2.1 at 0x02790C00 (the states), 0x03E4AB30 (the model
// of a state), 0x027A7840 (the list) and 0x027BB3B0 (what is drawn of it). Nothing here knows the game.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace gta6d {

enum class Drawn : uint8_t { Yes, NoModelInState, ModelNotIn, NoParts };
inline const char* WhyNotDrawn(Drawn drawn) {
  switch (drawn) {
    case Drawn::NoModelInState: return "not drawn: that state has no model";
    case Drawn::ModelNotIn: return "not drawn: its model is not in";
    case Drawn::NoParts: return "not drawn: its model has no parts";
    case Drawn::Yes: break;
  }
  return "drawn";
}

struct PieceShown {
  uint32_t item = 0;
  uint32_t asked = 0;      // the state it was put on in
  uint32_t state = 0;      // the one it is in
  Drawn drawn = Drawn::Yes;
  bool covering = false;   // it is worn where clothes are, which have a model: a tattoo may have none and be seen all the same
};

// A piece may have several parts on somebody: it is drawn when one of them is, and in another state when one of them is.
inline void AddPart(const PieceShown& part, std::vector<PieceShown>* pieces) {
  const auto known = std::find_if(pieces->begin(), pieces->end(), [&](const PieceShown& one) { return one.item == part.item; });
  if (known == pieces->end()) {
    pieces->push_back(part);
    return;
  }
  if (part.drawn == Drawn::Yes) known->drawn = Drawn::Yes;
  if (known->state == known->asked) {
    known->asked = part.asked;
    known->state = part.state;
  }
  known->covering = known->covering || part.covering;
}

// What is known of one person's pieces from one look at them to the next.
class ShownPieces {
 public:
  struct Change {
    PieceShown was, is;
  };
  // Seen again: the pieces on before and now that went into another state, or are drawn no more or again.
  std::vector<Change> See(std::vector<PieceShown> pieces) {
    std::vector<Change> changes;
    for (const PieceShown& is : pieces) {
      if (is.drawn == Drawn::Yes) drawn_once_.insert(is.item);
      const auto was = std::find_if(now_.begin(), now_.end(), [&](const PieceShown& one) { return one.item == is.item; });
      if (was != now_.end() && (was->state != is.state || was->drawn != is.drawn)) changes.push_back({*was, is});
    }
    now_ = std::move(pieces);
    return changes;
  }
  // The pieces that should be seen and are not: clothes, one that was drawn on this person before, one in another state.
  std::vector<PieceShown> NotDrawn() const {
    std::vector<PieceShown> out;
    for (const PieceShown& one : now_) {
      if (one.drawn != Drawn::Yes && (one.covering || one.state != one.asked || drawn_once_.count(one.item) != 0)) out.push_back(one);
    }
    return out;
  }

 private:
  std::vector<PieceShown> now_;
  std::set<uint32_t> drawn_once_;
};

// "in state 1A2B3C4D (put on in 44E21C90), not drawn: that state has no model", for the log.
inline std::string StateSaid(const PieceShown& piece) {
  char text[128];
  std::snprintf(text, sizeof text, "in state %08X (put on in %08X), %s", piece.state, piece.asked, WhyNotDrawn(piece.drawn));
  return text;
}

// "81E911FA was drawn and is in state ...", for the log.
inline std::string ChangeSaid(const ShownPieces::Change& change) {
  char text[40];
  std::snprintf(text, sizeof text, "%08X was %s and is ", change.is.item, change.was.drawn == Drawn::Yes ? "drawn" : "not drawn");
  return text + StateSaid(change.is);
}

// Of those not drawn (NotDrawn) the items whose state has no model: these stay so. A model that is not in, or has no parts, may
// still be loading, and putting the piece on again would only take it off for a moment.
inline std::vector<uint32_t> WithoutModel(const std::vector<PieceShown>& hidden) {
  std::vector<uint32_t> items;
  for (const PieceShown& one : hidden) {
    if (one.drawn == Drawn::NoModelInState) items.push_back(one.item);
  }
  return items;
}

// The pieces that are in another state than `base` or were put on in another, for the log ("81E911FA 44E21C90>1A2B3C4D"); empty for
// none, or where the states could not be read.
template <typename Piece>
std::vector<std::string> OtherStates(const std::vector<Piece>& worn, uint32_t base) {
  std::vector<std::string> out;
  for (const Piece& piece : worn) {
    if (piece.state == 0 || (piece.asked == base && piece.state == base)) continue;
    char one[40];
    std::snprintf(one, sizeof one, "%08X %08X>%08X", piece.item, piece.asked, piece.state);
    out.push_back(one);
  }
  return out;
}

// What there is to say, in as many lines as it takes: a line of the log holds 1023 characters with what it begins with
// (plugin/log.cpp), and drops the rest without a word.
inline std::vector<std::string> InLines(const std::vector<std::string>& said, size_t most = 800) {
  std::vector<std::string> lines;
  for (const std::string& one : said) {
    if (lines.empty() || lines.back().size() + 2 + one.size() > most) lines.push_back(one);
    else lines.back() += "; " + one;
  }
  return lines;
}

}  // namespace gta6d
