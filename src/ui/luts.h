#pragma once

// The .cube files of a film (core/cube_lut.h): a copy lies in a LUTs folder beside the film's file, so that a film moved
// or sent with its folder looks the same elsewhere. A film without a file yet has its copies beside where it will be saved
// first, in the Films folder.

#include <string>

namespace gta6d::ui {

// The LUTs folder beside `film_path`, or the one in the Films folder for a film without a file. Not made. Empty when
// Windows gives no such folder.
std::string LutsFolder(const std::string& film_path);
// Where the film's LUT is: beside the film, or in the Films folder's own. Empty when it is in neither.
std::string FindLut(const std::string& film_path, const std::string& name);
// Checks that the file at `from` is a LUT that can be used and puts a copy into the film's folder. `name`: what it is
// called there, its own name, with a number after it when another LUT has that name already.
bool PutLut(const std::string& from, const std::string& film_path, std::string* name, std::string* error);

struct LutPicked {
  std::string name;    // in the film's LUTs folder; empty when none was chosen
  std::string error;   // why the chosen one cannot be used
};
// Asks for a .cube file and puts it into the film's folder. On a thread of its own: Windows' window stays open for as long
// as the person looks for it.
LutPicked PickLut(const std::string& film_path);

}  // namespace gta6d::ui
