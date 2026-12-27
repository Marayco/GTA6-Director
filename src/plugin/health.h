#pragma once

// `health`: how each part that depends on the game's inner layout or on a hook stands (core/health.h), the World page as it
// is, and the editor's camera, in one answer, for the diagnostic (scripts/report-facts.ps1). Nothing is put in, tried or
// asked of the game's scripts for it: it answers while they stand, too. For the pipe's thread.

#include <string>
#include <vector>

namespace gta6d::health {

std::string Report();   // one line of JSON

// The host, and every module of the game's process that is not Windows' own, for the log: file names alone.
void SayModules();

}  // namespace gta6d::health
