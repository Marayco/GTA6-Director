#include "core/missions.h"

#include <charconv>

namespace gta6d {
namespace {

std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

std::string_view NextField(std::string_view* rest, char delim) {
  const size_t pos = rest->find(delim);
  if (pos == std::string_view::npos) {
    const std::string_view field = *rest;
    *rest = {};
    return field;
  }
  const std::string_view field = rest->substr(0, pos);
  rest->remove_prefix(pos + 1);
  return field;
}

}  // namespace

std::vector<MissionEntry> ParseMissions(std::string_view text) {
  std::vector<MissionEntry> out;
  out.reserve(160);
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = Trim(text.substr(pos, end - pos));
    pos = end + 1;
    if (line.empty() || line.front() == '#') continue;

    std::string_view rest = line;
    const std::string_view kind_sv = Trim(NextField(&rest, '|'));
    const std::string_view order_sv = Trim(NextField(&rest, '|'));
    const std::string_view id_sv = Trim(NextField(&rest, '|'));
    const std::string_view chapter_sv = Trim(NextField(&rest, '|'));
    const std::string_view name_sv = Trim(NextField(&rest, '|'));
    const std::string_view lead_sv = Trim(NextField(&rest, '|'));
    const std::string_view area_sv = Trim(NextField(&rest, '|'));
    std::string_view cps_sv = Trim(rest);

    if (id_sv.empty() || name_sv.empty()) continue;

    MissionEntry entry;
    entry.kind = kind_sv == "side" ? MissionKind::Side : MissionKind::Story;
    int order = 0;
    std::from_chars(order_sv.data(), order_sv.data() + order_sv.size(), order);
    entry.order = order;
    entry.id = std::string(id_sv);
    entry.chapter = std::string(chapter_sv);
    entry.name = std::string(name_sv);
    entry.lead = std::string(lead_sv);
    entry.area = std::string(area_sv);

    int cp_idx = 0;
    while (!cps_sv.empty()) {
      std::string_view cp_part = Trim(NextField(&cps_sv, ';'));
      if (cp_part.empty()) continue;
      const std::string_view cp_name = Trim(NextField(&cp_part, '~'));
      const std::string_view cp_detail = Trim(cp_part);
      if (cp_name.empty()) continue;
      MissionCheckpoint cp;
      cp.id = entry.id + "_" + std::to_string(cp_idx);
      cp.index = cp_idx;
      cp.name = std::string(cp_name);
      cp.detail = std::string(cp_detail);
      entry.checkpoints.push_back(std::move(cp));
      ++cp_idx;
    }

    out.push_back(std::move(entry));
  }
  return out;
}

}  // namespace gta6d
