#pragma once

// The weapons the director offers an actor, from the paths of the game's own records of them
// ("Common/Hardware/Weapons/MG/M250/M250_Ability" is the M250 machine gun). In this game a weapon a
// soldier carries is one of his "abilities" (plugin/weapons.h), and every one the game has loaded is
// listed with its path; the folder after "Weapons" says what kind of weapon it is.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gta6d {

enum class WeaponGroup {
  AssaultRifles, Carbines, Smgs, MachineGuns, Marksman, Snipers, Shotguns, Pistols, Melee, Other,
  // The city's further kinds (GTA VI's weapon groups).
  Revolvers, Rifles, Heavy, Thrown,
};
inline constexpr int kWeaponGroups = 14;
// The order a list shows the kinds in (a kind with no weapon is left out).
inline constexpr WeaponGroup kWeaponGroupOrder[kWeaponGroups] = {
    WeaponGroup::Pistols,     WeaponGroup::Revolvers, WeaponGroup::Smgs,     WeaponGroup::AssaultRifles, WeaponGroup::Carbines,
    WeaponGroup::Rifles,      WeaponGroup::Marksman,  WeaponGroup::Snipers,  WeaponGroup::MachineGuns,   WeaponGroup::Shotguns,
    WeaponGroup::Heavy,       WeaponGroup::Thrown,    WeaponGroup::Melee,    WeaponGroup::Other,
};
const char* WeaponGroupTitle(WeaponGroup group);   // "Machine guns"

struct WeaponName {
  WeaponGroup group = WeaponGroup::Other;
  std::string title;     // "M250"
  // What is fitted under its barrel ("M320HE"), or another build of it ("Suppressor"); empty for the
  // plain weapon.
  std::string variant;
};

// The weapon a record's path names. False for a path that is not a weapon a soldier holds (a gadget,
// a passive ability, a vehicle's gun).
bool ParseWeapon(const std::string& path, WeaponName* out);
// The city's weapons (GTA VI): a list of lines "kind|0xhash|title" (data/weapons.txt; '#' begins a
// comment) gives a path for each, "Weapons/<kind>/<title>/0x<hash>", which ParseWeapon reads as the
// others: the kind is the game's own group of it (pistol, revolver, smg, rifle, repeater, sniper, mg,
// shotgun, heavy, thrown, melee, other), the title its name in the game, and the hash what the game
// knows it by. A line that cannot be read is left out; a weapon listed twice is given once.
std::vector<std::string> ParseWeaponList(std::string_view text);
// The game's hash of a city weapon's path. False for any other path.
bool CityWeapon(const std::string& path, uint32_t* hash);

// "M250" for the plain weapon, "HK433 + M320HE" for one with something fitted; a path that does not
// parse gives its last part.
std::string WeaponLabel(const std::string& path);
// The same record: paths are compared without regard to case (the game's own spell the folder
// "Weapons" and "weapons").
bool SameWeapon(const std::string& a, const std::string& b);

// The paths of `group` among `paths`, by title: the plain weapons, or with `variants` every build.
// A path listed twice is given once.
std::vector<std::string> WeaponsOf(const std::vector<std::string>& paths, WeaponGroup group, bool variants);

// The weapon `words` names, for a command: its path, or words of its title and variant apart at
// spaces or ':' ("m250", "hk433 m320he"), each found in its label without regard to case. Words that
// name a title exactly give that weapon, plain before fitted; else the shortest label that has them
// all. The index into `paths`; -1 for none.
int FindWeapon(const std::vector<std::string>& paths, const std::string& words);

// What an actor is to hold (core/film.h Item::weapon): empty for what his kit gave him, kUnarmed
// for empty hands, else a weapon's path.
inline constexpr const char* kUnarmed = "none";
bool IsWeaponChoice(const std::string& choice);
std::string WeaponChoiceLabel(const std::string& choice);   // "Kit's own", "Unarmed", "M250"

}  // namespace gta6d
