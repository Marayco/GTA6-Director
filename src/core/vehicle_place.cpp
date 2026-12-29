#include "core/vehicle_place.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "core/feet_height.h"
#include "core/ride.h"
#include "core/seat_watch.h"

namespace gta6d {
namespace {

constexpr float kTurnOnce = 6.2831853f;

float Middle(std::vector<float>* values) {
  const auto middle = values->begin() + static_cast<ptrdiff_t>(values->size() / 2);
  std::nth_element(values->begin(), middle, values->end());
  return *middle;
}

// How they go back with the speed: `along` = `stands` - `late` * speed, by the least squares of the looks that `uses` takes.
bool Line(const std::vector<VehicleLook>& looks, const std::vector<bool>& uses, double* stands, double* late) {
  double n = 0, speed = 0, along = 0;
  for (size_t i = 0; i < looks.size(); ++i) {
    if (!uses[i]) continue;
    ++n;
    speed += looks[i].speed;
    along += looks[i].at.along;
  }
  if (n < 3) return false;
  speed /= n;
  along /= n;
  double spread = 0, both = 0;
  for (size_t i = 0; i < looks.size(); ++i) {
    if (!uses[i]) continue;
    const double off = looks[i].speed - speed;
    spread += off * off;
    both += off * (looks[i].at.along - along);
  }
  // At one speed all along nothing tells how late they are, and at nearly one a hand's breadth would count for metres.
  const double apart = std::max(1.0, 0.1 * std::fabs(speed));   // metres a second
  if (spread / n < apart * apart) return false;
  *late = std::clamp(-both / spread, 0.0, static_cast<double>(kMostLate));
  *stands = along + *late * speed;
  return true;
}

// The vehicle at a second of its recorded drive, as it was recorded.
VehiclePlace PlaceInTake(const std::vector<BodyKey>& drive, double seconds, const BodyKey& body) {
  const OnPath on = TakeAt(drive, drive.front().place, drive.front().heading, seconds);
  float turn[3] = {0, 0, on.heading};
  TakeTilt(drive, seconds, &turn[0], &turn[1]);
  return PlaceOnVehicle(on.position.data(), turn, body.place, body.heading);
}

// By the walks that end as somebody gets onto the seat, or begin as they leave it. On the way in they sit down where the walk
// ends; the way out begins where the game no longer has them on it, which is a little off it.
bool FromTheWalks(const Shot& shot, const Item& vehicle, int seat, int fps, VehiclePlace* out) {
  constexpr double kSameMoment = 2.0;             // frames
  constexpr float kLowest = -1.2f, kHighest = 2.5f;   // metres of the feet over the ground
  const VehicleSize size = VehicleSizeOf(vehicle.kit);
  const auto at = [&](double frame, const BodyKey& body) {
    for (const Drive& drive : vehicle.drives) {
      if (drive.take.size() < 2) continue;
      const double seconds = (frame - drive.start) / fps;
      if (seconds < 0 || seconds > TakeSeconds(drive.take)) continue;
      const VehiclePlace place = PlaceInTake(drive.take, seconds, body);
      if (!IsOnVehicle(place, size) || place.up < kLowest || place.up > kHighest) return false;
      *out = place;
      return true;
    }
    return false;
  };
  for (const bool gets_in : {true, false}) {
    for (const Item& item : shot.items) {
      for (const Ride& ride : RidesOf(item)) {
        if (ride.vehicle != vehicle.id || ride.seat != seat || (!gets_in && ride.until < 0)) continue;
        const double moment = gets_in ? ride.from : ride.until;
        for (const Walk& walk : item.walks) {
          if (!IsTake(walk) || walk.take.empty()) continue;
          const double there = gets_in ? walk.start + TakeSeconds(walk.take) * fps : walk.start;
          if (std::fabs(there - moment) <= kSameMoment && at(moment, gets_in ? walk.take.back() : walk.take.front())) return true;
        }
      }
    }
  }
  return false;
}

bool FromThisOne(const Shot& shot, const Item& vehicle, int seat, int fps, VehiclePlace* out) {
  for (const SeatPlace& place : vehicle.seat_places) {
    if (place.seat != seat) continue;
    *out = place.at;
    return true;
  }
  return FromTheWalks(shot, vehicle, seat, fps, out);
}

// Seen in recordings, for films that do not tell it.
struct KnownPlace {
  const char* model;
  int seat;
  VehiclePlace at;
};
constexpr KnownPlace kKnownPlaces[] = {
    {"caracara4x4", 6, {-0.49f, -1.66f, 0.28f, 3.13f}},   // in the bed, on the left, facing back
};

const BodySample& BodyIn(const BodySample& sample) { return sample; }
const BodySample& BodyIn(const OtherSample& sample) { return sample.body; }

// Somebody with their feet at `feet` at a second of a vehicle's samples. False when it was not seen in that tick.
template <typename Sample>
bool LookIn(const std::vector<Sample>& samples, double seconds, const WalkPoint& feet, float heading, VehicleLook* look) {
  const auto at = std::lower_bound(samples.begin(), samples.end(), seconds - kSameTick,
                                   [](const Sample& sample, double when) { return BodyIn(sample).seconds < when; });
  if (at == samples.end() || BodyIn(*at).seconds > seconds + kSameTick) return false;
  const BodySample& now = BodyIn(*at);
  const BodySample& before = at == samples.begin() ? now : BodyIn(*(at - 1));
  const BodySample& after = at + 1 == samples.end() ? now : BodyIn(*(at + 1));
  const float turn[3] = {now.pitch, now.roll, now.heading};
  look->at = PlaceOnVehicle(now.place.data(), turn, feet, heading);
  if (after.seconds > before.seconds) {
    const float from = PlaceOnVehicle(now.place.data(), turn, before.place, 0).along, to = PlaceOnVehicle(now.place.data(), turn, after.place, 0).along;
    look->speed = static_cast<float>((to - from) / (after.seconds - before.seconds));
  }
  return true;
}

// The looks at everybody on the seats of one of the recording's vehicles, by seat. It has the samples of one the person was in,
// on the recorder's clock, or those of one of the others, on the others' clock.
struct SeatLooks {
  int item = 0;
  const std::vector<BodySample>* own = nullptr;
  const std::vector<OtherSample>* others = nullptr;
  std::map<int, std::vector<VehicleLook>> by_seat;

