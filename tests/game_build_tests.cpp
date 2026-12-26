// Build fingerprint: the plugin works on exactly one build of the game's executable and must refuse
// every other image.
//
// Optional argument: path to a local copy of the supported executable. When given and
// present, its real header must match. Without it that group is skipped.

#include "core/game_build.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

constexpr uint32_t kTimestamp = 1794606036;   // Xbox Series 1.0.2.1
constexpr uint32_t kSizeOfImage = 0x0B06D000;

// A minimal PE32+ header: DOS stub pointing at "PE\0\0", file header, optional header.
std::vector<uint8_t> MakeHeader(uint32_t timestamp, uint32_t size_of_image,
                                uint16_t optional_magic = 0x20B, uint32_t pe_offset = 0x80) {
  std::vector<uint8_t> h(pe_offset + 4 + 20 + 240, 0);
  h[0] = 'M';
  h[1] = 'Z';
  std::memcpy(&h[0x3C], &pe_offset, 4);
  std::memcpy(&h[pe_offset], "PE\0\0", 4);
  const uint16_t machine = 0x8664;
  std::memcpy(&h[pe_offset + 4], &machine, 2);
  std::memcpy(&h[pe_offset + 4 + 4], &timestamp, 4);
  const size_t opt = pe_offset + 4 + 20;
  std::memcpy(&h[opt], &optional_magic, 2);
  std::memcpy(&h[opt + 56], &size_of_image, 4);
  return h;
}

void MatchesOnlyTheSupportedBuild() {
  const KnownBuild* b = MatchBuild({kTimestamp, kSizeOfImage});
  CHECK(b != nullptr);
  CHECK(b != nullptr && std::strcmp(b->version, "Xbox Series 1.0.2.1") == 0);
  CHECK(MatchBuild({kTimestamp + 1, kSizeOfImage}) == nullptr);
  CHECK(MatchBuild({kTimestamp, kSizeOfImage + 0x1000}) == nullptr);
  CHECK(MatchBuild({0, 0}) == nullptr);
}

void ReadsIdentityFromAPeHeader() {
  const auto h = MakeHeader(kTimestamp, kSizeOfImage);
  ImageIdentity id;
  CHECK(ReadImageIdentity(h.data(), h.size(), &id));
  CHECK(id.pe_timestamp == kTimestamp);
  CHECK(id.size_of_image == kSizeOfImage);
  CHECK(MatchBuild(id) != nullptr);
}

void RejectsHeadersThatAreNotPe64() {
  ImageIdentity id;
  auto bad_mz = MakeHeader(kTimestamp, kSizeOfImage);
  bad_mz[0] = 'X';
  CHECK(!ReadImageIdentity(bad_mz.data(), bad_mz.size(), &id));

  auto bad_sig = MakeHeader(kTimestamp, kSizeOfImage);
  bad_sig[0x80] = 'Q';
  CHECK(!ReadImageIdentity(bad_sig.data(), bad_sig.size(), &id));

  const auto pe32 = MakeHeader(kTimestamp, kSizeOfImage, 0x10B);
  CHECK(!ReadImageIdentity(pe32.data(), pe32.size(), &id));
}

void RejectsTruncatedOrHostileHeaders() {
  ImageIdentity id;
  const auto h = MakeHeader(kTimestamp, kSizeOfImage);
  CHECK(!ReadImageIdentity(nullptr, 0, &id));
  CHECK(!ReadImageIdentity(h.data(), 0x3F, &id));           // no e_lfanew
  CHECK(!ReadImageIdentity(h.data(), 0x80 + 4 + 20, &id));  // optional header missing
  // e_lfanew pointing far outside the buffer must not be followed.
  const auto far = MakeHeader(kTimestamp, kSizeOfImage, 0x20B, 0x80);
  std::vector<uint8_t> hostile = far;
  const uint32_t wild = 0x7FFFFFF0;
  std::memcpy(&hostile[0x3C], &wild, 4);
  CHECK(!ReadImageIdentity(hostile.data(), hostile.size(), &id));
}

