#pragma once

// Build fingerprint. GTA6 Director is written against one build of the game's executable; every
// address and layout it uses belongs to that build, so anything else is refused before it is touched.

#include <cstddef>
#include <cstdint>
#include <functional>

namespace gta6d {

struct ImageIdentity {
  uint32_t pe_timestamp{0};
  uint32_t size_of_image{0};
};

struct KnownBuild {
  const char* version;
  ImageIdentity identity;
};

// Returns the supported build that `identity` belongs to, or nullptr.
const KnownBuild* MatchBuild(const ImageIdentity& identity);

// Reads the identity from the first `size` bytes of a PE32+ image (a mapped module or the
// start of the file). Returns false for anything that is not a well-formed PE32+ header
// inside the buffer.
bool ReadImageIdentity(const uint8_t* header, size_t size, ImageIdentity* out);

// Reads the build identity of a PE32+ image through `read(offset, out, size)`. For a native-mode
// executable that wraps the game by appending runtime sections after the unmodified title image
// (HUSTLER2 `.pcdata` Kept header, or scarlett-gut/Native-VI `.nvi`/`.nv*` tail sections), recovers
// the original SizeOfImage when the mapped image has only grown. Set `mapped` to true when `offset`
// is an RVA in memory, or false for a file on disk.
bool ReadWrappedImageIdentity(const std::function<bool(uint64_t offset, void* out, size_t size)>& read,
                              bool mapped, ImageIdentity* out);

// Whether a PE32+ file's debug record names the game's own: true of the executable, and of a program made out of it,
// whose date and size are its own. `read` gives `size` bytes of the file from `offset`, or says that it cannot.
bool NamesTheGame(const std::function<bool(uint64_t offset, void* out, size_t size)>& read);

}  // namespace gta6d
