#pragma once

// A film as a file. A .gta6film file is JSON (core/json.h): it says that it is a GTA6 Director film
// and which version of the format it is, then holds the film as core/film.h has it, every field
// written out, so that a person can read it and an editor of another version can tell what it is.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "core/film.h"

namespace gta6d {

// The most a film's file may take: none larger is opened, so none larger is written either (ui/files.cpp). An hour
// of driving in traffic is some 90 MB.
inline constexpr size_t kMostFilmBytes = size_t{256} << 20;
// The longest a film may be, and any time in one: four hours at the highest rate a film can have. A file that
// says more is a slip or damaged, and the timeline would never be done drawing it.
inline constexpr int kMostFilmSeconds = 4 * 60 * 60;
inline constexpr int kMostFilmFrames = kMostFilmSeconds * 240;

// The film as the text of a .gta6film file: JSON.
std::string FilmToText(const Film& film, const std::string* recovery_file = nullptr, bool file_newer = false);

// Fast zero-allocation structural equality check matching FilmToText(a) == FilmToText(b) semantics.
bool SameFilm(const Film& a, const Film& b);

// Names this run of the game, by when it began: the notes it keeps of vehicles (Drive::condition) are numbered anew in the
// next, so a film's number means something in the run it was written in alone. Told once, before any film is read.
void NameTheRun(uint64_t run);

// Reads such a text. False, with a reason a person can act on in *error, when it is not one;
// *film is untouched then. It is not one when it is not JSON (the reason says where it goes
// wrong), does not say it is a film, is of a newer version of the format, has no shots, or holds
// an item of a kind this version does not know.
//
// Anything else is read, and put into the form the editor works with rather than refused: a
// field that is missing, null or of another type is its default (60 frames a second for the
// film's rate); the rate is held to 1..240; a shot is a frame long at least, longer than its
// last key, and kMostFilmFrames at most (a key past that goes, any other time is held to it);
// an item's keys are in order, one a frame, none before frame 0, and of two on one frame
// the later in the file wins; a camera has one view for each key, the n-th view of the file going
// with the n-th key (a key without one gets a default view, a view without a key goes), and
// nothing else has views; an id that is not positive, or that the film has used already, is given
// a new one above the largest in the file. A camera's rig of a name this version does not know is
// its own path; a camera whose subject is not an actor of its shot flies its own path, with no
// subject (a film from before rigs has neither, and so flies as it did). A view's anchor is read
// only when it is four numbers (place, heading); anything else leaves the key unanchored.
// Strings are kept as they are. A film already in that
// form reads back exactly as it was written. Any pointer may be null.
//
// `newer`: the film is of a later director, which knows things this one does not. Either its format is newer, and it
// is not read; or it only has more in it ("features" in the file), and is read without what this one does not know:
// saved over its own file, that would be gone, so the caller gives it no file to be saved to.
bool FilmFromText(std::string_view text, Film* film, std::string* error, std::string* recovery_file = nullptr,
                  bool* newer = nullptr);

// What a saved film is called and the name of its LUT, without reading the rest of it. False when the text is no film.
bool ReadFilmNames(std::string_view text, std::string* title, std::string* lut);
// The name the film's file had when it was kept for after a crash (FilmToText recovery_file); empty when the text has none.
std::string ReadRecoveryFile(std::string_view text);
// ... and whether that file was newer than the film (Document::file_newer).
bool ReadRecoveryFileNewer(std::string_view text);
// The same film with another title or another LUT (empty: as it is). Everything else stays letter for letter, also what a newer
// director wrote. False, and `out` as it was, when the text is no film.
bool WithFilmNames(std::string_view text, const std::string& title, const std::string& lut, std::string* out);
// The same for the videos on its screens (Item::screen_movie): `named` gets each as the file has it, and gives what it is to say.
bool WithScreenVideos(std::string_view text, const std::function<std::string(const std::string& written)>& named, std::string* out);

}  // namespace gta6d
