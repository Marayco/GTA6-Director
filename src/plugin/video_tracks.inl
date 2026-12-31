// The files beside the video being made (core/video_layers.h TrackKind), each by its word: as large and as fast as the
// video, and with a frame for each of its frames from the first on, so that an editing program has them on top of each
// other as they are. What a frame of one is made of is the caller's (plugin/video_layers.inl); a file more is one more
// Begin and a Write for each frame. Included by director.cpp, on the export's thread.

class VideoTracks {
 public:
  VideoTracks(const std::string& video, const ExportSettings& settings) : video_(video), settings_(settings) {}

  // As the video's file is begun: how large its frames are written, and how large the pictures come.
  void Shape(const ExportPlan& plan, uint32_t width, uint32_t height, uint32_t picture_width, uint32_t picture_height) {
    plan_ = plan;
    width_ = width;
    height_ = height;
    picture_width_ = picture_width;
    picture_height_ = picture_height;
  }

  // `blend`: how it is laid over what is under it (TrackFile).
  bool Begin(const std::string& word, TrackKind kind, std::string* why, const std::string& blend = {}) {
    auto out = std::make_unique<VideoOut>();
    const bool values = kind == TrackKind::Values || kind == TrackKind::FineValues;
    out->png = kind == TrackKind::FineValues || kind == TrackKind::Cut || settings_.format != ExportFormat::Mp4;
    out->deep = out->png && (values || kind == TrackKind::Cut || settings_.format == ExportFormat::Png16Sequence);
    out->path = TrackPath(video_, word, kind);
    out->name = word;
    std::error_code ignored;   // an earlier one of this name may have had more frames
    std::filesystem::remove_all(std::filesystem::u8path(out->path), ignored);
    if (!OpenVideoOut(out.get(), width_, height_, plan_, settings_, why)) return false;
    tracks_.push_back({word, std::move(out), blend});
    return true;
  }
  // A script beside them that puts the video and each of those that are over on a layer of its own (LayersScript), if
  // there is one. Without `frames` that of an earlier video of this name goes all the same.
  bool WriteScript(int frames, std::string* why) const {
    const std::filesystem::path video = std::filesystem::u8path(video_);
    const std::string name = (settings_.format == ExportFormat::Mp4 ? video.stem() : video.filename()).u8string();
    const std::filesystem::path script = video.parent_path() / std::filesystem::u8path(name + kScriptsEnd);
    std::error_code ignored;   // that of an earlier video of this name puts other files together
    std::filesystem::remove(script, ignored);
    if (over_.empty() || frames <= 0) return true;
    const auto file_of = [](const std::string& word, const std::string& path, const std::string& frames_name, bool png) {
      const std::string file = FileNameOf(path);
      return TrackFile{word, png ? file + "/" + FramesName(path, frames_name) + " 000001.png" : file, png, {}};
    };
    std::vector<TrackFile> files = {file_of("video", video_, name, InFrames(settings_))};
    for (const Over& one : over_) {
      files.push_back(file_of(one.word, one.path, one.word, one.png));
      files.back().blend = one.blend;
    }
    // Frames have their sound beside them (WriteVideo); an MP4 brings its own.
    const std::string sound = FramesSound(video_, name);
    if (InFrames(settings_) && std::filesystem::exists(std::filesystem::u8path(video_ + "\\" + sound), ignored)) {
      files.push_back({"sound", FileNameOf(video_) + "/" + sound, false, {}});
    }
    return ui::WriteText(script.u8string(), LayersScript(name, width_, height_, plan_.fps, frames, files), why);
  }
  // The folder of frames, or the file, of one that was begun.
  std::string PathOf(const std::string& word) {
    const Track* track = Of(word);
    return track ? track->out->path : std::string();
  }

