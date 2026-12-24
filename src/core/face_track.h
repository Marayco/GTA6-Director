#pragma once

// An actor's face over the film: at each of its keys the face it has from there on, until the next one. A face is one of
// the game's own face clips (data/faces.txt, read as performances are: core/game_performances.h) played over and over on
// the face alone, over whatever the body does. The moment of it shown follows from the film's time, so a film played,
// scrubbed or exported twice shows the same face at the same frame.

#include <string>
#include <string_view>
#include <vector>

#include "core/film.h"

namespace gta6d {

class Document;

// The path of a face in a film: "Faces/<folder>/<title>".
inline constexpr const char* kFaceRoot = "Faces/";

// In the order of their frames, none before frame 0, one at a frame (the later in the list stays), and none that says
// again what the one before it says.
void SettleFaces(std::vector<FaceKey>* faces);

// The key whose face the actor has at `frame`: null before the first, and where a key gives the face back to the game.
const FaceKey* FaceAt(const std::vector<FaceKey>& faces, double frame);

// Where in its clip (0 to 1) the face of `key` is at the film's `frame`: a loop starts over past its end, anything else
// stays on its last moment. A clip of no length (a pose) is at 0.
double FacePhase(const FaceKey& key, double frame, int fps, float seconds, bool loops);

// Cuts the keys to the frames [first, end) and counts them from `first`: the face the actor has at `first` begins there,
// as far into its clip as it was.
void TrimFaces(std::vector<FaceKey>* faces, int first, int end, int fps);

// Gives an actor a face from `frame` on (empty: the game's own again), or takes the key at `frame` away. One step of Undo
// each; false when nothing changed.
bool SetFace(Document* doc, int actor, int frame, const std::string& face, int in = 0, std::string_view gesture = {});
bool RemoveFace(Document* doc, int actor, int frame);

}  // namespace gta6d
