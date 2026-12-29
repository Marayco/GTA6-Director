#include "core/recorded_sky.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

#include "core/day_time.h"
#include "core/model_key.h"
#include "core/place_state.h"
#include "core/take_marks.h"
#include "core/weather_kinds.h"

namespace gta6d {
namespace {

// What lies this near to a straight line is on it: three seconds of the game's day, and of what a weather is made of a fiftieth.
constexpr double kHourWithin = 3.0 / 3600;
constexpr double kBlendWithin = 0.02;
constexpr double kRainWithin = 0.05;
// A weather that goes back, or on by more than this and by so much a second, was set and did not come by itself.
constexpr double kBlendBack = 0.02;
constexpr double kBlendOn = 0.1;
constexpr double kBlendASecond = 0.5;

// --- a run of keys, each on a frame of its own or a second one on it for a jump --------------------------------------------------

struct Ends {
  int from = 0, to = 0;
  bool any = false;
  void Take(int first, int last) {
    from = any ? std::min(from, first) : first;
    to = any ? std::max(to, last) : last;
    any = true;
  }
};
Ends EndsOf(const WorldSky& sky) {
  Ends ends;
  if (!sky.hours.empty()) ends.Take(sky.hours.front().frame, sky.hours.back().frame);
  if (!sky.weather.empty()) ends.Take(sky.weather.front().frame, sky.weather.back().frame);
  return ends;
}
bool Nothing(const WorldSky& sky) { return sky.hours.empty() && sky.weather.empty(); }

bool SameKinds(const SkyWeather& a, const SkyWeather& b) { return a.from == b.from && a.to == b.to; }

// Between `a` and the one after it. Another pair of kinds begins at its key: until there it is as it was.
SkyHour Between(const SkyHour& a, const SkyHour& b, double part) {
  return {a.frame, a.hour + (b.hour - a.hour) * static_cast<float>(part)};
}
SkyWeather Between(const SkyWeather& a, const SkyWeather& b, double part) {
  SkyWeather at = a;
  if (!SameKinds(a, b)) return at;
  at.blend += (b.blend - a.blend) * static_cast<float>(part);
  if (a.rain >= 0 && b.rain >= 0) at.rain += (b.rain - a.rain) * static_cast<float>(part);
  return at;
}
// As the first before it, as the last after that. At a jump it is what comes.
template <typename Key>
Key At(const std::vector<Key>& keys, double frame) {
  const double at = std::max(frame, static_cast<double>(keys.front().frame));
  const auto after = std::upper_bound(keys.begin(), keys.end(), at, [](double one, const Key& key) { return one < key.frame; });
  if (after == keys.end()) return keys.back();
  const Key& a = *(after - 1);
  return Between(a, *after, (at - a.frame) / (after->frame - a.frame));
}

// `keys` cut to the frames from `first` up to `end`, which is left out, `first` their frame 0 then.
template <typename Key>
void Cut(std::vector<Key>* keys, int first, int end) {
  if (keys->empty()) return;
  std::vector<Key> cut;
  const auto put = [&](Key key, int frame) {
    key.frame = frame - first;
    cut.push_back(key);
  };
  if (keys->front().frame <= first) put(At(*keys, first), first);
  for (const Key& key : *keys) {
    if (key.frame > first && key.frame < end) put(key, key.frame);
  }
  if (keys->front().frame < end - 1 && keys->back().frame >= end && cut.back().frame < end - 1 - first) put(At(*keys, end - 1), end - 1);
  if (cut.empty()) put(keys->front(), first);   // it is as it is before its take
  *keys = std::move(cut);
}
void Cut(WorldSky* sky, int first, int end) {
  Cut(&sky->hours, first, end);
  Cut(&sky->weather, first, end);
}

// --- few keys for many ---------------------------------------------------------------------------------------------------------------

struct Point {
  int frame = 0;
  std::array<double, 2> value = {};   // the hour; or the blend and the rain
  uint32_t from = 0, to = 0;
  bool jump = false;                  // nothing goes over from the one before into it
};
using Within = std::array<double, 2>;
constexpr Within kHours = {kHourWithin, 1.0};
constexpr Within kWeather = {kBlendWithin, kRainWithin};

Point PointOf(const SkyHour& key) { return {key.frame, {key.hour, 0.0}}; }
Point PointOf(const SkyWeather& key) { return {key.frame, {key.blend, key.rain}, key.from, key.to}; }
void KeyOf(const Point& point, SkyHour* key) { *key = {point.frame, static_cast<float>(point.value[0])}; }
void KeyOf(const Point& point, SkyWeather* key) {
  *key = {point.frame, point.from, point.to, static_cast<float>(point.value[0]), static_cast<float>(point.value[1])};
}

// The points in the order of their frames; of several on one frame without a jump the last counts, and before a jump there the one
// it comes from. Those on a line between two others are left out.
template <typename Key>
std::vector<Key> KeysOf(const std::vector<Point>& all, const Within& within) {
  std::vector<Point> points;
  for (Point point : all) {
    if (!points.empty() && (point.from != points.back().from || point.to != points.back().to)) point.jump = true;
    if (!points.empty() && point.frame <= points.back().frame) {
      point.frame = points.back().frame;
      const bool second = points.size() > 1 && points[points.size() - 2].frame == point.frame;
      if (!point.jump || second) {
        point.jump = points.back().jump;
        points.back() = point;
        continue;
      }
    } else if (!points.empty() && point.jump && point.from == points.back().from && point.to == points.back().to) {
      Point before = points.back();   // until there it is as it was
      before.frame = point.frame;
      before.jump = false;
      points.push_back(before);
    }
    points.push_back(point);
  }
  std::vector<Key> keys;
  const auto keep = [&](const Point& point) { KeyOf(point, &keys.emplace_back()); };
  constexpr double kAny = std::numeric_limits<double>::infinity();
  size_t anchor = 0;
  Within least{-kAny, -kAny}, most{kAny, kAny};   // how steep a line from the anchor may be to pass all since
  for (size_t i = 0; i < points.size(); ++i) {
    const auto from_here = [&](size_t at) {
      anchor = at;
      least = {-kAny, -kAny};
      most = {kAny, kAny};
    };
    if (i == 0 || points[i].jump) {
      if (i > anchor + 1) keep(points[i - 1]);
      keep(points[i]);
      from_here(i);
      continue;
    }
    const auto steep = [&](size_t part, double off) {
      return (points[i].value[part] + off - points[anchor].value[part]) / (points[i].frame - points[anchor].frame);
    };
    if (steep(0, 0) < least[0] || steep(0, 0) > most[0] || steep(1, 0) < least[1] || steep(1, 0) > most[1]) {
      keep(points[i - 1]);
      from_here(i - 1);
    }
    for (size_t part = 0; part < 2; ++part) {
      least[part] = std::max(least[part], steep(part, -within[part]));
      most[part] = std::min(most[part], steep(part, within[part]));
    }
  }
  if (points.size() > anchor + 1) keep(points.back());
  return keys;
}

// --- a take's keys go along with it -------------------------------------------------------------------------------------------------

// A few keys say a whole take, and a part of the take may go: so each piece of it goes along by itself.
int PieceOf(int fps) { return std::max(1, fps / 4); }

template <typename Key>
std::vector<Point> Pieces(const std::vector<Key>& keys, int piece) {
  std::vector<Point> points;
  for (size_t i = 0; i < keys.size(); ++i) {
    if (i > 0) {
      const Key& a = keys[i - 1];
      for (int frame = a.frame + piece; frame < keys[i].frame; frame += piece) {
        Key at = Between(a, keys[i], static_cast<double>(frame - a.frame) / (keys[i].frame - a.frame));
        at.frame = frame;
        points.push_back(PointOf(at));
      }
    }
    Point point = PointOf(keys[i]);
    point.jump = i > 0 && keys[i].frame == keys[i - 1].frame;
    points.push_back(point);
  }
  return points;
}

bool OfATake(const WorldSky& sky, int by) { return sky.take && sky.by == by; }

struct Pieced {
  WorldSky sky;
  std::vector<Point> hours, weather;
};
std::vector<Pieced> PiecesOf(const std::vector<WorldSky>& skies, int by, int fps, std::vector<int>* frames) {
  std::vector<Pieced> all;
  for (const WorldSky& sky : skies) {
    if (!OfATake(sky, by)) continue;
    Pieced& one = all.emplace_back(Pieced{sky, Pieces(sky.hours, PieceOf(fps)), Pieces(sky.weather, PieceOf(fps))});
    for (const std::vector<Point>* points : {&one.hours, &one.weather}) {
      for (const Point& point : *points) frames->push_back(point.frame);
    }
  }
  return all;
}

// Each point where it is now. Where the take was parted, by another put into it or by a piece that was moved, a new sky begins: it
// is over there, and goes on later.
template <typename Key>
std::vector<std::vector<Key>> Parted(const std::vector<Point>& points, const std::vector<int>& frames, size_t* next, int fps,
                                     const Within& within) {
  std::vector<std::vector<Key>> parts;
  std::vector<Point> part;
  int was = 0;
  const auto done = [&] {
    if (!part.empty()) parts.push_back(KeysOf<Key>(part, within));
    part.clear();
  };
  for (Point point : points) {
    const int now = frames[(*next)++];
    if (now == kFrameGone) continue;
    if (!part.empty()) {
      const int apart = now - part.back().frame;
      if (apart < 0 || apart > 4 * (point.frame - was) + fps) done();
    }
    was = point.frame;
    if (part.empty()) point.jump = false;
    point.frame = now;
    part.push_back(point);
  }
  done();
  return parts;
}

// `frames` as PiecesOf gave them, each where it is now.
std::vector<WorldSky> PutFrames(const std::vector<Pieced>& all, const std::vector<int>& frames, size_t from, int fps) {
  std::vector<WorldSky> skies;
  size_t next = from;
  for (const Pieced& one : all) {
    std::vector<std::vector<SkyHour>> hours = Parted<SkyHour>(one.hours, frames, &next, fps, kHours);
    std::vector<std::vector<SkyWeather>> weather = Parted<SkyWeather>(one.weather, frames, &next, fps, kWeather);
    // The hours and the weather of one take are parted at the same places, unless one of them is only a key or two there.
    const size_t parts = std::max(hours.size(), weather.size());
    for (size_t i = 0; i < parts; ++i) {
      WorldSky& sky = skies.emplace_back();
      sky.by = one.sky.by;
      sky.take = true;
      if (!hours.empty()) sky.hours = hours[std::min(i, hours.size() - 1)];
      if (!weather.empty()) sky.weather = weather[std::min(i, weather.size() - 1)];
    }
  }
  return skies;
}

// Those of the takes of `by` are `now`, in the place of the first of them.
void PutSkies(std::vector<WorldSky>* skies, int by, std::vector<WorldSky> now) {
  const auto its = [&](const WorldSky& sky) { return OfATake(sky, by); };
  const auto place = std::find_if(skies->begin(), skies->end(), its) - skies->begin();
  skies->erase(std::remove_if(skies->begin(), skies->end(), its), skies->end());
  skies->insert(skies->begin() + place, std::make_move_iterator(now.begin()), std::make_move_iterator(now.end()));
}

bool SameSkies(const std::vector<WorldSky>& a, const std::vector<WorldSky>& b) {
  const auto hour = [](const SkyHour& x, const SkyHour& y) { return x.frame == y.frame && x.hour == y.hour; };
  const auto weather = [](const SkyWeather& x, const SkyWeather& y) {
    return x.frame == y.frame && SameKinds(x, y) && x.blend == y.blend && x.rain == y.rain;
  };
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](const WorldSky& x, const WorldSky& y) {
    return x.by == y.by && x.take == y.take && std::equal(x.hours.begin(), x.hours.end(), y.hours.begin(), y.hours.end(), hour) &&
           std::equal(x.weather.begin(), x.weather.end(), y.weather.begin(), y.weather.end(), weather);
  });
}
bool HasAny(const Document& doc, int by) {
  const std::vector<WorldSky>& skies = doc.shot().skies;
  return by != 0 && std::any_of(skies.begin(), skies.end(), [&](const WorldSky& one) { return OfATake(one, by); });
}
void Keep(Document* doc, std::vector<WorldSky> now, const char* label, const char* gesture) {
  if (SameSkies(now, doc->shot().skies)) return;
  if (Shot* shot = doc->EditShot(label, gesture)) shot->skies = std::move(now);
}

