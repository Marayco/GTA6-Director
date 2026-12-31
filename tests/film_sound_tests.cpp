#include "core/film_sound.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "check.h"
#include "core/joined_video.h"
#include "core/sound_packets.h"
#include "core/sound_way.h"

using namespace gta6d;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kFilmFps = 60;

// --- the recorder's pieces ---

std::vector<int16_t> Piece(int first, int count) {   // each pair says which it is
  std::vector<int16_t> piece;
  for (int i = 0; i < count; ++i) {
    piece.push_back(static_cast<int16_t>((first + i) % 20000 + 100));
    piece.push_back(static_cast<int16_t>(-((first + i) % 20000 + 100)));
  }
  return piece;
}

// A recorder that is late by 0.4 s in the middle: Windows kept three pieces for it and says nothing of the others.
void AMissedPieceMovesNothing() {
  for (const bool told : {true, false}) {
    std::vector<int16_t> room(2 * 48000 * 4, 77);
    SoundPackets into(room.data(), 48000 * 4);
    for (int p = 0; p < 300; ++p) {
      if (p >= 100 && p < 137) continue;
      const double heard = p * 0.01, read = std::max(heard + 0.012, p >= 137 && p < 140 ? 1.402 : 0.0);
      into.Add(Piece(p * 480, 480).data(), 480, told ? heard : -9.0, read);
    }
    CHECK(into.holes() == 1);
    CHECK(std::fabs(into.missed() - 0.37) < (told ? 1e-9 : 0.05));
    CHECK(std::llabs(static_cast<long long>(into.count()) - 300 * 480) <= (told ? 0 : 48000 / 20));
    if (!told) continue;
    for (const int at : {5, 47000, 48000 + 18000, 100000, 143999}) CHECK(room[2 * static_cast<size_t>(at)] == at % 20000 + 100);
    for (int at = 48000 + 1920; at < 137 * 480; ++at) CHECK(room[2 * static_cast<size_t>(at)] == 0);
    // Nothing jumps where it begins and ends.
    for (const int at : {48000, 137 * 480}) CHECK(std::abs(room[2 * static_cast<size_t>(at)] - room[2 * static_cast<size_t>(at) - 2]) < 400);
  }
}

void PiecesAreNotBelievedBlindly() {
  std::vector<int16_t> room(2 * 48000, 77);
  SoundPackets late(room.data(), 48000);
  late.Add(Piece(0, 480).data(), 480, 0.025, 0.037);   // it runs 25 ms before the first piece
  CHECK(late.count() == 1200 + 480 && late.holes() == 0 && room[2 * 1199] == 0 && room[2 * 1200] == 100);
  late.Add(nullptr, 480, 0.035, 0.047);
  CHECK(late.count() == 2160 && room[2 * 2000] == 0);
  late.Add(Piece(0, 480).data(), 480, 0.0452, 0.057);   // a moment that is not even to the sample
  CHECK(late.count() == 2640 && late.holes() == 0 && room[2 * 2160] == 100);
  late.Add(Piece(0, 480).data(), 480, 1e9, 0.067);      // no such moment
  late.Add(Piece(0, 480).data(), 480, std::numeric_limits<double>::quiet_NaN(), 0.077);
  CHECK(late.count() == 3600 && late.holes() == 0);
  late.Add(Piece(0, 480).data(), 480, 0.065, 0.087);    // one that is there already
  CHECK(late.count() == 3600);
  for (int i = 0; i < 400; ++i) late.Add(Piece(0, 480).data(), 480, 0.075 + i * 0.01, 0.087 + i * 0.01);
  CHECK(late.count() == 48000);                         // no more than there is room for
  SoundPackets early(room.data(), 48000);
  early.Add(Piece(0, 480).data(), 480, -0.005, 0.01);   // half of it is from before the recording
  CHECK(early.count() == 240 && room[0] == 340);
}

// --- the video's sound ---

// A game that is drawn with frames of these lengths while its film goes by, as WriteVideo's pass is: what was heard, and
// where the film was.
struct Pass {
  std::vector<int16_t> recorded;
  SoundWay way;
  double film_seconds = 0;
  std::vector<double> shots;   // the film's seconds at which something bangs
};

