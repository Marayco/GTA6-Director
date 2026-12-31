// The game's notices (core/game_notice.h): which picture is one, which key it gets first, and how
// the watch goes through the keys until the scripts run.

#include "core/game_notice.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "check.h"

using namespace gta6d;

namespace {

// "Couldn't autosave" as the game showed it on 2026-12-16 (1680x1050), at the grid's 16 by 10 places.
const uint8_t kNotice[] = {
    120,61,97, 122,62,97, 128,65,100, 133,67,101, 138,70,102, 144,72,103, 151,77,105, 157,79,105, 163,83,105, 169,85,105, 175,89,106, 180,91,105, 185,93,105, 113,57,91, 190,96,104, 192,97,104,
    117,59,96, 119,61,97, 122,62,98, 126,64,99, 130,66,101, 136,69,102, 143,72,103, 149,75,104, 155,78,105, 162,82,105, 168,85,106, 109,55,91, 178,90,106, 115,58,92, 189,96,104, 190,96,104,
    115,58,96, 117,59,96, 118,60,96, 120,61,97, 125,64,99, 129,65,100, 134,67,102, 140,71,103, 147,75,104, 153,77,105, 159,80,105, 126,64,96, 109,55,91, 109,55,91, 111,56,91, 120,61,92,
    114,58,95, 115,58,95, 117,60,96, 118,60,96, 119,60,96, 122,62,97, 128,65,100, 132,67,101, 137,69,102, 144,72,103, 151,76,105, 109,55,91, 112,56,91, 109,55,91, 109,55,91, 180,91,105,
    114,58,95, 113,57,94, 115,59,96, 116,59,96, 117,60,96, 119,61,96, 121,62,98, 126,64,99, 131,66,101, 120,60,96, 110,55,91, 110,55,91, 109,55,91, 109,55,91, 109,55,91, 174,88,106,
    113,57,94, 114,58,95, 114,58,96, 114,58,96, 116,59,95, 117,60,96, 119,61,97, 230,230,230, 125,63,98, 127,64,99, 135,68,102, 140,71,103, 109,55,91, 109,55,91, 109,55,91, 166,84,106,
    115,59,95, 114,58,95, 114,58,95, 114,58,94, 115,59,95, 115,58,95, 116,59,96, 118,60,97, 120,61,97, 123,62,98, 127,64,99, 133,67,101, 109,55,91, 144,73,103, 151,76,104, 157,79,104,
    115,59,96, 114,59,95, 114,58,95, 114,58,95, 115,59,95, 114,59,96, 112,56,90, 116,59,96, 114,57,91, 119,61,96, 121,62,98, 126,64,99, 109,55,91, 118,59,92, 142,72,103, 148,75,104,
    114,58,95, 114,58,95, 114,58,95, 114,58,95, 114,58,95, 110,56,91, 114,58,95, 109,55,91, 115,59,96, 113,57,91, 119,61,97, 120,61,97, 124,63,98, 129,65,100, 134,68,102, 140,70,103,
    114,58,95, 114,58,95, 114,58,96, 114,58,96, 114,58,95, 114,58,95, 114,58,96, 114,58,96, 114,58,95, 115,59,95, 117,60,96, 118,60,97, 120,61,96, 123,62,98, 115,115,115, 115,115,115,
};
// A street by day, the same way.
const uint8_t kStreet[] = {
    75,86,106, 72,83,103, 71,82,101, 73,83,101, 75,83,100, 30,31,33, 77,86,104, 12,11,6, 30,28,14, 20,20,22, 79,86,101, 83,90,104, 83,89,103, 84,90,102, 82,88,99, 83,87,98,
    38,38,39, 133,144,161, 128,139,156, 127,138,155, 128,139,155, 27,28,28, 38,35,17, 147,149,155, 137,144,157, 140,148,160, 139,146,157, 140,146,156, 143,148,157, 143,148,157, 147,151,159, 144,148,155,
    53,47,43, 140,144,151, 180,184,191, 182,185,191, 174,178,184, 177,181,187, 142,145,149, 110,112,116, 189,190,192, 37,37,28, 69,64,61, 59,56,56, 55,54,55, 29,36,38, 35,43,45, 79,60,23,
    59,54,54, 206,190,174, 36,33,33, 74,60,33, 136,120,107, 125,103,86, 68,62,57, 66,60,56, 71,65,61, 68,65,54, 26,22,20, 102,55,55, 20,19,18, 25,22,21, 36,29,29, 30,28,27,
    190,171,147, 237,215,163, 191,168,143, 164,143,123, 169,149,127, 169,149,128, 197,178,156, 157,138,120, 131,114,98, 154,135,117, 186,167,145, 201,182,157, 192,173,151, 203,185,163, 199,181,159, 197,177,151,
    199,179,156, 156,137,119, 187,167,144, 199,181,162, 171,162,159, 132,123,121, 156,139,127, 196,179,159, 184,165,144, 174,153,130, 180,149,110, 191,166,136, 184,162,136, 173,151,125, 170,147,123, 158,136,113,
    207,190,168, 209,193,174, 201,182,159, 189,170,150, 160,148,144, 183,162,141, 185,165,144, 209,196,182, 204,189,170, 141,124,111, 176,160,147, 196,178,159, 170,147,121, 180,157,133, 145,123,99, 139,117,92,
    224,214,202, 190,167,140, 198,178,155, 188,165,140, 211,196,178, 212,194,170, 203,185,164, 209,194,176, 167,145,121, 163,142,120, 169,148,127, 208,192,174, 172,151,127, 173,151,126, 166,144,121, 174,151,126,
    236,228,217, 228,219,208, 191,169,145, 173,151,126, 190,168,142, 195,175,150, 183,161,136, 198,177,151, 208,192,168, 172,151,127, 200,182,161, 177,156,133, 211,197,178, 184,163,139, 179,158,134, 125,106,87,
    222,209,192, 221,210,196, 225,215,201, 198,179,156, 203,184,159, 211,194,169, 206,187,161, 180,158,134, 205,185,160, 221,207,185, 209,193,170, 202,183,157, 181,159,134, 211,196,175, 135,116,95, 210,194,174,
};

// A picture of `width` by `height` from a grid's 16 by 10 places, each filling its cell.
std::vector<uint8_t> Picture(const uint8_t* grid, uint32_t width, uint32_t height) {
  std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t row = y * kNoticeRows / height;
      const uint32_t column = x * kNoticeColumns / width;
      for (int c = 0; c < 3; ++c) rgb[(static_cast<size_t>(y) * width + x) * 3 + c] = grid[(row * kNoticeColumns + column) * 3 + c];
    }
  }
  return rgb;
}

