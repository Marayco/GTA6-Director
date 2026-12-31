#pragma once

// The game's full-screen notices, and their answer with nobody at the keyboard.
//
// GTA VI puts a notice over the whole picture now and then ("Couldn't autosave", "Autosave
// successful", "Couldn't save") and stops its scripts until a key is pressed: a film that plays stands,
// nothing made for it moves, and with the editor up the game does not get the person's keys. The
// director cannot ask the game what it shows (its natives run on the scripts that stand), so it
// looks: the scripts have not run for a while, and the picture is the notice's backdrop, plum to pink
// with a palm (measured 2026-12-16 on 1680x1050: green half of red everywhere, blue between the two).
// Then it presses the notice's keys in the game's own key reads (plugin/game_input.h Press), one after
// the other until the scripts run: R held ("Got it" on "Couldn't autosave"), Shift ("Got it" on
// "Autosave successful"), Space and Shift ("Couldn't save"). plugin/notices.cpp is the watch.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace gta6d {

// No script tick for this long before the picture is looked at: a late tick is not a notice.
inline constexpr double kNoticeStandsMs = 1500;
// The picture is looked at on a grid of this many places; this share of them on the backdrop makes
// it a notice (the notice's words and its keys' signs cover a few).
inline constexpr int kNoticeColumns = 16;
inline constexpr int kNoticeRows = 10;
inline constexpr float kNoticeShare = 0.85f;

// One pixel of the backdrop: nowhere dark, green half of red, blue between green and red.
inline bool NoticeBackdrop(uint8_t red, uint8_t green, uint8_t blue) {
  if (red < 70 || red > 240) return false;
  const float g = static_cast<float>(green) / static_cast<float>(red);
  const float b = static_cast<float>(blue) / static_cast<float>(red);
  return g > 0.44f && g < 0.57f && b > 0.48f && b < 0.92f && blue > green;
}

// The picture (8 bits a channel: red, green, blue, rows top to bottom) is one of the game's notices.
inline bool LooksLikeANotice(const uint8_t* rgb, uint32_t width, uint32_t height) {
  if (!rgb || width < static_cast<uint32_t>(kNoticeColumns) || height < static_cast<uint32_t>(kNoticeRows)) return false;
  int on = 0;
  for (int row = 0; row < kNoticeRows; ++row) {
    const uint32_t y = static_cast<uint32_t>((static_cast<uint64_t>(2 * row + 1) * height) / (2 * kNoticeRows));
    for (int column = 0; column < kNoticeColumns; ++column) {
      const uint32_t x = static_cast<uint32_t>((static_cast<uint64_t>(2 * column + 1) * width) / (2 * kNoticeColumns));
      const uint8_t* pixel = rgb + (static_cast<size_t>(y) * width + x) * 3;
      if (NoticeBackdrop(pixel[0], pixel[1], pixel[2])) ++on;
    }
  }
  return static_cast<float>(on) >= kNoticeShare * static_cast<float>(kNoticeColumns * kNoticeRows);
}

// A key of a notice: its virtual key and how long it is held.
struct NoticeKey {
  int key = 0;
  uint32_t held_ms = 0;
};
// R (held: the notice wants it so), Shift, Space. The game reads the LEFT Shift (VK_LSHIFT): the generic
// Shift (0x10), pressed five times for 1.2 s each, left "Autosave successful" standing (2026-12-16), and a
// tap of the left one answered it at once.
inline constexpr int kNoticeShift = 0xA0;
inline constexpr NoticeKey kNoticeKeys[] = {{0x52, 2500}, {kNoticeShift, 400}, {0x20, 700}};
inline constexpr int kNoticeKeyCount = static_cast<int>(sizeof(kNoticeKeys) / sizeof(kNoticeKeys[0]));
// After a key the game has this long before the picture is looked at again.
inline constexpr uint64_t kNoticeAfterKeyMs = 1200;
// A picture that is no notice (a menu, a load) is looked at again only after this long.
inline constexpr uint64_t kNoticeLookAgainMs = 2000;
// The scripts stood this long with another picture before the notice came: the person was in the game's pause menu, and it is
// the answer to something they chose there ("Start new game?"). Theirs to answer. The game's own notices come out of a
// running game, at most after the moment it takes to save.
inline constexpr uint64_t kNoticeFromAMenuMs = 6000;
// Keys pressed at one notice before the watch gives up.
inline constexpr int kNoticeMostKeys = 10;
// The sign of the notice's key stands at the bottom right, its middle at these shares of the picture's
// width and height. In a box this share of the width to each side, R's sign (a white plate with a big
// black R, in a grey ring) was bright at 41 in 100 pixels and dark at 41 on 1680x1050, bright at 55 and
// dark at 34 on 1920x1080; Shift's (a white plate with the small word "Shift") bright at 70 on 1680x1050
// and at 85, dark at 8, on 1920x1080 (2026-12-16). So the dark letter tells R, not the brightness.
inline constexpr float kNoticeSignX = 0.9714f;
inline constexpr float kNoticeSignY = 0.9638f;
inline constexpr float kNoticeSignHalf = 0.004f;
inline constexpr float kNoticeShiftBright = 0.55f;
inline constexpr float kNoticeRDark = 0.2f;