// Of the skies of the shot the one that counts at a frame.
const WorldSky* Counts(const Shot& shot, double frame) {
  const WorldSky* best = nullptr;
  std::pair<int, double> best_rank;
  for (const WorldSky& sky : shot.skies) {
    if (Nothing(sky) || !HasSky(shot, sky)) continue;
    const Ends ends = EndsOf(sky);
    // Under way there, over by then, or yet to come; of the first the one that began first, of the others the nearest.
    const std::pair<int, double> rank = ends.from <= frame && frame <= ends.to ? std::pair<int, double>{3, -ends.from}
                                        : ends.to < frame                      ? std::pair<int, double>{2, ends.to}
                                                                               : std::pair<int, double>{1, -ends.from};
    if (best && !(rank > best_rank)) continue;   // of two alike the earlier in the list, which was there first
    best = &sky;
    best_rank = rank;
  }
  return best;
}

}  // namespace

// --- the recorder ----------------------------------------------------------------------------------------------------------------------

void SkyLog::Look(double seconds, const SkyNow& now) {
  if (!std::isfinite(seconds)) return;
  const bool hour = std::isfinite(now.hour) && now.hour >= 0 && now.hour < 24;
  const bool weather = now.weather() && std::isfinite(now.blend) && now.blend > -0.01f && now.blend < 1.01f;
  if (!hour && !weather) return;
  if (hour) {
    LookAtTheClock(seconds, now.hour);
    if (first_.hour < 0) first_.hour = now.hour;
    last_.hour = now.hour;
  }
  if (weather) {
    SkyNow sky = now;
    sky.blend = std::clamp(now.blend, 0.0f, 1.0f);
    sky.rain = std::isfinite(now.rain) && now.rain >= 0 ? std::min(now.rain, 1.0f) : -1.0f;
    LookAtTheWeather(seconds, sky);
    for (SkyNow* one : {&first_, &last_}) {
      if (one == &first_ && first_.weather()) continue;
      one->from = sky.from;
      one->to = sky.to;
      one->blend = sky.blend;
      one->rain = sky.rain;
    }
  }
}