// The sign of a key at the bottom right: `bright` of every 100 pixels around its middle are white,
// `dark` black, the rest grey.
void Sign(std::vector<uint8_t>* rgb, uint32_t width, uint32_t height, int bright, int dark) {
  const int half = static_cast<int>(kNoticeSignHalf * static_cast<float>(width)) + 2;
  const int cx = static_cast<int>(kNoticeSignX * static_cast<float>(width));
  const int cy = static_cast<int>(kNoticeSignY * static_cast<float>(height));
  int n = 0;
  for (int y = cy - half; y <= cy + half; ++y) {
    for (int x = cx - half; x <= cx + half; ++x) {
      const int place = (n++ * 37) % 100;
      const uint8_t value = place < bright ? 255 : place < bright + dark ? 0 : 150;
      for (int c = 0; c < 3; ++c) (*rgb)[(static_cast<size_t>(y) * width + static_cast<size_t>(x)) * 3 + c] = value;
    }
  }
}

void TheNoticesBackdropIsKnownAndAStreetIsNot() {
  CHECK(sizeof(kNotice) == kNoticeColumns * kNoticeRows * 3);
  CHECK(sizeof(kStreet) == kNoticeColumns * kNoticeRows * 3);
  for (const auto& size : {std::pair<uint32_t, uint32_t>{1680, 1050}, {1920, 1080}, {2560, 1440}, {640, 360}}) {
    CHECK(LooksLikeANotice(Picture(kNotice, size.first, size.second).data(), size.first, size.second));
    CHECK(!LooksLikeANotice(Picture(kStreet, size.first, size.second).data(), size.first, size.second));
  }
  CHECK(!LooksLikeANotice(nullptr, 1680, 1050));
  CHECK(!LooksLikeANotice(Picture(kNotice, 8, 8).data(), 8, 8));
  // A black picture (a load), a white one and a grey one are none.
  for (const int level : {0, 128, 255}) {
    const uint8_t value = static_cast<uint8_t>(level);
    const std::vector<uint8_t> flat(640 * 360 * 3, value);
    CHECK(!LooksLikeANotice(flat.data(), 640, 360));
  }
  // A notice half covered by something else is none.
  std::vector<uint8_t> half = Picture(kNotice, 640, 360);
  for (size_t i = 0; i < half.size() / 2; ++i) half[i] = 20;
  CHECK(!LooksLikeANotice(half.data(), 640, 360));
  // A darker or brighter picture of it (the look's brightness over the frame) is still one.
  for (const float gain : {0.8f, 1.2f}) {
    std::vector<uint8_t> graded = Picture(kNotice, 640, 360);
    for (uint8_t& value : graded) value = static_cast<uint8_t>(std::min(255.0f, static_cast<float>(value) * gain));
    CHECK(LooksLikeANotice(graded.data(), 640, 360));
  }
}

