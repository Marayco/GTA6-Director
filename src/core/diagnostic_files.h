#pragma once

// The files of Help > Save diagnostic (plugin/diagnostic.cpp, scripts/report.ps1) outside of the zip: the open film on its
// way to the script, and what a script that was ended leaves behind.

#include <cstdint>
#include <filesystem>
#include <string>

namespace gta6d {

// The film as it is in the editor goes to the script in a file of this name, in a folder of its own among the temporary
// files: "gta6-report-film-<game>-<moment>". The script removes that folder, and knows by its name that it may
// (Test-Gta6GivenFilm).
inline constexpr char kOpenFilmName[] = "open-film.gta6film";
std::filesystem::path OpenFilmFolder(const std::filesystem::path& temporary, uint32_t process, uint64_t moment);

// The script with the number `process` was ended in the middle: its zip is not whole and goes, and so do the folders it had
// among the temporary files ("gta6-report-<process>-...").
void RemoveDiagnosticLeftovers(const std::filesystem::path& temporary, uint32_t process, const std::filesystem::path& zip);

}  // namespace gta6d
