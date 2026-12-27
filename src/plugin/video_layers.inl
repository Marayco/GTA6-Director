// The layers of the video being made (core/video_layers.h). WriteVideo goes through the film twice with one of these: the
// first time makes the video and its depth and keeps what the others need of each frame, the second time the people and
// vehicles cut out are not in the picture and the others are made. The film's overlays are made the first time too. What
// goes wrong here costs a layer, never the video.
// Files of other things the video is put together from go the same way: a Begin in Open, a Write in Picture, which has each
// frame as the first time through made it, before the look. Included by director.cpp, on the export's thread.

class VideoLayers {
 public:
  VideoLayers(const std::string& video, const ExportSettings& settings)
      : video_(video), settings_(settings), left_(settings.layers), samples_(VideoSamples(settings)), tracks_(video, settings) {}
  ~VideoLayers() { Forget(); }
  VideoLayers(const VideoLayers&) = delete;
  VideoLayers& operator=(const VideoLayers&) = delete;

  bool second() const { return second_; }
  // Whether the film has to be gone through once more, and from there on it is.
  bool wants_second() const { return !second_ && left_.Hides() && frames_ > 0; }
  void GoAgain() { second_ = true; }

  // Whether a frame's `sample`th is taken this time: for a matte alone only those whose depth is read.
  bool Takes(int sample) const { return !second_ || left_.Plate() || ReadsDepthOf(sample, samples_); }
  bool ReadsPictures() const { return !second_ || left_.Plate(); }
  // Where the camera was for it the first time, whoever's hand or head it was on.
  const LensView* ViewOf(int frame, int sample) const {
    const size_t at = static_cast<size_t>(frame) * samples_ + sample;
    return second_ && at < views_.size() ? &views_[at] : nullptr;
  }

  // Under g_mutex, as each time begins. False when the film is not the one the video was made of any more. (Its revision
  // says nothing: a film learns the looks of people and vehicles the game makes while it is gone through.)
  bool SameFilm() {
    const std::array<uint64_t, 2> now = {g_doc->serial(), static_cast<uint64_t>(g_doc->shot_index())};
    if (!second_) film_ = now;
    return film_ == now;
  }
  // The person's own camera, to go back to: as it was before the first time, for the second begins from the film's view.
  void OwnCamera(FreePose* own) {
    if (second_) *own = own_;
    else own_ = *own;
  }
  // The hour of the day the video's frames began at.
  float hour() const { return hour_; }

  // The files are begun, once the video's size is known. False with why: the second time there is nothing to make then.
  bool Open(const ExportPlan& plan, uint32_t width, uint32_t height, uint32_t picture_width, uint32_t picture_height, bool portrait,
            bool by_steps, std::string* why) {
    plan_ = plan;
    width_ = width;
    height_ = height;
    picture_width_ = picture_width;
    picture_height_ = picture_height;
    portrait_ = portrait;
    tracks_.Shape(plan, width, height, picture_width, picture_height);
    if (!second_) each_ = settings_.format == ExportFormat::Mp4 ? VideoBitrate(width, height, static_cast<uint32_t>(plan.fps), static_cast<int>(settings_.quality)) / 8.0 / plan.fps
                                                               : 3.0 * width * height * (settings_.format == ExportFormat::Png16Sequence ? 2 : 1);
    if (second_) {
      for (const Layer layer : {Layer::Green, Layer::Matte, Layer::Clean}) {
        if (left_.Has(layer) && !Begin(layer, why)) Drop(Only(layer), "it could not be started (" + *why + ")");
      }
      return left_.Hides();
    }
    {
      FilmLock lock(g_mutex);
      hour_ = g_hour_wish >= 0 ? g_hour_wish : g_hour;
    }
    if (!by_steps) {
      Drop(left_, "the game's time cannot be told step by step here");
      return true;
    }
    const std::string no_depth = NoDepthHere();
    if (!no_depth.empty()) Drop(OfDepths(), no_depth);
    if (left_.depth) {
      if (!Begin(Layer::Depth, why)) {
        Drop(Only(Layer::Depth), "it could not be started (" + *why + ")");
      } else {
        // Its far end in words, in the folder.
        const std::string word = LayerFileWord(Layer::Depth), folder = tracks_.PathOf(word);
        std::ofstream note(std::filesystem::u8path(folder + "\\" + word + ".txt"), std::ios::binary | std::ios::trunc);
        note << DepthNote(FileNameOf(folder), left_.far_metres);
        if (!note.flush()) Say("the note beside its depth could not be written");
      }
    }
    if (left_.overlays && !BeginOverlays(why)) Drop(Only(Layer::Overlays), *why);
    if (left_.Hides()) {
      const std::filesystem::path folder = std::filesystem::u8path(KeptLayersFolder(video_));
      std::error_code code;
      std::filesystem::remove_all(folder, code);   // of a game that closed in the middle of this one
      std::filesystem::create_directories(folder, code);
      keeps_ = !code;
      if (code) Drop(OfTheSecond(), "the folder for what they are made of could not be made (" + code.message() + ")");
    }
    views_.reserve(static_cast<size_t>(plan.frames) * samples_);
    breathes_.reserve(static_cast<size_t>(plan.frames));
    return true;
  }

