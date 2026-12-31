#include "core/render_queue.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include "check.h"
#include "core/joined_video.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

RenderJob Scene(const std::string& name, int camera = 0) {
  RenderJob job;
  job.name = name;
  job.source = "C:\\Films\\" + name + ".gta6film";
  job.camera = camera;
  job.added = 1000;
  job.settings.folder = "D:\\Out";
  return job;
}

// Scene 1, scene 2, scene 3 added, then the queue rendered from scene 1 on.
void TheScenesAreMadeInTheirOrder() {
  RenderQueue queue;
  CHECK(queue.Next() == 0 && RenderQueueSummary(queue).empty());
  const int one = queue.Add(Scene("Scene 1")), two = queue.Add(Scene("Scene 2")), three = queue.Add(Scene("Scene 3"));
  CHECK(one != two && two != three && queue.jobs().size() == 3);
  CHECK(queue.Next() == one);
  queue.Start(one);
  CHECK(queue.Next() == two && queue.Count(RenderState::Rendering) == 1);
  queue.Finish(one, true, "87 frames", "D:\\Out\\Scene 1.mp4", 40);
  // One that cannot be made does not hold up the others.
  queue.Start(two);
  queue.Finish(two, false, "two keys are needed", "", 0);
  CHECK(queue.Next() == three);
  queue.Start(three);
  CHECK(RenderQueueSummary(queue) == "1 being made, 1 done, 1 failed");
  // Stopped: it waits again, and is the next one.
  queue.Wait(three, "Stopped.");
  CHECK(queue.Next() == three && queue.Find(three)->note == "Stopped.");
  CHECK(queue.Again(two) && queue.Next() == two && queue.Find(two)->note.empty() && !queue.Again(two));
  CHECK(queue.ClearDone() == 1 && queue.jobs().size() == 2 && !queue.Find(one));
}

// Added again after a change, a scene is the same entry with the new version, in its place, and waits; another camera
// of the film is another scene. The one being made just now is left alone.
void TheSameSceneAgainTakesItsPlace() {
  RenderQueue queue;
  const int one = queue.Add(Scene("Scene 1"));
  const int two = queue.Add(Scene("Scene 2"));
  queue.Finish(one, true, "", "x", 1);
  RenderJob changed = Scene("Scene 1");
  changed.source = "c:/films/SCENE 1.gta6film";   // the same file to Windows
  changed.added = 2000;
  bool again = false;
  CHECK(queue.Add(changed, &again) == one && again);
  CHECK(queue.jobs().size() == 2 && queue.Next() == one && queue.Find(one)->added == 2000 && queue.Find(one)->output.empty());
  RenderJob other = Scene("Scene 1", 7);
  other.name = "Scene 1 Camera 2";
  CHECK(queue.Add(other, &again) != one && !again && queue.jobs().size() == 3);
  queue.Start(two);
  const int second = queue.Add(Scene("Scene 2"), &again);
  CHECK(second != two && !again && queue.Find(second)->name == "Scene 2");
}

// Films that were never saved have no file to be told apart by: the open film is, and their videos' names never meet.
void TwoFilmsOfOneNameAreTwoVideos() {
  RenderQueue queue;
  RenderJob first = Scene("Untitled film"), second = Scene("Untitled film");
  first.source.clear();
  second.source.clear();
  first.document = 11;
  second.document = 12;
  bool again = false;
  const int one = queue.Add(first), two = queue.Add(second, &again);
  CHECK(one != two && !again);
  CHECK(queue.Find(two)->name == "Untitled film 2");
  CHECK(queue.Add(first, &again) == one && again && queue.Find(one)->name == "Untitled film");
  second.document = 13;
  second.settings.folder = "D:\\Elsewhere";
  CHECK(queue.Find(queue.Add(second))->name == "Untitled film");
  first.document = 0;   // read back after a restart: it is nobody's open film
  CHECK(queue.Add(first, &again) != one && !again);
}

// Added from the editor and then again from the list of films, by its file alone: it is still the film the person has open, whose
// set they broke by hand. Fails if the one added last says whose it is.
void AddedFromItsFileItIsStillThatFilm() {
  RenderQueue queue;
  RenderJob job = Scene("Night");
  job.document = 11;
  bool again = false;
  const int id = queue.Add(job);
  job.document = 0;
  CHECK(queue.Add(job, &again) == id && again && queue.Find(id)->document == 11);
  job.document = 12;   // opened again since
  CHECK(queue.Add(job, &again) == id && queue.Find(id)->document == 12);
}

