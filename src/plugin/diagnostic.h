#pragma once

#include <string>

// Help > Save diagnostic: the zip for a bug report that the launcher makes too (scripts/report.ps1), with the open film in
// it. The launcher's own script makes it, in a hidden process of its own that asks this plugin through gta6d.exe, so the
// game does not wait for it and both are the same.
namespace gta6d::diagnostic {

// Begins one, written to `zip`. False, with the reason, when there is one on its way already or the script is not here.
bool Start(const std::string& zip, std::string* error);
// Once per Start, when it is over: true, with why there is no zip in *error, or nothing in it when there is one.
bool Done(std::string* error);
// The plugin goes. The process is left to finish by itself: what the plugin can no longer answer is missing in its zip.
void Shutdown();

}  // namespace gta6d::diagnostic