  // The first time, while the world stands at a frame's `sample`th.
  void Sample(int sample) {
    const fly::State now = fly::Get();
    LensView view;
    std::copy_n(now.position, 3, view.pose.position);
    view.pose.yaw = now.yaw;
    view.pose.pitch = now.pitch;
    view.pose.roll = now.roll;
    view.fov = now.fov;
    if (left_.Hides()) {
      views_.push_back(view);
      if (!anyone_ && sample == 0) {
        FilmLock lock(g_mutex);
        anyone_ = !CutOutNow(settings_.layers).empty();
      }
    }
    if (!(left_.depth || left_.Cuts()) || !ReadsDepthOf(sample, samples_)) return;
    char broke[kWhyRoom] = "";
    std::string why;
    bool read = false;
    if (!RunWork([&] {
          DepthFrame depth;
          read = ReadDepth(&depth, &why);
          if (!read) return;
          if (left_.Cuts()) {
            std::set<int> ids;
            {
              FilmLock lock(g_mutex);
              ids = CutOutNow(settings_.layers);
            }
            KeptSample kept;
            kept.view.pose = view.pose;
            kept.view.fov = view.fov;
            if (!ids.empty()) kept.view.places = PlacesOf(ids, &pelvises_);
            if (sample == 0) disc_ = std::max(disc_, DiscOnThem(kept.view.places, view.pose, view.fov));
            KeepNear(depth, kept.view, &kept.depth);
            kept_.samples.push_back(std::move(kept));
          }
          if (left_.depth) depths_.push_back(std::move(depth));
        }, broke)) {
      read = false;
      why = broke;
    }
    if (!read) Drop(OfDepths(), "the game's depth could not be read (" + why + ")");
  }

  // And the frame made of them, not graded yet.
  void Picture(int frame, const Picture16& picture, const Grade& grade) {
    breathes_.push_back({grade.af_blur, grade.ae_ev});
    char broke[kWhyRoom] = "";
    if (!RunWork([&] {
          std::string why;
          // What is kept for the others is by far the most: with it gone there may be room for the depth.
          if (left_.Hides() && !Room(plan_.frames - frame, kSpareForTheVideo, &why)) Drop(OfTheSecond(), why);
          if (left_.Any() && !Room(plan_.frames - frame, kSpareForTheVideo, &why)) Drop(left_, why);
          if (left_.depth && !WriteDepth(frame, grade, &why)) Drop(Only(Layer::Depth), why);
          if (left_.Hides() && !Keep(frame, picture, &why)) Drop(OfTheSecond(), why);
        }, broke)) {
      Drop(left_, broke);
    }
    depths_.clear();
    kept_ = {};
    pelvises_.clear();
    frames_ = frame + 1;
  }

