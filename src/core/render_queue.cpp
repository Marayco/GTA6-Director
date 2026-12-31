#include "core/render_queue.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <thread>

#include "core/file_names.h"
#include "core/film_projects.h"
#include "core/joined_video.h"
#include "core/json.h"
#include "core/video_layers.h"

namespace gta6d {
namespace {

using json::Value;

constexpr int kQueueVersion = 1;

std::string Folded(std::string_view path) {
  std::string out;
  out.reserve(path.size());
  for (const char c : path) out.push_back(c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  return out;
}

bool SameScene(const RenderJob& a, const RenderJob& b) {
  if (a.shot != b.shot || a.camera != b.camera) return false;
  if (a.source.empty() && b.source.empty()) return a.document != 0 && a.document == b.document;
  return SamePath(a.source, b.source);
}

std::string TextOf(const Value& object, const char* key) {
  const Value* value = object.Find(key);
  return value ? value->as_string() : std::string();
}
double NumberOf(const Value& object, const char* key) {
  const Value* value = object.Find(key);
  return value ? value->as_number() : 0.0;
}

// The longest path Windows opens as it is, in its own characters, and room for what is written into a folder beside the
// video's name: "\\<name> 000001.png", "\\<name> - green screen\\timing.json.saving".
constexpr size_t kMostPath = 259;
constexpr size_t kInAFolder = 48;

// How much of a name's end stays when it is made shorter: a camera's number or a date there tells it from the others.
constexpr size_t kNamesEnd = 16;

// "<folder>\\<name><added>.mp4", or the folder's name with it. Where only what is added makes the path too long to be
// written to, the name loses as much out of its middle, unless it is shorter than that. A folder needs to be no shorter
// than it is without: whatever has room in that one then has it here.
std::string NamedWith(const std::string& target, bool folder, const std::wstring& added) {
  const std::filesystem::path path = std::filesystem::u8path(target);
  std::wstring name = folder ? path.filename().wstring() : path.stem().wstring();
  const size_t own = path.wstring().size() + (folder ? name.size() + kInAFolder : 0), whole = own + added.size();
  const size_t less = whole <= kMostPath ? 0 : folder ? std::min(whole - kMostPath, added.size()) : own <= kMostPath ? whole - kMostPath : 0;
  if (less > 0 && less < name.size()) {
    const size_t keep = name.size() - less;
    size_t end = name.size() - std::min(kNamesEnd, keep / 2), begin = end - less;
    const auto half = [&](size_t at) { return at < name.size() && name[at] >= 0xDC00 && name[at] <= 0xDFFF; };
    if (half(begin)) --begin;   // not between the two halves of a character
    if (half(end)) ++end;
    name.erase(begin, end - begin);
  }
  return (path.parent_path() / (name + added + (folder ? std::wstring() : path.extension().wstring()))).u8string();
}

}  // namespace

const char* RenderStateName(RenderState state) {
  switch (state) {
    case RenderState::Rendering: return "rendering";
    case RenderState::Done: return "done";
    case RenderState::Failed: return "failed";
    case RenderState::Waiting: break;
  }
  return "waiting";
}

bool SamePath(std::string_view a, std::string_view b) { return Folded(a) == Folded(b); }

std::string RenderPlace(const RenderJob& job) {
  std::string folder = job.settings.folder;
  while (!folder.empty() && (folder.back() == '\\' || folder.back() == '/')) folder.pop_back();
  return folder + "\\" + job.name + (Separate(job.settings) ? "" : ExportEnd(job.settings));
}

std::string RenderTarget(const RenderJob& job, const std::string& place) {
  if (!Separate(job.settings)) return place;
  return place + "\\" + job.name + ExportEnd(job.settings);
}
std::string RenderTarget(const RenderJob& job) { return RenderTarget(job, RenderPlace(job)); }

std::string WithoutEndSlashes(std::string path) {
  while (path.size() > 1 && (path.back() == '\\' || path.back() == '/') && path[path.size() - 2] != ':') path.pop_back();
  return path;
}

std::string BeingMadePath(const std::string& target, bool folder) { return NamedWith(target, folder, L" (being made)"); }
std::string StoppedPath(const std::string& target, bool folder) { return NamedWith(target, folder, L" (stopped)"); }

std::string RenderNameOf(const Film& film, int shot, int camera, std::string_view file_path) {
  std::string name(file_path);
  if (const size_t slash = name.find_last_of("\\/"); slash != std::string::npos) name.erase(0, slash + 1);
  if (const size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0) name.erase(dot);
  if (name.empty()) name = film.title;
  if (shot >= 0 && shot < static_cast<int>(film.shots.size())) {
    const Shot& one = film.shots[static_cast<size_t>(shot)];
    const Item* first = ViewCamera(one, 0);
    const Item* used = ViewCamera(one, camera);
    if (used && first && used->id != first->id && !used->name.empty()) name += " " + used->name;
  }
  return SafeFileName(name);
}

void TakeCaptureRange(const Shot& shot, ExportSettings* settings) {
  settings->range = shot.capture_whole     ? ExportRange::WholeFilm
                    : shot.capture_in >= 0 ? ExportRange::Custom
                                           : ExportRange::CameraKeys;
  settings->in = std::max(0, shot.capture_in);
  settings->out = shot.capture_out >= 0 ? shot.capture_out : shot.length - 1;
}

ExportSource SourceOf(const Film& film, int shot, int camera) {
  ExportSource source;
  source.film_fps = std::max(1, film.fps);
  if (shot < 0 || shot >= static_cast<int>(film.shots.size())) return source;
  const Shot& one = film.shots[static_cast<size_t>(shot)];
  source.film_length = one.length;
  const auto blur = film.look.set.find("motion-blur");   // by the Look page's own name, in percent
  const auto blur_on_it = film.look.set.find("motion-blur-on");
  const float blur_still = blur != film.look.set.end() ? blur->second / 100.0f : 0.0f;
  const bool blur_on = blur_on_it != film.look.set.end() ? blur_on_it->second > 0.5f : (blur_still > 0.001f || !one.motion_blur_keys.empty());
  source.look_blur = blur_on ? MostLookBlur(blur_still, one.motion_blur_keys) : 0.0f;
  if (const Item* used = ViewCamera(one, camera)) {
    source.portrait = used->phone_portrait;
    source.viewfinder = used->phone_overlay;
    source.camera_keys = used->keys;
    if (int first = 0, last = 0; IsPlayerView(*used) && CameraSpan(*used, &first, &last)) source.camera_keys = {first, last};
    std::sort(source.camera_keys.begin(), source.camera_keys.end());
  }
  return source;
}

void LeaveOutWhatItHasNot(const Film& film, int shot, int camera, ExportSettings* settings) {
  if (shot < 0 || shot >= static_cast<int>(film.shots.size())) return;
  if (film.shots[static_cast<size_t>(shot)].overlays.empty()) settings->layers.overlays = false;
  if (SourceOf(film, shot, camera).viewfinder) settings->lens = 0;
}

const RenderJob* RenderQueue::Find(int id) const {
  for (const RenderJob& job : jobs_) {
    if (job.id == id) return &job;
  }
  return nullptr;
}

RenderJob* RenderQueue::Get(int id) { return const_cast<RenderJob*>(Find(id)); }

int RenderQueue::Add(RenderJob job, bool* again) {
  if (again) *again = false;
  RenderJob* before = nullptr;
  for (RenderJob& one : jobs_) {
    if (one.state != RenderState::Rendering && SameScene(one, job)) before = &one;
  }
  // Another scene's video keeps its name; the one being made now of this very scene gives way to the new one's.
  const std::string wanted = job.name;
  const auto taken = [&] {
    const std::string place = RenderPlace(job);
    return std::any_of(jobs_.begin(), jobs_.end(), [&](const RenderJob& one) {
      return &one != before && !SameScene(one, job) && SamePath(RenderPlace(one), place);
    });
  };
  for (int n = 2; taken(); ++n) job.name = wanted + " " + std::to_string(n);
  job.state = RenderState::Waiting;
  job.note.clear();
  job.output.clear();
  job.seconds = 0;
  if (before) {
    if (again) *again = true;
    job.id = before->id;
    job.crossfade = before->crossfade;
    if (job.document == 0) job.document = before->document;   // from its file this time: it is still that film
    *before = std::move(job);
    return before->id;
  }
  job.id = next_++;
  jobs_.push_back(std::move(job));
  return jobs_.back().id;
}

bool RenderQueue::Remove(int id) {
  const auto at = std::find_if(jobs_.begin(), jobs_.end(), [id](const RenderJob& job) { return job.id == id; });
  if (at == jobs_.end() || at->state == RenderState::Rendering) return false;
  jobs_.erase(at);
  return true;
}

bool RenderQueue::Move(int id, int by) {
  const auto at = std::find_if(jobs_.begin(), jobs_.end(), [id](const RenderJob& job) { return job.id == id; });
  if (at == jobs_.end()) return false;
  const int from = static_cast<int>(at - jobs_.begin());
  const int to = std::clamp(from + by, 0, static_cast<int>(jobs_.size()) - 1);
  if (to == from) return false;
  if (to > from) std::rotate(jobs_.begin() + from, jobs_.begin() + from + 1, jobs_.begin() + to + 1);
  else std::rotate(jobs_.begin() + to, jobs_.begin() + from, jobs_.begin() + from + 1);
  return true;
}

bool RenderQueue::Again(int id) {
  RenderJob* job = Get(id);
  if (!job || (job->state != RenderState::Done && job->state != RenderState::Failed)) return false;
  Wait(id, std::string());
  return true;
}

int RenderQueue::ClearDone() {
  const size_t before = jobs_.size();
  jobs_.erase(std::remove_if(jobs_.begin(), jobs_.end(), [](const RenderJob& job) { return job.state == RenderState::Done; }),
              jobs_.end());
  return static_cast<int>(before - jobs_.size());
}

bool RenderQueue::FilmMoved(const std::string& from, const std::string& to) {
  bool any = false;
  for (RenderJob& job : jobs_) {
    if (from.empty() || !SamePath(job.source, from)) continue;
    job.source = to;
    any = true;
  }
  return any;
}

int RenderQueue::Count(RenderState state) const {
  return static_cast<int>(std::count_if(jobs_.begin(), jobs_.end(), [state](const RenderJob& job) { return job.state == state; }));
}

std::vector<int> RenderQueue::Waiting() const {
  std::vector<int> ids;
  for (const RenderJob& job : jobs_) {
    if (job.state == RenderState::Waiting) ids.push_back(job.id);
  }
  return ids;
}

void RenderQueue::SetOneVideo(bool on, std::string name) {
  one_.on = on;
  one_.name = name.empty() ? std::string() : SafeFileName(name);
}

bool RenderQueue::SetCrossfade(int id, double seconds) {
  RenderJob* job = Get(id);
  const double kept = CrossfadeSeconds(seconds);
  if (!job || job->crossfade == kept) return false;
  job->crossfade = kept;
  return true;
}

std::string OneVideoName(const RenderQueue& queue) {
  if (!queue.one_video().name.empty()) return queue.one_video().name;
  const std::vector<int> ids = queue.Waiting();
  if (ids.empty()) return "One video";
  const std::string& first = queue.Find(ids.front())->name;
  return ids.size() == 1 ? first : SafeFileName(first + " to " + queue.Find(ids.back())->name);
}

std::string OneVideoTarget(const RenderQueue& queue) {
  const std::vector<int> ids = queue.Waiting();
  if (ids.empty()) return {};
  RenderJob whole = *queue.Find(ids.front());
  whole.name = OneVideoName(queue);
  whole.settings.format = ExportFormat::Mp4;
  whole.settings.separate = false;
  return RenderTarget(whole);
}

ExportSettings SettingsInOneVideo(const ExportSettings& first, int fps, const ExportSettings& own) {
  ExportSettings settings = own;
  settings.width = first.width;
  settings.height = first.height;
  settings.fps = fps;
  settings.format = ExportFormat::Mp4;
  settings.quality = first.quality;
  settings.folder = first.folder;
  settings.separate = false;   // the layers are of a scene, not of what several are joined to
  return settings;
}

int RenderQueue::Next() const {
  for (const RenderJob& job : jobs_) {
    if (job.state == RenderState::Waiting) return job.id;
  }
  return 0;
}

void RenderQueue::Start(int id) {
  if (RenderJob* job = Get(id)) {
    job->state = RenderState::Rendering;
    job->note.clear();
  }
}

void RenderQueue::Finish(int id, bool ok, std::string note, std::string output, double seconds) {
  if (RenderJob* job = Get(id)) {
    job->state = ok ? RenderState::Done : RenderState::Failed;
    job->note = std::move(note);
    job->output = std::move(output);
    job->seconds = seconds;
  }
}

void RenderQueue::Wait(int id, std::string note) {
  if (RenderJob* job = Get(id)) {
    job->state = RenderState::Waiting;
    job->note = std::move(note);
    job->output.clear();
    job->seconds = 0;
  }
}

std::string RenderQueue::Text() const {
  Value root = Value::Object();
  root.Set("render_queue", Value::Number(kQueueVersion));
  root.Set("next", Value::Number(next_));
  if (one_.on || !one_.name.empty()) {
    Value one = Value::Object();
    one.Set("on", Value::Bool(one_.on));
    if (!one_.name.empty()) one.Set("name", Value::String(one_.name));
    root.Set("one_video", std::move(one));
  }
  Value jobs = Value::Array();
  for (const RenderJob& job : jobs_) {
    Value one = Value::Object();
    one.Set("id", Value::Number(job.id));
    one.Set("name", Value::String(job.name));
    if (!job.source.empty()) one.Set("film", Value::String(job.source));
    if (job.shot) one.Set("shot", Value::Number(job.shot));
    one.Set("camera", Value::Number(job.camera));
    one.Set("added", Value::Number(static_cast<double>(job.added)));
    one.Set("state", Value::String(RenderStateName(job.state)));
    if (!job.note.empty()) one.Set("note", Value::String(job.note));
    if (!job.output.empty()) one.Set("output", Value::String(job.output));
    if (job.seconds > 0) one.Set("seconds", Value::Number(job.seconds));
    if (job.crossfade > 0) one.Set("crossfade", Value::Number(job.crossfade));
    one.Set("export", ExportSettingsValue(job.settings));
    if (!job.settings.layers.who.empty()) {   // items of this film, which the person's own settings do not keep
      Value who = Value::Array();
      for (const int id : job.settings.layers.who) who.Push(Value::Number(id));
      one.Set("cut_out", std::move(who));
    }
    jobs.Push(std::move(one));
  }
  root.Set("jobs", std::move(jobs));
  return json::Write(root);
}

bool RenderQueue::Read(std::string_view text, std::string* error) {
  Value root;
  std::string why;
  if (!json::Parse(text, &root, &why)) {
    if (error) *error = why;
    return false;
  }
  const Value* jobs = root.Find("jobs");
  if (!root.Find("render_queue") || !jobs || !jobs->is_array()) {
    if (error) *error = "it is no render queue";
    return false;
  }
  std::vector<RenderJob> read;
  int next = std::max(1, static_cast<int>(std::clamp(NumberOf(root, "next"), 1.0, 1e9)));
  for (const Value& one : jobs->items()) {
    RenderJob job;
    job.id = one.Find("id") ? one.Find("id")->as_int() : 0;
    job.name = SafeFileName(TextOf(one, "name"));
    const bool twice = std::any_of(read.begin(), read.end(), [&job](const RenderJob& other) { return other.id == job.id; });
    if (job.id <= 0 || twice || !one.Find("name")) continue;   // its film could not be told from another's
    job.source = TextOf(one, "film");
    job.shot = std::max(0, static_cast<int>(NumberOf(one, "shot")));
    job.camera = std::max(0, static_cast<int>(NumberOf(one, "camera")));
    job.added = static_cast<int64_t>(NumberOf(one, "added"));
    job.note = TextOf(one, "note");
    job.output = TextOf(one, "output");
    job.seconds = NumberOf(one, "seconds");
    job.crossfade = CrossfadeSeconds(NumberOf(one, "crossfade"));
    if (const Value* settings = one.Find("export")) ReadExportSettings(*settings, &job.settings);
    if (const Value* who = one.Find("cut_out"); who && who->is_array()) {
      for (const Value& id : who->items()) {
        if (id.as_int() > 0) job.settings.layers.who.push_back(id.as_int());
      }
    }
    const std::string state = TextOf(one, "state");
    if (state == "done") job.state = RenderState::Done;
    else if (state == "failed") job.state = RenderState::Failed;
    else if (state == "rendering") job.note = "The game closed while it was being made.";
    next = std::max(next, job.id + 1);
    read.push_back(std::move(job));
  }
  jobs_ = std::move(read);
  next_ = next;
  one_ = OneVideo{};
  if (const Value* one = root.Find("one_video"); one && one->is_object()) {
    const Value* on = one->Find("on");
    SetOneVideo(on && on->as_bool(), TextOf(*one, "name"));
  }
  return true;
}

bool QueueOnDisk::list() const {
  return std::any_of(files.begin(), files.end(), [](const std::string& name) { return SamePath(name, kQueueList); });
}

QueueRead ReadQueue(const QueueOnDisk& disk, RenderQueue* queue, std::string* error) {
  if (!disk.folder) {
    *error = "its folder is not there";
    return QueueRead::NotNow;
  }
  if (disk.list() && !disk.readable) return QueueRead::NotNow;   // `error` is the reader's
  RenderQueue read;
  if (disk.list() && !read.Read(disk.text, error)) return QueueRead::Damaged;
  for (const std::string& name : disk.files) {
    constexpr std::string_view kEnd = kFilmExtension;
    if (name.size() <= kEnd.size() || name.compare(name.size() - kEnd.size(), kEnd.size(), kEnd) != 0) continue;
    const std::string number = name.substr(0, name.size() - kEnd.size());
    if (number.size() > 9 || !std::all_of(number.begin(), number.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
    read.NumberFrom(std::stoi(number) + 1);
  }
  *queue = std::move(read);
  return QueueRead::InHand;
}

std::string RenderQueueSummary(const RenderQueue& queue) {
  std::string out;
  const auto add = [&](RenderState state, const char* word) {
    const int count = queue.Count(state);
    if (!count) return;
    if (!out.empty()) out += ", ";
    out += std::to_string(count) + " " + word;
  };
  add(RenderState::Rendering, "being made");
  add(RenderState::Waiting, "waiting");
  add(RenderState::Done, "done");
  add(RenderState::Failed, "failed");
  return out;
}

namespace {

// Whether a folder is what an earlier render of this name made, and may make way: one of the person's own stays.
bool ARender(const std::filesystem::path& folder, const std::string& name) {
  std::error_code code;
  if (!std::filesystem::is_directory(folder, code)) return false;
  for (const std::string& one : {name + ".mp4", name, name + " 000001.png", std::string("frame 000001.png"), std::string("timing.json")}) {
    if (std::filesystem::exists(folder / std::filesystem::u8path(one), code)) return true;
  }
  return std::filesystem::is_empty(folder, code);
}

// The person's own things out of the folder that was put aside, back into the one in its place: a project beside the
// layers it is made of. What cannot go back stays where it is.
void GiveBack(const std::filesystem::path& aside, const std::filesystem::path& to, const std::string& name) {
  namespace fs = std::filesystem;
  std::error_code code;
  std::vector<fs::path> theirs;
  for (fs::directory_iterator at(aside, code), end; !code && at != end; at.increment(code)) {
    if (!MadeWith(name, at->path().filename().u8string())) theirs.push_back(at->path());
  }
  for (const fs::path& one : theirs) {
    std::error_code moved;
    if (!fs::exists(to / one.filename(), moved)) fs::rename(one, to / one.filename(), moved);
  }
}

}  // namespace

bool PutRendered(const std::string& made, const std::string& target, const std::string& stamp, std::string* placed,
                 std::string* error, double patience, std::string* before, const std::string& video) {
  namespace fs = std::filesystem;
  std::error_code code;
  const fs::path from = fs::u8path(made);
  fs::path to = fs::u8path(target);
  if (!fs::exists(from, code)) {
    *error = "the finished video is not where it was written";
    return false;
  }
  const std::string stem = to.stem().u8string(), extension = to.extension().u8string();
  // Frames are in a folder, whose name has no extension to tell from the rest of it.
  const bool folder = fs::is_directory(from, code);
  const std::string name = folder ? to.filename().u8string() : stem, tail = folder ? std::string() : extension;
  const std::string within = video.empty() ? name : video;
  // Nothing is renamed onto a place that could not be looked at: a finished video may be there.
  const auto unknown = [&](const std::error_code& why) {
    *error = "it could not be renamed (" + why.message() + ")";
    *placed = made;
    return true;
  };
  fs::path aside;
  const bool there = fs::exists(to, code);
  if (!there && code) return unknown(code);
  if (there) {
    if (folder && !ARender(to, within)) {
      code = std::make_error_code(std::errc::file_exists);
    } else {
      const fs::path earlier = to.parent_path() / "Earlier versions";
      fs::create_directories(earlier, code);
      fs::path kept = earlier / fs::u8path(name + " " + stamp + tail);
      for (int n = 2; fs::exists(kept, code) && n < 100; ++n) kept = earlier / fs::u8path(name + " " + stamp + " " + std::to_string(n) + tail);
      code.clear();
      fs::rename(to, kept, code);
      if (!code) aside = kept;
    }
    std::error_code unseen;   // `code` says why the one there stays
    for (int n = 2; code && fs::exists(to, unseen) && n < 100; ++n) to = to.parent_path() / fs::u8path(name + " " + std::to_string(n) + tail);
    if (code && unseen) return unknown(unseen);
  }
  using Clock = std::chrono::steady_clock;
  const auto until = Clock::now() + std::chrono::duration<double>(patience);
  for (;;) {
    code.clear();
    fs::rename(from, to, code);
    if (!code || Clock::now() >= until) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }
  if (code) {
    *error = "it could not be renamed (" + code.message() + ")";
    if (!aside.empty()) fs::rename(aside, to, code);   // the one before stays where whatever uses it looks for it
    *placed = made;
    return true;
  }
  *placed = to.u8string();
  if (!aside.empty()) {
    if (folder) GiveBack(aside, to, within);
    if (before) *before = aside.u8string();
  }
  return true;
}

}  // namespace gta6d