void ItsListIsMovedAndCleared() {
  RenderQueue queue;
  const int a = queue.Add(Scene("a")), b = queue.Add(Scene("b")), c = queue.Add(Scene("c"));
  CHECK(queue.Move(c, -1) && queue.jobs()[1].id == c && queue.jobs()[2].id == b);
  CHECK(queue.Move(c, -9) && queue.jobs()[0].id == c && !queue.Move(c, -1));
  CHECK(queue.Move(c, 9) && queue.jobs()[2].id == c && queue.jobs()[0].id == a);
  queue.Start(a);
  CHECK(!queue.Remove(a) && queue.Remove(b) && !queue.Remove(b) && queue.jobs().size() == 2);
}

void TheQueueComesBackFromItsFile() {
  RenderQueue queue;
  RenderJob job = Scene("Scene 1", 3);
  job.shot = 1;
  job.settings.quality = ExportQuality::Best;
  job.settings.range = ExportRange::Custom;
  job.settings.in = 24;
  job.settings.out = 110;
  job.settings.fps = 24;
  job.settings.width = 1920;
  job.settings.height = 1080;
  job.settings.separate = true;
  job.settings.layers.matte = false;
  job.settings.layers.who = {3, 7};   // people of this film, which are kept with it
  const int one = queue.Add(job), two = queue.Add(Scene("Scene 2")), three = queue.Add(Scene("Scene 3"));
  queue.Finish(one, true, "87 frames", "D:\\Out\\Scene 1.mp4", 41.5);
  queue.Start(two);
  RenderQueue back;
  std::string error;
  CHECK(back.Read(queue.Text(), &error));
  CHECK(back.jobs().size() == 3);
  const RenderJob* read = back.Find(one);
  CHECK(read && read->settings == queue.Find(one)->settings && read->source == job.source && read->shot == 1 && read->camera == 3 &&
        read->added == 1000 && read->state == RenderState::Done && read->output == "D:\\Out\\Scene 1.mp4" && read->seconds == 41.5);
  // The game closed while the second was being made: it waits again, and says why.
  CHECK(back.Next() == two && back.Find(two)->note.find("closed") != std::string::npos);
  CHECK(back.Add(Scene("Scene 4")) > three);   // no id is given twice: a film kept for another is never taken for its own
  CHECK(!back.Read("{\"jobs\": []}", &error) && !back.Read("nonsense", &error) && back.jobs().size() == 4);
  RenderQueue lost;   // its list was damaged, and films up to number 7 lie there still
  lost.NumberFrom(8);
  lost.NumberFrom(3);
  CHECK(lost.Add(RenderJob{}) == 8);
  CHECK(back.Read("{\"render_queue\": 1, \"jobs\": [{\"id\": 4, \"name\": \"a\"}, {\"id\": 4, \"name\": \"b\"}, {\"name\": \"c\"}, 7]}", &error));
  CHECK(back.jobs().size() == 1 && back.Add(Scene("d")) == 5);
}

// A list that cannot be read is looked at again after a while from the end of the try, not from its beginning: a drive that takes
// 20 s to fail would have the picture stand for good. After one so slow only when something is to be done with it.
void AListThatCannotBeReadIsTriedAgain() {
  for (const uint64_t takes : {5ull, 400ull, 3000ull, 20000ull, 90000ull}) {
    ReadAgain again;
    uint64_t now = 1000000, stood = 0, end = now + 30 * 60 * 1000;
    int tries = 0;
    while (now < end) {   // each frame of the editor
      if (again.Due(now, false)) {
        again.Failed(now, now + takes);
        now += takes;
        stood += takes;
        ++tries;
      }
      now += 16;
    }
    CHECK(takes < ReadAgain::kSlow ? tries >= 30 && tries <= 40 : tries == 1);
    CHECK(stood <= 90000);
    CHECK(again.Due(now, true));
  }
  ReadAgain first;
  CHECK(first.Due(5, false));   // on a PC just started
  first.Failed(5, 10);
  CHECK(!first.Due(11, false) && !first.Due(2009, false) && first.Due(2010, false));
}