  // The phone's focus and exposure as they were the first time: what is left out now may have moved them.
  void BreatheAsBefore(int frame, Grade* grade) const {
    if (static_cast<size_t>(frame) >= breathes_.size()) return;
    grade->af_blur = breathes_[static_cast<size_t>(frame)][0];
    grade->ae_ev = breathes_[static_cast<size_t>(frame)][1];
  }

  // And graded, before the film's overlays are laid over it, at the film's `at`.
  void Graded(int frame, double at, const Picture16& picture, const Grade& grade) {
    if (!left_.overlays) return;
    char broke[kWhyRoom] = "";
    if (!RunWork([&] {
          std::string why;
          if (!WriteOverlays(frame, at, picture, grade, &why)) Drop(Only(Layer::Overlays), why);
        }, broke)) {
      Drop(Only(Layer::Overlays), broke);
    }
  }

  // The second time, while the world stands there again without them.
  bool SampleWithout(int sample, std::string* why) {
    if (!g_layer_hides.load(std::memory_order_acquire)) {
      *why = "the free camera was left";
      return false;
    }
    if (!left_.Cuts() || !ReadsDepthOf(sample, samples_)) return true;
    DepthFrame depth;
    if (ReadDepth(&depth, why)) {
      depths_.push_back(std::move(depth));
      return true;
    }
    LayerChoice cut = left_;
    cut.depth = cut.clean = cut.overlays = false;
    if (ExportStopped() || !GoesOnWithout(cut, "the game's depth could not be read (" + *why + ")")) return false;
    depths_.clear();
    return true;
  }

