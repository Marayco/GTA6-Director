// What Help > Save diagnostic leaves on the disk (core/diagnostic_files.h), and the folders it can go to.

#include "core/diagnostic_files.h"

#include <windows.h>

#include <fstream>

#include "core/text_file.h"

#include "check.h"

using namespace gta6d;
namespace fs = std::filesystem;

namespace {

void Put(const fs::path& path) {
  fs::create_directories(path.parent_path());
  std::ofstream(path) << "x";
}

void AnEndedScript(const fs::path& scratch) {
  const fs::path temporary = scratch / L"temp", zip = scratch / L"B\u00FCcher" / L"diagnostic.zip";
  Put(temporary / L"gta6-report-412-638000" / L"film" / L"open.json");
  Put(temporary / L"gta6-report-4120-638000" / L"report.txt");   // another script's
  Put(temporary / L"other" / L"a.txt");
  Put(OpenFilmFolder(temporary, 412, 5) / kOpenFilmName);
  Put(zip);
  Put(zip.parent_path() / L"earlier.zip");
  RemoveDiagnosticLeftovers(temporary, 412, zip);
  CHECK(!fs::exists(zip) && fs::exists(zip.parent_path() / L"earlier.zip"));
  CHECK(!fs::exists(temporary / L"gta6-report-412-638000"));
  CHECK(fs::exists(temporary / L"gta6-report-4120-638000") && fs::exists(temporary / L"other"));
  CHECK(fs::exists(temporary / L"gta6-report-film-412-5" / kOpenFilmName));   // whoever wrote it takes it away
  RemoveDiagnosticLeftovers(scratch / L"not there", 412, zip);
}

void Folders(const fs::path& scratch) {
  // The root of a drive is there, though Windows says of it that it cannot be made, and not that it exists.
  wchar_t windows[MAX_PATH]{};
  GetWindowsDirectoryW(windows, MAX_PATH);
  CHECK(MakeFolder(fs::path(windows).root_path().u8string()));
  const std::string made = (scratch / L"made").u8string(), file = (scratch / L"a file").u8string();
  CHECK(MakeFolder(made) && MakeFolder(made) && FolderExists(made));
  Put(scratch / L"a file");
  CHECK(CanWriteIn(made) && fs::is_empty(scratch / L"made"));
  CHECK(!CanWriteIn(file) && !CanWriteIn((scratch / L"no" / L"such").u8string()));
}

}  // namespace

int main() {
  const fs::path scratch = fs::temp_directory_path() / (L"gta6-diagnostic-files-" + std::to_wstring(GetCurrentProcessId()));
  fs::create_directories(scratch);
  AnEndedScript(scratch);
  Folders(scratch);
  std::error_code ignored;
  fs::remove_all(scratch, ignored);
  return test::Finish("diagnostic_files_tests");
}
