#include <string>
#include <vector>

#include "check.h"
#include "core/file_names.h"

using namespace gta6d;

namespace {

void TestAPlainTitleIsItsOwnName() {
  CHECK(SafeFileName("Opening shot") == "Opening shot");
  CHECK(SafeFileName("Take 2 (wide)") == "Take 2 (wide)");
  CHECK(SafeFileName("Caf\xC3\xA9 sc\xC3\xA8ne") == "Caf\xC3\xA9 sc\xC3\xA8ne");   // UTF-8 kept as it is
}

void TestCharactersWindowsRefusesBecomeSpaces() {
  CHECK(SafeFileName("a<b>c:d\"e/f\\g|h?i*j") == "a b c d e f g h i j");
  CHECK(SafeFileName("tab\there") == "tab here");                             // control characters too
  CHECK(SafeFileName("a  /  b") == "a b");                                    // and runs of spaces are one
}

void TestEndsAreTidied() {
  CHECK(SafeFileName("  padded  ") == "padded");
  CHECK(SafeFileName("dots...") == "dots");                                   // Windows drops a trailing dot
  CHECK(SafeFileName("ends. . .") == "ends");
}

void TestNothingLeftIsUntitled() {
  CHECK(SafeFileName("") == "Untitled film");
  CHECK(SafeFileName("   ") == "Untitled film");
  CHECK(SafeFileName("???") == "Untitled film");
  CHECK(SafeFileName("...") == "Untitled film");
}

void TestNamesWindowsKeepsForDevicesGetAMark() {
  CHECK(SafeFileName("CON") == "CON_");
  CHECK(SafeFileName("nul") == "nul_");
  CHECK(SafeFileName("com1") == "com1_");
  CHECK(SafeFileName("LPT9") == "LPT9_");
  CHECK(SafeFileName("con.txt") == "con_.txt");                               // before any extension as well
  CHECK(SafeFileName("Console") == "Console");                                // only the names themselves
  CHECK(SafeFileName("COM10") == "COM10");
}

void TestLongNamesAreCutOnACharacter() {
  const std::string long_name(300, 'x');
  CHECK(SafeFileName(long_name).size() == 120);
  std::string accented;
  for (int i = 0; i < 100; ++i) accented += "\xC3\xA9";                      // 200 bytes, two to a character
  const std::string cut = SafeFileName("a" + accented);
  CHECK(cut.size() == 119);                                                   // never half a character
  CHECK(cut.substr(cut.size() - 2) == "\xC3\xA9");
}

// Regression: with Documents kept from the game by Windows nothing was saved, kept or said.
void TestAnotherFolderWhenDocumentsCannotBeWritten() {
  std::vector<std::string> asked;
  const auto can = [&asked](const std::string& good) {
    return [&asked, good](const std::string& folder) {
      asked.push_back(folder);
      return folder == good;
    };
  };
  CHECK(FirstWritable({"documents", "local"}, can("documents")) == "documents" && asked.size() == 1);
  CHECK(FirstWritable({"documents", "local"}, can("local")) == "local");
  CHECK(FirstWritable({"documents", "local"}, can("neither")).empty());
  asked.clear();
  CHECK(FirstWritable({"", "local"}, can("local")) == "local" && asked.size() == 1);   // Windows did not say where Documents is
}

}  // namespace

int main() {
  TestAPlainTitleIsItsOwnName();
  TestCharactersWindowsRefusesBecomeSpaces();
  TestEndsAreTidied();
  TestNothingLeftIsUntitled();
  TestNamesWindowsKeepsForDevicesGetAMark();
  TestLongNamesAreCutOnACharacter();
  TestAnotherFolderWhenDocumentsCannotBeWritten();
  return test::Finish("file_names_tests");
}
