#include "ui/luts.h"

#include <filesystem>
#include <system_error>

#include "core/cube_lut.h"
#include "ui/files.h"

namespace gta6d::ui {

std::string LutsFolder(const std::string& film_path) {
  const size_t slash = film_path.find_last_of("\\/");
  const std::string folder = slash == std::string::npos ? FilmsFolder() : film_path.substr(0, slash);
  return folder.empty() ? std::string() : folder + "\\LUTs";
}

std::string FindLut(const std::string& film_path, const std::string& name) {
  if (!IsLutName(name)) return {};
  for (const std::string& folder : {LutsFolder(film_path), LutsFolder({})}) {
    if (const std::string path = folder + "\\" + name; !folder.empty() && FileExists(path)) return path;
  }
  return {};
}

bool PutLut(const std::string& from, const std::string& film_path, std::string* name, std::string* error) {
  std::string text, there;
  CubeLut lut;
  std::error_code unread;
  if (const auto bytes = std::filesystem::file_size(std::filesystem::u8path(from), unread); !unread && bytes > kMostLutBytes) {
    *error = "it is too large to be a LUT";
    return false;
  }
  if (!ReadText(from, &text, error) || !ReadCubeLut(text, &lut, error)) return false;
  const std::string folder = LutsFolder(film_path);
  if (folder.empty()) {
    *error = "Windows gives no folder to keep it in";
    return false;
  }
  std::error_code code;
  std::filesystem::create_directories(std::filesystem::u8path(folder), code);   // what fails here, the writing says
  const std::filesystem::path file = std::filesystem::u8path(from);
  const std::string stem = file.stem().u8string();
  for (int number = 1; number < 1000; ++number) {
    const std::string own = (number == 1 ? stem : stem + " " + std::to_string(number)) + ".cube";
    if (!IsLutName(own)) {
      *error = "its name is too long, or not one a film can keep";
      return false;
    }
    const std::string path = folder + "\\" + own;
    std::string ignored;
    if (FileExists(path) && ReadText(path, &there, &ignored) && there == text) {
      *name = own;
      return true;
    }
    if (FileExists(path)) continue;
    if (!WriteText(path, text, error)) return false;
    *name = own;
    return true;
  }
  *error = "there are too many LUTs of that name in the film's folder";
  return false;
}

LutPicked PickLut(const std::string& film_path) {
  LutPicked picked;
  const std::string path = PickCubeFile();
  if (!path.empty() && !PutLut(path, film_path, &picked.name, &picked.error)) picked.name.clear();
  return picked;
}

}  // namespace gta6d::ui