template <class Frame>
Pass Play(double film_seconds, const Frame& frame_seconds, double tone, double bang_each) {
  Pass pass;
  pass.film_seconds = film_seconds;
  double wall = 0.05, film = 0, next = bang_each / 2;
  std::vector<double> bangs;
  for (int i = 0; film < film_seconds + 0.2; ++i) {
    pass.way.Add(wall, film * kFilmFps);
    while (bang_each > 0 && next <= film) {   // heard from this tick on
      pass.shots.push_back(film);
      bangs.push_back(wall);
      next += bang_each;
    }
    const double took = frame_seconds(i, film);
    wall += took;
    film += std::min(took, 1.0 / 15);
  }
  pass.recorded.resize(static_cast<size_t>((wall + 0.2) * kSoundRate) * 2);
  for (size_t i = 0; i < pass.recorded.size() / 2; ++i) {
    const double at = static_cast<double>(i) / kSoundRate;
    pass.recorded[2 * i] = pass.recorded[2 * i + 1] = static_cast<int16_t>(std::lround(tone > 0 ? 3000 * std::sin(2 * kPi * tone * at) : 0));
  }
  for (const double bang : bangs) {
    for (int k = 0; k < kSoundRate / 5; ++k) {   // 0.2 s, dying away
      const size_t i = static_cast<size_t>(bang * kSoundRate) + static_cast<size_t>(k);
      if (2 * i + 1 >= pass.recorded.size()) break;
      const int v = static_cast<int>(20000 * std::exp(-k / 2400.0) * (k / 12 % 2 ? -1 : 1));
      pass.recorded[2 * i] = pass.recorded[2 * i + 1] = static_cast<int16_t>(pass.recorded[2 * i] + v);
    }
  }
  return pass;
}

FilmSoundPlan PlanOf(Pass pass, int fps, double speed) {
  FilmSoundPlan plan;
  plan.fps = fps;
  pass.way.Thin();
  const int pictures = static_cast<int>(pass.film_seconds / speed * fps);
  for (int i = 0; i <= pictures; ++i) {
    plan.at.push_back(pass.way.SecondsAt(static_cast<double>(i) / fps * speed * kFilmFps, kFilmFps) * kSoundRate);
    if (i < pictures) plan.speed.push_back(speed);
  }
  return plan;
}

// How it was made before: every picture's piece pressed into the picture's time.
std::vector<int16_t> Pressed(const Pass& pass, const FilmSoundPlan& plan) {
  std::vector<int16_t> out;
  for (size_t p = 0; p < plan.speed.size(); ++p) {
    const int64_t count = SoundBefore(static_cast<int64_t>(p) + 1, plan.fps) - SoundBefore(static_cast<int64_t>(p), plan.fps);
    for (int64_t i = 0; i < count; ++i) {
      const size_t at = static_cast<size_t>(plan.at[p] + (plan.at[p + 1] - plan.at[p]) * static_cast<double>(i) / static_cast<double>(count));
      const int16_t v = 2 * at + 1 < pass.recorded.size() ? pass.recorded[2 * at] : int16_t{0};
      out.push_back(v);
      out.push_back(v);
    }
  }
  return out;
}

// The tone in each tenth of a second, by where it crosses nothing: the lowest and the highest.
void Tones(const std::vector<int16_t>& sound, double* low, double* high) {
  *low = 1e9;
  *high = 0;
  const size_t count = sound.size() / 2, part = kSoundRate / 10;
  for (size_t from = kSoundRate / 100; from + part + kSoundRate / 100 < count; from += part) {
    int crossed = 0;
    for (size_t i = from; i < from + part; ++i) crossed += (sound[2 * i] < 0) != (sound[2 * i + 2] < 0);
    *low = std::min(*low, crossed * 5.0);
    *high = std::max(*high, crossed * 5.0);
  }
}

// The most a bang is heard off its picture, in seconds of the video; and how many were not heard at all.
double BangsOff(const std::vector<int16_t>& sound, const Pass& pass, double speed, int* lost) {
  double most = 0;
  *lost = 0;
  for (const double shot : pass.shots) {
    if (shot > pass.film_seconds - 0.2) continue;
    const double here = shot / speed;
    double off = 1e9;
    const int64_t from = static_cast<int64_t>((here - 0.12) * kSoundRate), to = static_cast<int64_t>((here + 0.12) * kSoundRate);
    for (int64_t i = std::max<int64_t>(from, 0); i < to && 2 * static_cast<size_t>(i) < sound.size(); ++i) {
      if (std::abs(sound[2 * static_cast<size_t>(i)]) > 14000) {
        off = static_cast<double>(i) / kSoundRate - here;
        break;
      }
    }
    if (off > 1) ++*lost;
    else most = std::max(most, std::fabs(off));
  }
  return most;
}

