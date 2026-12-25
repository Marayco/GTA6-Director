#include "core/weapon_names.h"

#include "check.h"

using namespace gta6d;

namespace {

// Paths as the game lists them (read live 2026-12-14 in the Prologue): the folder is spelled
// "Weapons" and "weapons", and the underbarrel builds follow their weapon.
std::vector<std::string> Loaded() {
  return {"Common/Hardware/Weapons/AssaultRifle/HK433/HK433_Ability",
          "Common/Hardware/Weapons/AssaultRifle/HK433/HK433_UBL_M320HE_Ability",
          "Common/Hardware/Weapons/AssaultRifle/HK433/HK433_UBL_M26DB_Ability",
          "Common/Hardware/weapons/AssaultRifle/G3A4/G3A4_Ability",
          "Common/Hardware/weapons/Carbine/XM7/XM7_Ability",
          "Common/Hardware/Weapons/MG/M250/M250_Ability",
          "Common/Hardware/Weapons/MG/M240L/M240L_Ability",
          "Common/Hardware/Weapons/DMR/M39EMR/M39EMR_Ability",
          "Common/Hardware/Weapons/BoltAction/M2010ESR/M2010ESR_Ability",
          "Common/Hardware/weapons/shotgun/M1014/M1014_Ability",
          "Common/Hardware/weapons/SMG/P90/P90_Ability",
          "Test/TestData/Hardware/Weapons/SMG/MP7A2/MP7A2_Suppressor_Ability_SP",
          "Common/Hardware/Weapons/SMG/MP7A2/MP7A2_Ability",
          "Common/Hardware/Weapons/Secondary/M18/M18_Ability",
          "Common/Hardware/Weapons/Melee/CombatKnife/Ability_Melee_CombatKnife",
          "Common/Hardware/Gadgets/Misc/Defibrillator/Ability_Defibrillator_Equipped_SP",
          "DiceAI/SP/Kits/Shared/Ability_SP_AI_Common"};
}

void APathNamesItsWeaponAndItsKind() {
  WeaponName name;
  CHECK(ParseWeapon("Common/Hardware/Weapons/MG/M250/M250_Ability", &name));
  CHECK(name.group == WeaponGroup::MachineGuns);
  CHECK(name.title == "M250");
  CHECK(name.variant.empty());
  CHECK(ParseWeapon("Common/Hardware/weapons/shotgun/M1014/M1014_Ability", &name));   // as the game spells it
  CHECK(name.group == WeaponGroup::Shotguns);
  CHECK(name.title == "M1014");
  CHECK(ParseWeapon("Common/Hardware/Weapons/Secondary/M18/M18_Ability", &name));
  CHECK(name.group == WeaponGroup::Pistols);
  CHECK(ParseWeapon("Common/Hardware/Weapons/BoltAction/M2010ESR/M2010ESR_Ability", &name));
  CHECK(name.group == WeaponGroup::Snipers);
  CHECK(ParseWeapon("Common/Hardware/Weapons/DMR/M39EMR/M39EMR_Ability", &name));
  CHECK(name.group == WeaponGroup::Marksman);
  CHECK(ParseWeapon("Common/Hardware/weapons/Carbine/XM7/XM7_Ability", &name));
  CHECK(name.group == WeaponGroup::Carbines);
  CHECK(ParseWeapon("Common/Hardware/weapons/SMG/P90/P90_Ability", &name));
  CHECK(name.group == WeaponGroup::Smgs);
}

void WhatIsFittedIsItsVariant() {
  WeaponName name;
  CHECK(ParseWeapon("Common/Hardware/Weapons/AssaultRifle/HK433/HK433_UBL_M320HE_Ability", &name));
  CHECK(name.group == WeaponGroup::AssaultRifles);
  CHECK(name.title == "HK433");
  CHECK(name.variant == "M320HE");
  CHECK(ParseWeapon("Test/TestData/Hardware/Weapons/SMG/MP7A2/MP7A2_Suppressor_Ability_SP", &name));
  CHECK(name.title == "MP7A2");
  CHECK(name.variant == "Suppressor");
  CHECK(WeaponLabel("Common/Hardware/Weapons/AssaultRifle/HK433/HK433_UBL_M320HE_Ability") == "HK433 + M320HE");
  CHECK(WeaponLabel("Common/Hardware/Weapons/MG/M250/M250_Ability") == "M250");
}

void AKnifeIsNamedWithoutItsPrefix() {
  WeaponName name;
  CHECK(ParseWeapon("Common/Hardware/Weapons/Melee/CombatKnife/Ability_Melee_CombatKnife", &name));
  CHECK(name.group == WeaponGroup::Melee);
  CHECK(name.title == "CombatKnife");
}

void WhatIsNotAWeaponIsRefused() {
  WeaponName name;
  CHECK(!ParseWeapon("Common/Hardware/Gadgets/Misc/Defibrillator/Ability_Defibrillator_Equipped_SP", &name));
  CHECK(!ParseWeapon("DiceAI/SP/Kits/Shared/Ability_SP_AI_Common", &name));
  CHECK(!ParseWeapon("", &name));
  CHECK(!ParseWeapon("Common/Hardware/Weapons", &name));
  CHECK(!ParseWeapon("Common/Hardware/Weapons/MG", &name));
  CHECK(WeaponLabel("DiceAI/SP/Kits/Shared/Ability_SP_AI_Common") == "Ability_SP_AI_Common");
}

void PathsAreTheSameWhateverTheirCase() {
  CHECK(SameWeapon("Common/Hardware/Weapons/MG/M250/M250_Ability", "common/hardware/weapons/mg/m250/m250_ability"));
  CHECK(!SameWeapon("Common/Hardware/Weapons/MG/M250/M250_Ability", "Common/Hardware/Weapons/MG/M240L/M240L_Ability"));
  CHECK(!SameWeapon("", "Common/Hardware/Weapons/MG/M250/M250_Ability"));
  CHECK(SameWeapon("", ""));
}

void AGroupListsItsPlainWeaponsByTitle() {
  const auto loaded = Loaded();
  const auto rifles = WeaponsOf(loaded, WeaponGroup::AssaultRifles, false);
  CHECK(rifles.size() == 2);
  CHECK(rifles.size() == 2 && WeaponLabel(rifles[0]) == "G3A4");
  CHECK(rifles.size() == 2 && WeaponLabel(rifles[1]) == "HK433");
  const auto all = WeaponsOf(loaded, WeaponGroup::AssaultRifles, true);
  CHECK(all.size() == 4);
  CHECK(all.size() == 4 && WeaponLabel(all[1]) == "HK433");            // the plain one before its builds
  const auto smgs = WeaponsOf(loaded, WeaponGroup::Smgs, false);
  CHECK(smgs.size() == 2);                                            // the suppressed MP7 is a build
  auto twice = loaded;
  twice.push_back("common/hardware/weapons/mg/m250/m250_ability");
  CHECK(WeaponsOf(twice, WeaponGroup::MachineGuns, false).size() == 2);
  CHECK(WeaponsOf(loaded, WeaponGroup::Other, true).empty());
}

void WordsFindAWeapon() {
  const auto loaded = Loaded();
  CHECK(FindWeapon(loaded, "m250") == 5);
  CHECK(FindWeapon(loaded, "HK433") == 0);                 // the plain one, not a build
  CHECK(FindWeapon(loaded, "hk433 m320he") == 1);
  CHECK(FindWeapon(loaded, "hk433:m26") == 2);
  CHECK(FindWeapon(loaded, "mp7a2") == 12);                // exact title, plain, though listed after its build
  CHECK(FindWeapon(loaded, "common/hardware/weapons/mg/m240l/m240l_ability") == 6);
  CHECK(FindWeapon(loaded, "m2") == 5);                    // a part of a title: the shortest label
  CHECK(FindWeapon(loaded, "defibrillator") == -1);       // not a weapon
  CHECK(FindWeapon(loaded, "bazooka") == -1);
  CHECK(FindWeapon(loaded, "") == -1);
}

void TheChoiceIsNamedForThePerson() {
  CHECK(WeaponChoiceLabel("") == "Kit's own");
  CHECK(WeaponChoiceLabel(kUnarmed) == "Unarmed");
  CHECK(WeaponChoiceLabel("Common/Hardware/Weapons/MG/M250/M250_Ability") == "M250");
  CHECK(IsWeaponChoice(""));
  CHECK(IsWeaponChoice(kUnarmed));
  CHECK(IsWeaponChoice("Common/Hardware/Weapons/MG/M250/M250_Ability"));
  CHECK(!IsWeaponChoice("Common/Hardware/Gadgets/Misc/Defibrillator/Ability_Defibrillator_Equipped_SP"));
}

// The city's weapons (GTA VI, 2026-12-15): the editor's own list, each a path that says its kind, its
// name in the game and the hash the game knows it by.
void TheCitysListGivesPaths() {
  const auto list = ParseWeaponList("# a comment\n"
                                    "pistol|0x5875B5DC|Klose K17\r\n"
                                    "rifle|0x77080F3E|Wortham W-14\n"
                                    "\n"
                                    "melee|0xEC26DA4A|Diving Knife\n"
                                    "pistol|0x5875b5dc|Klose K17 again\n"   // the same weapon twice: once
                                    "boat|0x00000001|Not a kind\n"
                                    "pistol|K17|No hash\n"
                                    "pistol|0x12345678|\n"
                                    "heavy|0x0000ABCD|Launcher .50\n");
  CHECK(list.size() == 4);
  CHECK(list.size() == 4 && list[0] == "Weapons/pistol/Klose K17/0x5875B5DC");
  CHECK(list.size() == 4 && list[3] == "Weapons/heavy/Launcher .50/0x0000ABCD");
  WeaponName name;
  CHECK(list.size() == 4 && ParseWeapon(list[1], &name) && name.group == WeaponGroup::AssaultRifles && name.title == "Wortham W-14" &&
        name.variant.empty());
  CHECK(list.size() == 4 && ParseWeapon(list[2], &name) && name.group == WeaponGroup::Melee);
  CHECK(list.size() == 4 && ParseWeapon(list[3], &name) && name.group == WeaponGroup::Heavy);
  CHECK(list.size() == 4 && WeaponLabel(list[0]) == "Klose K17");
  CHECK(list.size() == 4 && WeaponChoiceLabel(list[0]) == "Klose K17" && IsWeaponChoice(list[0]));
  CHECK(list.size() == 4 && WeaponsOf(list, WeaponGroup::Pistols, false).size() == 1);
  CHECK(list.size() == 4 && FindWeapon(list, "wortham") == 1 && FindWeapon(list, "diving knife") == 2);
  CHECK(ParseWeaponList("").empty());
}

void ACityWeaponIsKnownByItsHash() {
  uint32_t hash = 0;
  CHECK(CityWeapon("Weapons/pistol/Klose K17/0x5875B5DC", &hash) && hash == 0x5875B5DCu);
  CHECK(CityWeapon("Weapons/rifle/Wortham W-14/0x77080f3e", &hash) && hash == 0x77080F3Eu);
  // Neither the other game's paths nor the two choices that are no weapon.
  CHECK(!CityWeapon("Common/Hardware/Weapons/MG/M250/M250_Ability", &hash));
  CHECK(!CityWeapon("", &hash));
  CHECK(!CityWeapon(kUnarmed, &hash));
  CHECK(!CityWeapon("Weapons/pistol/Klose K17/5875B5DC", &hash));
  CHECK(!CityWeapon("Weapons/pistol/Klose K17/0x", &hash));
  CHECK(!CityWeapon("Weapons/boat/Klose K17/0x5875B5DC", &hash));
  // The other game's kinds are not the city's, and the city's not the other's.
  WeaponName name;
  CHECK(!ParseWeapon("Common/Hardware/Weapons/revolver/X/X_Ability", &name));
}

// Every kind is in the list's order once: a kind left out would never be shown.
void TheOrderHasEveryKindOnce() {
  bool seen[kWeaponGroups] = {};
  for (const WeaponGroup group : kWeaponGroupOrder) {
    const int g = static_cast<int>(group);
    CHECK(g >= 0 && g < kWeaponGroups && !seen[g]);
    if (g >= 0 && g < kWeaponGroups) seen[g] = true;
  }
  for (bool one : seen) CHECK(one);
}

void EveryGroupHasATitle() {
  for (int i = 0; i < kWeaponGroups; ++i) {
    const auto group = static_cast<WeaponGroup>(i);
    CHECK(WeaponGroupTitle(group) != nullptr && WeaponGroupTitle(group)[0] != 0);
  }
}

}  // namespace

int main() {
  APathNamesItsWeaponAndItsKind();
  WhatIsFittedIsItsVariant();
  AKnifeIsNamedWithoutItsPrefix();
  WhatIsNotAWeaponIsRefused();
  PathsAreTheSameWhateverTheirCase();
  AGroupListsItsPlainWeaponsByTitle();
  WordsFindAWeapon();
  TheChoiceIsNamedForThePerson();
  TheCitysListGivesPaths();
  ACityWeaponIsKnownByItsHash();
  TheOrderHasEveryKindOnce();
  EveryGroupHasATitle();
  return test::Finish("weapon_names_tests");
}
