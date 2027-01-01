#pragma once

#include "core/export_settings.h"

namespace gta6d {

// Both "video export" and "queue add" take options before the first path.
// Saved settings also contain inactive endpoints, so infer ranges only here.
inline bool ParseExportCommand(const std::vector<std::string>& tokens, size_t* at, ExportSettings* settings,
                               std::string* error) {
  bool has_range = false, has_in = false, has_out = false;
  for (*at = 2; *at < tokens.size(); ++*at) {
    const std::string_view token = tokens[*at];
    const auto equals = token.find('=');
    if (equals == std::string_view::npos) break;
    const auto key = token.substr(0, equals);
    const auto value = token.substr(equals + 1);
    if (tokens[0] == "queue" && key == "folder") settings->folder = value;
    else if (!ApplyExportOption(key, value, settings, error)) return false;
    if (key == "range") has_range = true;
    if (key == "in") has_in = true;
    if (key == "out") has_out = true;
  }
  if (!has_range && (has_in || has_out)) {
    if (!has_out) {
      *error = "Specify out= with in= to set the last frame.";
      return false;
    }
    settings->range = ExportRange::Custom;
  }
  return true;
}

}  // namespace gta6d