const auto kEven = [](int, double) { return 1.0 / 60; };
const auto kHitches = [](int i, double) { return i % 97 == 60 ? 0.5 : i % 97 == 20 ? 0.2 : 1.0 / 60; };
const auto kSlow = [](int i, double) { return i % 2 ? 0.12 : 0.1; };   // 9 frames a second: the film goes at 0.6 of its speed

void WhatIsEvenStaysAsItIs() {
  const Pass pass = Play(5, kEven, 440, 0);
  const FilmSoundPlan plan = PlanOf(pass, 30, 1);
  std::vector<int16_t> sound;
  const FilmSoundMade made = MakeFilmSound(pass.recorded, plan, &sound);
  CHECK(made.leaps == 0 && made.passed_over == 0);
  CHECK(sound.size() == 2 * static_cast<size_t>(SoundBefore(150, 30)));
  int most = 0;
  for (size_t i = 200; i + 200 < sound.size() / 2; ++i) most = std::max(most, std::abs(sound[2 * i] - pass.recorded[2 * (i + 2400)]));
  CHECK(most <= 2);
  CHECK(sound.front() == 0 && sound.back() == 0);   // no click at a cut
}

// At a hitch, and all through on a slow PC, a sound keeps its pitch and a bang comes with its picture. Fails as it was made before.
void AHitchIsNoChirp() {
  struct Case {
    Pass tone, bangs;
    double forgiven;
  };
  const Case cases[] = {{Play(12, kHitches, 440, 0), Play(12, kHitches, 0, 0.45), 0.04},
                        {Play(12, kSlow, 440, 0), Play(12, kSlow, 0, 0.45), 0.075}};
  for (const Case& one : cases) {
    for (const int fps : {24, 30, 60}) {
      const FilmSoundPlan plan = PlanOf(one.tone, fps, 1);
      std::vector<int16_t> sound;
      const FilmSoundMade made = MakeFilmSound(one.tone.recorded, plan, &sound);
      CHECK(made.leaps > 0 && made.passed_over > 1);
      double low = 0, high = 0;
      Tones(sound, &low, &high);
      CHECK(low >= 415 && high <= 465);
      Tones(Pressed(one.tone, plan), &low, &high);
      CHECK(high > 600);
      const FilmSoundPlan at = PlanOf(one.bangs, fps, 1);
      MakeFilmSound(one.bangs.recorded, at, &sound);
      int lost = 0;
      const double off = BangsOff(sound, one.bangs, 1, &lost);
      if (lost || off > one.forgiven) std::printf("  %d fps: %d lost, %.0f ms off\n", fps, lost, off * 1000);
      CHECK(lost == 0 && off <= one.forgiven);
    }
  }
}

// A blast that makes the game hitch rings out all the same.
void ABlastThatHitchesIsHeard() {
  bool hitched = false;
  const auto frames = [&](int, double film) {
    if (film < 2 || hitched) return 1.0 / 60;
    hitched = true;
    return 0.6;
  };
  Pass pass = Play(4, frames, 0, 0);
  const size_t bang = static_cast<size_t>((0.05 + 2.0) * kSoundRate);
  for (size_t k = 0; k < kSoundRate / 2; ++k) {
    pass.recorded[2 * (bang + k)] = pass.recorded[2 * (bang + k) + 1] = static_cast<int16_t>(20000 * std::exp(-static_cast<double>(k) / 7200) * (k / 12 % 2 ? -1 : 1));
  }
  const FilmSoundPlan plan = PlanOf(pass, 30, 1);
  std::vector<int16_t> sound;
  CHECK(MakeFilmSound(pass.recorded, plan, &sound).leaps == 1);
  const auto loud = [&](double from, double to) {
    double sum = 0;
    const size_t a = static_cast<size_t>(from * kSoundRate), b = static_cast<size_t>(to * kSoundRate);
    for (size_t i = a; i < b; ++i) sum += static_cast<double>(sound[2 * i]) * sound[2 * i];
    return std::sqrt(sum / static_cast<double>(b - a));
  };
  CHECK(loud(1.9, 1.99) < 1);
  CHECK(loud(2.0, 2.05) > 10000 && loud(2.05, 2.12) > 5000 && loud(2.12, 2.2) > 1500);
  // It does not get louder on the way, nor click.
  int most = 0;
  for (const int16_t v : sound) most = std::max(most, std::abs(static_cast<int>(v)));
  CHECK(most <= 23500);   // 20000 with the curve's own way over a sharp edge
}

