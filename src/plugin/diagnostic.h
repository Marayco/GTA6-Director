#pragma once

#include <functional>
#include <string>

// Help > Save diagnostic: the zip for a bug report that the launcher makes too (scripts/report.ps1), with the open film in
// it. The launcher's own script makes it, in a hidden process of its own that asks this plugin through gta6d.exe, so the
// game does not wait for it and both are the same.
namespace gta6d::diagnostic {

// Whether this edition comes with the launcher's scripts. The one for a mod loader's folder does not.
bool Offered();
// Begins one, written to `zip`. `film` gives the text of the open film, asked for on a thread of its own; without one the
// film that was kept on disk last goes in. False, with the reason, when there is one on its way already or the script is not
// here.
bool Start(const std::string& zip, std::function<std::string()> film, std::string* error);
// Once per Start, when it is over: true, with why there is no zip in *error, or nothing in it when there is one.
bool Done(std::string* error);
// The plugin goes. The process is left to finish by itself: what the plugin can no longer answer is missing in its zip.
void Shutdown();

}  // namespace gta6d::diagnostic
