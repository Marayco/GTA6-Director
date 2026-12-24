// An actor's face over the film (core/face_track.h): which it has at a frame, the moment of it, trims, the film's edits and file.

#include <cmath>
#include <string>

#include "check.h"
#include "core/face_track.h"
#include "core/film.h"
#include "core/film_io.h"

using namespace gta6d;

namespace {

bool Near(double a, double b) { return std::fabs(a - b) < 1e-6; }

void TestTheKeys() {
  std::vector<FaceKey> faces{{48, "", 0}, {24, "Faces/Moods/Angry", 0}, {-5, "", 0}, {24, "Faces/Rap/Rapping", 30}};
  SettleFaces(&faces);
  CHECK(faces.size() == 2);   // the later of two at a frame stays; nothing before the first is the game's own already
  CHECK(!FaceAt(faces, 23.9));
  CHECK(FaceAt(faces, 24) && FaceAt(faces, 24)->face == "Faces/Rap/Rapping");
  CHECK(FaceAt(faces, 47.9));
  CHECK(!FaceAt(faces, 48));
}

void TestTheMoment() {
  const FaceKey key{24, "Faces/Rap/Rapping", 30};   // half a second in at frame 24
  CHECK(Near(FacePhase(key, 24, 24, 4, true), 0.125));
  CHECK(Near(FacePhase(key, 48, 24, 4, true), 0.375));
  CHECK(Near(FacePhase(key, 24 + 24 * 4, 24, 4, true), 0.125));   // a round later
  CHECK(Near(FacePhase(key, 24 + 24 * 40, 24, 4, false), 1));     // stays on its last moment
  CHECK(Near(FacePhase(key, 60, 24, 0, true), 0));                // a pose
  CHECK(Near(FacePhase(key, 60, 60, 4, true), FacePhase(key, 60, 60, 4, true)));
}

void TestATrimKeepsTheMoment() {
  std::vector<FaceKey> faces{{24, "Faces/A/One", 0}, {100, "Faces/A/Two", 0}, {200, "", 0}};
  const double before = FacePhase(*FaceAt(faces, 60), 60, 24, 5, true);
  TrimFaces(&faces, 48, 150, 24);
  CHECK(faces.size() == 2);
  CHECK(faces[0].frame == 0 && faces[0].in == 60);
  CHECK(Near(FacePhase(*FaceAt(faces, 12), 12, 24, 5, true), before));
  CHECK(faces[1].frame == 52 && faces[1].face == "Faces/A/Two");
}

void TestTheFilmKeepsThem() {

  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  CHECK(FilmToText(doc.film()).find("\"faces\"") == std::string::npos);   // a film without them is written as before
  CHECK(SetFace(&doc, ann, 10, "Faces/Rap/Rapping", 15));
  CHECK(!SetFace(&doc, ann, 10, "Faces/Rap/Rapping", 15));
  CHECK(SetFace(&doc, ann, 40, ""));
  Film read;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &why));
  const std::vector<FaceKey>* faces = nullptr;
  for (const Item& item : read.shots.front().items)
    if (item.kind == ItemKind::Actor) faces = &item.faces;
  CHECK(faces && faces->size() == 2 && (*faces)[0] == (FaceKey{10, "Faces/Rap/Rapping", 15}) && (*faces)[1].face.empty());
  CHECK(RemoveFace(&doc, ann, 40));
  CHECK(!RemoveFace(&doc, ann, 40));
  doc.Undo();
  for (const Item& item : doc.shot().items)
    if (item.id == ann) CHECK(item.faces.size() == 2);
}

}  // namespace

int main() {
  TestTheKeys();
  TestTheMoment();
  TestATrimKeepsTheMoment();
  TestTheFilmKeepsThem();
  return test::Finish("face_track_tests");
}
