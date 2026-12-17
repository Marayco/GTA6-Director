#pragma once

// A two-person act (core/duo_acts.h: a fight, a chase, one threatening the other) on the timeline: a clip
// on the row of the actor who leads it, its label "Acts/<act>/<the other's item>".
// An act was only started by hand then: it never ended, so the two stayed in it through every play (the
// one's walk never played again), and while it lasted the world ran with the film stopped. On the timeline
// it begins and ends where its clip does, and the two are back on their marks after it.

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/duo_acts.h"
#include "core/film.h"

namespace gta6d {

inline constexpr std::string_view kActFolder = "Acts/";

inline bool IsActPath(const std::string& label) { return label.compare(0, kActFolder.size(), kActFolder) == 0; }

inline std::string ActClipLabel(std::string_view id, int partner) {
  return std::string(kActFolder) + std::string(id) + "/" + std::to_string(partner);
}

// The act and the other actor a clip's label names; false for a label that is no act of core/duo_acts.h.
inline bool ParseActClip(const std::string& label, std::string* id, int* partner) {
  if (!IsActPath(label)) return false;
  const size_t slash = label.find('/', kActFolder.size());
  if (slash == std::string::npos || slash + 1 >= label.size()) return false;
  const std::string act = label.substr(kActFolder.size(), slash - kActFolder.size());
  if (!FindDuoAct(act)) return false;
  int other = 0;
  for (size_t i = slash + 1; i < label.size(); ++i) {
    if (label[i] < '0' || label[i] > '9' || other > 100000000) return false;
    other = other * 10 + (label[i] - '0');
  }
  if (other <= 0) return false;
  if (id) *id = act;
  if (partner) *partner = other;
  return true;
}

// One actor's part in an act at a moment of the film.
struct ActPart {
  std::string id;      // "threaten"
  int partner = 0;     // the other actor's item
  bool leads = false;  // its clip is this actor's: it plays the act's first part
  int start = 0;       // where the clip begins
};

// Every actor in an act at `frame`: the one whose clip it is leads, the other follows. Clips are taken in the order
// they began (then by item): an actor already in an act is in that one, and a later act with it is none. An act whose
// other actor is not in the shot is none.
inline std::map<int, ActPart> ActsAt(const Shot& shot, double frame) {
  const auto actor = [&](int id) {
    for (const Item& item : shot.items) {
      if (item.id == id && item.kind == ItemKind::Actor) return true;
    }
    return false;
  };
  struct Lead {
    int item = 0;
    ActPart part;
  };
  std::vector<Lead> leads;
  for (const Item& item : shot.items) {
    if (item.kind != ItemKind::Actor) continue;
    for (const Clip& clip : item.clips) {
      if (frame < static_cast<double>(clip.start) || frame >= static_cast<double>(clip.start + clip.length)) continue;
      std::string id;
      int partner = 0;
      if (!ParseActClip(clip.label, &id, &partner) || partner == item.id || !actor(partner)) continue;
      leads.push_back({item.id, ActPart{id, partner, true, clip.start}});
    }
  }
  std::stable_sort(leads.begin(), leads.end(), [](const Lead& a, const Lead& b) {
    return a.part.start != b.part.start ? a.part.start < b.part.start : a.item < b.item;
  });
  std::map<int, ActPart> out;
  for (const Lead& lead : leads) {
    if (out.count(lead.item) || out.count(lead.part.partner)) continue;
    out[lead.item] = lead.part;
    out[lead.part.partner] = ActPart{lead.part.id, lead.item, false, lead.part.start};
  }
  return out;
}

// What the timeline calls an act's clip: "Threatens Hank", "Fight with Hank".
inline std::string ActClipTitle(const std::string& label, const std::string& partner_name) {
  std::string id;
  int partner = 0;
  if (!ParseActClip(label, &id, &partner)) return label;
  const std::string with = partner_name.empty() ? "actor " + std::to_string(partner) : partner_name;
  if (id == "attack") return "Attacks " + with;
  if (id == "chase") return "Chases " + with;
  if (id == "threaten") return "Threatens " + with;
  if (id == "finish") return "Attacks " + with + " on the ground";
  if (id == "knock-out") return "Stands over " + with + ", knocked out";
  return "Fights " + with;
}

}  // namespace gta6d
