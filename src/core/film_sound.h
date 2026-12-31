#pragma once

// The sound of a video, made of the recording of its film (core/sound_way.h: where in it each picture's moment was heard).
//
// The game plays its sounds by the clock on the wall, however slowly it draws. Where it hitched, and all through on a PC
// that draws fewer than 15 frames a second, more was recorded than the film is long. Pressed into the film's time that was
// a chirp at every hitch, and voices as of mice on a slow PC. So the recording is read at its own speed, and where it is
// ahead of or behind the picture by more than an ear forgives, the reading goes on where the picture is: what is passed over
// dies away under it, so that the shot whose blast made the game hitch still rings out.
//
// Slow motion of the film is slow in its sound too, and deeper; that is asked for (`speed`).

#include <cstdint>
#include <string>
#include <vector>

namespace gta6d {

struct FilmSoundPlan {
  int fps = 60;                 // the video's
  std::vector<double> at;       // where in the recording each picture's moment is, in its samples; and the end of the last
  std::vector<double> speed;    // seconds of the film in a second of the video, at each picture
};

struct FilmSoundMade {
  int leaps = 0;                // how often the reading went on elsewhere
  double passed_over = 0;       // seconds of the recording in them
};

// `recorded`: 48 kHz stereo. The video's sound, SoundBefore(pictures, fps) pairs of samples.
FilmSoundMade MakeFilmSound(const std::vector<int16_t>& recorded, const FilmSoundPlan& plan, std::vector<int16_t>* sound);

// A 48 kHz stereo WAV of 16 bits, which every editing program takes: `count` pairs of samples.
bool WriteWav(const std::string& path, const int16_t* stereo, size_t count, std::string* error);

}  // namespace gta6d
