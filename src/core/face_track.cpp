#include "core/face_track.h"

#include <algorithm>
#include <cmath>


namespace gta6d {
namespace {

const Item* ActorOf(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id && item.kind == ItemKind::Actor) return &item;
  }
  return nullptr;
}

}  // namespace

void SettleFaces(std::vector<FaceKey>* faces) {
  for (FaceKey& key : *faces) {
    key.frame = std::max(0, key.frame);
    key.in = std::max(0, key.in);
    key.pace = std::isfinite(key.pace) ? std::clamp(key.pace, 0.0f, 4.0f) : 1.0f;
    key.amount = std::isfinite(key.amount) ? std::clamp(key.amount, 0.0f, 1.0f) : 1.0f;
  }
  std::stable_sort(faces->begin(), faces->end(), [](const FaceKey& a, const FaceKey& b) { return a.frame < b.frame; });
  std::vector<FaceKey> kept;
  for (const FaceKey& key : *faces) {
    if (!kept.empty() && kept.back().frame == key.frame) kept.pop_back();
    // Nothing before the first key is the game's own face already.
    if (key.face.empty() && (kept.empty() || kept.back().face.empty())) continue;
    kept.push_back(key);
  }
  *faces = std::move(kept);
}

const FaceKey* FaceAt(const std::vector<FaceKey>& faces, double frame) {
  const FaceKey* now = nullptr;
  for (const FaceKey& key : faces) {
    if (key.frame > frame) break;
    now = &key;
  }
  return now && !now->face.empty() ? now : nullptr;
}

double FacePhase(const FaceKey& key, double frame, int fps, float seconds, bool loops) {
  if (!(seconds > 0) || fps <= 0) return 0;
  const double into = key.in / 60.0 + std::max(0.0, frame - key.frame) / fps * key.pace;
  const double rounds = into / seconds;
  return loops ? rounds - std::floor(rounds) : std::min(rounds, 1.0);
}

void TrimFaces(std::vector<FaceKey>* faces, int first, int end, int fps) {
  std::vector<FaceKey> kept;
  if (const FaceKey* now = FaceAt(*faces, first)) {
    FaceKey begins = *now;
    if (fps > 0) begins.in += static_cast<int>(std::lround((first - now->frame) * 60.0 / fps * now->pace));
    begins.frame = 0;
    kept.push_back(begins);
  }
  for (FaceKey key : *faces) {
    if (key.frame <= first || key.frame >= end) continue;
    key.frame -= first;
    kept.push_back(key);
  }
  *faces = std::move(kept);
  SettleFaces(faces);
}

bool SetFace(Document* doc, int actor, int frame, const std::string& face, int in, std::string_view gesture) {
  const Item* who = ActorOf(*doc, actor);
  if (!who) return false;
  std::vector<FaceKey> faces = who->faces;
  FaceKey key{frame, face, in};
  // One set again keeps its pace and how much of it shows.
  for (const FaceKey& was : faces) {
    if (was.frame == frame && was.face == face) {
      key.pace = was.pace;
      key.amount = was.amount;
    }
  }
  faces.push_back(key);
  SettleFaces(&faces);
  if (faces == who->faces) return false;
  const size_t cut = face.rfind('/');
  const std::string title = face.empty() ? "the game's own face" : face.substr(cut == std::string::npos ? 0 : cut + 1);
  if (Item* edit = doc->EditItem(actor, who->name + ": " + title, gesture)) edit->faces = std::move(faces);
  if (gesture.empty()) doc->EndGesture();
  return true;
}

bool RemoveFace(Document* doc, int actor, int frame) {
  const Item* who = ActorOf(*doc, actor);
  if (!who) return false;
  std::vector<FaceKey> faces;
  for (const FaceKey& key : who->faces) {
    if (key.frame != frame) faces.push_back(key);
  }
  SettleFaces(&faces);
  if (faces == who->faces) return false;
  if (Item* edit = doc->EditItem(actor, who->name + ": face key removed")) edit->faces = std::move(faces);
  doc->EndGesture();
  return true;
}

}  // namespace gta6d
