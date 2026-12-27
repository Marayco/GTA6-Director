#include "core/diagnostic_files.h"

#include <system_error>
#include <vector>

namespace gta6d {

std::filesystem::path OpenFilmFolder(const std::filesystem::path& temporary, uint32_t process, uint64_t moment) {
  return temporary / (L"gta6-report-film-" + std::to_wstring(process) + L"-" + std::to_wstring(moment));
}

void RemoveDiagnosticLeftovers(const std::filesystem::path& temporary, uint32_t process, const std::filesystem::path& zip) {
  std::error_code ignored;
  std::filesystem::remove(zip, ignored);
  const std::wstring own = L"gta6-report-" + std::to_wstring(process) + L"-";
  std::vector<std::filesystem::path> found;
  std::filesystem::directory_iterator at(temporary, ignored), end;
  for (; at != end; at.increment(ignored)) {
    if (at->path().filename().wstring().compare(0, own.size(), own) == 0) found.push_back(at->path());
  }
  for (const auto& folder : found) std::filesystem::remove_all(folder, ignored);
}

}  // namespace gta6d