  // `seconds`: on the others' clock; the recorder's was at `began` as that began.
  void Add(int seat, double seconds, double began, const WalkPoint& feet, float heading) {
    VehicleLook look;
    if (own ? LookIn(*own, seconds + began, feet, heading, &look) : LookIn(*others, seconds, feet, heading, &look)) by_seat[seat].push_back(look);
  }
};

}  // namespace

VehiclePlace PlaceOnVehicle(const float ground[3], const float turn[3], const WalkPoint& feet, float heading) {
  // By the middle of the body: it stays where it is on a vehicle that rises or leans, and a point a metre under it does not.
  const float origin[3] = {ground[0], ground[1] + kOriginOverGround, ground[2]};
  const float middle[3] = {feet[0], feet[1] + kPersonMiddleOverFeet, feet[2]};
  const std::array<float, 3> at = WithinVehicle(origin, turn, middle);
  VehiclePlace place;
  place.across = at[0];
  place.along = at[1];
  place.up = at[2] + kOriginOverGround - kPersonMiddleOverFeet;
  place.turn = std::remainder(heading - turn[2], kTurnOnce);
  return place;
}

std::array<float, 3> OutOfVehicle(const float vehicle[3], const float turn[3], const std::array<float, 3>& within) {
  const float ch = std::cos(turn[2]), sh = std::sin(turn[2]), cp = std::cos(turn[0]), sp = std::sin(turn[0]), cr = std::cos(turn[1]), sr = std::sin(turn[1]);
  const float across = within[0] * cr + within[2] * sr, over = within[2] * cr - within[0] * sr;
  const float level = within[1] * cp - over * sp;
  return {vehicle[0] + across * ch - level * sh, vehicle[1] + within[1] * sp + over * cp, vehicle[2] - across * sh - level * ch};
}

bool PlaceAtAStand(const std::vector<VehicleLook>& looks, VehiclePlace* out, float* late) {
  if (looks.empty()) return false;
  std::vector<float> values(looks.size());
  const auto middle_of = [&](const auto& value) {
    std::transform(looks.begin(), looks.end(), values.begin(), value);
    return Middle(&values);
  };
  const float first = looks.front().at.turn;
  VehiclePlace place;
  place.across = middle_of([](const VehicleLook& look) { return look.at.across; });
  place.up = middle_of([](const VehicleLook& look) { return look.at.up; });
  place.turn = std::remainder(first + middle_of([&](const VehicleLook& look) { return std::remainder(look.at.turn - first, kTurnOnce); }), kTurnOnce);
  // Twice more without the looks that are far off the line: they moved on it, or one of the two was put elsewhere.
  constexpr float kNear = 0.25f;   // metres
  std::vector<bool> uses(looks.size(), true);
  double stands = 0, by = 0;
  for (int round = 0; round < 3; ++round) {
    double line = 0, falls_back = 0;
    if (!Line(looks, uses, &line, &falls_back)) break;
    stands = line;
    by = falls_back;
    const auto off = [&](const VehicleLook& look) { return std::fabs(look.at.along + static_cast<float>(by) * look.speed - static_cast<float>(stands)); };
    const float within = std::max(kNear, 3 * middle_of(off));
    for (size_t i = 0; i < looks.size(); ++i) uses[i] = off(looks[i]) <= within;
  }
  place.along = middle_of([&](const VehicleLook& look) { return look.at.along + static_cast<float>(by) * look.speed; });
  *out = place;
  if (late) *late = static_cast<float>(by);
  return true;
}

bool IsOnVehicle(const VehiclePlace& place, VehicleSize size, float room) {
  return std::fabs(place.across) <= size.width * 0.5f + room && std::fabs(place.along) <= size.length * 0.5f + room;
}

bool SeatPlaceOf(const Shot& shot, const Item& vehicle, int seat, int fps, VehiclePlace* out) {
  if (FromThisOne(shot, vehicle, seat, fps, out)) return true;
  for (const Item& other : shot.items) {
    if (other.kind == ItemKind::Vehicle && other.id != vehicle.id && other.kit == vehicle.kit && FromThisOne(shot, other, seat, fps, out)) return true;
  }
  VehicleKind kind;
  if (!ParseVehicleKind(vehicle.kit, &kind)) return false;
  for (const KnownPlace& known : kKnownPlaces) {
    if (known.seat != seat || kind.model != known.model) continue;
    *out = known.at;
    return true;
  }
  return false;
}

void KeepSeatPlaces(Document* doc, const Recording& recording, const std::vector<std::pair<int, int>>& cars,
                    const std::vector<std::pair<int, int>>& others, const std::string& label, const char* gesture) {
  const double began = recording.car.empty() ? 0 : recording.car.front().seconds - std::max(0.0, recording.car_from);
  std::map<int, SeatLooks> seen;   // the vehicles that are in the film, by their keys
  const auto know = [&](int key, const std::vector<BodySample>* own, const std::vector<OtherSample>* samples) {
    const auto is = [&](const std::pair<int, int>& one) { return one.first == key && one.second != 0; };
    auto at = std::find_if(cars.begin(), cars.end(), is);
    if (at == cars.end() && (at = std::find_if(others.begin(), others.end(), is)) == others.end()) return;
    SeatLooks looks;
    looks.item = at->second;
    looks.own = own;
    looks.others = samples;
    seen.emplace(key, std::move(looks));
  };
  know(recording.car_key, &recording.car, nullptr);
  for (const RecordedCar& car : recording.other_cars) know(car.key, &car.samples, nullptr);
  for (const OtherTrack& track : recording.others) {
    if (track.vehicle) know(track.key, nullptr, &track.samples);
  }
  const int own_cars = static_cast<int>(recording.other_cars.size());
  for (const RecordedSeat& seat : recording.seats) {
    if (!seat.placed || seat.seat <= 0 || seat.car >= own_cars) continue;
    const auto car = seen.find(seat.car < 0 ? recording.car_key : recording.other_cars[static_cast<size_t>(seat.car)].key);
    if (car != seen.end()) car->second.Add(seat.seat, seat.seconds - began, began, seat.place, seat.heading);
  }
  for (const OtherTrack& track : recording.others) {
    if (track.vehicle) continue;
    for (const OtherSample& sample : track.samples) {
      if (!sample.seated || sample.off || sample.seat <= 0) continue;
      const auto car = seen.find(sample.car);
      if (car != seen.end()) car->second.Add(sample.seat, sample.body.seconds, began, sample.body.place, sample.body.heading);
    }
  }
  for (const auto& [key, looks] : seen) {
    for (const auto& [seat, all] : looks.by_seat) {
      const Item* vehicle = nullptr;
      for (const Item& item : doc->shot().items) {
        if (item.id == looks.item && item.kind == ItemKind::Vehicle) vehicle = &item;
      }
      SeatPlace place;
      place.seat = seat;
      if (!vehicle || seat >= kMostSeats || !PlaceAtAStand(all, &place.at) || !IsOnVehicle(place.at, VehicleSizeOf(vehicle->kit))) continue;
      Item* edit = doc->EditItem(looks.item, label, gesture);
      if (!edit) continue;
      std::vector<SeatPlace>& places = edit->seat_places;
      const auto had = std::find_if(places.begin(), places.end(), [&](const SeatPlace& one) { return one.seat == seat; });
      if (had == places.end()) places.push_back(place);
      else *had = place;
    }
  }
}

}  // namespace gta6d
