// How the plugin came into the game, by the name of its file: the launcher's copy, the .asi of a mods folder, or a .dll
// somebody put there.

#include <string>

#include "check.h"
#include "core/plugin_file.h"

using namespace gta6d;

namespace {

// The two ways people have it. Fails when either is taken for the other.
void TheLauncherAndTheShippedFile() {
  const std::wstring copy = L"C:\\GTA6 Director\\live\\" + CopyName(18244, 0x1a2b3c4d, L"");
  CHECK(copy == L"C:\\GTA6 Director\\live\\gta6director-18244-1a2b3c4d.dll");
  CHECK(IsCopyOfTheTool(copy) && !IsLoadedAsMod(copy));
  CHECK(IsLoadedAsMod(L"D:\\vodka\\mods\\gta6director.asi") && !IsCopyOfTheTool(L"D:\\vodka\\mods\\gta6director.asi"));
  CHECK(IsLoadedAsMod(L"D:\\vodka\\mods\\GTA6Director.ASI") && IsLoadedAsMod(L"D:\\mods\\.vise-hot\\gta6director-18244-1a2b.asi"));
}

// Every copy the tool makes is known again, with its tags too.
void EveryCopyIsKnown() {
  for (const uint32_t process : {4u, 999u, 4294967295u}) {
    for (const uint64_t moment : {uint64_t{0}, uint64_t{15}, uint64_t{0xffffffffffffffffull}}) {
      for (const wchar_t* tag : {L"", L"bare", L"a1b2", L"0"}) CHECK(IsCopyOfTheTool(CopyName(process, moment, tag)));
    }
  }
  CHECK(IsCopyOfTheTool(L"GTA6DIRECTOR-12-AB.DLL"));
}

// A .dll put into the mods folder is a mod, and never the tool's to delete, whatever somebody called it.
void OnePutThereByHand() {
  for (const wchar_t* path : {L"D:\\vodka\\mods\\gta6director.dll", L"D:/vodka/mods/gta6director.dll", L"D:\\mods\\gta6director-copy.dll",
                              L"D:\\mods\\gta6director-1.dll", L"D:\\mods\\gta6director-0.2.1.dll", L"D:\\mods\\gta6director (2).dll",
                              L"D:\\mods\\gta6director-12-ab-.dll", L"D:\\mods\\gta6director-12-ab-x-y.dll", L"D:\\mods\\director.dll",
                              L"D:\\gta6director-12-ab.dll\\gta6director.dll", L"D:\\mods\\gta6director--.dll"}) {
    CHECK(IsLoadedAsMod(path) && !IsCopyOfTheTool(path));
  }
  for (const wchar_t* path : {L"", L"\\", L".dll", L".asi", L"gta6director", L"C:\\Windows\\System32\\notepad.exe"}) {
    CHECK(!IsLoadedAsMod(path) && !IsCopyOfTheTool(path));
  }
}

}  // namespace

int main() {
  TheLauncherAndTheShippedFile();
  EveryCopyIsKnown();
  OnePutThereByHand();
  return test::Finish("plugin_file_tests");
}
