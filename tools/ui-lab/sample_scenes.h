#pragma once

// The saved scenes of the lab's "scenes" states: files in a home folder of its own, never the person's.

#include <cstdint>
#include <string>
#include <vector>

#include "core/film.h"

// While it lives the editor's home folder is the one GTA6D_HOME names, else a new one in the temporary folder, which goes
// with it. An empty one is given `count` scenes in several projects, with pictures cut from `picture` (RGBA).
class SampleScenes {
 public:
  SampleScenes(int count, const gta6d::Film& film, const std::vector<uint8_t>& picture, int width, int height);
  ~SampleScenes();
  SampleScenes(const SampleScenes&) = delete;
  SampleScenes& operator=(const SampleScenes&) = delete;

  const std::string& home() const { return home_; }
  std::string film_path(const std::string& name) const;   // "Military/Night watch"

 private:
  std::string home_;
  bool own_ = false;
};
