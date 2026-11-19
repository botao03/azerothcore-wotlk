/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef AZEROTHCORE_RACIALSPELLS_H
#define AZEROTHCORE_RACIALSPELLS_H

#include "Define.h"

class Player;

namespace Acore::Racials
{
enum Spell : uint32
{
    WillOfTheForsaken = 7744,
    Endurance = 20550,
    Regeneration = 20555,
    BloodFuryAttack = 20572,
    Quickness = 20582,
    EngineeringSpecialization = 20593,
    Stoneform = 20594,
    ArcaneTorrentEnergy = 25046,
    ArcaneTorrentMana = 28730,
    GiftOfTheNaaruWarrior = 28880,
    BloodFuryHybrid = 33697,
    BloodFurySpell = 33702,
    ArcaneTorrentRunic = 50613,
    Shadowmeld = 58984,
    GiftOfTheNaaruPaladin = 59542,
    GiftOfTheNaaruHunter = 59543,
    GiftOfTheNaaruPriest = 59544,
    GiftOfTheNaaruDeathKnight = 59545,
    GiftOfTheNaaruShaman = 59547,
    GiftOfTheNaaruMage = 59548,
    EveryManForHimself = 59752,
    StoneformImmunity = 90000,
    ShadowmeldStealth = 90001,
    BloodFuryBonus = 90002,
    EveryManForHimselfBonus = 90003
};

inline constexpr int32 QuicknessBonus = 5;
inline constexpr int32 HealthBonusPerStack = 3;
inline constexpr int32 HealthBonusMaxStacks = 5;

[[nodiscard]] int32 GetHealthBonus(Player const& player);
void UpdateHealthBonus(Player& player);
[[nodiscard]] bool IsEngineeringDevice(uint32 itemId);
[[nodiscard]] bool IsEngineeringEnchantmentSpell(uint32 spellId);

constexpr bool IsGiftOfTheNaaru(uint32 spellId)
{
    switch (spellId)
    {
        case GiftOfTheNaaruWarrior:
        case GiftOfTheNaaruPaladin:
        case GiftOfTheNaaruHunter:
        case GiftOfTheNaaruPriest:
        case GiftOfTheNaaruDeathKnight:
        case GiftOfTheNaaruShaman:
        case GiftOfTheNaaruMage:
            return true;
        default:
            return false;
    }
}
}

#endif