// The folder is away (a network drive), or the list is held by another program: that is no empty queue, and nothing is given a
// number of what may lie there. Fails if an empty queue is made of it, over which the next scene is written.
void NoFolderIsNoEmptyQueue() {
  RenderQueue waits;
  waits.Add(Scene("Scene 1"));
  waits.Add(Scene("Scene 2"));
  RenderQueue queue;
  std::string error;
  QueueOnDisk disk;
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::NotNow && !error.empty());
  disk.folder = true;
  disk.files = {"1.gta6film", "Queue.json"};
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::NotNow);
  disk.readable = true;
  disk.text = "nonsense";
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::Damaged && queue.jobs().empty());
  disk.text = waits.Text();
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::InHand && queue.jobs().size() == 2);
  QueueOnDisk none;   // the folder is there, and nothing in it
  none.folder = true;
  CHECK(ReadQueue(none, &queue, &error) == QueueRead::InHand && queue.jobs().empty() && queue.Add(Scene("a")) == 1);
}

// The list could not be written the last time, and is older than the films beside it, or it is gone: a new scene gets no number of a
// film that lies there. Fails if the list alone is asked.
void ANumberIsGivenOutOnce() {
  RenderQueue old;
  old.Add(Scene("Scene 1"));
  QueueOnDisk disk;
  disk.folder = disk.readable = true;
  disk.text = old.Text();
  disk.files = {"queue.json", "1.gta6film", "2.gta6film", "12.gta6film", "my film.gta6film", ".gta6film", "99.txt", "4444444444444.gta6film", "7.gta6film movement"};
  RenderQueue queue;
  std::string error;
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::InHand && queue.jobs().size() == 1 && queue.Add(Scene("Scene 2")) == 13);
  disk.files.erase(disk.files.begin());
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::InHand && queue.jobs().empty() && queue.Add(Scene("Scene 3")) == 13);
  disk.files.push_back("queue.json");   // and never a lower one than the list has
  for (int i = 0; i < 20; ++i) old.Add(Scene("Scene b" + std::to_string(i)));
  disk.text = old.Text();
  CHECK(ReadQueue(disk, &queue, &error) == QueueRead::InHand && queue.Add(Scene("Scene 4")) == 22);
}

Film TwoCameras() {
  Film film;
  film.title = "My film";
  film.fps = 24;
  film.shots.emplace_back();
  Shot& shot = film.shots[0];
  shot.length = 200;
  Item camera;
  camera.kind = ItemKind::Camera;
  camera.id = 1;
  camera.name = "Camera";
  camera.keys = {10, 90};
  shot.items.push_back(camera);
  camera.id = 5;
  camera.name = "Crane";
  camera.keys = {0, 50, 150};
  shot.items.push_back(camera);
  return film;
}

// The clip has exactly the scene's name, so that a shot made again takes the old one's place in an edit.
void TheVideoHasTheScenesName() {
  const Film film = TwoCameras();
  CHECK(RenderNameOf(film, 0, 1, "C:\\Films\\SC_01_Street.gta6film") == "SC_01_Street");
  CHECK(RenderNameOf(film, 0, 0, "") == "My film");
  CHECK(RenderNameOf(film, 0, 5, "C:/Films/Night v1.2.gta6film") == "Night v1.2 Crane");
  CHECK(RenderNameOf(film, 0, 99, "") == "My film");   // a camera that is gone: the first is used
  RenderJob job = Scene("Night");
  CHECK(RenderTarget(job) == "D:\\Out\\Night.mp4");
  job.settings.format = ExportFormat::PngSequence;
  job.settings.folder = "D:\\Out\\";
  CHECK(RenderTarget(job) == "D:\\Out\\Night" && RenderPlace(job) == RenderTarget(job));
  // With its layers: all of them in one folder, which is what is put in its place.
  job.settings.separate = true;
  CHECK(RenderPlace(job) == "D:\\Out\\Night" && RenderTarget(job) == "D:\\Out\\Night\\Night");
  job.settings.format = ExportFormat::Mp4;
  CHECK(RenderPlace(job) == "D:\\Out\\Night" && RenderTarget(job) == "D:\\Out\\Night\\Night.mp4");
  CHECK(RenderTarget(job, "D:\\Out\\Night 2") == "D:\\Out\\Night 2\\Night.mp4");
  // The sound alone is one file, whatever layers were ticked for a video.
  RenderJob sound = Scene("Night");
  sound.settings.format = ExportFormat::Sound;
  sound.settings.separate = true;
  CHECK(RenderPlace(sound) == "D:\\Out\\Night.wav" && RenderTarget(sound) == RenderPlace(sound));
  CHECK(BeingMadePath(RenderPlace(sound), false) == "D:\\Out\\Night (being made).wav");
  RenderQueue queue;
  RenderJob frames = Scene("Night"), video = Scene("Night");
  frames.source = "D:\\a.gta6film";
  frames.settings.format = ExportFormat::PngSequence;
  video.source = "D:\\b.gta6film";
  job.source = "D:\\c.gta6film";
  queue.Add(frames);
  CHECK(queue.Find(queue.Add(job))->name == "Night 2");    // that folder is the frames of another scene
  CHECK(queue.Find(queue.Add(video))->name == "Night");    // a file is in nobody's way
  CHECK(SamePath("D:/Out/night.MP4", "d:\\out\\Night.mp4") && !SamePath("a", "ab"));
}

