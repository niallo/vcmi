/*
 * RetailTraits.h, part of VCMI engine
 *
 * Retail Heroes III Complete static traits tables (spells, creatures, artifacts,
 * hero specialties, combat geometry constants) overlaid with VCMI LIBRARY data.
 */
#pragma once

#include "RetailTypes.h"

#include <bitset>
#include <vector>

namespace RetailAI::shadow
{

struct TSpellTraits
{
	int m_karma = 0;
	unsigned int m_flags = 0;
	int m_level = 0;
	TSpellSchool m_school = const_invalid_school;
	int m_manaCost[kNumMasteries] = {0, 0, 0, 0};
	int m_power_factor = 0;
	int m_mastery_bonus[kNumMasteries] = {0, 0, 0, 0};
	int m_townGetsItChance[TOWN_TYPE_COUNT] = {0};
	int m_AI_value[kNumMasteries] = {0, 0, 0, 0};
};

struct TCreatureTypeTraits
{
	int townType = eTownNeutral;
	int level = 0;
	unsigned int attributes = 0;
	int cost[NUM_RESOURCES] = {0};
	int baseFightValue = 0;
	int AI_value = 0;
	int growthRate = 0;
	short horde_growth_rate = 0;
	int hitPoints = 1;
	int speed = 1;
	int attackSkill = 0;
	int defenseSkill = 0;
	int damageLowBound = 1;
	int damageHighBound = 1;
	int numShots = 0;
	int m_hasSpell = 0;
	int wanderingLow = 0;
	int wanderingHigh = 0;
};

struct TArtifactTraits
{
	int m_cost = 0;
	int m_allowableSlotMask = 0;
	int m_class = 0;
	int m_comboType = -1;
	int m_targetCombo = -1;
	unsigned char m_disabled = 0;
	unsigned char m_givesSpells = 0;
};

struct TCombinationArtifact
{
	int m_artifactId = ARTIFACT_NONE;
	std::bitset<ARTIFACT_COUNT> m_components;
};

struct THeroSpecificAbility
{
	int m_type = -1;
	int m_subject = -1;
	int m_creatureAttackBonus = 0;
	int m_creatureDefenseBonus = 0;
	int m_creatureDamageBonus = 0;
	TCreatureType m_upgradeAlternateSubject = CREATURE_NONE;
	TCreatureType m_upgradeResult = CREATURE_NONE;
};

// Static constants proven in homm3-decomp
extern const int64_t g_bitNumber[64];
extern const unsigned char g_castleWallColumns[11];
extern const long g_castleWallGateTargets[5];
extern const unsigned char g_moatHexes[11];
extern const unsigned char g_innerMoatHexes[11];
extern const int g_moatDamage[TOWN_TYPE_COUNT];
extern const long g_wideDirectionRingIndex[8];
extern const long g_wideDirectionRingOrder[8];
extern const long g_hypnotizeTurns[kNumMasteries];
extern const long g_chainLightningTargets[kNumMasteries];
extern const TTerrainType g_townNativeTerrains[10];

// Runtime-initialized tables (exact retail flags + VCMI LIBRARY stats)
extern TSpellTraits g_spellTraits[kNumSpellsAndCreatureEffects];
extern const TSpellTraits (&akSpellTraits)[kNumSpellsAndCreatureEffects];

extern TCreatureTypeTraits g_creatureTraits[kNumAllCreatureTypes];
extern const TCreatureTypeTraits (&akCreatureTypeTraits)[kNumAllCreatureTypes];

extern TArtifactTraits g_artifactTraits[ARTIFACT_COUNT];
extern const TArtifactTraits (&akArtifactTraits)[ARTIFACT_COUNT];

extern TCombinationArtifact g_combinationArtifactTable[12];
extern const TCombinationArtifact * g_combinationArtifacts;

extern THeroSpecificAbility g_heroSpecificAbilitiesStorage[HERO_COUNT];
extern const THeroSpecificAbility (&g_heroSpecificAbilities)[HERO_COUNT];

// Safe accessors supporting both vanilla H3 IDs and modded VCMI IDs
const TCreatureTypeTraits & getCreatureTraits(int type);
const TSpellTraits & getSpellTraits(int spell);
const TArtifactTraits & getArtifactTraits(int artId);

// Populates retail tables from VCMI LIBRARY (idempotent, thread-safe)
void ensureTraitsInitialized();

inline unsigned char isMindSpell(int spell)
{
	if(spell < 0 || spell >= kNumSpellsAndCreatureEffects)
		return 0;
	return (akSpellTraits[spell].m_flags & 0x400) != 0;
}

inline unsigned char spellTargetsASingleArmy(int spell, int sslevel)
{
	if(spell < 0 || spell >= kNumSpellsAndCreatureEffects)
		return 1;
	unsigned int flags = akSpellTraits[spell].m_flags;
	if((flags & SPELL_TARGET_ALWAYS_SINGLE)
		|| ((flags & SPELL_TARGET_MASS_AT_EXPERT) && sslevel <= 2)
		|| ((flags & SPELL_TARGET_MASS_AT_ADVANCED) && sslevel <= 1))
		return 1;
	return 0;
}

} // namespace RetailAI::shadow