// R's sign has a big dark letter, Shift's plate only a small word (measured on the notices, game_notice.h).
void TheSignSaysWhichKeyComesFirst() {
  for (const auto& size : {std::pair<uint32_t, uint32_t>{1680, 1050}, {1920, 1080}, {640, 360}}) {
    std::vector<uint8_t> rgb = Picture(kNotice, size.first, size.second);
    Sign(&rgb, size.first, size.second, 41, 41);   // R on 1680x1050
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 0);
    // R on 1920x1080, live 2026-12-16: as bright as Shift's plate is said to be, and still R.
    Sign(&rgb, size.first, size.second, 55, 34);
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 0);
    Sign(&rgb, size.first, size.second, 62, 25);
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 0);
    Sign(&rgb, size.first, size.second, 70, 10);   // Shift on 1680x1050
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 1);
    Sign(&rgb, size.first, size.second, 85, 8);    // Shift on 1920x1080
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 1);
    Sign(&rgb, size.first, size.second, 0, 0);     // no sign: R, the one that ends "Couldn't autosave"
    CHECK(NoticeFirstKey(rgb.data(), size.first, size.second) == 0);
  }
  CHECK(NoticeFirstKey(nullptr, 1680, 1050) == 0);
}

// "Couldn't autosave", then "Autosave successful" in its place: R held, then Shift, and the scripts run.
void ANoticeIsAnsweredWithItsKey() {
  NoticeWatch watch;
  uint64_t now = 100000;
  CHECK(!NoticeLookNow(&watch, 30.0, now));                       // the scripts run
  CHECK(!NoticeLookNow(&watch, kNoticeStandsMs - 1, now));        // a late tick is no notice
  CHECK(NoticeLookNow(&watch, kNoticeStandsMs, now));
  const NoticeKey* key = NoticeSeen(&watch, true, 0, true, now);
  CHECK(key && key->key == 'R' && key->held_ms >= 2000);
  CHECK(watch.up && !watch.gave_up);
  // Nothing while the key is held and the game has its time after it.
  CHECK(!NoticeLookNow(&watch, 4000, now + key->held_ms));
  CHECK(!NoticeLookNow(&watch, 4000, now + key->held_ms + kNoticeAfterKeyMs - 1));
  now += key->held_ms + kNoticeAfterKeyMs;
  CHECK(NoticeLookNow(&watch, 5200, now));
  // The next notice stands in its place, with Shift's sign.
  key = NoticeSeen(&watch, true, 1, true, now);
  CHECK(key && key->key == kNoticeShift);
  // The left Shift: the game did not take the generic one (0x10), held five times on a live "Autosave
  // successful" (2026-12-16).
  CHECK(kNoticeShift == 0xA0 && key->held_ms <= 1000);
  now += key->held_ms + kNoticeAfterKeyMs;
  CHECK(!NoticeLookNow(&watch, 40.0, now));
  CHECK(!watch.up && watch.answered == 1 && watch.tried == 0);
}

