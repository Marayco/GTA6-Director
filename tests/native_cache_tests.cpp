// Where each native's handler was found, kept between plugin loads (core/native_cache.h).

#include <string>

#include "core/native_cache.h"
#include "check.h"

using namespace gta6d;

namespace {

NativeCache Sample() {
  NativeCache cache;
  cache.timestamp = 1794606036u;   // Xbox Series 1.0.2.1
  cache.size = 0x0A1B2C3Du;
  cache.natives.push_back({0x6471F11FF69D8A77ull, 0x00451000u, 0x00451040u});   // PLAYER_PED_ID
  cache.natives.push_back({0xBE1267E300BE4B4Eull, 0x01234560u, 0x012345C8u});
  return cache;
}

void ItIsReadAsItWasWritten() {
  NativeCache back;
  CHECK(ReadNativeCache(NativeCacheText(Sample()), &back));
  CHECK(back.timestamp == 1794606036u);
  CHECK(back.size == 0x0A1B2C3Du);
  CHECK(back.natives.size() == 2);
  CHECK(back.natives[0].id == 0x6471F11FF69D8A77ull);
  CHECK(back.natives[0].begin == 0x00451000u && back.natives[0].end == 0x00451040u);
  CHECK(back.natives[1].id == 0xBE1267E300BE4B4Eull);
  CHECK(back.natives[1].end == 0x012345C8u);
}

void AFileCutShortIsNotACache() {
  const std::string text = NativeCacheText(Sample());
  NativeCache back;
  CHECK(!ReadNativeCache(text.substr(0, text.size() - 30), &back));
  CHECK(!ReadNativeCache(std::string(), &back));
  CHECK(!ReadNativeCache("something else\n1 2 3\n", &back));
  // An empty cache is none: the scan found nothing to keep.
  NativeCache none = Sample();
  none.natives.clear();
  CHECK(!ReadNativeCache(NativeCacheText(none), &back));
}

void EachImageHasItsOwnFile() {
  CHECK(NativeCacheName(1794606036u, 0x0A1B2C3Du) == "natives-1794606036-0A1B2C3D.txt");
  CHECK(NativeCacheName(1794606036u, 0x0A1B2C3Eu) != NativeCacheName(1794606036u, 0x0A1B2C3Du));
}

// What tells a longer list that is kept from a shorter one found under another program.
void ItsCountIsForItsImageAlone() {
  const std::string text = NativeCacheText(Sample());
  CHECK(CachedCount(text, 1794606036u, 0x0A1B2C3Du) == 2);
  CHECK(CachedCount(text, 1794606037u, 0x0A1B2C3Du) == 0);
  CHECK(CachedCount(text, 1794606036u, 0x0A1B2C3Eu) == 0);
  CHECK(CachedCount(text.substr(0, text.size() - 30), 1794606036u, 0x0A1B2C3Du) == 0);
}

}  // namespace

int main() {
  ItIsReadAsItWasWritten();
  AFileCutShortIsNotACache();
  EachImageHasItsOwnFile();
  ItsCountIsForItsImageAlone();
  return test::Finish("native_cache_tests");
}
