#pragma once

// The render queue: the scenes that wait to be made into videos, one after another. Each entry has the film as it
// was added, so
// one that was never saved, or is changed or deleted afterwards, still renders; the entries are kept on disk
// (Documents\GTA6 Director\Render Queue), so a game that closes meanwhile loses none of them.
// Nothing here knows the game: plugin/director.cpp opens the films and makes the videos, ui/render_queue_ui.cpp
// shows the list. PutRendered at the end is the only thing that touches a file.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/export_settings.h"
#include "core/film.h"

namespace gta6d {

enum class RenderState { Waiting, Rendering, Done, Failed };
const char* RenderStateName(RenderState state);   // "waiting", "rendering", "done", "failed"

struct RenderJob {
  int id = 0;               // its own for as long as the queue lives; its film is kept as "<id>.gta6film"
  std::string name;         // what the video is called, without an extension: the film's, and its camera's if it has several
  std::string source;       // the film's own file; empty for one that was never saved
  uint64_t document = 0;    // the open film it was added from (Document::serial), for one without a file; not on disk
  int shot = 0;             // which shot of the film
  int camera = 0;           // the item whose path it is; 0: the first
  int64_t added = 0;        // when its film was kept here, seconds since 1970
  ExportSettings settings;  // with the folder it goes to
  RenderState state = RenderState::Waiting;
  std::string note;         // done: what was made; failed: why; waiting: what became of the last try
  std::string output;       // done: the file, or the folder of frames
  double seconds = 0;       // done: how long it took
  double crossfade = 0;     // in one video: seconds it comes in over the scene before it (core/joined_video.h); 0: a straight cut
};

// All that wait made into one finished video, in the queue's order, instead of one each.
struct OneVideo {
  bool on = false;
  std::string name;         // what it is called, without an extension; empty: after the scenes it has (OneVideoName)
};

// Where what a job makes goes: "<folder>\<name>.mp4", or a folder of that name for frames, and for a video with its
// layers. No time in it: a scene made again takes the place of the one before in whatever uses it (PutRendered keeps the
// older one beside it).
std::string RenderPlace(const RenderJob& job);
// And the video itself: with layers "<folder>\<name>\<name>.mp4". `place`: where what was made is, if not there.
std::string RenderTarget(const RenderJob& job);
std::string RenderTarget(const RenderJob& job, const std::string& place);
// The name a video has while it is made, beside its own: "<name> (being made).mp4". It gets its own once it is whole
// (PutRendered), so nothing that has the video's name is ever half of one. `folder`: frames in a folder of that name.
std::string BeingMadePath(const std::string& target, bool folder);
// A folder as it is named above and in PutRendered: "D:\\Frames", also where it was given as "D:\\Frames\\".
std::string WithoutEndSlashes(std::string path);
// And the first part of one that was stopped or broke off, which plays: "<name> (stopped).mp4".
std::string StoppedPath(const std::string& target, bool folder);
// Two paths that are one file to Windows.
bool SamePath(std::string_view a, std::string_view b);

// What a scene's video is called: the film's file's name, or its title when it has none, and its camera's name after
// it when the film has more than one camera and this is not the first. `shot` is the one of `film` it is made of.
std::string RenderNameOf(const Film& film, int shot, int camera, std::string_view file_path);
// The stretch of the shot that is made, as its marks on the timeline say, into `settings` (Shot::capture_in...).
void TakeCaptureRange(const Shot& shot, ExportSettings* settings);
// What an export of the shot through this camera is, for a plan before the film is open (without the picture's size).
ExportSource SourceOf(const Film& film, int shot, int camera);
// What was chosen and this one cannot have: layers of overlays where there are none, and the real lens behind a phone's
// viewfinder, which is in every frame.
void LeaveOutWhatItHasNot(const Film& film, int shot, int camera, ExportSettings* settings);

class RenderQueue {
 public:
  const std::vector<RenderJob>& jobs() const { return jobs_; }
  const RenderJob* Find(int id) const;

  // Adds a scene to the end and returns its id. The same scene again (the same film, shot and camera) takes the place
  // of its entry, waiting again, unless that one is being made just now. A name another scene's video already has in
  // that folder gets a number. `again` (when wanted) says whether it was there.
  int Add(RenderJob job, bool* again = nullptr);
  // The next new one gets this number or a higher one: films of a list that was lost may have those below.
  void NumberFrom(int next) { next_ = next > next_ ? next : next_; }
  bool Remove(int id);              // not the one being made
  bool Move(int id, int by);        // up (below 0) or down the list, as far as it goes; false when it does not move
  bool Again(int id);               // a done or failed one waits again
  int ClearDone();                  // takes the done ones out; how many
  // A film's file is somewhere else now: the scenes added from it are still that film's. False when none is.
  bool FilmMoved(const std::string& from, const std::string& to);
  int Count(RenderState state) const;
  std::vector<int> Waiting() const;      // in their order