// The key a notice wants first, by that sign: 1 (Shift) for a bright plate without a big dark letter,
// else 0 (R held). A guess that is wrong costs one key's time: the others follow.
inline int NoticeFirstKey(const uint8_t* rgb, uint32_t width, uint32_t height) {
  if (!rgb || width < 64 || height < 64) return 0;
  const int half = static_cast<int>(kNoticeSignHalf * static_cast<float>(width)) < 2 ? 2 : static_cast<int>(kNoticeSignHalf * static_cast<float>(width));
  const int cx = static_cast<int>(kNoticeSignX * static_cast<float>(width));
  const int cy = static_cast<int>(kNoticeSignY * static_cast<float>(height));
  int bright = 0;
  int dark = 0;
  int all = 0;
  for (int y = cy - half; y <= cy + half; ++y) {
    for (int x = cx - half; x <= cx + half; ++x) {
      if (x < 0 || y < 0 || x >= static_cast<int>(width) || y >= static_cast<int>(height)) continue;
      const uint8_t* pixel = rgb + (static_cast<size_t>(y) * width + static_cast<size_t>(x)) * 3;
      ++all;
      if (pixel[0] > 200 && pixel[1] > 200 && pixel[2] > 200) {
        ++bright;
      } else if (pixel[0] < 90 && pixel[1] < 90 && pixel[2] < 90) {
        ++dark;
      }
    }
  }
  if (all == 0) return 0;
  const float share = static_cast<float>(all);
  return static_cast<float>(bright) > kNoticeShiftBright * share && static_cast<float>(dark) < kNoticeRDark * share ? 1 : 0;
}

struct NoticeWatch {
  bool up = false;          // a notice is in the picture and the scripts stand
  bool gave_up = false;     // every key was tried at it and it stands
  int last = -1;            // the key last pressed at the notice that is up; -1 before the first
  int tried = 0;            // keys pressed at the notice that is up
  int asked = 0;            // keys the person asked for (NoticeAnswer), pressed whatever `may` says
  int answered = 0;         // notices that went after a key of the watch's
  bool pressed = false;     // a key was pressed at the notice that is up
  uint64_t wait_until = 0;  // nothing before then: a key is held, or the game has its time after one
  uint64_t other_ms = 0;    // so long another picture is known to have stood, since the scripts stood still
  uint64_t other_at = 0;    // when another picture was read; 0: not in the last look
  bool of_a_menu = false;   // what is up came out of a menu the person was in, until the scripts run again
};

// The person asks for the notice to be answered now: the keys once round, also where the watch
// does not answer by itself, and anew where it had given up.
inline void NoticeAnswer(NoticeWatch* watch) {
  watch->asked = kNoticeKeyCount;
  watch->wait_until = 0;
  watch->gave_up = false;
  watch->tried = 0;
}

// How long the scripts have stood, for NoticeLookNow: `age_ms` from the tick hook, below 0 when it saw no
// tick since the plugin came in, which then counts `watched_ms`, the time since the watch began. A plugin
// swapped in while the game showed a notice saw no tick at all and so never looked (2026-12-16); the game's
// start screens, before its scripts ever run, are looked at and are no notice.
inline double NoticeStood(double age_ms, uint64_t watched_ms) { return age_ms >= 0 ? age_ms : static_cast<double>(watched_ms); }

// Called now and then with how long ago the scripts last ran (`age_ms`, below 0 before they ever
// did). True when the picture is to be looked at now, and NoticeSeen told what it showed.
inline bool NoticeLookNow(NoticeWatch* watch, double age_ms, uint64_t now_ms) {
  if (age_ms < kNoticeStandsMs) {
    // The scripts run (or never did): no notice is up, and one answered is counted.
    if (watch->up && watch->pressed) ++watch->answered;
    watch->up = false;
    watch->gave_up = false;
    watch->pressed = false;
    watch->last = -1;
    watch->tried = 0;
    watch->asked = 0;
    watch->wait_until = 0;
    watch->other_ms = 0;
    watch->other_at = 0;
    watch->of_a_menu = false;
    return false;
  }
  return now_ms >= watch->wait_until;
}

