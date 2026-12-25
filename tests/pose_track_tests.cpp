// An actor posed by hand (core/pose_track.h): turns as axis and angle, keys between which they run, trims, a limb that
// reaches for a place, the film's edits and file.

#include <cmath>
#include <string>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/pose_track.h"
#include "core/underneath.h"

using namespace gta6d;

namespace {

bool Near(double a, double b, double by = 1e-3) { return std::fabs(a - b) < by; }
double Apart(const float a[3], const float b[3]) { return std::hypot(std::hypot(a[0] - b[0], a[1] - b[1]), a[2] - b[2]); }

// One joint turned. (Written as nested braces inside CHECK, the compiler gives up.)
std::vector<JointTurn> Only(const char* joint, float x, float y, float z) {
  JointTurn turn;
  turn.joint = joint;
  turn.turn[0] = x;
  turn.turn[1] = y;
  turn.turn[2] = z;
  return {turn};
}

void TestTheJoints() {
  const auto& joints = PoseJoints();
  for (int i = 0; i < static_cast<int>(joints.size()); ++i) {
    const PoseJointKind& one = joints[static_cast<size_t>(i)];
    CHECK(PoseJointOf(one.key) == i);
    CHECK(one.parent < i);
    CHECK(joints[static_cast<size_t>(one.mirror)].mirror == i);
    CHECK(one.bones[0]);
    if (one.mirror != i) CHECK(one.key[0] != joints[static_cast<size_t>(one.mirror)].key[0]);
  }
  CHECK(PoseJointOf("tail") < 0);
}

void TestTheTurns() {
  const float quarter[3] = {0, 0, 90}, x[3] = {1, 0, 0};
  float out[3];
  Turned(QuatOfTurn(quarter), x, out);
  CHECK(Near(out[0], 0) && Near(out[1], 1) && Near(out[2], 0));
  const float some[3] = {20, -35, 50};
  float back[3];
  TurnOfQuat(QuatOfTurn(some), back);
  CHECK(Near(Apart(some, back), 0));
  // b first, then a.
  const float about_x[3] = {90, 0, 0};
  Turned(Times(QuatOfTurn(about_x), QuatOfTurn(quarter)), x, out);
  CHECK(Near(out[2], 1));
  Turned(Times(Back(QuatOfTurn(some)), QuatOfTurn(some)), x, out);
  CHECK(Near(Apart(out, x), 0));
  const float a[3] = {1, 2, 3}, b[3] = {-2, 1, 0.5f}, about[3] = {-1, -2, -3};
  Turned(Between(a, b), a, out);
  const double la = std::sqrt(14.0), lb = std::sqrt(5.25);
  for (int i = 0; i < 3; ++i) CHECK(Near(out[i] / la, b[i] / lb));
  Turned(Between(a, about), a, out);
  CHECK(Near(Apart(out, about), 0));
}

void TestTheNearestTurn() {
  // A turn set past half a circle goes on the way it went, and does not come back round the other side.
  const float was[3] = {0, 0, 170};
  float next[3] = {0, 0, -170};
  NearestTurn(was, next);
  CHECK(Near(next[2], 190));
  const float whole[3] = {0, 0, 350};
  float none[3] = {0, 0, 0};
  NearestTurn(whole, none);
  CHECK(Near(none[2], 360));
  const float still[3] = {0, 0, 10};
  float same[3] = {5, 0, 12};
  NearestTurn(still, same);
  CHECK(Near(same[0], 5) && Near(same[2], 12));
}

void TestTheKeys() {
  std::vector<PoseTrack> pose{{"head", {{20, {0, 0, 40}}, {0, {0, 0, 0}}, {20, {0, 0, 60}}}}, {"hips", {{0, {0, 0, 0}, {0, 0, 50}}}},
                              {"chest", {}}, {"gills", {{5, {1, 2, 3}}}}, {"head", {{40, {NAN, 0, 5000}}}}};
  SettlePose(&pose);
  CHECK(pose.size() == 3);
  CHECK(pose[0].joint == "hips" && pose[1].joint == "head" && pose[2].joint == "gills");
  CHECK(Near(pose[0].keys[0].move[2], kPoseMostMove));
  CHECK(pose[1].keys.size() == 3 && Near(pose[1].keys[1].turn[2], 60));
  CHECK(Near(pose[1].keys[2].turn[0], 0) && Near(pose[1].keys[2].turn[2], kPoseMostTurn));

  PoseTrack track{"head", {{10, {0, 0, 0}, {0, 0, 0}, KeyEase::Linear}, {30, {0, 0, 60}, {0, 0, 1}, KeyEase::Linear}}};
  float turn[3], move[3];
  CHECK(PoseAt(track, 0, turn, move) && Near(turn[2], 0));
  CHECK(PoseAt(track, 20, turn, move) && Near(turn[2], 30) && Near(move[2], 0.5));
  CHECK(PoseAt(track, 99, turn, move) && Near(turn[2], 60) && Near(move[2], 1));
  CHECK(!PoseAt(PoseTrack{}, 5, turn, move) && turn[0] == 0);
}

void TestATrimKeepsThePose() {
  std::vector<PoseTrack> pose{{"head", {{0, {0, 0, 0}, {0, 0, 0}, KeyEase::Linear}, {100, {0, 0, 100}, {0, 0, 0}, KeyEase::Linear}}}};
  const std::vector<PoseTrack> was = pose;
  TrimPose(&pose, 20, 60);
  CHECK(pose.size() == 1);
  for (int frame = 0; frame < 40; ++frame) {
    float turn[3], move[3], before[3];
    PoseAt(pose[0], frame, turn, move);
    PoseAt(was[0], frame + 20, before, move);
    CHECK(Near(turn[2], before[2], 0.01));
  }
  // Keys only before the piece: it holds the last of them.
  pose = was;
  TrimPose(&pose, 150, 200);
  CHECK(pose.size() == 1 && pose[0].keys.size() == 1 && pose[0].keys[0].frame == 0 && Near(pose[0].keys[0].turn[2], 100));
  // Keys only after it: it holds the first of them, as it did.
  pose = {{"head", {{80, {0, 0, 7}}}}};
  TrimPose(&pose, 0, 40);
  CHECK(pose.size() == 1 && pose[0].keys.size() == 1 && pose[0].keys[0].frame == 39 && Near(pose[0].keys[0].turn[2], 7));
}

void TestTheReach() {
  const float a[3] = {0, 1.5f, 0}, b[3] = {0.05f, 1.2f, 0.02f}, c[3] = {0.1f, 0.95f, -0.08f};
  const auto after = [&](const float target[3], float hand[3], float elbow[3]) {
    Quat first, second;
    ReachWith(a, b, c, target, &first, &second);
    const float upper[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, lower[3] = {c[0] - b[0], c[1] - b[1], c[2] - b[2]};
    float u[3], l[3];
    Turned(first, upper, u);
    Turned(Times(first, second), lower, l);
    for (int i = 0; i < 3; ++i) {
      elbow[i] = a[i] + u[i];
      hand[i] = elbow[i] + l[i];
    }
  };
  float hand[3], elbow[3];
  const float targets[][3] = {{0.3f, 1.4f, -0.2f}, {0.1f, 1.7f, -0.3f}, {-0.2f, 1.2f, -0.1f}, {0.1f, 0.95f, -0.08f}, {0.0f, 1.5f, -0.4f}};
  for (const auto& target : targets) {
    after(target, hand, elbow);
    CHECK(Apart(hand, target) < 0.002);
    CHECK(Near(Apart(a, elbow), Apart(a, b)) && Near(Apart(elbow, hand), Apart(b, c)));
  }
  // Out of reach: the arm points there, stretched.
  const float away[3] = {5, 1.5f, 0};
  after(away, hand, elbow);
  CHECK(hand[0] > 0.99 * (Apart(a, b) + Apart(b, c)) && Near(hand[1], 1.5, 0.01));
  // Where it is already: nothing turns.
  Quat first, second;
  ReachWith(a, b, c, c, &first, &second);
  CHECK(Near(first.w, 1) && Near(second.w, 1));
  // A limb out straight can still bend.
  const float bb[3] = {0, 1.2f, 0}, cc[3] = {0, 0.9f, 0}, up[3] = {0.2f, 1.2f, 0};
  ReachWith(a, bb, cc, up, &first, &second);
  const float upper[3] = {0, -0.3f, 0};
  float u[3], l[3];
  Turned(first, upper, u);
  Turned(Times(first, second), upper, l);
  for (int i = 0; i < 3; ++i) hand[i] = a[i] + u[i] + l[i];
  CHECK(Apart(hand, up) < 0.002);
}

void TestTheFilmKeepsIt() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  CHECK(FilmToText(doc.film()).find("\"pose\"") == std::string::npos);   // a film without one is written as before
  const float up[3] = {0, 0, 45.5f}, none[3] = {0, 0, 0}, lift[3] = {0, 0, 0.25f};
  CHECK(SetPose(&doc, ann, "l-arm", 10, up, nullptr));
  CHECK(!SetPose(&doc, ann, "l-arm", 10, up, nullptr));
  CHECK(!SetPose(&doc, ann, "", 10, up, nullptr));
  CHECK(!SetPose(&doc, ann + 100, "l-arm", 10, up, nullptr));
  CHECK(SetPose(&doc, ann, "l-arm", 40, none, nullptr));
  CHECK(SetPose(&doc, ann, "hips", 0, none, lift));
  const auto actor = [](const Film& film) -> const Item* {
    for (const Item& item : film.shots.front().items)
      if (item.kind == ItemKind::Actor) return &item;
    return nullptr;
  };
  Film read;
  std::string why;
  CHECK(FilmFromText(FilmToText(doc.film()), &read, &why));
  CHECK(actor(read) && actor(read)->pose == actor(doc.film())->pose);
  CHECK(actor(read)->pose.size() == 2 && TrackOf(*actor(read), "l-arm")->keys.size() == 2);
  // A drag is one step of Undo.
  for (int i = 1; i <= 5; ++i) {
    const float turn[3] = {static_cast<float>(i), 0, 0};
    CHECK(SetPose(&doc, ann, "head", 5, turn, nullptr, "pose-drag"));
  }
  doc.EndGesture();
  CHECK(TrackOf(*actor(doc.film()), "head"));
  doc.Undo();
  CHECK(!TrackOf(*actor(doc.film()), "head") && TrackOf(*actor(doc.film()), "hips"));
  CHECK(RemovePoseKey(&doc, ann, "l-arm", 40) && !RemovePoseKey(&doc, ann, "l-arm", 40));
  CHECK(RemovePoseKeysAt(&doc, ann, 10) && !TrackOf(*actor(doc.film()), "l-arm"));
  CHECK(ClearPose(&doc, ann) && actor(doc.film())->pose.empty() && !ClearPose(&doc, ann));
}

// A body as the game poses one: every joint hangs on its parent by a turn and a place, and what the film turns comes after
// the clip's own turn.
struct Rig {
  std::vector<Quat> rest;
  std::vector<std::vector<float>> offset;
  Rig() {
    const size_t count = PoseJoints().size();
    for (size_t j = 0; j < count; ++j) {
      const float turn[3] = {static_cast<float>(j * 37 % 50) - 25, static_cast<float>(j * 53 % 70) - 35, static_cast<float>(j * 29 % 90) - 45};
      rest.push_back(QuatOfTurn(turn));
      offset.push_back({0.12f + 0.01f * static_cast<float>(j % 7), 0.03f * static_cast<float>(j % 3), 0.02f * static_cast<float>(j % 5)});
    }
  }
  PosedBody Stand(const std::vector<PoseTrack>& pose, double frame) const {
    PosedBody body;
    const float facing[3] = {-90, 0, 40};
    body.root = QuatOfTurn(facing);
    for (size_t j = 0; j < rest.size(); ++j) {
      float turn[3] = {}, move[3] = {};
      for (const PoseTrack& track : pose) {
        if (track.joint == PoseJoints()[j].key) PoseAt(track, frame, turn, move);
      }
      const int above = PoseJoints()[j].parent;
      const Quat within = above < 0 ? body.root : body.joints[static_cast<size_t>(above)].turn;
      const float from[3] = {offset[j][0] + move[0], offset[j][1] + move[1], offset[j][2] + move[2]};
      JointPlace place;
      place.there = true;
      Turned(within, from, place.at);
      for (int i = 0; i < 3; ++i) place.at[i] += above < 0 ? 10.0f : body.joints[static_cast<size_t>(above)].at[i];
      place.turn = Times(within, Times(rest[j], QuatOfTurn(turn)));
      body.joints.push_back(place);
    }
    return body;
  }
};

const Item* ActorIn(const Document& doc, int id) {
  for (const Item& item : doc.shot().items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

void TestAJointIsDragged() {
  const Rig rig;
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  // Taken from one place to the next, each joint comes where the pointer has it, over turns it had before.
  const char* joints[] = {"hips", "l-hand", "r-foot", "l-forearm", "r-hand", "l-hand", "hips", "l-foot"};
  for (const char* name : joints) {
    const int joint = PoseJointOf(name);
    const std::vector<PoseTrack> pose = ActorIn(doc, ann)->pose;
    const PosedBody body = rig.Stand(pose, 0);
    const JointPlace& held = body.joints[static_cast<size_t>(joint)];
    const float target[3] = {held.at[0] + 0.03f, held.at[1] - 0.04f, held.at[2] + 0.02f};
    const std::vector<JointTurn> turns = DragJoint(body, pose, 0, joint, target);
    CHECK(!turns.empty());
    CHECK(TurnJoints(&doc, ann, 0, turns));
    const PosedBody after = rig.Stand(ActorIn(doc, ann)->pose, 0);
    const JointPlace& now = after.joints[static_cast<size_t>(joint)];
    if (std::string(name) == "l-forearm") {
      // An elbow stays as far from its shoulder as the arm is long: it points at the place.
      const float* shoulder = after.joints[static_cast<size_t>(PoseJointOf("l-arm"))].at;
      const float way[3] = {target[0] - shoulder[0], target[1] - shoulder[1], target[2] - shoulder[2]};
      const float is[3] = {now.at[0] - shoulder[0], now.at[1] - shoulder[1], now.at[2] - shoulder[2]};
      const Quat off = Between(is, way);
      CHECK(Near(off.w, 1));
    } else {
      CHECK(Apart(now.at, target) < 0.004);
    }
  }
  PosedBody gone;
  const float somewhere[3] = {0, 0, 0};
  CHECK(DragJoint(gone, {}, 0, 0, somewhere).empty());
  gone.joints.resize(PoseJoints().size());
  CHECK(DragJoint(gone, {}, 0, PoseJointOf("l-hand"), somewhere).empty());
}

void TestTheBodysWay() {
  // Three points turned together: the two frames tell by how much.
  const float a[3] = {0.1f, 0.2f, 0}, b[3] = {0.1f, 0.3f, 0.6f}, c[3] = {0.4f, 0.25f, 0.5f};
  const float turns[][3] = {{0, 0, 0}, {-90, 0, 0}, {20, 130, -60}, {0, 180, 0}, {0, 0, 179}};
  for (const auto& turn : turns) {
    const Quat q = QuatOfTurn(turn);
    float aa[3], bb[3], cc[3];
    Turned(q, a, aa);
    Turned(q, b, bb);
    Turned(q, c, cc);
    for (float* p : {aa, bb, cc}) p[0] += 5, p[1] -= 7;
    const Quat found = Times(FrameOf(aa, bb, cc), Back(FrameOf(a, b, c)));
    const float d = std::fabs(found.x * q.x + found.y * q.y + found.z * q.z + found.w * q.w);
    CHECK(d > 0.99999f);
  }
}

void TestAPoseStandsThenMoves() {
  Document doc(GameFilm());
  const int ann = doc.AddItem(ItemKind::Actor, "Ann");
  const auto pose = [&]() -> const std::vector<PoseTrack>& { return ActorIn(doc, ann)->pose; };
  const std::vector<int> none;
  CHECK(PoseFrames(pose()) == none && !KeyPose(&doc, ann, 0) && !MirrorPose(&doc, ann, 0));
  // One key: a pose over the whole film, changed where it is, wherever the playhead stands.
  CHECK(TurnJoints(&doc, ann, 12, Only("l-arm", 0, 0, 30)));
  CHECK(TurnJoints(&doc, ann, 40, Only("head", 0, 10, 0)));
  CHECK(TurnJoints(&doc, ann, 50, Only("l-arm", 0, 0, 35)));
  CHECK(PoseFrames(pose()) == std::vector<int>{12} && pose().size() == 2);
  // A second one, and it moves: changes are keys at the playhead.
  CHECK(KeyPose(&doc, ann, 60) && !KeyPose(&doc, ann, 60));
  CHECK((PoseFrames(pose()) == std::vector<int>{12, 60}));
  CHECK(TurnJoints(&doc, ann, 60, Only("l-arm", 0, 0, 90)));
  CHECK(Near(PoseNow(pose(), 12)[1].turn[2], 35) && Near(PoseNow(pose(), 60)[1].turn[2], 90));
  // One turned for the first time is at rest at the other keys.
  CHECK(TurnJoints(&doc, ann, 60, Only("r-arm", 20, 0, 0)));
  const PoseTrack* fresh = TrackOf(*ActorIn(doc, ann), "r-arm");
  CHECK(fresh && fresh->keys.size() == 2 && Near(fresh->keys[0].turn[0], 0) && Near(fresh->keys[1].turn[0], 20));
  CHECK(!MovePoseKeys(&doc, ann, 12, 60) && !MovePoseKeys(&doc, ann, 12, -1));
  CHECK(MovePoseKeys(&doc, ann, 12, 20) && (PoseFrames(pose()) == std::vector<int>{20, 60}));
  // Mirrored twice it is what it was; mirrored once, the arms have changed places.
  const std::vector<PoseTrack> was = pose();
  CHECK(MirrorPose(&doc, ann, 60));
  float turn[3], move[3];
  CHECK(PoseAt(*TrackOf(*ActorIn(doc, ann), "r-arm"), 60, turn, move) && Near(turn[2], 90));
  CHECK(PoseAt(*TrackOf(*ActorIn(doc, ann), "r-arm"), 20, turn, move) && Near(turn[0], 0));   // the other key stays
  CHECK(MirrorPose(&doc, ann, 60) && pose() == was);
  // A turn across the body goes the other way, one about the axis across it stays; the jaw's bone lies otherwise.
  float bent[3] = {10, 20, 30}, moved[3] = {1, 2, 3};
  MirrorTurn(PoseJointOf("head"), bent, moved);
  CHECK(Near(bent[0], -10) && Near(bent[1], -20) && Near(bent[2], 30) && Near(moved[0], -1) && Near(moved[1], 2));
  float jaw[3] = {10, 20, 30}, still[3] = {};
  MirrorTurn(PoseJointOf("jaw"), jaw, still);
  CHECK(Near(jaw[0], 10) && Near(jaw[1], -20) && Near(jaw[2], -30));
}

// A lean whose arms go into each other: turned for it where it is seen, given back to a gesture's own arms.
void TestRoomForTheArms() {
  const std::vector<JointTurn>& room = RoomForTheArms("Performances/On a car/Lean back on the hood (Man)");
  CHECK(room.size() == 2 && RoomForTheArms("").empty() && RoomForTheArms("Performances/On a car/Sit on the hood (Man)").empty());
  for (const JointTurn& one : room) CHECK(PoseJointOf(one.joint) >= 0);
  Item actor;
  CHECK(Near(UnderneathShows(actor, 100, 24, true), 1));
  Clip clip;
  clip.label = "Performances/Gestures/Talking/Make a point";
  clip.start = 48;
  clip.length = 48;
  actor.clips.push_back(clip);
  const auto shows = [&](double frame) { return UnderneathShows(actor, frame, 24, true); };
  CHECK(Near(shows(47), 1) && Near(shows(48), 1) && shows(51) > 0.4f && shows(51) < 0.8f);
  CHECK(Near(shows(60), 0) && Near(shows(96), 0) && Near(shows(120), 1));
  // A film that stands has either whole.
  CHECK(Near(UnderneathShows(actor, 48, 24, false), 0) && Near(UnderneathShows(actor, 95, 24, false), 0));
  CHECK(Near(UnderneathShows(actor, 47, 24, false), 1) && Near(UnderneathShows(actor, 96, 24, false), 1));
  // One held is there at once.
  actor.clips[0].hold = true;
  CHECK(Near(shows(48), 0));
  actor.clips[0].hold = false;
  // Another gesture right after it: not a glimpse of the lean between them.
  clip.start = 96;
  actor.clips.push_back(clip);
  for (int frame = 60; frame <= 144; ++frame) CHECK(Near(shows(frame), 0));
  // What is not played on a vehicle leaves the lean as it is.
  for (Clip& other : actor.clips) other.label = "Scenes/Somewhere/Smoking";
  CHECK(Near(shows(70), 1));
  // The person's own turn is kept, after the lean's.
  const std::vector<JointTurn> both = WithRoom(Only("r-arm", 0, 0, 30), room, 1);
  CHECK(both.size() == 2 && WithRoom({}, room, 1).size() == 2);
  const Quat want = Times(QuatOfTurn(room[0].turn), QuatOfTurn(Only("r-arm", 0, 0, 30)[0].turn)), got = QuatOfTurn(both[0].turn);
  CHECK(Near(std::fabs(want.x * got.x + want.y * got.y + want.z * got.z + want.w * got.w), 1));
  CHECK(Near(WithRoom(Only("r-arm", 0, 0, 30), room, 0)[0].turn[2], 30));
}

}  // namespace

int main() {
  TestRoomForTheArms();
  TestTheJoints();
  TestTheTurns();
  TestTheNearestTurn();
  TestTheKeys();
  TestATrimKeepsThePose();
  TestTheReach();
  TestTheFilmKeepsIt();
  TestAJointIsDragged();
  TestTheBodysWay();
  TestAPoseStandsThenMoves();
  return test::Finish("pose_track_tests");
}