  const OneVideo& one_video() const { return one_; }
  void SetOneVideo(bool on, std::string name);
  bool SetCrossfade(int id, double seconds);   // from the scene before into this one; false when nothing changes

  // The next one to make: the first that waits. 0 for none.
  int Next() const;
  void Start(int id);
  // It was made (`note` says what, `output` where), or it was not (`note` says why).
  void Finish(int id, bool ok, std::string note, std::string output, double seconds);
  void Wait(int id, std::string note);   // stopped before it was done: it waits again

  // The queue as a file, and back. One that was being made when the file was written waits again. False, and nothing
  // changes, when the text is no queue.
  std::string Text() const;
  bool Read(std::string_view text, std::string* error);

 private:
  RenderJob* Get(int id);

  std::vector<RenderJob> jobs_;
  int next_ = 1;
  OneVideo one_;
};

// The queue's folder as it was just looked at.
struct QueueOnDisk {
  bool folder = false;               // it is there, and `files` is all that is in it
  std::vector<std::string> files;    // their names
  bool readable = false;             // its list, one of them, could be read ...
  std::string text;                  // ... and says this
  bool list() const;
};
inline constexpr char kQueueList[] = "queue.json";
enum class QueueRead {
  NotNow,    // nobody knows what waits there: it is looked at again, and nothing is written until then
  Damaged,   // the list is no list: it is put aside, and the folder looked at again
  InHand,    // `queue` is what waits there, nothing where the folder is there and has no list
};
// A new scene's film never gets the number of one that lies there, on the list or not: it may be the only one of a scene whose
// list could not be written. `queue` is left alone but for InHand; `error` says why it is not.
QueueRead ReadQueue(const QueueOnDisk& disk, RenderQueue* queue, std::string* error);

// When the queue's list is looked at again that could not be read, by the thread that draws the editor: after a while that grows
// from 2 to 60 seconds, counted from the end of the last try. One that took long itself (a drive that is slow to fail) is tried
// again only where something is to be done with the list. Milliseconds of one clock.
class ReadAgain {
 public:
  static constexpr uint64_t kFirst = 2000, kMost = 60000, kSlow = 500;
  bool Due(uint64_t now, bool asked) const { return asked || wait_ == 0 || (!slow_ && now - ended_ >= wait_); }
  void Failed(uint64_t began, uint64_t ended) {
    slow_ = ended - began >= kSlow;
    ended_ = ended;
    wait_ = wait_ == 0 ? kFirst : wait_ * 2 < kMost ? wait_ * 2 : kMost;
  }

 private:
  uint64_t ended_ = 0, wait_ = 0;
  bool slow_ = false;
};

// The one video of all that wait: its name as typed, or "<first> to <last>".
std::string OneVideoName(const RenderQueue& queue);
// Its file, "" when nothing waits: in the folder of the first scene of it.
std::string OneVideoTarget(const RenderQueue& queue);
// A scene's settings in it: size, rate, file and quality are the first scene's for all of them, with `fps` the rate that
// one has; its stretch, and how finely its frames are made, stay its own. Layers are only made of a video of its own.
ExportSettings SettingsInOneVideo(const ExportSettings& first, int fps, const ExportSettings& own);

// Whether a job is made of the film's own file, saved again since the scene was added, instead of the film as added:
// what the person did last counts. `modified`: when the file was last written, 0 when it is not there.
inline bool SavedSince(const RenderJob& job, int64_t modified) { return modified > job.added; }

// "3 waiting, 2 done, 1 failed"; "" for an empty queue.
std::string RenderQueueSummary(const RenderQueue& queue);

// A finished video from where it was written to where it belongs. One that is there already is not lost: it goes to
// "Earlier versions" beside it, with `stamp` ("2026-12-22 21-55-10") after its name. When it cannot be moved (another
// program has it open), or is a folder no render made, the new one gets a number instead. `placed` is where it is now.
// The new one may be held for a moment by whatever looks at new files (a virus scan, the search index, a sync client):
// it is tried for `patience` seconds. Still held then, it stays where it was written, `placed` says so and `error` why.
// False only when there is no finished video.
// Out of a folder that makes way what the person put into it comes into the new one: a project made of the layers beside
// them. `before`: where the one before is now, if there was one. `video`: what the video or the frames in a folder are
// called, where that is not the folder's own name ("Scene 1" in "Scene 1 (stopped)").
bool PutRendered(const std::string& made, const std::string& target, const std::string& stamp, std::string* placed,
                 std::string* error, double patience = 10.0, std::string* before = nullptr, const std::string& video = {});

}  // namespace gta6d
