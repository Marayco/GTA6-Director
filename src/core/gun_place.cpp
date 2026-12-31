#include "core/gun_place.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gta6d {

bool IsAPlace(double number) {
  return number == kAtTheRightHand || number == kAtTheLeftHand ||
         std::any_of(std::begin(kOnTheBody), std::end(kOnTheBody), [&](int place) { return number == place; });
}

uint32_t InTheRightHand(const GunAnswers& has) {
  if (IsAWeapon(has.right)) return has.right;
  return IsAWeapon(has.body[kBack]) && HangsAtTheRightHand(has.hangs) ? has.body[kBack] : 0;
}

uint32_t InTheHands(const GunAnswers& has) {
  const uint32_t right = InTheRightHand(has);
  return right != 0 ? right : IsAWeapon(has.left) ? has.left : 0;
}

bool HasCome(const GunAnswers& has, uint32_t weapon, bool left) {
  if (!IsAWeapon(weapon)) return false;
  const uint32_t right = InTheRightHand(has);
  return right == weapon || (left && right == 0 && has.left == weapon);
}

GunThere WhereTheGunIs(const GunAnswers& has, const GunThere& last, double seconds) {
  if (const uint32_t weapon = InTheHands(has); weapon != 0) {
    return {weapon, InTheRightHand(has) != 0 ? kAtTheRightHand : kAtTheLeftHand, seconds, seconds, weapon};
  }
  if (IsAWeapon(has.wanted)) {
    for (size_t i = 0; i < std::size(kOnTheBody); ++i) {
      if (has.body[i] == has.wanted) return {has.wanted, kOnTheBody[i], seconds, last.had_at, last.had};
    }
    if (last.seen_at >= 0 && seconds - last.seen_at <= kWantedBridges) return {has.wanted, last.place, last.seen_at, last.had_at, last.had};
  }
  // A long gun on the back is theirs with nothing wanted in the hand too, or with a phone in it.
  if (IsAWeapon(has.body[kBack])) return {has.body[kBack], kOnTheBack, seconds, last.had_at, last.had};
  return {0, kAtTheRightHand, last.seen_at, last.had_at, last.had};
}

HandsHave WhatTheHandsHave(const GunAnswers& has, bool (*listed)(uint32_t weapon), double seconds, double* since) {
  const uint32_t weapon = InTheHands(has);
  if (weapon != 0 || !IsAWeapon(has.wanted) || !listed(has.wanted)) {
    *since = -1;
    return weapon != 0 && listed(weapon) ? HandsHave::AWeapon : HandsHave::Things;
  }
  if (*since < 0) *since = seconds;
  return seconds - *since <= kWantedBridges ? HandsHave::OneOnItsWay : HandsHave::Things;
}

uint32_t ThrewTheLast(const GunThere& before, const GunThere& now, double seconds, bool throws) {
  if (!throws || before.had == 0 || before.had_at < 0 || seconds - before.had_at > kThrownWithin) return 0;
  const uint32_t in_it = now.had_at >= seconds ? now.had : 0;
  return in_it != before.had ? before.had : 0;
}

bool BetweenTwoThrows(const Gunplay& gun, double frame, int fps, NextOfAStack* out) {
  fps = std::max(1, fps);
  const GunShot* shot = nullptr;
  for (const GunShot& one : gun.shots) {
    if (one.frame > frame) break;
    shot = &one;
  }
  if (!shot || (!shot->landed.known() && shot->landed.flight.empty())) return false;
  const GunHeld* with = HoldAt(gun, shot->frame);
  if (!with || with->weapon == 0 || with->place != kAtTheRightHand || (shot->weapon != 0 && shot->weapon != with->weapon)) return false;
  const size_t at = static_cast<size_t>(with - gun.held.data());
  if (at + 1 >= gun.held.size() || gun.held[at + 1].frame - shot->frame > kThrownWithin * fps) return false;
  const int left = gun.held[at + 1].frame;
  for (size_t i = at + 1; i < gun.held.size() && gun.held[i].frame - left <= kNextComesWithin * fps; ++i) {
    const GunHeld& next = gun.held[i];
    if (!InAHand(next.place) || next.weapon == 0) continue;
    if (next.weapon != with->weapon || next.place != kAtTheRightHand || frame >= next.frame) return false;
    *out = {next.weapon, shot->frame, next.frame};
    return true;
  }
  return false;
}

GunWish GunWishAt(const Gunplay& gun, double frame, const GunHands& hands, bool left, bool on_the_body) {
  GunWish wish;
  const GunHeld* held = HoldAt(gun, frame);
  if (!held) return wish;
  wish.recorded = true;
  if (const int gone = LetsGoAt(gun, hands.dies_at, hands.fps); gone >= 0 && frame >= gone) return wish;
  if (NextOfAStack next; BetweenTwoThrows(gun, frame, hands.fps, &next)) {
    wish.has = wish.weapon = wish.carry = next.weapon;
    wish.next = NextGunAt(gun, next.until);
    return wish;
  }
  wish.has = held->weapon;
  wish.carry = CarriedGunAt(gun, frame);
  if (held->weapon == 0) return wish;
  const bool in_the_left = held->place == kAtTheLeftHand;
  if (in_the_left && left) {
    wish.weapon = held->weapon;
    wish.place = kAtTheLeftHand;
  } else if (held->place == kAtTheRightHand || hands.raised) {
    wish.weapon = held->weapon;
  } else if (in_the_left || on_the_body) {
    wish.carry = held->weapon;
  }
  if (wish.weapon != 0) wish.next = NextGunAt(gun, frame);
  return wish;
}

int LetsGoAt(const Gunplay& gun, int dies_at, int fps) {
  if (dies_at < 0) return -1;
  const GunHeld* held = HoldAt(gun, dies_at - 1);
  if (!held || held->weapon == 0 || !InAHand(held->place)) return -1;
  const int latest = dies_at + static_cast<int>(std::lround(kDeadHandSeconds * std::max(1, fps)));
  for (const GunHeld& one : gun.held) {
    if (one.weapon == 0 && one.frame >= dies_at && one.frame < latest) return one.frame;
  }
  return latest;
}

}  // namespace gta6d