// A key that did not take is followed by the next, and the sign's key comes again after it: R and
// Shift in turn at "Couldn't autosave"; Shift, Space, Shift at a notice with a white sign.
void TheKeysGoRoundWhileTheNoticeStands() {
  NoticeWatch watch;
  uint64_t now = 5000;
  std::vector<int> pressed;
  for (int i = 0; i < 4; ++i) {
    CHECK(NoticeLookNow(&watch, 3000.0 + static_cast<double>(now), now));
    const NoticeKey* key = NoticeSeen(&watch, true, 0, true, now);
    CHECK(key != nullptr);
    if (!key) return;
    pressed.push_back(key->key);
    now += key->held_ms + kNoticeAfterKeyMs;
  }
  CHECK((pressed == std::vector<int>{'R', kNoticeShift, 'R', kNoticeShift}));
  watch = NoticeWatch{};
  pressed.clear();
  for (int i = 0; i < 3; ++i) {
    const NoticeKey* key = NoticeSeen(&watch, true, 1, true, now);
    CHECK(key != nullptr);
    if (!key) return;
    pressed.push_back(key->key);
    now += key->held_ms + kNoticeAfterKeyMs;
  }
  CHECK((pressed == std::vector<int>{kNoticeShift, 0x20, kNoticeShift}));
}

// After kNoticeMostKeys keys the watch leaves the notice to the person, until the scripts ran again.
void TheWatchGivesUpAndBeginsAnew() {
  NoticeWatch watch;
  uint64_t now = 0;
  int keys = 0;
  for (int i = 0; i < kNoticeMostKeys + 5; ++i) {
    if (const NoticeKey* key = NoticeSeen(&watch, true, 0, true, now)) {
      ++keys;
      now += key->held_ms + kNoticeAfterKeyMs;
    } else {
      now += kNoticeLookAgainMs;
    }
  }
  CHECK(keys == kNoticeMostKeys);
  CHECK(watch.gave_up && watch.up);
  // The person asks: the keys once more, three of them.
  NoticeAnswer(&watch);
  CHECK(!watch.gave_up);
  CHECK(NoticeLookNow(&watch, 90000.0, now));
  keys = 0;
  for (int i = 0; i < kNoticeKeyCount; ++i) keys += NoticeSeen(&watch, true, 0, false, now) ? 1 : 0;
  CHECK(keys == kNoticeKeyCount);
  CHECK(!NoticeSeen(&watch, true, 0, false, now));
  // The scripts run: the next notice is a new one.
  CHECK(!NoticeLookNow(&watch, 10.0, now));
  CHECK(!watch.gave_up && watch.tried == 0 && watch.answered == 1);
  CHECK(NoticeSeen(&watch, true, 0, true, now) != nullptr);
}

// Where the watch may not answer (the person plays, or switched it off) it only says a notice is up;
// a picture that is no notice (a menu, a load) gets no key and is looked at again later.
void NoKeyWhereItMayNotAndNoneAtAMenu() {
  NoticeWatch watch;
  uint64_t now = 7000;
  CHECK(NoticeLookNow(&watch, 2000, now));
  CHECK(!NoticeSeen(&watch, true, 0, false, now));
  CHECK(watch.up && watch.tried == 0);
  CHECK(!NoticeLookNow(&watch, 2500, now + kNoticeLookAgainMs - 1));
  CHECK(NoticeLookNow(&watch, 4000, now + kNoticeLookAgainMs));
  now += kNoticeLookAgainMs;
  CHECK(!NoticeSeen(&watch, false, 0, true, now));
  CHECK(!watch.up);
  CHECK(!NoticeLookNow(&watch, 6000, now + kNoticeLookAgainMs - 1));
  // NoticeLookNow itself takes an age below 0 as scripts that run: NoticeStood gives it the real one.
  NoticeWatch fresh;
  CHECK(!NoticeLookNow(&fresh, -1.0, 99999));
}

