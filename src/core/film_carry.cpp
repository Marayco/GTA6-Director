#include "core/film_carry.h"

#include <charconv>
#include <cstdio>

namespace gta6d {

bool FilmWorthCarrying(const Film& film) {
  if (film.shots.size() > 1) return true;
  for (const Shot& shot : film.shots) {
    // A place lit and graded before anyone stands in it is work too.
    if (!shot.speed_keys.empty() || !shot.markers.empty() || !shot.freezes.empty()) return true;
    for (int i = 0; i < kLookChannelCount; ++i) {
      if (!LookKeysOf(shot, static_cast<LookChannel>(i)).empty()) return true;
    }
    for (const Item& item : shot.items) {
      // A film vehicle is kept as an actor is (regression, 2026-12-09: a film of vehicles alone was lost
      // with a swap).
      if (!item.keys.empty() || !item.clips.empty() || !item.walks.empty() || !item.drives.empty() || !item.played.empty() ||
          item.kind == ItemKind::Actor || item.kind == ItemKind::Vehicle || item.kind == ItemKind::Light) {
        return true;
      }
    }
  }
  return false;
}

std::string CarriedFilmName(uint32_t pid, std::string_view map) {
  return "carried-film-" + std::to_string(pid) + std::string(map) + ".json";
}

std::string KeptFilmName(std::string_view map) {
  const std::string_view whole = kKeptFilmName;
  const size_t dot = whole.rfind('.');
  return std::string(whole.substr(0, dot)) + std::string(map) + std::string(whole.substr(dot));
}

uint32_t CarriedFilmGame(std::string_view name) {
  constexpr std::string_view kBegins = "carried-film-";
  if (name.substr(0, kBegins.size()) != kBegins) return 0;
  uint32_t game = 0;
  const std::string_view rest = name.substr(kBegins.size());
  const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), game);
  return error == std::errc() && end != rest.data() ? game : 0;
}

bool CarryIsFresh(int64_t written, int64_t now, int64_t game_started) {
  if (written <= 0) return false;
  if (game_started > 0 && written >= game_started) return true;
  return now >= written && now - written <= kCarryFreshSeconds;
}

bool CarryGoes(uint32_t game, uint32_t self, bool game_running, int64_t written, int64_t now) {
  return game != self && !game_running && now - written > kCarryFreshSeconds;
}

bool TakeCarry(bool film_empty, int64_t taken, bool untouched, int64_t written) {
  if (film_empty) return true;
  return taken > 0 && untouched && written >= taken;
}

bool CarryWatch::Look(double now) {
  if (now - looked_ < kCarryLookSeconds) return false;
  looked_ = now;
  return true;
}

std::vector<CarriedLease> GiveLeases(const std::vector<CarriedLease>& leases, const std::function<bool(const CarriedLease&)>& give) {
  std::vector<CarriedLease> left;
  for (const CarriedLease& lease : leases) {
    if (!give(lease)) left.push_back(lease);
  }
  return left;
}

namespace {

constexpr std::string_view kWritten = "written ";
constexpr std::string_view kLeases = "leases ";
constexpr std::string_view kMade = "made ";   // ends in a NUL: snprintf takes its data()

// The line at `*at` (without its end), and `*at` moved past it. False at the end of the text.
bool NextLine(std::string_view text, size_t* at, std::string_view* line) {
  if (*at >= text.size()) return false;
  const size_t end = text.find('\n', *at);
  if (end == std::string_view::npos) return false;
  *line = text.substr(*at, end - *at);
  if (!line->empty() && line->back() == '\r') line->remove_suffix(1);
  *at = end + 1;
  return true;
}

template <typename T>
bool Number(std::string_view text, int base, T* out) {
  if (text.empty()) return false;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *out, base);
  return error == std::errc() && end == text.data() + text.size();
}

}  // namespace

std::string CarryText(int64_t written, const std::vector<CarriedLease>& leases, std::string_view film_text) {
  std::string text = std::string(kWritten) + std::to_string(written) + "\n";
  if (!leases.empty()) {
    text += kLeases;
    char one[48];
    for (size_t i = 0; i < leases.size(); ++i) {
      std::snprintf(one, sizeof(one), "%s%d=0x%llX", i ? " " : "", leases[i].item,
                    static_cast<unsigned long long>(leases[i].soldier));
      text += one;
    }
    text += "\n";
  }
  for (const CarriedLease& lease : leases) {
    if (!lease.Made()) continue;
    char one[96];
    std::snprintf(one, sizeof(one), "%s%d 0x%llX 0x%llX 0x%llX ", kMade.data(), lease.item,
                  static_cast<unsigned long long>(lease.server), static_cast<unsigned long long>(lease.spawner),
                  static_cast<unsigned long long>(lease.kind));
    text += one;
    for (const char c : lease.kit) text.push_back(c == '\n' || c == '\r' ? ' ' : c);
    text += "\n";
  }
  text += film_text;
  return text;
}