void SkyLog::LookAtTheClock(double seconds, float hour) {
  if (hours_.empty()) {
    last_hour_ = {seconds, hour, false};
    hours_.push_back(last_hour_);
    return;
  }
  if (!(seconds > last_hour_.seconds)) return;
  double on = hour - std::fmod(last_hour_.hour, 24.0);
  if (on < -12) on += 24;   // past midnight
  if (on > 12) on -= 24;
  const RecordedSky::Hour before{last_hour_.seconds, last_hour_.hour, false};
  if (on < -kGoesBack || on > kJumps + (seconds - last_hour_.seconds) * kRunsAtMost) {
    ++jumps_;
    last_hour_ = {seconds, hour, true};
    if (hours_.size() + 2 > kMost) return;
    if (before.seconds > hours_.back().seconds) hours_.push_back(before);
    hours_.push_back(last_hour_);
    return;
  }
  ran_seconds_ += seconds - last_hour_.seconds;
  ran_hours_ += std::max(on, 0.0);
  last_hour_ = {seconds, last_hour_.hour + std::max(on, 0.0), false};
  if (seconds - hours_.back().seconds >= kEvery && hours_.size() < kMost) hours_.push_back(last_hour_);
}

void SkyLog::LookAtTheWeather(double seconds, const SkyNow& now) {
  RecordedSky::Weather look{seconds, now.from, now.to, now.blend, now.rain, false};
  if (weather_.empty()) {
    last_weather_ = look;
    weather_.push_back(look);
    return;
  }
  if (!(seconds > last_weather_.seconds)) return;
  RecordedSky::Weather before = last_weather_;
  before.at_once = false;
  const bool other = look.from != before.from || look.to != before.to;
  const double on = static_cast<double>(look.blend) - before.blend;
  look.at_once = other || on < -kBlendBack || on > kBlendOn + (seconds - before.seconds) * kBlendASecond;
  last_weather_ = look;
  if (weather_.size() + 2 > kMost) return;
  if (look.at_once) {
    if (before.seconds > weather_.back().seconds) weather_.push_back(before);
    weather_.push_back(look);
  } else if (seconds - weather_.back().seconds >= kEvery) {
    weather_.push_back(look);
  }
}