// A plugin swapped in while a notice was up saw no tick at all, and its watch never looked (live
// 2026-12-16): without a tick since it came, the scripts have stood since the watch began.
void NoTickSinceThePluginCameIsAStandingScript() {
  CHECK(NoticeStood(12.5, 60000) == 12.5);
  CHECK(NoticeStood(0, 60000) == 0);
  CHECK(NoticeStood(-1.0, 700) == 700);
  CHECK(NoticeStood(-1.0, 6765) == 6765);
  NoticeWatch watch;
  CHECK(!NoticeLookNow(&watch, NoticeStood(-1.0, 1000), 1000));
  CHECK(NoticeLookNow(&watch, NoticeStood(-1.0, 1500), 1500));
  const NoticeKey* key = NoticeSeen(&watch, true, 0, true, 1500);
  CHECK(key && key->key == 0x52);
  // The first tick after R: the notice went, and it counts as answered.
  CHECK(!NoticeLookNow(&watch, NoticeStood(16.5, 5000), 5000));
  CHECK(watch.answered == 1 && !watch.up);
}

// "Start new game?" came out of the pause menu, and the watch said No by itself (live 2026-12-27).
void AQuestionOfTheGamesMenuIsThePersons() {
  NoticeWatch watch;
  uint64_t now = 10000;
  // In the menu for a while, looked at every two seconds, then the question.
  for (; now < 18000; now += 2000) {
    CHECK(NoticeLookNow(&watch, static_cast<double>(now - 8000), now));
    CHECK(!NoticeSeen(&watch, false, 0, true, now));
  }
  CHECK(NoticeLookNow(&watch, 10000, now));
  CHECK(!NoticeSeen(&watch, true, 0, true, now));
  CHECK(watch.up && watch.tried == 0);
  now += 2000;
  CHECK(!NoticeSeen(&watch, true, 1, true, now));   // still theirs, and so is the next one of the same menu
  // Asked for, it is answered.
  NoticeAnswer(&watch);
  CHECK(NoticeSeen(&watch, true, 0, true, now) != nullptr);
  // The game ran, and saves: its picture stands for a moment, then comes its own notice.
  CHECK(!NoticeLookNow(&watch, 5, now + 4000));
  now += 10000;
  CHECK(NoticeLookNow(&watch, 1600, now));
  CHECK(!NoticeSeen(&watch, false, 0, true, now));
  now += 2000;
  CHECK(NoticeLookNow(&watch, 3600, now));
  CHECK(NoticeSeen(&watch, true, 0, true, now) != nullptr);
  // And one that needs several keys gets them, however long that takes.
  now += 9000;
  CHECK(NoticeSeen(&watch, true, 0, true, now) != nullptr);
}

// A game that is short of memory draws no frame for some seconds: what it showed then is not known, and no menu.
void APictureThatWasNotReadIsNoMenu() {
  NoticeWatch watch;
  uint64_t now = 10000;
  CHECK(NoticeLookNow(&watch, 1500, now));
  for (int i = 0; i < 3; ++i) {
    now += 3000;   // so long until the look is given up
    NoticeNotRead(&watch, now);
    CHECK(!watch.up && !NoticeLookNow(&watch, 5000, now + kNoticeLookAgainMs - 1));
    now += kNoticeLookAgainMs;
    CHECK(NoticeLookNow(&watch, 6500, now));
  }
  CHECK(NoticeSeen(&watch, true, 0, true, now) != nullptr);
  // Nor with another picture seen before them, as the game saved.
  watch = {};
  CHECK(!NoticeSeen(&watch, false, 0, true, now));
  for (int i = 0; i < 2; ++i) NoticeNotRead(&watch, now += 5000);
  CHECK(NoticeSeen(&watch, true, 0, true, now += 2000) != nullptr);
  // One look that failed in the menu does not make its question the game's.
  watch = {};
  for (int i = 0; i < 4; ++i) CHECK(!NoticeSeen(&watch, false, 0, true, now += 2000));
  NoticeNotRead(&watch, now += 5000);
  CHECK(!NoticeSeen(&watch, false, 0, true, now += 2000));
  CHECK(!NoticeSeen(&watch, true, 0, true, now += 2000));
}