void TheStretchIsTheScenesOwn() {
  Film film = TwoCameras();
  ExportSettings settings;
  settings.range = ExportRange::WholeFilm;
  TakeCaptureRange(film.shots[0], &settings);
  CHECK(settings.range == ExportRange::CameraKeys);
  film.shots[0].capture_in = 38;
  film.shots[0].capture_out = 124;
  TakeCaptureRange(film.shots[0], &settings);
  CHECK(settings.range == ExportRange::Custom && settings.in == 38 && settings.out == 124);
  film.shots[0].capture_whole = true;
  TakeCaptureRange(film.shots[0], &settings);
  CHECK(settings.range == ExportRange::WholeFilm);
  const ExportSource source = SourceOf(film, 0, 5);
  CHECK(source.film_fps == 24 && source.film_length == 200 && source.camera_keys == (std::vector<int>{0, 50, 150}));
  CHECK(SourceOf(film, 3, 0).film_length == 0);
  settings.range = ExportRange::CameraKeys;
  CHECK(PlanExport(settings, source).frames == 151);
}

// Several films are added with one choice: each keeps of it what it can have.
void WhatASceneCannotHaveIsLeftOut() {
  Film film = TwoCameras();
  ExportSettings chosen;
  chosen.separate = true;
  chosen.lens = 64;
  CHECK(chosen.layers.overlays);
  ExportSettings own = chosen;
  LeaveOutWhatItHasNot(film, 0, 5, &own);
  CHECK(own.lens == 64 && !own.layers.overlays && own.layers.depth && !SourceOf(film, 0, 5).viewfinder);
  // Behind a phone's viewfinder there is no real lens, and so there are the layers.
  for (Item& item : film.shots[0].items) item.phone_overlay = item.kind == ItemKind::Camera;
  AddOverlay(&film.shots[0], NewOverlay(film.shots[0], film.fps, StartOverlayLook(OverlayKind::LightLeak), 0, 0));
  own = chosen;
  LeaveOutWhatItHasNot(film, 0, 5, &own);
  CHECK(SourceOf(film, 0, 5).viewfinder && own.lens == 0 && own.layers == chosen.layers && Separate(own));
  own = chosen;
  LeaveOutWhatItHasNot(film, 3, 0, &own);
  CHECK(own == chosen);
}

void TheLaterOfTheFileAndTheQueuedOneCounts() {
  const RenderJob job = Scene("Scene 1");
  CHECK(!SavedSince(job, 0) && !SavedSince(job, 1000) && SavedSince(job, 1001));
}