RecordedSky SkyLog::Kept() const {
  RecordedSky kept{hours_, weather_};
  // To the last look: how it was when the recording ended.
  if (!hours_.empty() && last_hour_.seconds > hours_.back().seconds) kept.hours.push_back(last_hour_);
  if (!weather_.empty() && last_weather_.seconds > weather_.back().seconds) kept.weather.push_back(last_weather_);
  return kept;
}

void StartLater(RecordedSky* sky, double seconds) {
  for (RecordedSky::Hour& one : sky->hours) one.seconds -= seconds;
  for (RecordedSky::Weather& one : sky->weather) one.seconds -= seconds;
}

// --- in the film -----------------------------------------------------------------------------------------------------------------------

WorldSky SkyOfTake(const RecordedSky& sky, int fps, int by) {
  const double rate = std::max(1, fps);
  // A jump is there with the first frame that is not before it.
  const auto frame_of = [&](double seconds, bool at_once) {
    const double at = std::clamp(seconds * rate, -1e8, 1e8);
    return static_cast<int>(at_once ? std::ceil(at - 1e-6) : std::lround(at));
  };
  std::vector<Point> hours, weather;
  for (const RecordedSky::Hour& one : sky.hours) {
    hours.push_back({frame_of(one.seconds, one.at_once), {one.hour, 0.0}, 0, 0, one.at_once});
  }
  for (const RecordedSky::Weather& one : sky.weather) {
    weather.push_back({frame_of(one.seconds, one.at_once), {one.blend, one.rain}, one.from, one.to, one.at_once});
  }
  // The first look comes a tick or two after the recording's start.
  for (std::vector<Point>* points : {&hours, &weather}) {
    if (!points->empty() && points->front().frame > 0 && points->front().frame < rate / 2) points->front().frame = 0;
  }
  WorldSky out;
  out.by = by;
  out.hours = KeysOf<SkyHour>(hours, kHours);
  out.weather = KeysOf<SkyWeather>(weather, kWeather);
  Cut(&out, 0, std::numeric_limits<int>::max());
  return out;
}