// The host's warning over the top of the picture: its amber plate and the dark bar beside it, in 8 and in 16 bits.
template <typename Channel>
std::vector<Channel> Street(uint32_t width, uint32_t height, Channel most) {
  std::vector<Channel> rgb(static_cast<size_t>(width) * height * 3);
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      Channel* pixel = rgb.data() + (static_cast<size_t>(y) * width + x) * 3;
      pixel[0] = static_cast<Channel>(most * (0.35 + 0.5 * x / width));
      pixel[1] = static_cast<Channel>(most * (0.40 + 0.4 * y / height));
      pixel[2] = static_cast<Channel>(most * 0.55);
    }
  }
  return rgb;
}
template <typename Channel>
void Box(std::vector<Channel>* rgb, uint32_t width, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, float r, float g, float b, float most) {
  for (uint32_t y = y0; y < y1; ++y) {
    for (uint32_t x = x0; x < x1; ++x) {
      Channel* pixel = rgb->data() + (static_cast<size_t>(y) * width + x) * 3;
      pixel[0] = static_cast<Channel>(r / 255 * most);
      pixel[1] = static_cast<Channel>(g / 255 * most);
      pixel[2] = static_cast<Channel>(b / 255 * most);
    }
  }
}
template <typename Channel>
void TheHostsWarningIsSeen(uint32_t width, uint32_t height, Channel most) {
  const float high = static_cast<float>(most), s = static_cast<float>(height) / 1080.0f;
  const auto at = [&](float v) { return static_cast<uint32_t>(v * s); };
  auto rgb = Street<Channel>(width, height, most);
  CHECK(!HasAHostWarning(rgb.data(), width, height, high));
  const uint32_t left = width / 2 - at(436);
  // An amber sign with no bar beside it is a sign in the street, and a dark bar with no plate is a roof.
  auto sign = rgb;
  Box<Channel>(&sign, width, left, at(21), left + at(58), at(89), 252, 191, 36, high);
  CHECK(!HasAHostWarning(sign.data(), width, height, high));
  auto roof = rgb;
  Box<Channel>(&roof, width, left, at(21), left + at(872), at(89), 18, 16, 14, high);
  CHECK(!HasAHostWarning(roof.data(), width, height, high));
  Box<Channel>(&roof, width, left, at(21), left + at(58), at(89), 252, 191, 36, high);
  Box<Channel>(&roof, width, left + at(72), at(36), left + at(350), at(50), 235, 235, 235, high);   // its words
  CHECK(HasAHostWarning(roof.data(), width, height, high));
}

}  // namespace

int main() {
  TheNoticesBackdropIsKnownAndAStreetIsNot();
  TheSignSaysWhichKeyComesFirst();
  ANoticeIsAnsweredWithItsKey();
  TheKeysGoRoundWhileTheNoticeStands();
  TheWatchGivesUpAndBeginsAnew();
  NoKeyWhereItMayNotAndNoneAtAMenu();
  NoTickSinceThePluginCameIsAStandingScript();
  AQuestionOfTheGamesMenuIsThePersons();
  APictureThatWasNotReadIsNoMenu();
  TheHostsWarningIsSeen<uint8_t>(1920, 1080, 255);
  TheHostsWarningIsSeen<uint16_t>(1920, 1080, 65535);
  TheHostsWarningIsSeen<uint8_t>(1280, 720, 255);
  TheHostsWarningIsSeen<uint16_t>(3840, 2160, 65535);
  CHECK(!HasAHostWarning<uint8_t>(nullptr, 1920, 1080, 255.0f));
  return test::Finish("game_notice_tests");
}
