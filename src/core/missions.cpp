#include "core/missions.h"

#include <cctype>
#include <charconv>
#include <cstdlib>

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

bool ParseHex32(std::string_view sv, uint32_t* out) {
  sv = Trim(sv);
  if (sv.size() >= 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) sv.remove_prefix(2);
  if (sv.empty() || sv.size() > 8) return false;
  uint32_t value = 0;
  const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), value, 16);
  if (res.ec != std::errc{} || res.ptr != sv.data() + sv.size()) return false;
  *out = value;
  return true;
}

bool ParseFloat(std::string_view sv, float* out) {
  sv = Trim(sv);
  if (sv.empty()) return false;
  std::string tmp(sv);
  char* end = nullptr;
  const float val = std::strtof(tmp.c_str(), &end);
  if (end == tmp.c_str() || *end != '\0') return false;
  *out = val;
  return true;
}

bool EqualsFold(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

void ParseEngineMeta(std::string_view meta, MissionEntry* entry) {
  while (!meta.empty()) {
    const std::string_view token = Trim(NextField(&meta, ','));
    if (token.empty()) continue;
    const size_t eq = token.find('=');
    if (eq == std::string_view::npos) continue;
    const std::string_view key = Trim(token.substr(0, eq));
    const std::string_view val = Trim(token.substr(eq + 1));
    if (key == "script") {
      uint32_t h = 0;
      if (ParseHex32(val, &h)) entry->script_hash = h;
    } else if (key == "key") {
      uint32_t h = 0;
      if (ParseHex32(val, &h)) entry->mission_hash = h;
    } else if (key == "flow") {
      uint32_t h = 0;
      if (ParseHex32(val, &h)) entry->flow_node = h;
    } else if (key == "pos") {
      // pos=x,y,z,h spans four comma-separated values.
      float coords[4] = {};
      if (!ParseFloat(val, &coords[0])) continue;
      bool ok = true;
      for (int i = 1; i < 4; ++i) {
        if (!ParseFloat(NextField(&meta, ','), &coords[i])) {
          ok = false;
          break;
        }
      }
      if (ok) {
        for (int i = 0; i < 4; ++i) entry->trigger[i] = coords[i];
        entry->has_trigger = true;
      }
    }
  }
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
    std::string_view cps_sv = Trim(NextField(&rest, '|'));
    const std::string_view meta_sv = Trim(rest);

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
    if (!meta_sv.empty()) ParseEngineMeta(meta_sv, &entry);

    int cp_idx = 0;
    while (!cps_sv.empty()) {
      std::string_view cp_part = Trim(NextField(&cps_sv, ';'));
      if (cp_part.empty()) continue;
      const std::string_view cp_name = Trim(NextField(&cp_part, '~'));
      const std::string_view cp_detail = Trim(NextField(&cp_part, '~'));
      const std::string_view cp_hash_sv = Trim(cp_part);
      if (cp_name.empty()) continue;
      MissionCheckpoint cp;
      cp.id = entry.id + "_" + std::to_string(cp_idx);
      cp.index = cp_idx;
      if (!cp_hash_sv.empty()) {
        uint32_t h = 0;
        if (ParseHex32(cp_hash_sv, &h)) cp.hash = h;
      }
      cp.name = std::string(cp_name);
      cp.detail = std::string(cp_detail);
      entry.checkpoints.push_back(std::move(cp));
      ++cp_idx;
    }

    out.push_back(std::move(entry));
  }
  return out;
}

const MissionEntry* FindMission(const std::vector<MissionEntry>& missions, std::string_view query) {
  query = Trim(query);
  if (query.empty()) return nullptr;
  uint32_t hex_hash = 0;
  const bool is_hex = query.size() >= 3 && query[0] == '0' && (query[1] == 'x' || query[1] == 'X') &&
                      ParseHex32(query, &hex_hash);
  for (const MissionEntry& m : missions) {
    if (EqualsFold(m.id, query)) return &m;
    if (is_hex && m.script_hash == hex_hash && hex_hash != 0) return &m;
  }
  for (const MissionEntry& m : missions) {
    if (EqualsFold(m.name, query)) return &m;
  }
  return nullptr;
}

}  // namespace gta6d