int SkyBy(const Shot& shot, const WorldSky& sky) {
  const auto is = [&](const Item& item) { return item.id == sky.by && item.kind == ItemKind::Actor; };
  return sky.by != 0 && std::any_of(shot.items.begin(), shot.items.end(), is) ? sky.by : 0;
}
bool HasSky(const Shot& shot, const WorldSky& sky) { return !sky.take || SkyBy(shot, sky) != 0; }
bool SkiesMeet(const WorldSky& a, const WorldSky& b) {
  const Ends one = EndsOf(a), other = EndsOf(b);
  return one.any && other.any && one.from <= other.to && other.from <= one.to;
}
bool HasRecordedHour(const Shot& shot) {
  return std::any_of(shot.skies.begin(), shot.skies.end(), [&](const WorldSky& sky) { return !sky.hours.empty() && HasSky(shot, sky); });
}
bool HasRecordedWeather(const Shot& shot) {
  return std::any_of(shot.skies.begin(), shot.skies.end(), [&](const WorldSky& sky) { return !sky.weather.empty() && HasSky(shot, sky); });
}

SkyNow SkyAt(const Shot& shot, double frame) {
  SkyNow now;
  const WorldSky* sky = shot.skies.empty() ? nullptr : Counts(shot, frame);
  if (!sky) return now;
  if (!sky->hours.empty()) now.hour = ClockHour(At(sky->hours, frame).hour);
  if (!sky->weather.empty()) {
    const SkyWeather at = At(sky->weather, frame);
    now.from = at.from;
    now.to = at.to;
    now.blend = at.blend;
    now.rain = at.rain;
  }
  return now;
}