bool ReadCarryText(std::string_view text, int64_t* written, std::vector<CarriedLease>* leases, std::string_view* film_text) {
  leases->clear();
  size_t at = 0;
  std::string_view line;
  if (!NextLine(text, &at, &line) || line.substr(0, kWritten.size()) != kWritten ||
      !Number(line.substr(kWritten.size()), 10, written)) {
    return false;
  }
  const size_t after_written = at;
  if (NextLine(text, &at, &line) && line.substr(0, kLeases.size()) == kLeases) {
    std::string_view rest = line.substr(kLeases.size());
    while (!rest.empty()) {
      const size_t space = rest.find(' ');
      const std::string_view word = rest.substr(0, space);
      rest = space == std::string_view::npos ? std::string_view() : rest.substr(space + 1);
      const size_t equals = word.find('=');
      if (equals == std::string_view::npos) continue;
      CarriedLease lease;
      std::string_view soldier = word.substr(equals + 1);
      if (soldier.substr(0, 2) == "0x" || soldier.substr(0, 2) == "0X") soldier.remove_prefix(2);
      if (Number(word.substr(0, equals), 10, &lease.item) && Number(soldier, 16, &lease.soldier)) leases->push_back(lease);
    }
    // The soldiers the director made, a line each; the film starts at the first line that is not one.
    size_t line_start = at;
    while (NextLine(text, &at, &line) && line.substr(0, kMade.size()) == kMade) {
      line_start = at;
      std::string_view tail = line.substr(kMade.size());
      std::string_view words[4];
      bool read = true;
      for (std::string_view& word : words) {
        const size_t space = tail.find(' ');
        word = tail.substr(0, space);
        tail = space == std::string_view::npos ? std::string_view() : tail.substr(space + 1);
        if (word.substr(0, 2) == "0x" || word.substr(0, 2) == "0X") word.remove_prefix(2);
        read = read && !word.empty();
      }
      int item = 0;
      uint64_t server = 0, spawner = 0, kind = 0;
      read = read && Number(words[0], 10, &item) && Number(words[1], 16, &server) && Number(words[2], 16, &spawner) &&
             Number(words[3], 16, &kind);
      for (CarriedLease& lease : *leases) {
        if (!read || lease.item != item) continue;
        lease.server = server;
        lease.spawner = spawner;
        lease.kind = kind;
        lease.kit = std::string(tail);
      }
    }
    at = line_start;
  } else {
    at = after_written;
  }
  *film_text = text.substr(at);
  return true;
}

namespace {
constexpr std::string_view kGame = "game ";
}  // namespace

std::string KeptText(int64_t written, uint32_t game, std::string_view film_text) {
  std::string text = std::string(kWritten) + std::to_string(written) + "\n" + std::string(kGame) + std::to_string(game) + "\n";
  text += film_text;
  return text;
}

bool ReadKeptText(std::string_view text, int64_t* written, uint32_t* game, std::string_view* film_text) {
  size_t at = 0;
  std::string_view line;
  if (!NextLine(text, &at, &line) || line.substr(0, kWritten.size()) != kWritten ||
      !Number(line.substr(kWritten.size()), 10, written)) {
    return false;
  }
  if (!NextLine(text, &at, &line) || line.substr(0, kGame.size()) != kGame || !Number(line.substr(kGame.size()), 10, game)) {
    return false;
  }
  *film_text = text.substr(at);
  return true;
}

bool WriterStillRuns(int64_t started, int64_t written) { return started > 0 && started <= written; }

KeptFate FateOfKeptFilm(const KeptFilmFound& found) {
  if (found.readable && !found.worth) return KeptFate::Leave;
  const bool own = found.writer != kKeptByNobody && found.writer == found.self;
  if (found.writer != kKeptByNobody && !own && found.writer_running) return KeptFate::Leave;
  // This game's own: the film a swap carried is the same one, as late or later. Without one (the director was away
  // too long, or it could not be written) this is the last there is of it, however old.
  if (own && !found.film_empty) return KeptFate::Leave;
  if (!found.readable || !found.film_empty) return KeptFate::SetAside;
  if (own) return KeptFate::Open;
  if (found.tried) return KeptFate::SetAside;
  const bool fresh = found.written > 0 && found.now >= found.written && found.now - found.written <= kKeptFreshSeconds;
  return fresh ? KeptFate::Open : KeptFate::SetAside;
}

namespace {
std::string Numbered(std::string name, int nth) { return nth > 1 ? name + " (" + std::to_string(nth) + ")" : name; }
}  // namespace

std::string RecoveredFilmName(std::string_view date, int nth) { return Numbered("Recovered " + std::string(date), nth); }

std::string UnreadFilmName(std::string_view date, int nth) {
  return Numbered("kept-film-unread-" + std::string(date), nth) + ".json";
}

bool KeepFilmNow(bool changed, double seconds_since_write, bool failed) {
  return (changed && seconds_since_write >= kKeepEverySeconds) || (failed && seconds_since_write >= kKeepAgainSeconds);
}

}  // namespace gta6d