std::string Read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
void Write(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

void AVideoMadeAgainKeepsTheOneBefore() {
  const fs::path folder = fs::temp_directory_path() / "gta6d render queue test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  const std::string target = (folder / "Scene 1.mp4").u8string(), made = (folder / "Scene 1.part.mp4").u8string();
  std::string placed, error;
  CHECK(!PutRendered(made, target, "now", &placed, &error) && !error.empty());
  Write(fs::u8path(made), "first");
  CHECK(PutRendered(made, target, "now", &placed, &error) && placed == target && Read(fs::u8path(target)) == "first");
  CHECK(!fs::exists(folder / "Earlier versions"));
  for (const char* text : {"second", "third"}) {
    Write(fs::u8path(made), text);
    CHECK(PutRendered(made, target, "now", &placed, &error) && placed == target && Read(fs::u8path(target)) == text);
  }
  CHECK(Read(folder / "Earlier versions" / "Scene 1 now.mp4") == "first");
  CHECK(Read(folder / "Earlier versions" / "Scene 1 now 2.mp4") == "second");
  {
    // An editing program has the clip open: it cannot be moved, and the new one goes beside it.
    std::ifstream open(folder / "Scene 1.mp4", std::ios::binary);
    Write(fs::u8path(made), "fourth");
    CHECK(PutRendered(made, target, "later", &placed, &error) && Read(fs::u8path(placed)) == "fourth");
    CHECK(Read(folder / "Scene 1.mp4") == "third" ? placed != target : placed == target);
  }
  // Frames are a folder of pictures, and one with a dot in its name keeps it.
  for (const char* text : {"a", "b"}) {
    fs::create_directories(folder / "making");
    Write(folder / "making" / "Night v1.2 000001.png", text);
    CHECK(PutRendered((folder / "making").u8string(), (folder / "Night v1.2").u8string(), "now", &placed, &error));
  }
  CHECK(Read(folder / "Night v1.2" / "Night v1.2 000001.png") == "b");
  CHECK(Read(folder / "Earlier versions" / "Night v1.2 now" / "Night v1.2 000001.png") == "a");
  // A project the person keeps beside the layers it is made of stays beside them, and nothing of the render before does.
  const fs::path dusk = folder / "Dusk", aside = folder / "Earlier versions" / "Dusk now";
  std::string before;
  for (const char* text : {"old", "new"}) {
    fs::create_directories(folder / "making" / "Dusk - depth");
    Write(folder / "making" / "Dusk.mp4", text);
    Write(folder / "making" / "Dusk - depth" / "depth 000001.png", text);
    if (*text == 'o') Write(folder / "making" / "Dusk - matte.mp4", text);
    CHECK(PutRendered((folder / "making").u8string(), dusk.u8string(), "now", &placed, &error, 10.0, &before));
    if (*text != 'o') break;
    CHECK(before.empty());
    Write(dusk / "Dusk.aep", "theirs");
    Write(dusk / "song.wav", "theirs too");
    fs::create_directories(dusk / "Auto-Save");
  }
  CHECK(before == aside.u8string() && Read(dusk / "Dusk.mp4") == "new" && Read(aside / "Dusk.mp4") == "old");
  CHECK(Read(dusk / "Dusk.aep") == "theirs" && Read(dusk / "song.wav") == "theirs too" && fs::exists(dusk / "Auto-Save"));
  // A folder of theirs that only has the scene's name is no earlier render: it stays, and the new one has a number.
  fs::create_directories(folder / "Dawn" / "footage");
  Write(folder / "Dawn" / "cut.aep", "theirs");
  fs::create_directories(folder / "making");
  Write(folder / "making" / "Dawn.mp4", "new");
  before.clear();
  CHECK(PutRendered((folder / "making").u8string(), (folder / "Dawn").u8string(), "now", &placed, &error, 10.0, &before));
  CHECK(placed == (folder / "Dawn 2").u8string() && before.empty() && Read(folder / "Dawn 2" / "Dawn.mp4") == "new");
  CHECK(Read(folder / "Dawn" / "cut.aep") == "theirs" && fs::exists(folder / "Dawn" / "footage"));
  CHECK(!fs::exists(aside / "Dusk.aep") && !fs::exists(dusk / "Dusk - matte.mp4") && Read(aside / "Dusk - matte.mp4") == "old");
  // One that was stopped is a folder of another name than what is in it, frames or a video with its layers: stopped
  // twice, the earlier one makes way as a whole one does, and what the person put beside it comes along.
  for (const char* file : {"Noon 000001.png", "Noon.mp4"}) {
    const fs::path noon = folder / "Noon (stopped)", earlier = folder / "Earlier versions" / (std::string("Noon (stopped) ") + file);
    for (const char* text : {"old", "new"}) {
      fs::create_directories(folder / "making");
      Write(folder / "making" / file, text);
      if (*text == 'n') Write(noon / "Noon.aep", "theirs");
      CHECK(PutRendered((folder / "making").u8string(), noon.u8string(), file, &placed, &error, 10.0, nullptr, "Noon") && placed == noon.u8string());
    }
    CHECK(Read(noon / file) == "new" && Read(noon / "Noon.aep") == "theirs" && Read(earlier / file) == "old");
    CHECK(!fs::exists(earlier / "Noon.aep"));
    fs::remove_all(noon);
  }
  fs::remove_all(folder);
}

// A virus scan, the search index or a sync client holds a new file for a moment: the whole video was then taken for a
// failure, deleted and made again.
void AVideoHeldForAMomentIsWaitedFor() {
  const fs::path folder = fs::temp_directory_path() / "gta6d render queue held test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  const fs::path made = folder / "Scene 1 (being made).mp4", target = folder / "Scene 1.mp4";
  std::string placed, error;
  Write(target, "before");
  Write(made, "whole");
  {
    std::ifstream held(made, std::ios::binary);
    std::thread scan([&held] {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      held.close();
    });
    CHECK(PutRendered(made.u8string(), target.u8string(), "now", &placed, &error, 20.0));
    scan.join();
  }
  CHECK(placed == target.u8string() && error.empty() && Read(target) == "whole" && !fs::exists(made));
  // Held for longer than that: it stays where it was written, whole, and it is said where. The one before keeps its place.
  Write(made, "again");
  {
    std::ifstream held(made, std::ios::binary);
    CHECK(PutRendered(made.u8string(), target.u8string(), "later", &placed, &error, 0.3));
  }
  CHECK(placed == made.u8string() && !error.empty() && Read(made) == "again" && Read(target) == "whole");
  fs::remove_all(folder);
}

// All that wait as one video: named after the first and the last of them, in the first one's folder, and kept with the
// list; an older list has none of it.
void TheWaitingOnesAsOneVideo() {
  RenderQueue queue;
  CHECK(!queue.one_video().on && OneVideoTarget(queue).empty() && queue.Text().find("one_video") == std::string::npos);
  RenderJob first = Scene("Scene 1");
  first.settings.format = ExportFormat::PngSequence;
  const int one = queue.Add(first), two = queue.Add(Scene("Scene 2")), three = queue.Add(Scene("Scene 3"));
  CHECK((queue.Waiting() == std::vector<int>{one, two, three}));
  CHECK(OneVideoName(queue) == "Scene 1 to Scene 3" && OneVideoTarget(queue) == "D:\\Out\\Scene 1 to Scene 3.mp4");
  CHECK(queue.SetCrossfade(two, 1.5) && !queue.SetCrossfade(two, 1.5) && !queue.SetCrossfade(99, 1));
  CHECK(queue.SetCrossfade(three, 40) && queue.Find(three)->crossfade == kMostCrossfade);
  CHECK(queue.SetCrossfade(three, 0.01) && queue.Find(three)->crossfade == 0);
  queue.SetOneVideo(true, "Night: out");
  CHECK(OneVideoName(queue) == "Night out");
  queue.Finish(one, true, "", "x", 1);
  CHECK((queue.Waiting() == std::vector<int>{two, three}));
  RenderQueue back;
  std::string error;
  CHECK(back.Read(queue.Text(), &error) && back.one_video().on && back.one_video().name == "Night out" && back.Find(two)->crossfade == 1.5);
  // Added again, a scene keeps how it comes in.
  CHECK(back.Add(Scene("Scene 2")) == two && back.Find(two)->crossfade == 1.5);
  // A list from before, and one with nonsense in it.
  CHECK(back.Read(R"({"render_queue":1,"next":2,"jobs":[{"id":1,"name":"A","crossfade":"long"}]})", &error));
  CHECK(!back.one_video().on && back.one_video().name.empty() && back.Find(1)->crossfade == 0);
}

void ASceneInOneVideoHasTheFirstOnesFile() {
  ExportSettings first, own;
  first.width = 1920;
  first.height = 1080;
  first.quality = ExportQuality::Best;
  first.folder = "D:\\Out";
  own.width = 1280;
  own.height = 720;
  own.fps = 25;
  own.format = ExportFormat::PngSequence;
  own.folder = "E:\\";
  own.range = ExportRange::Custom;
  own.in = 5;
  own.out = 50;
  own.samples = 8;
  own.separate = true;
  const ExportSettings used = SettingsInOneVideo(first, 60, own);
  CHECK(used.width == 1920 && used.height == 1080 && used.fps == 60 && used.format == ExportFormat::Mp4);
  CHECK(used.quality == ExportQuality::Best && used.folder == "D:\\Out");
  CHECK(used.range == ExportRange::Custom && used.in == 5 && used.out == 50 && used.samples == 8);
  CHECK(Separate(own) && !Separate(used));   // layers are of one scene
}

// A video that is not whole never has the name of one.
void AHalfVideoHasAnotherName() {
  CHECK(BeingMadePath("D:\\Out\\Scene 1.mp4", false) == "D:\\Out\\Scene 1 (being made).mp4");
  CHECK(BeingMadePath("D:\\Out\\v1.2 frames", true) == "D:\\Out\\v1.2 frames (being made)");
  CHECK(StoppedPath("D:\\Out\\Scene 1.mp4", false) == "D:\\Out\\Scene 1 (stopped).mp4");
  CHECK(StoppedPath("D:\\Out\\Caf\xC3\xA9.mp4", false) == "D:\\Out\\Caf\xC3\xA9 (stopped).mp4");
  CHECK(WithoutEndSlashes("D:\\Out\\") == "D:\\Out" && WithoutEndSlashes("D:\\Out/\\") == "D:\\Out");
  CHECK(WithoutEndSlashes("D:\\Out") == "D:\\Out" && WithoutEndSlashes("D:\\") == "D:\\" && WithoutEndSlashes("").empty());
}

// Windows opens a path of 259 characters at most: one that has room for the video's own name has it for the others.
void ALongNameCanStillBeMade() {
  const auto length = [](const std::string& path) { return fs::u8path(path).wstring().size(); };
  const fs::path folder = fs::temp_directory_path() / "gta6d render queue long test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  for (const char* letter : {"a", "\xC3\xA9", "\xF0\x9F\x8E\xAC"}) {
    std::string name;
    while (length((folder / fs::u8path(name + letter + ".mp4")).u8string()) <= 259) name += letter;
    const std::string target = (folder / fs::u8path(name + ".mp4")).u8string();
    const std::string making = BeingMadePath(target, false), stopped = StoppedPath(target, false);
    CHECK(length(target) >= 258 && length(making) <= 259 && length(stopped) <= 259 && making != stopped && making != target);
    CHECK(making.find(std::string(letter) + " (being made).mp4") != std::string::npos);   // no half of a character
    Write(fs::u8path(making), letter);
    CHECK(Read(fs::u8path(making)) == letter);
    std::string placed, error;
    CHECK(PutRendered(making, target, "now", &placed, &error) && placed == target && Read(fs::u8path(target)) == letter);
  }
  // Frames: their folder's name is in theirs too.
  std::string name(40, 'f');
  while (length((folder / (name + "f") / (name + "f 000001.png")).u8string()) <= 259) name += "f";
  const std::string target = (folder / name).u8string(), making = BeingMadePath(target, true);
  CHECK(making != target && making.find(" (being made)") == making.size() - 13);
  fs::create_directories(fs::u8path(making));
  const fs::path frame = fs::u8path(making) / (name + " 000001.png");
  Write(frame, "one");
  CHECK(frame.wstring().size() <= 259 && Read(frame) == "one");
  // With layers what is in the folder beside the video is longer: whatever has room in the folder as it will be called has
  // it while it is made, and in the one of a video that was stopped.
  for (size_t length_of = 40; length((folder / std::string(length_of, 'g') / std::string(length_of, 'g')).u8string()) <= 259; ++length_of) {
    const std::string own = (folder / std::string(length_of, 'g')).u8string();
    for (const std::string& other : {BeingMadePath(own, true), StoppedPath(own, true)}) {
      const std::string file = "\\" + std::string(length_of, 'g');
      for (const char* rest : {" 000001.png", " - green screen\\timing.json.saving", " (for its layers)\\000001.kept"}) {
        CHECK(other != own && (length(own + file + rest) > 259 || length(other + file + rest) <= 259));
      }
    }
  }
  // Wherever the cut falls it leaves no half of a character: each is two units here, and the end begins between two of one.
  const auto whole = [](const std::string& path) {
    const std::wstring text = fs::u8path(path).wstring();
    for (size_t i = 0; i < text.size(); ++i) {
      const bool first = text[i] >= 0xD800 && text[i] <= 0xDBFF, second = i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF;
      if (first != second || (i == 0 && text[0] >= 0xDC00 && text[0] <= 0xDFFF)) return false;
      if (first) ++i;
    }
    return true;
  };
  for (int before = 0; before < 2; ++before) {
    for (int after = 0; after < 2; ++after) {
      for (int letters = 20; letters < 120; ++letters) {
        std::string film = std::string(static_cast<size_t>(before), 'b');
        for (int i = 0; i < letters; ++i) film += "\xF0\x9F\x8E\xAC";
        film += std::string(static_cast<size_t>(after), 'a');
        for (const bool frames : {false, true}) {
          const std::string own = "D:\\Out\\" + film + (frames ? "" : ".mp4");
          CHECK(whole(BeingMadePath(own, frames)) && whole(StoppedPath(own, frames)));
        }
      }
    }
  }
  // What goes out of the middle of a name, and one that is no longer than that stays as it is.
  const std::string deep = "D:\\" + std::string(231, 'd') + "\\";   // 235 characters
  const std::pair<const char*, const char*> cut[] = {{"1", "1"}, {"abcdefghij", "abcdefghij"}, {"abcdefghijk", "a"}, {"abcdefghijklm", "abm"}, {"abcdefghijklmnopq", "abcdopq"}};
  for (const auto& [own, is] : cut) CHECK(StoppedPath(deep + own, true) == deep + is + " (stopped)");
  CHECK(BeingMadePath(deep + "Scene of the night 2.mp4", false) == deep + "Scent 2 (being made).mp4");
  // The end stays, where a second camera's name and a date are: two scenes have a file and a folder of their own.
  for (const bool frames : {false, true}) {
    for (size_t length_of = 40; length((folder / (std::string(length_of, 'h') + " Camera 2") / "x").u8string()) <= 250; ++length_of) {
      const std::string one = (folder / (std::string(length_of, 'h') + " Camera ")).u8string(), end = frames ? "" : ".mp4";
      CHECK(BeingMadePath(one + "2" + end, frames) != BeingMadePath(one + "3" + end, frames));
      CHECK(StoppedPath(one + "2" + end, frames).find(" Camera 2 (stopped)") != std::string::npos);
    }
  }
  // Short ones are as they are, and so is one that was too long already.
  const std::string over = "D:\\" + std::string(300, 'x');
  CHECK(BeingMadePath(over + ".mp4", false) == over + " (being made).mp4");
  fs::remove_all(folder);
}