  // `clean`: the frame without them, not graded; empty where none is needed.
  bool PictureWithout(int frame, Picture16* clean, const Grade& grade, std::string* why) {
    const std::string file = KeptFile(frame);
    KeptFrame kept;
    if (!Room(0, kSpare, why)) return false;
    if (!ReadKeptFrame(file, &kept, why)) return false;
    Plane matte;
    if (left_.Cuts()) {
      CoverMean cover;
      std::vector<uint8_t> covers;
      DepthFrame with;
      for (size_t i = 0; i < std::min(kept.samples.size(), depths_.size()); ++i) {
        if (SpreadNear(kept.samples[i].depth, &with) && CutOut(with, depths_[i], &covers, &kept.samples[i].view))
          cover.Add(covers, with.width, with.height, picture_width_, picture_height_);
      }
      depths_.clear();
      if (!cover.Mean(&matte)) {
        *why = "the depths with them and without are not of one size";
        return false;
      }
      DropSpecks(LeastPiece(matte.width, matte.height), &matte);
    }
    if (left_.Plate()) {
      std::vector<NearDepth> near_depths;
      for (KeptSample& sample : kept.samples) near_depths.push_back(std::move(sample.depth));
      std::vector<uint8_t> mask;
      if (!near_depths.empty()) NearMask(near_depths, clean->width, clean->height, kBeyond, &mask);
      LightField light;
      LightOf(*clean, mask.empty() ? nullptr : &mask, &light);
      Lighten(PlateGain(kept.light, light), clean);
    }
    if (left_.green) {
      // What is not kept is as the street is there: what the look spreads of bright places comes from the same ones.
      Picture16 whole = *clean, alone;
      if (!LayOver(kept.picture, &whole) || !OffThePlate(whole, *clean, matte, &alone)) {
        *why = "the picture changed its size";
        return false;
      }
      whole = {};
      GradePicture(grade, static_cast<unsigned>(frame), &alone, portrait_);
      Plane bent = matte;
      BendPlane(grade.fisheye, portrait_, false, &bent);
      LayOnGreen(bent, &alone);
      if (!tracks_.Write(LayerFileWord(Layer::Green), frame, alone, why) && !GoesOnWithout(Only(Layer::Green), *why)) return false;
    }
    if (left_.matte) {
      BendPlane(grade.fisheye, portrait_, false, &matte);
      if (!tracks_.Write(LayerFileWord(Layer::Matte), frame, matte, false, 1.0f, why) && !GoesOnWithout(Only(Layer::Matte), *why)) return false;
    }
    if (left_.clean) {
      GradePicture(grade, static_cast<unsigned>(frame), clean, portrait_);
      if (!tracks_.Write(LayerFileWord(Layer::Clean), frame, *clean, why) && !GoesOnWithout(Only(Layer::Clean), *why)) return false;
    }
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::u8path(file), ignored);
    return true;
  }

  // This time through is over, `written` of the frames made: `why` it ended before the last, "" when it did not. The files
  // are closed, those without a frame taken away.
  void Close(int written, const std::string& why, double film_fps, double speed) {
    if (!second_ && left_.overlays) CloseOverlays(written, film_fps, speed);
    for (const Layer layer : kLayers) {
      if (!left_.Has(layer) || layer == Layer::Overlays || (layer != Layer::Depth) != second_) continue;
      std::string error;
      if (tracks_.Close(LayerFileWord(layer), written, film_fps, speed, &error)) made_.Set(layer, true);
      else if (!error.empty()) Drop(Only(layer), "it could not be finished (" + error + ")");
    }
    if (!second_) {
      if (!why.empty()) left_ = {};   // the video says why it ended there
      if (!anyone_ && frames_ > 0) {
        Drop(OfTheSecond(), settings_.layers.who.empty() ? "there is nobody in the scene to cut out" : "none of those chosen is in the scene");
      }
    } else if (written == 0) {
      Drop(OfTheSecond(), why);
    } else if (!why.empty() && left_.Hides()) {
      Say("only " + std::to_string(written) + " of its " + std::to_string(frames_) + " frames of " + LayersWords(OfTheSecond()) + ", " + why);
    }
  }
  void Broke(const std::string& why) {
    tracks_.DropAll();
    Drop(OfTheSecond(), why);
  }

  // All is over, `whole`: the video is there.
  void End(bool whole) {
    if (frames_ == 0) return;   // nothing was written over an earlier one
    std::string why;
    if (!tracks_.WriteScript(whole ? frames_ : 0, &why)) Say("there is no script for After Effects (" + why + ")");
    LayerChoice stale;   // of an earlier video in the same place
    for (const Layer layer : kLayers) {
      std::error_code ignored;
      const std::string path = TrackPath(video_, LayerFileWord(layer), KindOf(layer));
      stale.Set(layer, !made_.Has(layer) && std::filesystem::exists(std::filesystem::u8path(path), ignored));
    }
    if (stale.Any()) Say("an earlier video's " + LayersWords(stale) + " is left beside it");
  }

  const LayerChoice& made() const { return made_; }
  // What is said of them after the video's own note.
  std::string Words() const {
    std::string out;
    if (made_.Any()) out = " Beside it: its " + LayersWords(made_) + ".";
    if (const std::string less = OverlayTracksNote(overlays_, false); made_.overlays && !less.empty()) out += " " + less;
    if (!why_.empty()) out += " Not all its layers: " + why_ + ".";
    if (made_.Cuts() && disc_ > kSoftDisc) {
      out += " Depth of field blurs some of those cut out, and a matte's edges are sharp: turn it off, or focus on them, for a clean cut.";
    }
    return out;
  }
  const std::string& missing() const { return why_; }

 private:
  static constexpr int kBeyond = 6;                        // pixels round them that are kept: an edge's own few and the look's
  static constexpr double kSpare = 512.0 * 1024 * 1024;     // bytes a disk is never filled beyond
  static constexpr double kSpareForTheVideo = 4 * kSpare;  // nor while the video itself is still to be written

  std::string KeptFile(int frame) const {
    char name[24];
    std::snprintf(name, sizeof(name), "\\%06d.kept", frame + 1);
    return KeptLayersFolder(video_) + name;
  }

  bool Begin(Layer layer, std::string* why) { return tracks_.Begin(LayerFileWord(layer), KindOf(layer), why); }

  // Whether the disk has room for `frames` more of the video, and `spare` bytes: the layers give way to it.
  bool Room(int frames, double spare, std::string* why) const {
    std::error_code code;
    const auto space = std::filesystem::space(std::filesystem::u8path(video_).parent_path(), code);
    if (code || static_cast<double>(space.available) >= frames * each_ + spare) return true;
    *why = frames ? "the disk has only room for the video" : "the disk is nearly full";
    return false;
  }

  // The film's overlays, each a file of its own where its look can be one (core/overlay_tracks.h), and the video without them.
  bool BeginOverlays(std::string* why) {
    overlays_ = OverlayTracksNow(plan_.first, plan_.last, why);
    if (!why->empty()) return false;
    if (overlays_.empty()) {
      left_.overlays = false;
      if (!left_.Any()) Say("the film shows no overlays");
      return true;
    }
    if (!tracks_.Begin(kBareWord, TrackKind::Picture, why)) {
      *why = "they could not be started (" + *why + ")";
      return false;
    }
    int number = 0;
    for (OverlayTrack& one : overlays_) {
      if (one.ground == OverlayGround::None) continue;
      ++number;
      // A long title gives way to what Windows takes.
      if (!FitsWindows(TrackPath(video_, one.word, KindOf(one.ground)) + "\\timing.json.saving")) one.word = "overlay " + std::to_string(number);
      if (tracks_.Begin(one.word, KindOf(one.ground), why, BlendOf(one))) continue;
      one.ground = OverlayGround::None;
      one.says = "it could not be started (" + *why + ")";
      why->clear();
    }
    return true;
  }

  bool WriteOverlays(int frame, double at, const Picture16& picture, const Grade& grade, std::string* why) {
    if (!g_overlays_later.load()) {   // they could not be drawn over a frame before, and the video goes on without
      FilmLock lock(g_mutex);
      *why = g_overlays_missing.empty() ? "they could not be drawn" : g_overlays_missing;
      return false;
    }
    bare_ = picture;
    if (!LayViewfinder(at, portrait_, &bare_, why) || !tracks_.Write(kBareWord, frame, bare_, why)) return false;
    for (const OverlayTrack& one : overlays_) {
      if (one.ground == OverlayGround::None) continue;
      if (!DrawOverlayAlone(one, OverlayTrackNow(one, at, grade), portrait_, picture_width_, picture_height_, width_, height_, &alone_, &cover_, why)) return false;
      if (one.ground == OverlayGround::Cut ? !tracks_.Write(one.word, frame, alone_, cover_, why) : !tracks_.Write(one.word, frame, alone_, why)) return false;
    }
    return true;
  }

  // The upper ones first, as they lie in an editing program; the video without them is under them all.
  void CloseOverlays(int written, double film_fps, double speed) {
    std::string error;
    const auto close = [&](const std::string& word) {
      if (tracks_.Close(word, written, film_fps, speed, &error)) made_.overlays = true;
      else if (!error.empty()) Say("no " + word + ", it could not be finished (" + error + ")");
    };
    for (auto one = overlays_.rbegin(); one != overlays_.rend(); ++one) {
      if (one->ground != OverlayGround::None) close(one->word);
    }
    close(kBareWord);
    if (const std::string none = OverlayTracksNote(overlays_, true); made_.overlays && !none.empty()) Say(none);
  }

  bool WriteDepth(int frame, const Grade& grade, std::string* why) {
    Plane metres;
    if (!DepthPlane(depths_, picture_width_, picture_height_, &metres)) {
      *why = "a frame's depth could not be read";
      return false;
    }
    BendPlane(grade.fisheye, portrait_, true, &metres);
    return tracks_.Write(LayerFileWord(Layer::Depth), frame, metres, true, left_.far_metres, why);
  }

  bool Keep(int frame, const Picture16& picture, std::string* why) {
    if (left_.Plate()) {
      std::vector<uint8_t> mask;
      if (left_.Cuts()) {
        std::vector<NearDepth> near_depths;
        for (const KeptSample& sample : kept_.samples) near_depths.push_back(sample.depth);
        NearMask(near_depths, picture.width, picture.height, kBeyond, &mask);
      }
      if (left_.green && !KeepNear(picture, mask, &kept_.picture)) {
        *why = "the picture changed its size";
        return false;
      }
      LightOf(picture, mask.empty() ? nullptr : &mask, &kept_.light);
    }
    return WriteKeptFrame(KeptFile(frame), kept_, why);
  }

  static LayerChoice Only(Layer layer) {
    LayerChoice one;
    one.Set(layer, true);
    return one;
  }
  // Of those that can still be made: what needs the game's depth, and what needs the film once more.
  LayerChoice OfDepths() const {
    LayerChoice some = left_;
    some.clean = some.overlays = false;
    return some;
  }
  LayerChoice OfTheSecond() const {
    LayerChoice some = left_;
    some.depth = some.overlays = false;
    return some;
  }
  void Drop(LayerChoice which, const std::string& why) {
    for (const Layer layer : kLayers) {
      if (!left_.Has(layer)) which.Set(layer, false);
      if (!which.Has(layer)) continue;
      left_.Set(layer, false);
      if (layer != Layer::Overlays) {
        tracks_.Drop(LayerFileWord(layer));
        continue;
      }
      for (const OverlayTrack& one : overlays_) tracks_.Drop(one.word);
      tracks_.Drop(kBareWord);
    }
    if (which.Any()) Say("no " + LayersWords(which) + ", " + why);
    if (!left_.Hides()) Forget();
  }
  // The second time, when `which` cannot go on: whether another does. If none does it ends here, and what there is of
  // them is kept (Close).
  bool GoesOnWithout(const LayerChoice& which, const std::string& why) {
    LayerChoice others = left_;
    for (const Layer layer : kLayers) others.Set(layer, left_.Has(layer) && !which.Has(layer));
    if (!others.Hides()) return false;
    Drop(which, why);
    return true;
  }
  void Say(const std::string& what) {
    why_ += (why_.empty() ? "" : "; ") + what;
    log::Line("video: its layers: %s", what.c_str());
  }
  // What was kept between the two times goes, however this ends.
  void Forget() {
    if (!keeps_) return;
    keeps_ = false;
    std::error_code ignored;
    std::filesystem::remove_all(std::filesystem::u8path(KeptLayersFolder(video_)), ignored);
  }

  const std::string video_;
  const ExportSettings settings_;
  LayerChoice left_, made_;        // what can still be made, and what is there
  const int samples_;
  bool second_ = false, keeps_ = false, portrait_ = false;
  bool anyone_ = false;            // of those chosen was in the scene at all
  float disc_ = 0;                 // the widest the lens made of one of them
  int frames_ = 0;                 // the video's, as many as were made
  std::string why_;                // what is missing, and why
  std::array<uint64_t, 2> film_ = {};
  FreePose own_;
  float hour_ = 12;
  ExportPlan plan_;
  uint32_t width_ = 0, height_ = 0;   // as written
  uint32_t picture_width_ = 0, picture_height_ = 0;
  double each_ = 0;                // bytes of one of the video's frames, no fewer
  VideoTracks tracks_;
  std::vector<LensView> views_;    // the camera's of each sample of each frame
  std::vector<std::array<float, 2>> breathes_;   // the phone's focus blur and exposure in each frame
  std::vector<DepthFrame> depths_; // this frame's
  KeptFrame kept_;
  std::vector<OverlayTrack> overlays_;
  Picture16 bare_, alone_;         // the frame without the overlays, and one of them
  Plane cover_;
  std::vector<CutPlace> pelvises_; // of those cut out, as the frame opened: within it they go no farther than their reach
};