void SlowMotionIsSlowInItsSound() {
  for (const double speed : {0.25, 0.5, 2.0}) {
    const Pass tone = Play(8, kHitches, 440, 0), bangs = Play(8, kHitches, 0, 0.45);
    std::vector<int16_t> sound;
    MakeFilmSound(tone.recorded, PlanOf(tone, 30, speed), &sound);
    CHECK(sound.size() == 2 * static_cast<size_t>(SoundBefore(static_cast<int64_t>(8 / speed * 30), 30)));
    double low = 0, high = 0;
    Tones(sound, &low, &high);
    CHECK(low >= 440 * speed * 0.93 - 5 && high <= 440 * speed * 1.07 + 5);
    MakeFilmSound(bangs.recorded, PlanOf(bangs, 30, speed), &sound);
    int lost = 0;
    const double off = BangsOff(sound, bangs, speed, &lost);
    if (off > 0.09) std::printf("  at %.2f: %.0f ms off\n", speed, off * 1000);
    CHECK(off <= 0.09);
  }
}

// What there is no recording of is silent, and nothing is no sound.
void ShortAndEmpty() {
  std::vector<int16_t> sound{1, 2};
  CHECK(MakeFilmSound({}, {}, &sound).leaps == 0 && sound.empty());
  FilmSoundPlan plan;
  plan.fps = 30;
  plan.at = {0, 1600, 3200, 4800};
  plan.speed = {1, 1, 1};
  MakeFilmSound({}, plan, &sound);
  CHECK(sound.size() == 9600 && std::all_of(sound.begin(), sound.end(), [](int16_t v) { return v == 0; }));
  MakeFilmSound(std::vector<int16_t>(4000, 1000), plan, &sound);
  CHECK(sound[2 * 1000] == 1000 && sound[2 * 3000] == 0);
  plan.at = {4800, 4800, 4800, 4800};   // the film went by in no time at all
  MakeFilmSound(std::vector<int16_t>(20000, 1000), plan, &sound);
  CHECK(sound.size() == 9600);
}

void AWavIsWhatItSays() {
  const std::filesystem::path folder = std::filesystem::path("build") / "film sound tests";
  std::filesystem::remove_all(folder);
  const std::filesystem::path file = folder / std::filesystem::u8path("K\xC3\xBCste.wav");
  const std::vector<int16_t> sound = {1, -2, 300, -400, 32767, -32768};
  std::string error;
  CHECK(WriteWav(file.u8string(), sound.data(), 3, &error) && error.empty());
  std::ifstream in(file, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  CHECK(bytes.size() == 56);
  if (bytes.size() == 56) {
    const auto word = [&](size_t at) { return *reinterpret_cast<const uint32_t*>(bytes.data() + at); };
    CHECK(std::string(bytes.data(), 4) == "RIFF" && word(4) == 48 && std::string(bytes.data() + 8, 8) == "WAVEfmt ");
    CHECK(word(16) == 16 && word(20) == 0x00020001 && word(24) == 48000 && word(28) == 192000 && word(32) == 0x00100004);
    CHECK(std::string(bytes.data() + 36, 4) == "data" && word(40) == 12);
    CHECK(std::equal(sound.begin(), sound.end(), reinterpret_cast<const int16_t*>(bytes.data() + 44)));
  }
  CHECK(!WriteWav((folder / "K?ste.wav").u8string(), sound.data(), 3, &error) && !error.empty());
  std::filesystem::remove_all(folder);
}

}  // namespace

int main() {
  AMissedPieceMovesNothing();
  PiecesAreNotBelievedBlindly();
  WhatIsEvenStaysAsItIs();
  AHitchIsNoChirp();
  ABlastThatHitchesIsHeard();
  SlowMotionIsSlowInItsSound();
  ShortAndEmpty();
  AWavIsWhatItSays();
  return test::Finish("film_sound");
}
