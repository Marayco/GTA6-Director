#include "core/film_sound.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "core/joined_video.h"
#include "core/sound_packets.h"
#include "core/text_file.h"

namespace gta6d {
namespace {

constexpr int kBlock = kSoundRate / 1000;            // looked at each millisecond
constexpr double kForgiven = 0.04 * kSoundRate;      // what a sound may be off its picture by: about a frame of 24
constexpr double kAhead = 0.08;                      // seconds of the film a hitch is over in: the game's longest step is 1/15 s
constexpr double kBend = 0.02;                       // of the speed, to close in on the picture: a third of a semitone
constexpr double kClosesIn = 0.5 * kSoundRate;
constexpr int kJoin = kSoundRate / 100;              // 10 ms from one place to the other
constexpr double kLongestRing = 0.4 * kSoundRate;
constexpr double kRingsFirst = 0.04 * kSoundRate;    // what bangs is heard so long before the reading leaves it
constexpr int kEdges = kSoundRate / 333;             // 3 ms: a cut in the middle of a sound clicks

class Recorded {
 public:
  explicit Recorded(const std::vector<int16_t>& stereo) : data_(stereo.data()), count_(static_cast<int64_t>(stereo.size() / 2)) {}
  // Between two samples by the curve through the four round it; read faster than it was recorded, the mean of what is passed.
  void Read(double at, double speed, double* left, double* right) const {
    const int64_t i = static_cast<int64_t>(std::floor(at));
    if (speed > 1.5) {
      const int64_t n = std::llround(speed);
      double sum[2] = {};
      for (int64_t k = 0; k < n; ++k) {
        sum[0] += At(i + k, 0);
        sum[1] += At(i + k, 1);
      }
      *left = sum[0] / static_cast<double>(n);
      *right = sum[1] / static_cast<double>(n);
      return;
    }
    const double f = at - static_cast<double>(i);
    *left = Curve(i, 0, f);
    *right = Curve(i, 1, f);
  }
  double Mono(int64_t i) const { return At(i, 0) + At(i, 1); }