// The film's file is moved or renamed: its scenes are still that film's, added again or not.
void AMovedFilmIsStillTheSameFilm() {
  RenderQueue queue;
  const int one = queue.Add(Scene("Scene 1")), other = queue.Add(Scene("Scene 2"));
  CHECK(queue.FilmMoved("c:\\films\\scene 1.gta6film", "C:\\Films\\Military\\Night.gta6film"));
  CHECK(queue.Find(one)->source == "C:\\Films\\Military\\Night.gta6film" && queue.Find(other)->source == Scene("Scene 2").source);
  CHECK(!queue.FilmMoved("C:\\Films\\Scene 1.gta6film", "C:\\Films\\x.gta6film") && !queue.FilmMoved("", "C:\\x.gta6film"));
  RenderJob again = Scene("Night");
  again.source = "C:\\Films\\Military\\Night.gta6film";
  bool there = false;
  CHECK(queue.Add(again, &there) == one && there);
}

}  // namespace

int main() {
  TheScenesAreMadeInTheirOrder();
  TheSameSceneAgainTakesItsPlace();
  TwoFilmsOfOneNameAreTwoVideos();
  AddedFromItsFileItIsStillThatFilm();
  ItsListIsMovedAndCleared();
  TheQueueComesBackFromItsFile();
  AListThatCannotBeReadIsTriedAgain();
  NoFolderIsNoEmptyQueue();
  ANumberIsGivenOutOnce();
  TheVideoHasTheScenesName();
  TheStretchIsTheScenesOwn();
  WhatASceneCannotHaveIsLeftOut();
  TheLaterOfTheFileAndTheQueuedOneCounts();
  AVideoMadeAgainKeepsTheOneBefore();
  AVideoHeldForAMomentIsWaitedFor();
  TheWaitingOnesAsOneVideo();
  ASceneInOneVideoHasTheFirstOnesFile();
  AHalfVideoHasAnotherName();
  ALongNameCanStillBeMade();
  AMovedFilmIsStillTheSameFilm();
  return test::Finish("render_queue_tests");
}