// The picture was looked at: `notice` when it is one, `first` the key its sign asks for
// (NoticeFirstKey), `may` when the watch answers by itself. The key to press now, or null.
inline const NoticeKey* NoticeSeen(NoticeWatch* watch, bool notice, int first, bool may, uint64_t now_ms) {
  watch->up = notice;
  if (watch->other_at != 0) watch->other_ms += now_ms - watch->other_at;
  watch->other_at = notice ? 0 : now_ms;
  if (!notice) {
    watch->wait_until = now_ms + kNoticeLookAgainMs;
    return nullptr;
  }
  if (!watch->pressed && watch->other_ms >= kNoticeFromAMenuMs) watch->of_a_menu = true;
  if (watch->asked > 0) {
    --watch->asked;
  } else if (!may || watch->of_a_menu || watch->gave_up) {
    watch->wait_until = now_ms + kNoticeLookAgainMs;
    return nullptr;
  } else if (watch->tried >= kNoticeMostKeys) {
    watch->gave_up = true;
    watch->wait_until = now_ms + kNoticeLookAgainMs;
    return nullptr;
  }
  // The key the sign shows; when that one was just pressed and the notice stands, the one after it.
  // So "Couldn't autosave" gets R and Shift in turn, "Autosave successful" Shift, and "Couldn't save"
  // Shift, Space, Shift; a notice that came in place of the last gets its own key at once.
  const int shown = first >= 0 && first < kNoticeKeyCount ? first : 0;
  const int now = shown != watch->last ? shown : (watch->last + 1) % kNoticeKeyCount;
  const NoticeKey* key = &kNoticeKeys[now];
  watch->last = now;
  ++watch->tried;
  watch->pressed = true;
  watch->wait_until = now_ms + key->held_ms + kNoticeAfterKeyMs;
  return key;
}

// The picture could not be read, as with a game that draws none for some seconds: it is looked at again later, and what
// stood meanwhile counts for no menu.
inline void NoticeNotRead(NoticeWatch* watch, uint64_t now_ms) {
  watch->up = false;
  watch->other_at = 0;
  watch->wait_until = now_ms + kNoticeLookAgainMs;
}

// The host's own warning over the top of the picture ("VRAM nearly full", "System memory is low"), which a video would keep:
// an amber plate at the left end of a dark bar, near the top and left of the middle. Measured 2026-12-31 on 1920x1080: the
// plate 58 wide and 68 high, 21 from the top, 252 191 36; the bar beside it under 65 in every channel. F11 takes it away.
// The picture in 8 or 16 bits a channel (`most`: a channel's largest value).
inline constexpr int kHostWarningKey = 0x7A;       // F11
inline constexpr uint32_t kHostWarningHeldMs = 300;
template <typename Channel>
inline bool HasAHostWarning(const Channel* rgb, uint32_t width, uint32_t height, float most) {
  if (!rgb || width < 320 || height < 180 || most <= 0.0f) return false;
  const auto level = [&](uint32_t x, uint32_t y, int channel) {
    return static_cast<float>(rgb[(static_cast<size_t>(y) * width + x) * 3 + static_cast<size_t>(channel)]) / most;
  };
  const auto amber = [&](uint32_t x, uint32_t y) {
    const float red = level(x, y, 0), green = level(x, y, 1), blue = level(x, y, 2);
    return red > 0.86f && green > 0.62f && green < 0.84f && blue < 0.32f;
  };
  const uint32_t top = height / 8, least = std::max(12u, height / 40);
  const uint32_t from = width / 10, to = width / 2;
  uint32_t columns = 0;   // amber ones side by side
  for (uint32_t x = from; x < to; ++x) {
    uint32_t run = 0, longest = 0, ends = 0;
    for (uint32_t y = 0; y < top; ++y) {
      run = amber(x, y) ? run + 1 : 0;
      if (run > longest) {
        longest = run;
        ends = y;
      }
    }
    if (longest < least) {
      columns = 0;
      continue;
    }
    if (++columns < 5) continue;
    // The bar to its right: dark from there on, but for its words.
    const uint32_t row = ends - longest / 2;
    int dark = 0, looked = 0;
    for (uint32_t k = 1; k <= 24; ++k) {
      const uint32_t at = x + k * height / 40;   // to 0.6 of the picture's height
      if (at >= width) break;
      ++looked;
      if (std::max({level(at, row, 0), level(at, row, 1), level(at, row, 2)}) < 0.36f) ++dark;
    }
    return looked >= 12 && dark * 10 >= looked * 6;
  }
  return false;
}

}  // namespace gta6d