SkyNow SkyToShow(const Shot& shot, const FilmWorld& world, double frame) {
  SkyNow now = SkyAt(shot, frame);
  if (world.hour >= 0 || !shot.hour_keys.empty()) now.hour = -1;
  if (WeatherKindOf(world.weather) >= 0) now.from = now.to = 0;
  return now;
}

void CarrySkies(std::vector<WorldSky>* skies, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, int fps) {
  if (by == 0) return;
  std::vector<int> frames;
  const std::vector<Pieced> pieces = PiecesOf(*skies, by, fps, &frames);
  if (!frames.empty()) PutSkies(skies, by, PutFrames(pieces, CarryFrames(frames, was, now, fps), 0, fps));
}

void PlaceSkies(std::vector<WorldSky>* skies, const Item& before, const Walk& take, const WorldSky& taken, int fps, const GaitTable& gaits,
                const WalkRestart* restart) {
  WorldSky its = taken;
  its.by = before.id;
  its.take = true;
  std::vector<int> frames, brought;
  const std::vector<Pieced> pieces = PiecesOf(*skies, before.id, fps, &frames), new_ones = PiecesOf({its}, before.id, fps, &brought);
  if (frames.empty() && brought.empty()) return;
  const std::vector<int> now = PlaceFrames(before, frames, take, brought, fps, gaits, restart);
  std::vector<WorldSky> all = PutFrames(pieces, now, 0, fps);
  std::vector<WorldSky> put = PutFrames(new_ones, now, frames.size(), fps);
  all.insert(all.end(), std::make_move_iterator(put.begin()), std::make_move_iterator(put.end()));
  PutSkies(skies, before.id, std::move(all));
}

void ShiftSkies(std::vector<WorldSky>* skies, int by, int frames) {
  for (WorldSky& sky : *skies) {
    if (by == 0 || !OfATake(sky, by)) continue;
    for (SkyHour& key : sky.hours) key.frame += frames;
    for (SkyWeather& key : sky.weather) key.frame += frames;
    Cut(&sky, 0, std::numeric_limits<int>::max());   // what is before the film's start
  }
}

void CarrySkies(Document* doc, int by, const std::vector<Walk>& was, const std::vector<Walk>& now, const char* label, const char* gesture) {
  CarryPlaces(doc, by, was, now, label, gesture);
  if (!HasAny(*doc, by)) return;
  std::vector<WorldSky> skies = doc->shot().skies;
  CarrySkies(&skies, by, was, now, std::max(1, doc->film().fps));
  Keep(doc, std::move(skies), label, gesture);
}

