// A vehicle's switches (core/vehicle_switches.h): what the game is told to go from one set to another, the words a
// command sets them by, which kinds have a siren, and the film keeping them.

#include <string>
#include <vector>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"
#include "core/vehicle_switches.h"

using namespace gta6d;

namespace {

void JustMade() {
  // Nothing asked: nothing told, the game's own.
  VehicleSwitches none;
  SwitchSteps steps = StepsTo(none, nullptr);
  CHECK(!steps.shut_all && steps.open == 0 && !steps.lights && !steps.cabin && !steps.roof);

  VehicleSwitches wanted;
  wanted.SetDoor(4, true);
  wanted.SetDoor(0, true);
  wanted.headlights = Headlights::FullBeam;
  wanted.roof_down = true;
  steps = StepsTo(wanted, nullptr);
  CHECK(!steps.shut_all);
  CHECK(steps.open == ((1u << 4) | 1u));
  CHECK(steps.lights);
  CHECK(steps.roof && steps.roof_at_once);
  CHECK(!steps.cabin);
}

void Changes() {
  VehicleSwitches before;
  before.SetDoor(4, true);
  before.SetDoor(5, true);
  VehicleSwitches wanted = before;
  // Opening one more: only it.
  wanted.SetDoor(1, true);
  SwitchSteps steps = StepsTo(wanted, &before);
  CHECK(!steps.shut_all);
  CHECK(steps.open == (1u << 1));
  CHECK(!steps.lights && !steps.roof);
  // Shutting the bonnet: all shut, the boot (and the door) opened again.
  VehicleSwitches shut = wanted;
  shut.SetDoor(4, false);
  steps = StepsTo(shut, &wanted);
  CHECK(steps.shut_all);
  CHECK(steps.open == ((1u << 5) | (1u << 1)));
  // The lights alone.
  VehicleSwitches lit = shut;
  lit.headlights = Headlights::On;
  steps = StepsTo(lit, &shut);
  CHECK(steps.lights && !steps.shut_all && steps.open == 0 && !steps.cabin);
  // The roof raised by the person: not at once.
  VehicleSwitches down = lit;
  down.roof_down = true;
  steps = StepsTo(down, &lit);
  CHECK(steps.roof && !steps.roof_at_once);
  // Nothing changed: nothing told.
  steps = StepsTo(down, &down);
  CHECK(!steps.shut_all && steps.open == 0 && !steps.lights && !steps.cabin && !steps.roof);
}

void Doors() {
  VehicleSwitches s;
  for (int d = 0; d < kVehicleDoors; ++d) CHECK(!s.DoorOpen(d));
  s.SetDoor(3, true);
  CHECK(s.DoorOpen(3) && !s.DoorOpen(2));
  s.SetDoor(3, false);
  CHECK(s.Default());
  s.SetDoor(9, true);   // no such door
  s.SetDoor(-1, true);
  CHECK(s.Default());
  CHECK(std::string(VehicleDoorName(1)) == "Rear left");
  CHECK(std::string(VehicleDoorName(2)) == "Front right");
  CHECK(std::string(VehicleDoorName(4)) == "Bonnet");
  // Every door is shown once.
  uint8_t shown = 0;
  for (const int door : kDoorsShown) shown = static_cast<uint8_t>(shown | (1u << door));
  CHECK(shown == 0x3F);
  CHECK(std::string(VehicleDoorName(5)) == "Boot");
  CHECK(std::string(VehicleDoorName(6)).empty());
}

void Words() {
  VehicleSwitches s;
  std::string error;
  CHECK(SwitchByWords({"lights", "full", "door", "hood", "open", "door", "rl", "open", "cabin", "on"}, &s, &error));
  CHECK(s.headlights == Headlights::FullBeam);
  CHECK(s.DoorOpen(4) && s.DoorOpen(1) && !s.DoorOpen(2) && !s.DoorOpen(5));
  CHECK(s.cabin_light);
  CHECK(SwitchByWords({"door", "trunk", "open", "siren", "on", "roof", "down"}, &s, &error));
  CHECK(s.DoorOpen(5) && s.siren && s.roof_down);
  CHECK(SwitchByWords({"hazards", "on", "searchlight", "on", "drift", "on"}, &s, &error));
  CHECK(s.indicators == Indicators::Hazards && s.searchlight && s.drift);
  CHECK(SwitchByWords({"signals", "left", "searchlight", "off", "drift", "off"}, &s, &error));
  CHECK(s.indicators == Indicators::Left && !s.searchlight && !s.drift);
  CHECK(SwitchByWords({"hazards", "off"}, &s, &error));
  CHECK(s.indicators == Indicators::Off);
  CHECK(SwitchByWords({"door", "all", "shut", "lights", "off"}, &s, &error));
  CHECK(s.doors_open == 0 && s.headlights == Headlights::Off);
  CHECK(SwitchByWords({"door", "all", "open"}, &s, &error));
  CHECK(s.doors_open == 0x3F);
  // Words it does not know change nothing.
  const VehicleSwitches before = s;
  CHECK(!SwitchByWords({"door", "all", "shut", "lights", "dim"}, &s, &error));
  CHECK(!error.empty());
  CHECK(s == before);
  CHECK(!SwitchByWords({"door", "7", "open"}, &s, &error));
  CHECK(!SwitchByWords({"cabin"}, &s, &error));
  CHECK(!SwitchByWords({"wipers", "on"}, &s, &error));
  CHECK(s == before);
}

// A vehicle whose recording moves its doors: one kept shut by hand, and given back.
void KeptShut() {
  VehicleSwitches s;
  std::string error;
  CHECK(!SwitchByWords({"door", "fl", "recorded"}, &s, &error));
  CHECK(SwitchByWords({"door", "fl", "shut"}, &s, &error) && s.Default());
  CHECK(SwitchByWords({"door", "fl", "shut", "door", "boot", "open"}, &s, &error, true));
  CHECK(s.DoorKeptShut(0) && !s.DoorOpen(0) && s.DoorOpen(5) && !s.DoorKeptShut(5) && !s.Default());
  Film film;
  film.shots.resize(1);
  Item car;
  car.id = 1;
  car.kind = ItemKind::Vehicle;
  car.vehicle_switches = s;
  film.shots[0].items.push_back(car);
  Film back;
  CHECK(FilmFromText(FilmToText(film), &back, &error) && back.shots[0].items[0].vehicle_switches == s);
  CHECK(SwitchByWords({"door", "all", "recorded"}, &s, &error, true) && s.Default());
  s.KeepDoorShut(2);
  s.SetDoor(2, true);
  CHECK(s.DoorOpen(2) && !s.DoorKeptShut(2));
}

void Sirens() {
  CHECK(KitHasSiren("Coupes & Sedans/buffalo6/Police"));
  CHECK(KitHasSiren("Muscle/gauntlet4/Police 2"));
  CHECK(KitHasSiren("Emergency/ambulance"));
  CHECK(!KitHasSiren("Sports/carbonizzare"));
  CHECK(!KitHasSiren("Super/banshee"));
  CHECK(!KitHasSiren(""));
}

void FilmKeepsThem() {
  Film film;
  film.shots.resize(1);
  Item car;
  car.id = 3;
  car.kind = ItemKind::Vehicle;
  car.name = "Vehicle 1";
  car.kit = "Sports/carbonizzare";
  car.vehicle_switches.SetDoor(4, true);
  car.vehicle_switches.headlights = Headlights::On;
  car.vehicle_switches.indicators = Indicators::Hazards;
  car.vehicle_switches.siren = true;
  car.vehicle_switches.roof_down = true;
  car.vehicle_switches.searchlight = true;
  car.vehicle_switches.drift = true;
  film.shots[0].items.push_back(car);
  Item plain;
  plain.id = 4;
  plain.kind = ItemKind::Vehicle;
  plain.name = "Vehicle 2";
  plain.kit = "Super/banshee";
  film.shots[0].items.push_back(plain);
  const std::string text = FilmToText(film);
  CHECK(text.find("\"vehicle_switches\"") != std::string::npos);
  Film back;
  std::string error;
  CHECK(FilmFromText(text, &back, &error));
  CHECK(back.shots.size() == 1 && back.shots[0].items.size() == 2);
  if (back.shots.size() == 1 && back.shots[0].items.size() == 2) {
    CHECK(back.shots[0].items[0].vehicle_switches == car.vehicle_switches);
    CHECK(back.shots[0].items[1].vehicle_switches.Default());
  }
  // A film with none says nothing of them.
  Film bare;
  bare.shots.resize(1);
  bare.shots[0].items.push_back(plain);
  CHECK(FilmToText(bare).find("\"vehicle_switches\"") == std::string::npos);
}

// The person had it for a while: everything is told again, the lights only if they are the film's.
void HadByThePerson() {
  VehicleSwitches none;
  VehicleSwitches by_hand = SwitchedByHand(none, nullptr);
  SwitchSteps steps = StepsTo(none, &by_hand);
  CHECK(steps.shut_all && steps.open == 0 && steps.cabin && steps.roof && !steps.roof_at_once);
  CHECK(!steps.lights);
  CHECK(!StepsTo(none, &(by_hand = SwitchedByHand(none, &none))).lights);   // nor the next time
  VehicleSwitches lit;
  lit.headlights = Headlights::On;
  by_hand = SwitchedByHand(none, &lit);
  CHECK(StepsTo(none, &by_hand).lights);

  VehicleSwitches wanted;
  wanted.SetDoor(5, true);
  wanted.headlights = Headlights::FullBeam;
  wanted.indicators = Indicators::Right;
  wanted.siren = true;
  wanted.searchlight = true;
  wanted.drift = true;
  by_hand = SwitchedByHand(wanted, nullptr);
  steps = StepsTo(wanted, &by_hand);
  CHECK(steps.shut_all && steps.open == (1u << 5));
  CHECK(steps.lights && steps.indicators && steps.cabin && steps.roof && steps.searchlight && steps.drift);
}

}  // namespace

int main() {
  HadByThePerson();
  JustMade();
  Changes();
  Doors();
  Words();
  KeptShut();
  Sirens();
  FilmKeepsThem();
  return test::Finish("vehicle_switches_tests");
}