  // A frame of one. True for one that was never begun: there is nothing to write.
  bool Write(const std::string& word, int frame, const Picture16& picture, std::string* why) {
    Track* track = Of(word);
    if (!track) return true;
    if (!Fits(picture, why)) return false;
    VideoOut* out = track->out.get();
    const bool shrinks = picture.width != width_ || picture.height != height_;
    if (shrinks) ShrinkRgb16(picture.rgb.data(), picture.width, picture.height, picture.width, width_, height_, &smaller_);
    const uint16_t* rgb = shrinks ? smaller_.data() : picture.rgb.data();
    if (out->deep) return Wrote(WriteVideoFrame16(out, rgb, width_, frame, why), word, why);
    NarrowRgb16(rgb, width_, height_, width_, &narrow_);
    return Wrote(WriteVideoFrame(out, narrow_.data(), width_, frame, why), word, why);
  }
  // One of TrackKind::Cut: the picture, and how much it covers of what is under it.
  bool Write(const std::string& word, int frame, const Picture16& picture, const Plane& cover, std::string* why) {
    Track* track = Of(word);
    if (!track) return true;
    if (!Fits(picture, why)) return false;
    if (cover.width != picture.width || cover.height != picture.height) {
      *why = "the picture changed its size";
      return false;
    }
    const bool shrinks = picture.width != width_ || picture.height != height_;
    if (shrinks) ShrinkRgb16(picture.rgb.data(), picture.width, picture.height, picture.width, width_, height_, &smaller_);
    const uint16_t* rgb = shrinks ? smaller_.data() : picture.rgb.data();
    Plane16 covers;
    CodePlane(Fitted(cover, false), 1.0f, &covers);
    std::vector<uint16_t> rgba(static_cast<size_t>(width_) * height_ * 4);
    for (size_t i = 0; i < covers.value.size(); ++i) {
      std::copy_n(rgb + i * 3, 3, rgba.data() + i * 4);
      rgba[i * 4 + 3] = covers.value[i];
    }
    const bool ok = track->out->png_queue
                        ? track->out->png_queue->WriteCut16(FrameFile(*track->out, frame), std::move(rgba), width_, height_, why)
                        : WriteCutPng16File(FrameFile(*track->out, frame), rgba.data(), width_, height_, width_, why);
    return Wrote(ok, word, why);
  }
  // One of values: `white` is the largest a file can say. `nearest`: they are never mixed.
  bool Write(const std::string& word, int frame, const Plane& plane, bool nearest, float white, std::string* why) {
    Track* track = Of(word);
    if (!track) return true;
    const Plane& from = Fitted(plane, nearest);
    if (track->out->png) {
      Plane16 coded;
      CodePlane(from, white, &coded);
      const bool ok = track->out->png_queue
                          ? track->out->png_queue->WriteGrey16(FrameFile(*track->out, frame), std::move(coded.value), coded.width, coded.height, why)
                          : WriteGrey16PngFile(FrameFile(*track->out, frame), coded.value.data(), coded.width, coded.height, coded.width, why);
      return Wrote(ok, word, why);
    }
    narrow_.resize(static_cast<size_t>(from.width) * from.height * 3);
    for (size_t i = 0; i < from.value.size(); ++i) {
      const auto grey = static_cast<uint8_t>(std::lround(std::clamp(from.value[i] / white, 0.0f, 1.0f) * 255.0f));
      std::fill_n(narrow_.begin() + static_cast<ptrdiff_t>(i * 3), 3, grey);
    }
    return Wrote(WriteVideoFrame(track->out.get(), narrow_.data(), from.width, frame, why), word, why);
  }

  // One that is not to be, with all that was written of it: a disk that runs full has the room again at once.
  void Drop(const std::string& word) {
    const auto at = Find(word);
    if (at == tracks_.end()) return;
    const std::string path = at->out->path;
    tracks_.erase(at);   // which closes its file
    std::error_code ignored;
    std::filesystem::remove_all(std::filesystem::u8path(path), ignored);
  }
  void DropAll() {
    while (!tracks_.empty()) Drop(std::string(tracks_.back().word));
  }
  // One is over after `written` frames: false when nothing of it can be used, with why if something went wrong.
  bool Close(const std::string& word, int written, double film_fps, double speed, std::string* why) {
    why->clear();
    const auto at = Find(word);
    if (at == tracks_.end()) return false;
    const bool finished = CloseVideoOut(at->out.get(), plan_, written, film_fps, speed, why);
    if (written <= 0 || (!finished && !at->out->png)) {   // an MP4 without its end opens nowhere
      Drop(word);
      return false;
    }
    why->clear();
    over_.push_back({word, at->out->path, at->out->png, at->blend});
    tracks_.erase(at);
    return true;
  }

 private:
  struct Track {
    std::string word;
    std::unique_ptr<VideoOut> out;
    std::string blend;
  };
  struct Over {
    std::string word, path;
    bool png = false;
    std::string blend;
  };
  std::vector<Track>::iterator Find(const std::string& word) {
    return std::find_if(tracks_.begin(), tracks_.end(), [&](const Track& one) { return one.word == word; });
  }
  Track* Of(const std::string& word) {
    const auto at = Find(word);
    return at == tracks_.end() ? nullptr : &*at;
  }
  bool Fits(const Picture16& picture, std::string* why) const {
    if (picture.width == picture_width_ && picture.height == picture_height_) return true;
    if (picture.width == width_ && picture.height == height_) return true;   // made smaller already
    *why = "the picture changed its size";
    return false;
  }
  const Plane& Fitted(const Plane& plane, bool nearest) {
    if (plane.width == width_ && plane.height == height_) return plane;
    ShrinkPlane(plane, width_, height_, nearest, &fitted_);
    return fitted_;
  }
  static std::wstring FrameFile(const VideoOut& out, int frame) {
    char number[16];
    std::snprintf(number, sizeof(number), "%06d", frame + 1);
    return std::filesystem::u8path(out.stem + number + ".png").wstring();
  }
  static bool Wrote(bool ok, const std::string& word, std::string* why) {
    if (!ok) *why = "a frame of the " + word + " could not be written (" + *why + ")";
    return ok;
  }

  const std::string video_;
  const ExportSettings settings_;
  ExportPlan plan_;
  uint32_t width_ = 0, height_ = 0, picture_width_ = 0, picture_height_ = 0;
  std::vector<Track> tracks_;
  std::vector<Over> over_;   // whole, in the order they were ended
  Plane fitted_;
  std::vector<uint16_t> smaller_;
  std::vector<uint8_t> narrow_;
};