// A program made out of the game still carries the name of the game's own debug file, at other sizes and dates.
std::vector<uint8_t> MakeProgram(const char* debug_file) {
  std::vector<uint8_t> h = MakeHeader(1, 0x9000);
  h.resize(0x1000, 0);
  const size_t pe = 0x80, opt = pe + 24, sections = opt + 240;
  const auto put16 = [&](size_t at, uint16_t v) { std::memcpy(&h[at], &v, 2); };
  const auto put32 = [&](size_t at, uint32_t v) { std::memcpy(&h[at], &v, 4); };
  put16(pe + 6, 2);       // sections
  put16(pe + 20, 240);    // size of the optional header
  put32(opt + 108, 16);   // directories
  put32(opt + 112 + 6 * 8, 0x5010);      // the debug directory: in the second section
  put32(opt + 112 + 6 * 8 + 4, 2 * 28);
  std::memcpy(&h[sections], ".text", 5);
  put32(sections + 8, 0x1000), put32(sections + 12, 0x1000), put32(sections + 16, 0x200), put32(sections + 20, 0x400);
  std::memcpy(&h[sections + 40], ".rdata", 6);
  put32(sections + 48, 0x1000), put32(sections + 52, 0x5000), put32(sections + 56, 0x800), put32(sections + 60, 0x600);
  const size_t entry = 0x610 + 28;       // the second one: the first is of another kind
  put32(0x610 + 12, 13);
  put32(entry + 12, 2);
  put32(entry + 16, static_cast<uint32_t>(24 + std::strlen(debug_file) + 1));
  put32(entry + 24, 0x700);
  std::memcpy(&h[0x700], "RSDS", 4);
  std::memcpy(&h[0x700 + 24], debug_file, std::strlen(debug_file) + 1);
  return h;
}

bool Names(const std::vector<uint8_t>& file) {
  return NamesTheGame([&](uint64_t offset, void* out, size_t size) {
    if (offset > file.size() || file.size() - offset < size) return false;
    std::memcpy(out, file.data() + offset, size);
    return true;
  });
}

void AProgramMadeOfTheGameIsKnownByItsDebugFile() {
  CHECK(Names(MakeProgram("X:\\build\\game_scarlett_master.pdb")));
  CHECK(Names(MakeProgram("GAME_SCARLETT_MASTER.PDB")));
  CHECK(!Names(MakeProgram("X:\\build\\tequila.pdb")));
  CHECK(!Names(MakeProgram("game_scarlett_master.pdb.txt")));
  CHECK(!Names(MakeHeader(kTimestamp, kSizeOfImage)));   // no debug directory at all
  CHECK(!Names({}));
  // Cut short anywhere, and with every byte of its headers wrong, it is read to its end and no farther.
  const auto whole = MakeProgram("game_scarlett_master.pdb");
  for (size_t n = 0; n < whole.size(); n += 7) (void)Names(std::vector<uint8_t>(whole.begin(), whole.begin() + n));
  for (size_t i = 0; i < 0x700; ++i) {
    auto bad = whole;
    bad[i] = 0xFF;
    (void)Names(bad);
  }
}

void LocalExecutableCopyMatches(const char* path) {
  std::FILE* f = nullptr;
  if (fopen_s(&f, path, "rb") != 0 || !f) {
    std::printf("SKIP local executable check: cannot open %s\n", path);
    return;
  }
  std::vector<uint8_t> header(0x1000);
  const size_t got = std::fread(header.data(), 1, header.size(), f);
  CHECK(NamesTheGame([&](uint64_t offset, void* out, size_t size) {
    return _fseeki64(f, static_cast<long long>(offset), SEEK_SET) == 0 && std::fread(out, 1, size, f) == size;
  }));
  std::fclose(f);
  ImageIdentity id;
  CHECK(ReadImageIdentity(header.data(), got, &id));
  const KnownBuild* b = MatchBuild(id);
  CHECK(b != nullptr);
  CHECK(b != nullptr && std::strcmp(b->version, "Xbox Series 1.0.2.1") == 0);
}

}  // namespace

int main(int argc, char** argv) {
  MatchesOnlyTheSupportedBuild();
  ReadsIdentityFromAPeHeader();
  RejectsHeadersThatAreNotPe64();
  RejectsTruncatedOrHostileHeaders();
  AProgramMadeOfTheGameIsKnownByItsDebugFile();
  if (argc > 1) {
    LocalExecutableCopyMatches(argv[1]);
  } else {
    std::printf("SKIP local executable check: no path given\n");
  }
  return test::Finish("game_build_tests");
}