 private:
  double At(int64_t i, int channel) const { return i >= 0 && i < count_ ? data_[2 * i + channel] : 0.0; }
  double Curve(int64_t i, int c, double f) const {
    const double a = At(i - 1, c), b = At(i, c), d = At(i + 1, c), e = At(i + 2, c);
    return b + 0.5 * f * (d - a + f * (2 * a - 5 * b + 4 * d - e + f * (3 * (b - d) + e - a)));
  }
  const int16_t* data_;
  int64_t count_;
};

// The place within a few milliseconds of `to` that goes on most like `from` does: an engine keeps its beat over the join.
double GoesOnAlike(const Recorded& recorded, double from, double to) {
  constexpr int kReach = kSoundRate / 200, kStride = 4;
  const int64_t a = std::llround(from), b = std::llround(to);
  const auto alike = [&](int64_t by, int stride) {
    double both = 0, mine = 0;
    for (int k = 0; k < kJoin; k += stride) {
      const double x = recorded.Mono(a + k), y = recorded.Mono(b + by + k);
      both += x * y;
      mine += y * y;
    }
    return mine > 0 ? both / std::sqrt(mine) : 0.0;
  };
  double most = alike(0, kStride);
  int64_t best = 0;
  for (int64_t by = -kReach; by <= kReach; by += kStride) {
    if (const double now = alike(by, kStride); now > most * 1.0001 + 1e-9) {
      most = now;
      best = by;
    }
  }
  return to + static_cast<double>(best);
}

// Where in the recording something bangs first between `from` and `to`: a millisecond much louder than the twenty before it.
// -1: nowhere.
double BangsAt(const Recorded& recorded, double from, double to) {
  constexpr int kBefore = 20;
  const auto peak = [&](int64_t block) {
    double most = 0;
    for (int64_t i = block * kBlock; i < (block + 1) * kBlock; ++i) most = std::max(most, std::fabs(recorded.Mono(i)) / 2);
    return most;
  };
  const int64_t first = static_cast<int64_t>(from) / kBlock, last = static_cast<int64_t>(to) / kBlock;
  std::vector<double> peaks;
  for (int64_t block = first - kBefore; block <= last; ++block) {
    const double now = peak(block);
    if (block >= first && now > 600 + 2.5 * *std::max_element(peaks.end() - kBefore, peaks.end())) return static_cast<double>(block * kBlock);
    peaks.push_back(now);
  }
  return -1;
}

}  // namespace

FilmSoundMade MakeFilmSound(const std::vector<int16_t>& recorded, const FilmSoundPlan& plan, std::vector<int16_t>* sound) {
  FilmSoundMade made;
  const int pictures = static_cast<int>(std::min(plan.at.size() - (plan.at.empty() ? 0 : 1), plan.speed.size()));
  sound->clear();
  if (pictures <= 0 || plan.fps <= 0) return made;
  const int64_t count = SoundBefore(pictures, plan.fps);
  sound->resize(static_cast<size_t>(count) * 2);
  const Recorded from(recorded);
  const double each = static_cast<double>(kSoundRate) / plan.fps;   // samples to a picture
  const auto picture_of = [&](double i) { return std::clamp(static_cast<int>(i / each), 0, pictures - 1); };
  // Where the picture's moment is in the recording, at sample `i` of the video.
  const auto wanted = [&](double i) {
    const int p = picture_of(i);
    const double a = plan.at[static_cast<size_t>(p)], b = plan.at[static_cast<size_t>(p) + 1];
    return a + (b - a) * std::min(1.0, i / each - p);
  };
  const auto speed_at = [&](double i) { return std::clamp(plan.speed[static_cast<size_t>(picture_of(i))], 0.01, 64.0); };
  struct Ring {   // what was left, dying away
    double at;
    int64_t done, length;
  };
  std::vector<Ring> rings;
  double at = wanted(0);
  int64_t joined = kJoin;   // samples since the last leap
  double stays = -1;        // up to there in the recording it goes on as it is: something bangs
  for (int64_t i = 0; i < count; i += kBlock) {
    const double speed = speed_at(static_cast<double>(i));
    const double off = wanted(static_cast<double>(i)) - at;
    const double forgiven = kForgiven * std::min(1.0, speed);
    if (std::fabs(off) > forgiven && at >= stays) {
      // Only what is still off once a hitch is over: in it the picture is on its way to where the reading goes at once.
      const double soon = std::min(static_cast<double>(count), static_cast<double>(i) + kAhead / speed * kSoundRate);
      double read = 0;
      for (double k = static_cast<double>(i); k < soon; k += kBlock) read += speed_at(k) * std::min<double>(kBlock, soon - k);
      double leap = wanted(soon) - read - at;
      bool leaps = std::fabs(leap) > forgiven && (leap > 0) == (off > 0);
      // Never over the beginning of a shot: up to it, and on once it has been heard.
      if (const double bang = leaps && leap > 0 ? BangsAt(from, at - kBlock, at + leap + kJoin) : -1; bang >= 0) {
        leaps = bang - at > 3 * kJoin;
        if (leaps) leap = bang - at - 1.5 * kJoin;
        else stays = bang + kRingsFirst;
      }
      if (leaps) {
        const double to = GoesOnAlike(from, at, at + leap);
        const double ring = std::clamp(leap / speed, static_cast<double>(kJoin), kLongestRing);
        rings.push_back({at, 0, std::llround(ring)});
        ++made.leaps;
        made.passed_over += std::max(0.0, to - at) / kSoundRate;
        at = to;
        joined = 0;
      }
    }
    const double bend = std::clamp((wanted(static_cast<double>(i)) - at) / (kClosesIn * speed), -kBend, kBend);
    const double step = speed * (1 + bend);
    for (int64_t k = i; k < std::min<int64_t>(i + kBlock, count); ++k) {
      double left = 0, right = 0;
      from.Read(at, step, &left, &right);
      if (joined < kJoin) {
        const double in = static_cast<double>(++joined) / kJoin;
        left *= in;
        right *= in;
      }
      for (Ring& ring : rings) {
        double l = 0, r = 0;
        from.Read(ring.at, step, &l, &r);
        const double out = 1 - static_cast<double>(++ring.done) / static_cast<double>(ring.length);
        // Over a short join the two make one; a long one falls off quickly at first, so that it is no louder for long.
        const double gain = ring.length <= 2 * kJoin ? out : out * out;
        left += l * gain;
        right += r * gain;
        ring.at += step;
      }
      const int64_t edge = std::min(k, count - 1 - k);
      const double soft = edge < kEdges ? static_cast<double>(edge) / kEdges : 1.0;
      (*sound)[static_cast<size_t>(2 * k)] = static_cast<int16_t>(std::lround(std::clamp(left * soft, -32768.0, 32767.0)));
      (*sound)[static_cast<size_t>(2 * k) + 1] = static_cast<int16_t>(std::lround(std::clamp(right * soft, -32768.0, 32767.0)));
      at += step;
      rings.erase(std::remove_if(rings.begin(), rings.end(), [](const Ring& ring) { return ring.done >= ring.length; }), rings.end());
    }
  }
  return made;
}

bool WriteWav(const std::string& path, const int16_t* stereo, size_t count, std::string* error) {
  if (count > (0xFFFFFFFFull - 36) / 4) {   // what its head can say
    *error = "it is too long for a WAV";
    return false;
  }
  const uint32_t bytes = static_cast<uint32_t>(count * 4);
  uint8_t head[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0};
  const auto put = [&](size_t at, uint32_t value, int size) {
    for (int i = 0; i < size; ++i) head[at + static_cast<size_t>(i)] = static_cast<uint8_t>(value >> (8 * i));
  };
  put(4, 36 + bytes, 4);
  put(24, kSoundRate, 4);
  put(28, kSoundRate * 4, 4);
  put(32, 4, 2);
  put(34, 16, 2);
  std::memcpy(head + 36, "data", 4);
  put(40, bytes, 4);
  std::error_code code;
  const std::filesystem::path file = std::filesystem::u8path(path);
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), code);
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(head), sizeof(head));
  if (count > 0) out.write(reinterpret_cast<const char*>(stereo), static_cast<std::streamsize>(count * 4));
  out.close();
  if (!out) {
    std::filesystem::remove(file, code);   // half a sound plays, and nobody would know
    *error = "the sound could not be written: is there room on the disk?";
    return false;
  }
  if (!FlushFile(file.wstring())) {
    *error = "the disk did not take the sound";
    return false;
  }
  return true;
}

}  // namespace gta6d
