#include "sample_scenes.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <filesystem>

#include "core/film_io.h"
#include "core/film_projects.h"
#include "core/scene_preview.h"
#include "core/text_file.h"

using namespace gta6d;

namespace {

constexpr const char* kProjects[] = {"Military", "Miami street", "Music video", "Car commercials",
                                     "Director showcase with all the scenes that were filmed on the boulevard"};
constexpr const char* kNames[] = {"Night watch",  "Dawn patrol", "Harbour gate", "Rooftop wide",  "Checkpoint",
                                  "Convoy",       "Extraction",  "Door close up", "Car park",     "Street corner",
                                  "\xC3\x9C" "berfall am Hafen", "Long lens"};
constexpr const char* kLongName = "Two soldiers walk along the pier at sunset while the convoy passes behind them, second take with the long lens";

struct Sample {
  std::string project, name;
};

// Five of them: the one saved last has no project, two projects have a scene of the same name, and one has none.
std::vector<Sample> Samples(int count) {
  std::vector<Sample> samples{{"", "Test drive"},
                              {"Military", "Night watch"},
                              {"Miami street", "Night watch"},
                              {"", kLongName},
                              {"Military", "Dawn patrol"}};
  for (int i = 5; i < count; ++i) {
    const int place = i % 7;
    const std::string number = " " + std::to_string(2 + i / 7);
    samples.push_back({place < 2 ? "" : place < 4 ? kProjects[0] : kProjects[place - 3], kNames[i % 12] + number});
  }
  samples.resize(static_cast<size_t>(std::max(0, std::min(count, static_cast<int>(samples.size())))));
  return samples;
}

// A part of the picture in its own colours, moving a little to the side.
std::string Picture(int which, const std::vector<uint8_t>& picture, int width, int height) {
  const int w = width / 2, h = height / 2;
  constexpr float kTints[][3] = {{1, 1, 1}, {1.15f, 0.9f, 0.7f}, {0.7f, 0.85f, 1.2f}, {0.75f, 1.0f, 0.8f}, {1.2f, 0.75f, 0.85f}};
  const float* tint = kTints[which % 5];
  PreviewTaker taker(6, 12);
  std::vector<uint8_t> part(static_cast<size_t>(w) * h * 3);
  for (int frame = 0; frame < 6; ++frame) {
    if (!taker.Wants(frame)) continue;
    const int left = std::min(width - w, which * width / 24 + frame * width / 60), top = (which * 5 % 4) * (height - h) / 4;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const uint8_t* from = &picture[(static_cast<size_t>(top + y) * width + left + x) * 4];
        uint8_t* to = &part[(static_cast<size_t>(y) * w + x) * 3];
        for (int c = 0; c < 3; ++c) to[c] = static_cast<uint8_t>(std::min(255.0f, from[c] * tint[c]));
      }
    }
    taker.Take(part.data(), nullptr, static_cast<uint32_t>(w), static_cast<uint32_t>(h), static_cast<uint32_t>(w));
  }
  return PreviewBytes(taker.Made());
}

void SetTime(const std::string& path, int minutes_ago) {
  FILETIME now{};
  GetSystemTimeAsFileTime(&now);
  uint64_t time = (static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
  time -= static_cast<uint64_t>(minutes_ago) * 60 * 10000000;
  const FILETIME then{static_cast<DWORD>(time), static_cast<DWORD>(time >> 32)};
  const HANDLE file = CreateFileW(WideText(path).c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;
  SetFileTime(file, nullptr, nullptr, &then);
  CloseHandle(file);
}

}  // namespace

SampleScenes::SampleScenes(int count, const Film& film, const std::vector<uint8_t>& picture, int width, int height) {
  namespace fs = std::filesystem;
  wchar_t named[MAX_PATH] = L"";
  const DWORD length = GetEnvironmentVariableW(L"GTA6D_HOME", named, MAX_PATH);
  std::error_code error;
  if (length > 0 && length < MAX_PATH) {
    home_ = NarrowText(named);
  } else {
    const fs::path made = fs::temp_directory_path(error) / (L"gta6-ui-lab-" + std::to_wstring(GetCurrentProcessId()));
    if (error || !fs::create_directory(made, error)) return;
    own_ = true;
    home_ = made.u8string();
    SetEnvironmentVariableW(L"GTA6D_HOME", made.c_str());
  }
  const std::string films = home_ + "\\Films";
  if (FolderExists(films)) return;
  fs::create_directories(fs::u8path(films), error);
  if (count > 0) {
    for (const char* project : kProjects) fs::create_directory(fs::u8path(films + "\\" + project), error);
  }
  std::array<std::string, 10> pictures;
  std::string ignored;
  const std::vector<Sample> samples = Samples(count);
  for (size_t i = 0; i < samples.size(); ++i) {
    Film one = film;
    one.title = samples[i].name;
    if (i == 2) {
      one.look.lut = "Dusk.cube";
      const std::string luts = films + "\\" + samples[i].project + "\\LUTs";
      fs::create_directory(fs::u8path(luts), error);
      WriteText(luts + "\\Dusk.cube", "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n", &ignored);
    }
    const std::string path = FilmPath(films, samples[i].project, samples[i].name);
    WriteText(path, FilmToText(one), &ignored);
    SetTime(path, 9 + static_cast<int>(i) * 317);
    if (i % 5 == 4) continue;   // one that was never seen playing has no picture
    std::string& bytes = pictures[i % pictures.size()];
    if (bytes.empty()) bytes = Picture(static_cast<int>(i % pictures.size()), picture, width, height);
    const std::string preview = PreviewPathOf(path);
    fs::create_directory(fs::u8path(preview).parent_path(), error);
    WriteText(preview, bytes, &ignored);
  }
}

SampleScenes::~SampleScenes() {
  std::error_code ignored;
  if (own_) std::filesystem::remove_all(std::filesystem::u8path(home_), ignored);
}

std::string SampleScenes::film_path(const std::string& name) const {
  const size_t slash = name.find('/');
  return slash == std::string::npos ? FilmPath(home_ + "\\Films", {}, name)
                                    : FilmPath(home_ + "\\Films", name.substr(0, slash), name.substr(slash + 1));
}