void ShiftSkies(Document* doc, int by, int frames, const char* label, const char* gesture) {
  ShiftPlaces(doc, by, frames, label, gesture);
  if (!HasAny(*doc, by)) return;
  std::vector<WorldSky> skies = doc->shot().skies;
  ShiftSkies(&skies, by, frames);
  Keep(doc, std::move(skies), label, gesture);
}

void TrimSkies(Shot* shot, int first, int end) {
  if (shot->skies.empty()) return;
  const WorldSky* begins = Counts(*shot, first);
  std::vector<const WorldSky*> stay;
  for (const WorldSky& sky : shot->skies) {
    if (Nothing(sky) || !HasSky(*shot, sky)) continue;
    const Ends ends = EndsOf(sky);
    if (&sky == begins || (ends.to >= first && ends.from < end)) stay.push_back(&sky);
  }
  // Those that began before the cut begin together after it: the first of them is the one that had been under way the longest.
  std::stable_sort(stay.begin(), stay.end(), [](const WorldSky* a, const WorldSky* b) { return EndsOf(*a).from < EndsOf(*b).from; });
  std::vector<WorldSky> kept;
  for (const WorldSky* sky : stay) Cut(&kept.emplace_back(*sky), first, end);
  shot->skies = std::move(kept);
}

// --- in the game -----------------------------------------------------------------------------------------------------------------------

ClockByTake::Step ClockByTake::To(float hour, float clock) {
  constexpr int kDay = 24 * 3600;
  int apart = std::abs(ClockSecond(hour) - ClockSecond(clock));
  apart = std::min(apart, kDay - apart);
  Step step;
  step.set = apart > kApart;
  step.sky_comes = apart > kFar;
  return step;
}

bool WeatherByTake::Tell(const SkyNow& sky, double seconds) {
  if (!sky.weather()) return false;
  const bool so = told_ && sky.from == last_.from && sky.to == last_.to && std::fabs(sky.blend - last_.blend) < kApart &&
                  seconds >= at_ && seconds - at_ < kAgain;
  if (so) return false;
  told_ = true;
  last_ = sky;
  at_ = seconds;
  return true;
}

float WeatherApart(const SkyNow& a, const SkyNow& b) {
  const auto part = [](const SkyNow& sky, uint32_t kind) { return (sky.from == kind ? 1 - sky.blend : 0) + (sky.to == kind ? sky.blend : 0); };
  float same = std::min(part(a, a.from), part(b, a.from));
  if (a.to != a.from) same += std::min(part(a, a.to), part(b, a.to));
  return std::clamp(1 - same, 0.0f, 1.0f);
}

bool SkySettle::Far(const SkyNow& a, const SkyNow& b) {
  if (a.hour >= 0 && b.hour >= 0 && HoursApart(a.hour, b.hour) > kFarHours) return true;
  return a.weather() && b.weather() && WeatherApart(a, b) > kFarWeather;
}

bool SkySettle::Step(const SkyNow& sky, bool runs, bool waits) {
  if (!runs && (waits || !Far(sky, light_))) return false;
  light_ = sky;
  return !runs;
}

std::string WeatherName(uint32_t hash) {
  for (const WeatherKind& kind : kWeatherKinds) {
    if (Joaat(kind.id) == hash) return kind.id;
  }
  char text[16];
  std::snprintf(text, sizeof(text), "0x%08X", hash);
  return text;
}

std::string SkyText(const SkyNow& sky) {
  std::string text = sky.hour >= 0 ? HourText(sky.hour) : std::string("no hour");
  if (!sky.weather()) return text + ", weather not known";
  char part[48];
  std::snprintf(part, sizeof(part), " (%.2f), rain %.2f", sky.blend, sky.rain);
  text += ", " + WeatherName(sky.from);
  if (sky.to != sky.from) text += " to " + WeatherName(sky.to);
  return text + part;
}

}  // namespace gta6d
