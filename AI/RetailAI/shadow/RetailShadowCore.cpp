/*
 * RetailShadowCore.cpp, part of VCMI engine
 *
 * Ported non-AI combat/game helper methods from homm3-decomp:
 * army.cpp, armygrp.cpp, cmbtmgr.cpp, spells.cpp, hero.cpp, town.cpp, command.cpp.
 */
#include "StdInc.h"
#include "RetailShadowCore.h"

#include <cmath>

namespace RetailAI::shadow
{

#define g_combatManager (::RetailAI::shadow::ctx().combatManagerPtr)
#define g_searchArray (::RetailAI::shadow::ctx().searchArrayPtr)
#define g_game (::RetailAI::shadow::ctx().gamePtr)
#define g_config (::RetailAI::shadow::ctx().config)
#define g_goSolo (::RetailAI::shadow::ctx().goSolo)
#define g_remoteOn (::RetailAI::shadow::ctx().remoteOn)

namespace
{
const float g_archeryFactors[kNumMasteries] = {0.0f, 0.1f, 0.25f, 0.5f};
const float g_offenseFactors[kNumMasteries] = {0.0f, 0.1f, 0.2f, 0.3f};
const float g_defenseFactors[kNumMasteries] = {0.0f, 0.05f, 0.1f, 0.15f};
const float g_diplomacyFactors[kNumMasteries] = {0.0f, 0.2f, 0.4f, 0.6f};
const float g_magicResistanceFactors[kNumMasteries] = {0.0f, 0.05f, 0.1f, 0.2f};
const float g_learningFactors[kNumMasteries] = {0.0f, 0.05f, 0.1f, 0.15f};
const float g_sorceryFactors[kNumMasteries] = {0.0f, 0.05f, 0.1f, 0.15f};
const float g_intelligenceFactors[kNumMasteries] = {0.0f, 0.25f, 0.5f, 1.0f};
const float g_firstAidFactors[kNumMasteries] = {0.0f, 0.05f, 0.1f, 0.15f};
const int g_buffSpecialtyBonus[7] = {3, 3, 2, 2, 1, 1, 0};
const int g_slayerSpecialtyBonus[7] = {4, 3, 2, 1, 0, 0, 0};
const double g_artilleryFactors[kNumMasteries] = {1.0, 1.5, 1.5, 2.0};
const long g_berserkRadius[kNumMasteries] = {0, 0, 1, 2};
} // namespace

// ============================================================================
// armyGroup
// ============================================================================

unsigned char armyGroup::isMember(TCreatureType monType) const
{
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
		if(m_armies[i] == monType && m_numTroops[i] > 0)
			return 1;
	return 0;
}

long armyGroup::getAIValue() const
{
	long total = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] != CREATURE_NONE && m_numTroops[i] > 0)
			total += getCreatureTraits(m_armies[i]).AI_value * m_numTroops[i];
	}
	return total;
}

long armyGroup::getCreatureTotal(TCreatureType monType) const
{
	long total = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
		if(m_armies[i] == monType && m_numTroops[i] > 0)
			total += m_numTroops[i];
	return total;
}

int armyGroup::getNumArmies() const
{
	int count = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
		if(m_armies[i] != CREATURE_NONE && m_numTroops[i] > 0)
			++count;
	return count;
}

// ============================================================================
// hero
// ============================================================================

int hero::getMaxMana() const
{
	return static_cast<int>(getPrimarySkill(PRIMARY_SKILL_KNOWLEDGE) * 10 * getIntelligenceFactor());
}

int hero::getSpecialTerrain() const
{
	if(g_combatManager)
		return g_combatManager->m_magicTerrain;
	return MAGIC_TERRAIN_INVALID;
}

bool hero::isWieldingArtifact(int artifactId) const
{
	if(artifactId < 0 || artifactId >= ARTIFACT_COUNT)
		return false;

	for(int slot = 0; slot < kNumAllArtifactSlots; ++slot)
	{
		if(m_equipped[slot].m_artifactId == artifactId)
			return true;
	}

	int targetCombo = akArtifactTraits[artifactId].m_targetCombo;
	if(targetCombo >= 0 && targetCombo < 12)
		return isWieldingArtifact(g_combinationArtifacts[targetCombo].m_artifactId);

	return false;
}

float hero::getArcheryFactor() const
{
	float factor = g_archeryFactors[m_skillLevel[eSecSkillArchery]];
	if(m_skillLevel[eSecSkillArchery] > 0)
	{
		if(m_id >= 0 && m_id < HERO_COUNT)
		{
			const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
			if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillArchery)
				factor = (m_level * 0.05f + 1.0f) * factor;
		}
		if(isWieldingArtifact(ARTIFACT_BOW_OF_ELVEN_CHERRYWOOD))
			factor += 0.05f;
		if(isWieldingArtifact(ARTIFACT_BOWSTRING_OF_THE_UNICORNS_MANE))
			factor += 0.1f;
		if(isWieldingArtifact(ARTIFACT_ANGEL_FEATHER_ARROWS))
			factor += 0.15f;
	}
	return factor;
}

float hero::getOffenseFactor() const
{
	float factor = g_offenseFactors[m_skillLevel[eSecSkillOffense]];
	if(m_skillLevel[eSecSkillOffense] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillOffense)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	return factor;
}

float hero::getDefenseFactor() const
{
	float factor = g_defenseFactors[m_skillLevel[eSecSkillDefense]];
	if(m_skillLevel[eSecSkillDefense] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillDefense)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	if(factor > 1.0f)
		factor = 1.0f;
	return 1.0f - factor;
}

float hero::getSurrenderCostFactor() const
{
	float factor = g_diplomacyFactors[m_skillLevel[eSecSkillDiplomacy]];
	if(m_skillLevel[eSecSkillDiplomacy] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillDiplomacy)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	if(isWieldingArtifact(ARTIFACT_STATESMANS_MEDAL))
		factor += 0.1f;
	if(isWieldingArtifact(ARTIFACT_DIPLOMATS_RING))
		factor += 0.1f;
	if(isWieldingArtifact(ARTIFACT_AMBASSADORS_SASH))
		factor += 0.1f;
	if(factor > 0.9f)
		factor = 0.9f;
	return 1.0f - factor;
}

float hero::getMagicResistanceFactor() const
{
	float factor = g_magicResistanceFactors[m_skillLevel[eSecSkillMagicResistance]];
	if(m_skillLevel[eSecSkillMagicResistance] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillMagicResistance)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	if(isWieldingArtifact(ARTIFACT_GARNITURE_OF_INTERFERENCE))
		factor += 0.05f;
	if(isWieldingArtifact(ARTIFACT_SURCOAT_OF_COUNTERPOISE))
		factor += 0.1f;
	if(isWieldingArtifact(ARTIFACT_BOOTS_OF_POLARITY))
		factor += 0.15f;
	if(factor > 1.0f)
		factor = 1.0f;
	return 1.0f - factor;
}

float hero::getExperienceBonusFactor() const
{
	float factor = g_learningFactors[m_skillLevel[eSecSkillLearning]];
	if(m_skillLevel[eSecSkillLearning] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillLearning)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	return factor + 1.0f;
}

float hero::getSorceryFactor() const
{
	float factor = g_sorceryFactors[getSecondarySkill(eSecSkillSorcery)];
	if(getSecondarySkill(eSecSkillSorcery) > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillSorcery)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	return factor + 1.0f;
}

float hero::getIntelligenceFactor() const
{
	float factor = g_intelligenceFactors[m_skillLevel[eSecSkillIntelligence]];
	if(m_skillLevel[eSecSkillIntelligence] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillIntelligence)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	return factor + 1.0f;
}

float hero::getFirstAidFactor() const
{
	float factor = g_firstAidFactors[m_skillLevel[eSecSkillFirstAid]];
	if(m_skillLevel[eSecSkillFirstAid] > 0 && m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillFirstAid)
			factor = (m_level * 0.05f + 1.0f) * factor;
	}
	return factor + 1.0f;
}

int hero::getSpellDurationBonus() const
{
	int bonus = 0;
	if(isWieldingArtifact(ARTIFACT_COLLAR_OF_CONJURING))
		bonus++;
	if(isWieldingArtifact(ARTIFACT_RING_OF_CONJURING))
		bonus += 2;
	if(isWieldingArtifact(ARTIFACT_CAPE_OF_CONJURING))
		bonus += 3;
	if(isWieldingArtifact(ARTIFACT_RING_OF_THE_MAGI))
		bonus += 50;
	return bonus;
}

TSkillMastery hero::getSpellLevel(SpellID spell, int magicTerrain) const
{
	if(spell == SPELL_ARMAGEDDON && isWieldingArtifact(ARTIFACT_ARMAGEDDONS_BLADE))
		return eMasteryExpert;
	return getSpellSchoolLevel(getSpellTraits(spell).m_school, magicTerrain);
}

TSkillMastery hero::getSpellLevel(SpellID spell) const
{
	return getSpellLevel(spell, getSpecialTerrain());
}

TSkillMastery hero::getSpellSchoolLevel(TSpellSchool schoolMask, int magicTerrain) const
{
	TSpellSchool terrainSchool = const_invalid_school;
	switch(magicTerrain)
	{
	case MAGIC_TERRAIN_MAGIC_PLAINS: terrainSchool = eSchoolAll; break;
	case MAGIC_TERRAIN_LUCID_POOLS:  terrainSchool = eSchoolWater; break;
	case MAGIC_TERRAIN_FIERY_FIELDS: terrainSchool = eSchoolFire; break;
	case MAGIC_TERRAIN_ROCKLANDS:    terrainSchool = eSchoolEarth; break;
	case MAGIC_TERRAIN_MAGIC_CLOUDS: terrainSchool = eSchoolAir; break;
	default: break;
	}

	if(schoolMask & terrainSchool)
		return eMasteryExpert;

	TSkillMastery level = eMasteryNone;
	if((schoolMask & eSchoolAir) && m_skillLevel[eSecSkillSchoolOfAirMagic] > level)
		level = static_cast<TSkillMastery>(m_skillLevel[eSecSkillSchoolOfAirMagic]);
	if((schoolMask & eSchoolFire) && m_skillLevel[eSecSkillSchoolOfFireMagic] > level)
		level = static_cast<TSkillMastery>(m_skillLevel[eSecSkillSchoolOfFireMagic]);
	if((schoolMask & eSchoolEarth) && m_skillLevel[eSecSkillSchoolOfEarthMagic] > level)
		level = static_cast<TSkillMastery>(m_skillLevel[eSecSkillSchoolOfEarthMagic]);
	if((schoolMask & eSchoolWater) && m_skillLevel[eSecSkillSchoolOfWaterMagic] > level)
		level = static_cast<TSkillMastery>(m_skillLevel[eSecSkillSchoolOfWaterMagic]);
	return level;
}

TSpellSchool hero::getHighestSchool(TSpellSchool schoolMask) const
{
	int bestLevel = -1;
	TSpellSchool bestSchool = const_invalid_school;
	if((schoolMask & eSchoolAir) && m_skillLevel[eSecSkillSchoolOfAirMagic] > bestLevel)
	{
		bestLevel = m_skillLevel[eSecSkillSchoolOfAirMagic];
		bestSchool = eSchoolAir;
	}
	if((schoolMask & eSchoolFire) && m_skillLevel[eSecSkillSchoolOfFireMagic] > bestLevel)
	{
		bestLevel = m_skillLevel[eSecSkillSchoolOfFireMagic];
		bestSchool = eSchoolFire;
	}
	if((schoolMask & eSchoolEarth) && m_skillLevel[eSecSkillSchoolOfEarthMagic] > bestLevel)
	{
		bestLevel = m_skillLevel[eSecSkillSchoolOfEarthMagic];
		bestSchool = eSchoolEarth;
	}
	if((schoolMask & eSchoolWater) && m_skillLevel[eSecSkillSchoolOfWaterMagic] > bestLevel)
	{
		bestLevel = m_skillLevel[eSecSkillSchoolOfWaterMagic];
		bestSchool = eSchoolWater;
	}
	return bestSchool;
}

int hero::getManaCost(int whichSpell, const armyGroup * enemy, int magicTerrain) const
{
	if(whichSpell == SPELL_TITANS_LIGHTNING_BOLT)
		return 0;
	TSkillMastery mastery = getSpellLevel(whichSpell, magicTerrain);
	int cost = getSpellTraits(whichSpell).m_manaCost[mastery];
	if(enemy)
	{
		if(enemy->isMember(CREATURE_PEGASUS) || enemy->isMember(CREATURE_SILVER_PEGASUS))
			cost += 2;
		if(hasArmy(CREATURE_MAGE) || hasArmy(CREATURE_ARCH_MAGE))
			cost -= 2;
	}
	if(cost < 1)
		cost = 1;
	return cost;
}

long hero::modifySpellDamage(SpellID spell, int damage, const army * targetArmy) const
{
	float value = static_cast<float>(damage);
	int school = getSpellTraits(spell).m_school;
	if(((school & eSchoolAir) && isWieldingArtifact(ARTIFACT_ORB_OF_THE_FIRMAMENT))
		|| ((school & eSchoolEarth) && isWieldingArtifact(ARTIFACT_ORB_OF_SILT))
		|| ((school & eSchoolFire) && isWieldingArtifact(ARTIFACT_ORB_OF_TEMPESTUOUS_FIRE))
		|| ((school & eSchoolWater) && isWieldingArtifact(ARTIFACT_ORB_OF_DRIVING_RAIN)))
		value *= 1.5f;

	value *= getSorceryFactor();
	if(targetArmy)
		value += static_cast<float>(getHeroSpellBonus(spell, targetArmy->m_monInfo.level, static_cast<int>(value)));
	return static_cast<long>(value);
}

int hero::getHeroSpellBonus(SpellID spellId, int targetLevel, int value) const
{
	if(m_id < 0 || m_id >= HERO_COUNT)
		return 0;
	int clampedLevel = limitValue(targetLevel, 0, 6);
	const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
	if(ability.m_type == eHeroAbilitySpell && ability.m_subject == spellId)
	{
		switch(spellId)
		{
		case SPELL_BLOODLUST:
		case SPELL_PRECISION:
		case SPELL_WEAKNESS:
		case SPELL_STONE_SKIN:
		case SPELL_PRAYER:
		case SPELL_HASTE:
			return g_buffSpecialtyBonus[clampedLevel];
		case SPELL_SLAYER:
			return g_slayerSpecialtyBonus[clampedLevel];
		case SPELL_FORTUNE:
			return 3 - value;
		case SPELL_FIRE_WALL:
			return value;
		case SPELL_DISRUPTING_RAY:
			return 2;
		case SPELL_MAGIC_ARROW:
			return value >> 1;
		default:
			return static_cast<int>(std::ceil((m_level / (clampedLevel + 1)) * value * 0.03));
		}
	}
	return 0;
}

long hero::getCombatSpeedBonus() const
{
	long bonus = 0;
	if(isWieldingArtifact(ARTIFACT_NECKLACE_OF_SWIFTNESS))
		bonus++;
	if(isWieldingArtifact(ARTIFACT_RING_OF_THE_WAYFARER))
		bonus++;
	if(isWieldingArtifact(ARTIFACT_CAPE_OF_VELOCITY))
		bonus += 2;
	if(m_id >= 0 && m_id < HERO_COUNT && g_heroSpecificAbilities[m_id].m_type == eHeroAbilityKind5)
		bonus += 2;
	return bonus;
}

long hero::getHitPointBonus(int creatureType) const
{
	long bonus = 0;
	if(isWieldingArtifact(ARTIFACT_RING_OF_VITALITY))
		bonus = 1;
	if(isWieldingArtifact(ARTIFACT_RING_OF_LIFE))
		bonus++;
	if(isWieldingArtifact(ARTIFACT_VIAL_OF_LIFEBLOOD))
		bonus += 2;
	const auto & tr = getCreatureTraits(creatureType);
	if((tr.attributes & creatureAlive) && isWieldingArtifact(ARTIFACT_ELIXIR_OF_LIFE))
		bonus += tr.hitPoints / 4;
	return bonus;
}

void hero::applyCreatureStatBonuses(int creatureType, TCreatureTypeTraits * traits) const
{
	traits->attackSkill += getPrimarySkill(PRIMARY_SKILL_ATTACK);
	traits->defenseSkill += getPrimarySkill(PRIMARY_SKILL_DEFENSE);

	if(m_id >= 0 && m_id < HERO_COUNT)
	{
		const THeroSpecificAbility & ability = g_heroSpecificAbilities[m_id];
		if(isWieldingArtifact(127) && (traits->attributes & creatureDragon)) // Vial of Dragon Blood
		{
			traits->attackSkill += 5;
			traits->defenseSkill += 5;
		}
		switch(ability.m_type)
		{
		case eHeroAbilityCreature:
		case eHeroAbilityCreatureUniversal:
			if(creatureType == ability.m_subject
				|| (ability.m_subject != CREATURE_BALLISTA && g_game
					&& creatureType == g_game->upgradedCreatureType(static_cast<TCreatureType>(ability.m_subject))))
			{
				if(ability.m_type == eHeroAbilityCreature)
				{
					double scale = (m_level / (traits->level + 1)) * 0.05;
					const auto & baseTraits = getCreatureTraits(creatureType);
					traits->attackSkill = static_cast<int>(std::ceil(baseTraits.attackSkill * scale) + traits->attackSkill);
					traits->defenseSkill = static_cast<int>(std::ceil(baseTraits.defenseSkill * scale) + traits->defenseSkill);
					if(!(traits->attributes & creatureSiegeWeapon))
						traits->speed++;
				}
				else
				{
					traits->attackSkill += ability.m_creatureAttackBonus;
					traits->defenseSkill += ability.m_creatureDefenseBonus;
					traits->damageLowBound += ability.m_creatureDamageBonus;
					traits->damageHighBound += ability.m_creatureDamageBonus;
					if(m_id == g_heroXeron)
						traits->speed++;
				}
			}
			break;
		case eHeroAbilityDragons:
			if(getCreatureTraits(creatureType).attributes & creatureDragon)
			{
				traits->attackSkill += ability.m_creatureAttackBonus;
				traits->defenseSkill += ability.m_creatureDefenseBonus;
				traits->damageLowBound += ability.m_creatureDamageBonus;
				traits->damageHighBound += ability.m_creatureDamageBonus;
			}
			break;
		default:
			break;
		}
	}

	if(!(traits->attributes & creatureSiegeWeapon))
		traits->speed += static_cast<int>(getCombatSpeedBonus());
	traits->hitPoints += static_cast<int>(getHitPointBonus(creatureType));
}

float hero::getCombatValueModifier() const
{
	int attackValue = getPrimarySkill(PRIMARY_SKILL_ATTACK);
	int defenseValue = getPrimarySkill(PRIMARY_SKILL_DEFENSE);
	return static_cast<float>(std::sqrt((attackValue * 0.05 + 1.0) * (defenseValue * 0.05 + 1.0)));
}

short hero::getPrimarySkillTotal() const
{
	short total = 0;
	for(int skill = 0; skill < kNumPrimarySkills; ++skill)
		total = static_cast<short>(total + getPrimarySkill(skill));
	return total;
}

// ============================================================================
// town & game
// ============================================================================

void town::calcNumLevelArchers(int * numArchers, int * archerLevel) const
{
	*archerLevel = 10;
	int count = 4;
	for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
	{
		if(isLegalBuilding(static_cast<type_building_id>(b)) && hasBuilding(b, false))
			count++;
	}
	*numArchers = count;
}

int game::getAlignment(int creature) const
{
	if(creature < 0)
		return eTownNeutral;
	return getCreatureTraits(creature).townType;
}

TCreatureType game::upgradedCreatureType(TCreatureType base) const
{
	if(base < 0)
		return CREATURE_NONE;
	// Standard H3 even->odd upgrade pairing for town creatures 0..111
	if(base <= 111 && (base % 2 == 0))
		return static_cast<TCreatureType>(base + 1);
	switch(base)
	{
	case CREATURE_AIR_ELEMENTAL:     return CREATURE_STORM_ELEMENTAL;
	case CREATURE_EARTH_ELEMENTAL:   return CREATURE_MAGMA_ELEMENTAL;
	case CREATURE_FIRE_ELEMENTAL:    return CREATURE_ENERGY_ELEMENTAL;
	case CREATURE_WATER_ELEMENTAL:   return CREATURE_ICE_ELEMENTAL;
	case CREATURE_PIXIE:             return CREATURE_SPRITE;
	case CREATURE_PSYCHIC_ELEMENTAL: return CREATURE_MAGIC_ELEMENTAL;
	case CREATURE_FIREBIRD:          return CREATURE_PHOENIX;
	default:                         return CREATURE_NONE;
	}
}

// ============================================================================
// hexcell
// ============================================================================

army * hexcell::getArmy() const
{
	if(m_armySide < 0 || m_armySlot < 0 || !g_combatManager)
		return nullptr;
	return &g_combatManager->m_armies[m_armySide][m_armySlot];
}

army * hexcell::getDeadArmy(int i) const
{
	if(i < 0 || i >= m_bodiesInHex || !g_combatManager)
		return nullptr;
	int side = m_deadArmySide[i];
	int slot = m_deadArmySlot[i];
	if(side < 0 || slot < 0)
		return nullptr;
	return &g_combatManager->m_armies[side][slot];
}

// ============================================================================
// army
// ============================================================================

void army::initClean()
{
	groupToAttack = -1;
	indexToAttack = -1;
	targetCellIndex = -1;
	m_mirrorDestIndex = -1;
	m_creatureType = CREATURE_NONE;
	m_gridIndex = -1;
	m_facing = FACING_ATTACKER;
	m_numTroops = 0;
	m_numTroopsBattleResurrected = 0;
	m_topCreatureDamage = 0;
	m_origNumTroops = 0;
	m_baseSpeed = 0;
	m_origHitPoints = 1;
	m_luckStatus = 0;
	m_monInfo = TCreatureTypeTraits();
	m_allUnitsKilled = 0;
	group = 0;
	index = 0;
	m_imageHeight = 0;
	m_expectedMoveOrder = 0;
	m_numSpellInfluences = 0;
	std::memset(m_spellInfluence, 0, sizeof(m_spellInfluence));
	std::memset(m_spellLevel, 0, sizeof(m_spellLevel));
	m_spellInfluenceQueue.clear();
	m_retaliationCount = 1;
	m_blessAmount = 0;
	m_curseAmount = 0;
	m_antiMagicSpellLevel = 0;
	m_bloodlustAmount = 0;
	m_precisionAmount = 0;
	m_weaknessPenalty = 0;
	m_toughskinBonus = 0;
	m_prayerBonus = 0;
	m_slayerLevel = 0;
	m_frenzyFactor = 0.0f;
	m_blindFactor = 0.5f;
	m_fireShieldStrength = 0.0f;
	m_poisonPenalty = 1.0f;
	m_protectionFromAirFactor = 1.0f;
	m_protectionFromFireFactor = 1.0f;
	m_protectionFromWaterFactor = 1.0f;
	m_protectionFromEarthFactor = 1.0f;
	m_shieldFactor = 1.0f;
	m_airShieldFactor = 1.0f;
	m_residualBlindness = 0;
	m_residualParalyze = 0;
	m_forgetfulnessLevel = 0;
	m_slowFactor = 1.0f;
	m_tailwindBonus = 0;
	m_diseaseDefensePenalty = 0;
	m_diseaseAttackPenalty = 0;
	m_onNativeTerrain = 0;
	m_faerieDragonSpell = SPELL_MAGIC_ARROW;
	m_backlashChance = 0;
	m_morale = 0;
	m_luck = 0;
	m_boundArmies.clear();
	m_binders.clear();
	m_auraClients.clear();
	m_auraSources.clear();
	vcmiUnitId = -1;
	AI_expected_damage = 0;
	clearAIValues();
}

void army::initialize(TCreatureType type, int amount, int ownerSide, int slotIndex, const hero * ownerHero)
{
	initClean();
	m_creatureType = type;
	m_numTroops = amount;
	m_origNumTroops = amount;
	group = ownerSide;
	index = slotIndex;
	m_facing = ownerSide == 0 ? FACING_ATTACKER : FACING_DEFENDER;
	m_monInfo = getCreatureTraits(type);
	if(ownerHero)
		ownerHero->applyCreatureStatBonuses(type, &m_monInfo);
	if(g_combatManager && g_game)
	{
		int align = g_game->getAlignment(type);
		if(town::getNativeTerrain(align) == g_combatManager->m_terrainType)
		{
			m_onNativeTerrain = 1;
			m_monInfo.attackSkill++;
			m_monInfo.defenseSkill++;
			m_monInfo.speed++;
		}
	}
	m_baseSpeed = m_monInfo.speed;
	m_origHitPoints = m_monInfo.hitPoints;
}

long army::getClockwise(long dir) const
{
	if(is(creatureDoubleWide))
	{
		long idx = g_wideDirectionRingIndex[dir & 7];
		return g_wideDirectionRingOrder[(idx + 1) & 7];
	}
	return (dir + 1) % COMBAT_DIRECTION_COUNT;
}

long army::getCounterClockwise(long dir) const
{
	if(is(creatureDoubleWide))
	{
		long idx = g_wideDirectionRingIndex[dir & 7];
		return g_wideDirectionRingOrder[(idx + 7) & 7];
	}
	return (dir + 5) % COMBAT_DIRECTION_COUNT;
}

long army::getAdjustedAttack(const army * enemy, bool rangedAttack) const
{
	long attack = m_monInfo.attackSkill;
	if(rangedAttack)
	{
		if(m_spellInfluence[SPELL_PRECISION])
			attack += m_precisionAmount;
	}
	else
	{
		if(m_spellInfluence[SPELL_BLOODLUST])
			attack += m_bloodlustAmount;
	}
	if(m_spellInfluence[SPELL_SLAYER] && enemy)
	{
		if((enemy->is(creatureKing1) && m_slayerLevel >= 0)
			|| (enemy->is(creatureKing2) && m_slayerLevel >= 2)
			|| (enemy->is(creatureKing3) && m_slayerLevel >= 3))
		{
			attack += 8;
			if(hero * castingHero = getController())
				attack += castingHero->getHeroSpellBonus(SPELL_SLAYER, m_monInfo.level, 8);
		}
	}
	if(m_spellInfluence[SPELL_FRENZY])
		return static_cast<long>(getAdjustedDefense(enemy, false) * m_frenzyFactor + attack);
	return attack;
}

long army::getAttackModifier(const army * enemy, bool rangedAttack) const
{
	return getAdjustedAttack(enemy, rangedAttack) - getCreatureTraits(m_creatureType).attackSkill;
}

long army::getAdjustedDefense(const army * enemy, bool frenzyIncluded) const
{
	if(frenzyIncluded && m_spellInfluence[SPELL_FRENZY])
		return 0;
	long defense = m_monInfo.defenseSkill;
	if(enemy)
	{
		if(enemy->m_creatureType == CREATURE_BEHEMOTH)
			defense = static_cast<long>(defense - defense * 0.4f);
		else if(enemy->m_creatureType == CREATURE_ANCIENT_BEHEMOTH)
			defense = static_cast<long>(defense - defense * 0.8f);
	}
	if(g_combatManager && g_combatManager->m_moatOn)
	{
		int secondHex = is(creatureDoubleWide) ? m_gridIndex + offsetToFront(-1) : -1;
		if(g_combatManager->isInMoat(m_gridIndex, nullptr) || g_combatManager->isInMoat(secondHex, nullptr))
			defense -= 3;
	}
	return defense;
}

long army::getDefenseModifier() const
{
	return getAdjustedDefense(nullptr, true) - getCreatureTraits(m_creatureType).defenseSkill;
}

hero * army::getController() const
{
	return g_combatManager ? g_combatManager->m_heroes[getControllingSide()] : nullptr;
}

hero * army::getOwner() const
{
	return g_combatManager ? g_combatManager->m_heroes[getOwningSide()] : nullptr;
}

unsigned char isNaturalEnemy(TCreatureType attacker, TCreatureType defender)
{
	switch(attacker)
	{
	case CREATURE_ANGEL:
	case CREATURE_ARCHANGEL:
		return defender == CREATURE_DEVIL || defender == CREATURE_ARCH_DEVIL;
	case CREATURE_DEVIL:
	case CREATURE_ARCH_DEVIL:
		return defender == CREATURE_ANGEL || defender == CREATURE_ARCHANGEL;
	case CREATURE_EFREETI:
	case CREATURE_EFREET_SULTAN:
		return defender == CREATURE_GENIE || defender == CREATURE_MASTER_GENIE;
	case CREATURE_GENIE:
	case CREATURE_MASTER_GENIE:
		return defender == CREATURE_EFREETI || defender == CREATURE_EFREET_SULTAN;
	case CREATURE_BLACK_DRAGON:
		return defender == CREATURE_TITAN;
	case CREATURE_TITAN:
		return defender == CREATURE_BLACK_DRAGON;
	default:
		return 0;
	}
}

double army::getAverageDamage() const
{
	if(m_spellInfluence[SPELL_BLESS])
		return m_blessAmount + m_monInfo.damageHighBound;
	if(m_spellInfluence[SPELL_CURSE])
		return cppMax(m_monInfo.damageLowBound - m_curseAmount, 1);
	return (m_monInfo.damageHighBound + m_monInfo.damageLowBound) / 2.0;
}

long army::getAverageDamage(const army & enemy, bool rangedAttack, long amount, bool limitDamage, long distance) const
{
	double average = getAverageDamage();
	long damage = adjustDamage(const_cast<army *>(&enemy), static_cast<long>(amount * average), rangedAttack, true, distance, nullptr);
	long totalLife = enemy.getTotalHitPoints(false);
	if(damage < 1)
		damage = 1;
	if(rangedAttack && is(creatureTwoAttacks))
		damage += damage;
	if(limitDamage && damage > totalLife)
		damage = totalLife;
	return damage;
}

bool army::isEnemy(const army * arg) const
{
	if(!arg || this == arg)
		return false;
	if(!m_spellInfluence[SPELL_BERSERK] && !arg->m_spellInfluence[SPELL_BERSERK])
		return getControllingSide() != arg->getOwningSide();
	return true;
}

bool army::canShoot(const army * excluded) const
{
	if(m_creatureType == CREATURE_BALLISTA || m_creatureType == CREATURE_ARROW_TOWER)
		return true;
	if(!is(creatureShootingArmy) || m_monInfo.numShots <= 0)
		return false;
	hero * controller = getController();
	return ((controller && controller->isWieldingArtifact(ARTIFACT_BOW_OF_THE_SHARPSHOOTER))
		|| !enemyIsAdjacent(excluded))
		&& (m_spellInfluence[SPELL_FORGETFULNESS] == 0 || m_forgetfulnessLevel < 2);
}

bool army::enemyIsAdjacent(const army * excluded) const
{
	if(g_combatManager->enemyIsAdjacent(this, m_gridIndex, excluded))
		return true;
	if(is(creatureDoubleWide))
		return g_combatManager->enemyIsAdjacent(this, getSecondGridIndex(), excluded);
	return false;
}

double army::getUnitCombatValue(long lowestAttack, long lowestDefense, bool ranged, const army * /*excluded*/) const
{
	long attackDiff = getAttackModifier(nullptr, ranged) - lowestAttack;
	long defenseDiff = getDefenseModifier() - lowestDefense;
	double defense = computeDefenderDamageReduction(ranged);
	defense = (defenseDiff * 0.05 + 1.0) * defense;
	if(ranged && !canShoot(nullptr))
		ranged = false;
	double attack = attackDiff * 0.05 + 1.0;
	if(!ranged && is(creatureShootingArmy))
		attack *= 0.5;
	if(m_creatureType == CREATURE_BALLISTA)
	{
		if(hero * ctrl = getController())
		{
			if(ctrl->getSecondarySkill(eSecSkillBattlefieldBallistics) > 1)
				attack += attack;
			attack *= g_artilleryFactors[ctrl->getSecondarySkill(eSecSkillBattlefieldBallistics)];
		}
	}
	if(m_spellInfluence[SPELL_BLESS] || m_spellInfluence[SPELL_CURSE])
	{
		long damageRange = m_monInfo.damageLowBound + m_monInfo.damageHighBound;
		if(damageRange > 0)
		{
			double baseAverage = damageRange / 2.0;
			attack = (getAverageDamage() / baseAverage) * attack;
		}
	}
	if(ranged && is(creatureTwoAttacks))
		attack += attack;
	if(attack < 0.0) attack = 0.0;
	if(defense < 0.0) defense = 0.0;
	double result = std::sqrt(attack * defense) * getCreatureTraits(m_creatureType).baseFightValue;
	if(is(creatureSiegeWeapon | creatureSummoned))
	{
		long total = getTotalHitPoints(false);
		long sum = 0;
		army * stack = g_combatManager->m_armies[group];
		for(long i = 0; i < g_combatManager->m_numArmies[group]; i++, stack++)
		{
			if(!stack->is(creatureSiegeWeapon | creatureImmobilized | creatureSummoned))
				sum += stack->getTotalHitPoints(false);
		}
		if(total == 0)
			result = 0.1;
		else
			result = sum * result / (total + sum);
	}
	return result;
}

long army::getTotalCombatValue(long lowestAttack, long lowestDefense) const
{
	if(m_numTroops <= 0)
		return 0;
	bool ranged = canShoot(nullptr);
	double value = getUnitCombatValue(lowestAttack, lowestDefense, ranged, nullptr);
	if(is(creatureClone))
		return static_cast<long>(m_numTroops * value / 5.0);
	int hp = m_monInfo.hitPoints > 0 ? m_monInfo.hitPoints : 1;
	return static_cast<long>(getTotalHitPoints(false) * value / hp);
}

long army::getLossCombatValue(long lowestAttack, long lowestDefense, bool ranged, long damage, bool killsOnly) const
{
	double value = getUnitCombatValue(lowestAttack, lowestDefense, ranged, nullptr);
	if(is(creatureClone))
		return static_cast<long>(m_numTroops * value / 5.0);
	if(killsOnly)
		value = 1000.0;
	int hp = m_monInfo.hitPoints > 0 ? m_monInfo.hitPoints : 1;
	long lost = 0;
	if(damage % hp + m_topCreatureDamage >= hp)
		lost = m_topCreatureDamage;
	return static_cast<long>((lost + damage) * value / hp);
}

long army::getTotalHitPoints(bool simulated) const
{
	long total;
	if(is(creatureClone))
		total = 1;
	else
		total = m_monInfo.hitPoints * m_numTroops - m_topCreatureDamage;
	if(simulated)
		total = retailMax(total - static_cast<long>(AI_expected_damage), 0L);
	return total;
}

void army::setAIExpectedDamage(long arg)
{
	AI_expected_damage = static_cast<int>(retailMin(arg, getTotalHitPoints(false)));
}

float army::getFireShieldStrength() const
{
	if(m_spellInfluence[SPELL_FIRE_SHIELD])
		return m_fireShieldStrength;
	if(m_creatureType == CREATURE_EFREET_SULTAN)
		return 0.2f;
	return 0.0f;
}

int army::computeAttackerBonus(int baseDamage, bool isShooting, army * defender, bool /*announce*/, long distance) const
{
	int bonus = 0;
	if((m_creatureType == CREATURE_CAVALIER || m_creatureType == CREATURE_CHAMPION)
		&& defender && defender->m_creatureType != CREATURE_PIKEMAN && defender->m_creatureType != CREATURE_HALBERDIER)
	{
		bonus = static_cast<int>(static_cast<double>(baseDamage) * distance * 0.05);
	}
	if(m_luckStatus > 0)
		bonus += baseDamage;

	long attack = getAdjustedAttack(defender, isShooting);
	long defense = defender ? defender->getAdjustedDefense(this, true) : 0;
	if(attack >= defense)
	{
		double factor = (attack - defense) * 0.05;
		if(factor > 3.0)
			factor = 3.0;
		bonus = static_cast<int>(baseDamage * factor + bonus);
	}

	if(defender != nullptr)
	{
		switch(m_creatureType)
		{
		case CREATURE_EARTH_ELEMENTAL:
		case CREATURE_MAGMA_ELEMENTAL:
			if(defender->m_creatureType == CREATURE_AIR_ELEMENTAL || defender->m_creatureType == CREATURE_STORM_ELEMENTAL)
				bonus += baseDamage;
			break;
		case CREATURE_AIR_ELEMENTAL:
		case CREATURE_STORM_ELEMENTAL:
			if(defender->m_creatureType == CREATURE_EARTH_ELEMENTAL || defender->m_creatureType == CREATURE_MAGMA_ELEMENTAL)
				bonus += baseDamage;
			break;
		case CREATURE_WATER_ELEMENTAL:
		case CREATURE_ICE_ELEMENTAL:
			if(defender->m_creatureType == CREATURE_FIRE_ELEMENTAL || defender->m_creatureType == CREATURE_ENERGY_ELEMENTAL)
				bonus += baseDamage;
			break;
		case CREATURE_FIRE_ELEMENTAL:
		case CREATURE_ENERGY_ELEMENTAL:
			if(defender->m_creatureType == CREATURE_WATER_ELEMENTAL || defender->m_creatureType == CREATURE_ICE_ELEMENTAL)
				bonus += baseDamage;
			break;
		default:
			break;
		}
		if(isNaturalEnemy(m_creatureType, defender->m_creatureType))
			bonus += baseDamage / 2;
	}

	int total = bonus;
	if(hero * controller = getController())
	{
		if(isShooting)
			total = static_cast<int>(controller->getArcheryFactor() * static_cast<float>(baseDamage) + static_cast<float>(bonus));
		else
			total = static_cast<int>(controller->getOffenseFactor() * static_cast<float>(baseDamage) + static_cast<float>(bonus));
		if(m_spellInfluence[SPELL_BLESS])
			total += controller->getHeroSpellBonus(SPELL_BLESS, m_monInfo.level, baseDamage);
	}
	return total;
}

int army::computeAttackerDamageBonuses(int baseDamage, bool isShooting, army * defender, bool /*simulateOnly*/, long distance) const
{
	return computeAttackerBonus(baseDamage, isShooting, defender, false, distance);
}

double army::computeAttackerDamageReduction(const army * defender, bool isShooting) const
{
	double reduction = 1.0;
	long attack = getAdjustedAttack(defender, isShooting);
	long defense = defender ? defender->getAdjustedDefense(this, true) : 0;
	if(defense > attack)
	{
		double factor = 1.0 - (defense - attack) * 0.025;
		if(factor < 0.3)
			factor = 0.3;
		reduction = factor;
	}
	if(defender)
	{
		if(m_creatureType == CREATURE_PSYCHIC_ELEMENTAL && defender->is(creatureImmuneToMindSpells))
			reduction *= 0.5;
		if(m_creatureType == CREATURE_MAGIC_ELEMENTAL
			&& (defender->m_creatureType == CREATURE_MAGIC_ELEMENTAL || defender->m_creatureType == CREATURE_BLACK_DRAGON))
			reduction *= 0.5;
	}
	if(isShooting && defender)
	{
		int hex = is(creatureDoubleWide) ? getSecondGridIndex() : m_gridIndex;
		if(g_combatManager->shotIsThroughWall(this, hex, defender->m_gridIndex))
			reduction *= 0.5;
		if(g_combatManager->shotIsNotOptimal(this, defender))
			reduction *= 0.5;
	}
	if(is(creatureShootingArmy) && !isShooting && !is(creatureNoMeleePenalty))
		reduction *= 0.5;
	if(m_residualBlindness && m_residualParalyze)
	{
		double penalty = retailMin(static_cast<double>(m_blindFactor), akSpellTraits[SPELL_BLIND].m_mastery_bonus[2] / 100.0);
		reduction *= penalty;
	}
	else if(m_residualBlindness)
		reduction *= m_blindFactor;
	else if(m_residualParalyze)
		reduction *= akSpellTraits[SPELL_BLIND].m_mastery_bonus[2] / 100.0;
	return reduction;
}

double army::computeDefenderDamageReduction(bool isShooting) const
{
	double reduction = getDefenseDamageModifier(isShooting);
	if(isShooting)
	{
		if(m_spellInfluence[SPELL_AIR_SHIELD])
			reduction *= m_airShieldFactor;
	}
	else
	{
		if(m_spellInfluence[SPELL_SHIELD])
			reduction *= m_shieldFactor;
	}
	if(m_spellInfluence[SPELL_STONE])
		reduction *= 0.5;
	if(hero * castingHero = getController())
		reduction *= castingHero->getDefenseFactor();
	return reduction;
}

long army::getEstimatedDamage(const army * target, long amount, bool ranged, long distance) const
{
	if(!target)
		return 0;
	long damage = amount + computeAttackerBonus(static_cast<int>(amount), ranged, const_cast<army *>(target), false, distance);
	damage += target->computeDefenderDamageBonuses(static_cast<int>(amount));
	damage = static_cast<long>(computeAttackerDamageReduction(target, ranged) * damage);
	damage = static_cast<long>(damage * target->computeDefenderDamageReduction(ranged));
	if(damage <= 0)
		damage = 1;
	return damage;
}

long army::adjustDamage(army * enemy, long baseDamage, bool isShot, bool simulated, long distance, long * fireDamage) const
{
	if(fireDamage)
		*fireDamage = 0;
	if(!enemy)
		return 0;
	int totalDamage = static_cast<int>(baseDamage)
		+ computeAttackerDamageBonuses(static_cast<int>(baseDamage), isShot, enemy, simulated, distance)
		+ enemy->computeDefenderDamageBonuses(static_cast<int>(baseDamage));
	if(fireDamage)
		*fireDamage = g_combatManager->computeFireShieldDamage(totalDamage, this, enemy, enemy->getTotalHitPoints(false));
	totalDamage = static_cast<int>(totalDamage * computeAttackerDamageReduction(enemy, isShot));
	totalDamage = static_cast<int>(totalDamage * enemy->computeDefenderDamageReduction(isShot));
	if(totalDamage <= 0)
		totalDamage = 1;
	return totalDamage;
}

void army::adjustHitpoints()
{
	if(m_spellInfluence[SPELL_AGE])
		m_monInfo.hitPoints = static_cast<int>(m_origHitPoints * m_poisonPenalty * 0.5f + 0.95f);
	else
		m_monInfo.hitPoints = static_cast<int>(m_origHitPoints * m_poisonPenalty + 0.95f);
	if(m_monInfo.hitPoints < 1)
		m_monInfo.hitPoints = 1;
	m_topCreatureDamage = retailMin(m_topCreatureDamage, m_monInfo.hitPoints - 1);
}

void army::cancelIndividualSpell(int spell)
{
	if(spell < 0 || spell >= kNumSpellsAndCreatureEffects)
		return;
	if(m_spellInfluence[spell] <= 0 || spell == SPELL_DISRUPTING_RAY)
		return;
	m_numSpellInfluences--;
	m_spellInfluence[spell] = 0;
	switch(spell)
	{
	case SPELL_BIND:
		m_binders.clear();
		break;
	case SPELL_HYPNOTIZE:
		// Safe on temporary stack copies (do not mutate live stacks' aura pointer lists)
		break;
	case SPELL_STONE_SKIN:
		m_monInfo.defenseSkill -= m_toughskinBonus;
		break;
	case SPELL_WEAKNESS:
		m_monInfo.attackSkill += m_weaknessPenalty;
		break;
	case SPELL_PRAYER:
		m_monInfo.attackSkill -= m_prayerBonus;
		m_monInfo.defenseSkill -= m_prayerBonus;
		if(!is(creatureSiegeWeapon))
			m_monInfo.speed -= m_prayerBonus;
		break;
	case SPELL_HASTE:
		if(!is(creatureSiegeWeapon))
			m_monInfo.speed -= m_tailwindBonus;
		break;
	case SPELL_AGE:
		adjustHitpoints();
		break;
	case SPELL_DISEASE:
		m_monInfo.attackSkill += m_diseaseAttackPenalty;
		m_monInfo.defenseSkill += m_diseaseDefensePenalty;
		break;
	default:
		break;
	}
	auto si = std::find(m_spellInfluenceQueue.begin(), m_spellInfluenceQueue.end(), spell);
	if(si != m_spellInfluenceQueue.end())
		m_spellInfluenceQueue.erase(si);
}

void army::getBerserkTargets(std::vector<army *> & armies) const
{
	long closest = 0;
	unsigned char canShootTarget;
	if(canShoot(nullptr))
	{
		canShootTarget = 1;
	}
	else
	{
		canShootTarget = 0;
		g_searchArray->seedCombatPosition(this, -1, 127, false, -1);
	}
	for(int side = 0; side < 2; side++)
	{
		army * target = g_combatManager->m_armies[side];
		long count = g_combatManager->m_numArmies[side];
		for(; count-- > 0; target++)
		{
			if(target->is(creatureImmobilized) || target == this || target->m_creatureType == CREATURE_ARROW_TOWER)
				continue;
			long value;
			if(canShootTarget)
			{
				value = combatManager::getDistance(m_gridIndex, target->m_gridIndex);
			}
			else
			{
				if(!combatManager::validHex(target->m_gridIndex) || !g_combatManager->m_cells[target->m_gridIndex].m_validMove)
					continue;
				value = g_searchArray->getHex(target->m_gridIndex)->m_cost;
			}
			if(!armies.empty() && value > closest)
				continue;
			if(value < closest)
				armies.clear();
			armies.push_back(target);
			closest = value;
		}
	}
}

void army::goBerserk()
{
	std::vector<army *> berserkTargets;
	getBerserkTargets(berserkTargets);
	int count = static_cast<int>(berserkTargets.size());
	if(count == 0)
	{
		g_combatManager->m_nextAction = AI_ORDER_NONE;
		return;
	}
	army * target = berserkTargets[static_cast<size_t>(random(0, count - 1))];
	if(canShoot(nullptr))
	{
		g_combatManager->m_nextAction = AI_ORDER_SHOOT;
		g_combatManager->m_nextActionGridIndex = target->m_gridIndex;
		if(target->getOwningSide() == getOwningSide())
			g_combatManager->m_playDoh[getOwningSide()] = 1;
		return;
	}
	g_combatManager->berserkAttack(this, target);
}

long army::getAttackDirection(long ourHex, const army * enemy, long enemyHex) const
{
	long secondHex = enemyHex;
	if(enemy->is(creatureDoubleWide))
		secondHex = enemyHex + enemy->offsetToFront(-1);
	for(long direction = 0; direction <= COMBAT_DIRECTION_WIDE_LOWER; direction++)
	{
		if(direction < COMBAT_DIRECTION_COUNT || is(creatureDoubleWide))
		{
			long hex = getAdjacentHex(ourHex, direction);
			if(hex == enemyHex || hex == secondHex)
				return direction;
		}
	}
	return -1;
}

long army::getAttackDirection(long ourHex, const army * enemy) const
{
	long best = -1;
	for(long direction = 0; direction <= COMBAT_DIRECTION_WIDE_LOWER; ++direction)
	{
		if(direction < COMBAT_DIRECTION_COUNT || is(creatureDoubleWide))
		{
			long hex = getAdjacentHex(ourHex, direction);
			if(combatManager::validHex(hex) && enemy == g_combatManager->m_cells[hex].getArmy())
			{
				if(!needToTurn(static_cast<int>(direction)))
					return direction;
				if(best == -1)
					best = direction;
			}
		}
	}
	return best;
}

int army::midY() const
{
	return g_combatManager->m_cells[m_gridIndex].m_refY - m_imageHeight / 2;
}

int army::midX() const
{
	int x = g_combatManager->m_cells[m_gridIndex].m_refX;
	if(is(creatureDoubleWide))
		x += m_facing ? 22 : -22;
	return x;
}

int army::getSecondGridIndex() const
{
	if(!is(creatureDoubleWide))
		return m_gridIndex;
	return m_gridIndex + offsetToFront(-1);
}

bool army::isAdjacent(int hex) const
{
	if(g_combatManager->isAdjacent(m_gridIndex, hex))
		return true;
	if(is(creatureDoubleWide))
		return g_combatManager->isAdjacent(getSecondGridIndex(), hex);
	return false;
}

bool army::isAdjacent(const army & otherArmy) const
{
	if(isAdjacent(otherArmy.m_gridIndex))
		return true;
	if(otherArmy.is(creatureDoubleWide))
		return isAdjacent(otherArmy.getSecondGridIndex());
	return false;
}

int army::canFit(int destIndex, int allowShifting, int * newDestIndex) const
{
	if(newDestIndex)
		*newDestIndex = destIndex;

	if(!combatManager::validHex(destIndex) || combatManager::inInvisibleColumn(destIndex))
		return 0;

	const hexcell * cell = &g_combatManager->m_cells[destIndex];
	if(g_combatManager->hexIsBlocked(destIndex))
		return 0;
	if(cell->hasArmy() && (cell->m_armySide != group || cell->m_armySlot != index))
		return 0;

	if(!is(creatureDoubleWide))
		return 1;

	int otherIndex = getAdjacentCellIndex(destIndex, m_facing ? 1 : 4);
	if(!combatManager::validHex(otherIndex) || combatManager::inInvisibleColumn(otherIndex))
		return 0;
	const hexcell * otherCell = &g_combatManager->m_cells[otherIndex];
	if(!g_combatManager->hexIsBlocked(otherIndex))
	{
		if(!otherCell->hasArmy() || (otherCell->m_armySide == group && otherCell->m_armySlot == index))
			return 1;
	}

	if(allowShifting)
	{
		int shiftedIndex = getAdjacentCellIndex(destIndex, m_facing ? 4 : 1);
		if(!combatManager::validHex(shiftedIndex) || combatManager::inInvisibleColumn(shiftedIndex))
			return 0;
		const hexcell * shiftedCell = &g_combatManager->m_cells[shiftedIndex];
		if(g_combatManager->hexIsBlocked(shiftedIndex))
			return 0;
		if(shiftedCell->hasArmy()
			&& (shiftedCell->m_armySide != g_combatManager->m_actingSide || shiftedCell->m_armySlot != g_combatManager->m_actingSlot))
			return 0;
		if(newDestIndex)
			*newDestIndex = shiftedIndex;
		return 1;
	}
	return 0;
}

long army::getResurrectionSize(const army * target) const
{
	int hp = target->m_monInfo.hitPoints > 0 ? target->m_monInfo.hitPoints : 1;
	if(m_creatureType == CREATURE_ARCHANGEL)
	{
		int missing = target->m_origNumTroops - target->m_numTroops;
		int raised = m_numTroops * 100 / hp;
		return retailMin(raised, missing);
	}
	int demonHp = getCreatureTraits(CREATURE_DEMON).hitPoints;
	if(demonHp < 1) demonHp = 35;
	int totalLife = hp * target->m_origNumTroops;
	int raised = retailMin(totalLife, m_numTroops * 50) / demonHp;
	return retailMin(raised, target->m_origNumTroops);
}

bool army::canCastResurrect(long hex) const
{
	if(!canCastResurrect())
		return false;
	long side = getControllingSide();
	if(!g_combatManager->canCastSpells(side, 0))
		return false;
	army * target = (m_creatureType == CREATURE_PIT_LORD)
		? g_combatManager->findDemonicResurrectionTarget(static_cast<int>(side), static_cast<int>(hex))
		: g_combatManager->findResurrectionTarget(static_cast<int>(side), static_cast<int>(hex), 1);
	if(!target)
		return false;
	return getResurrectionSize(target) > 0;
}

bool army::canCastSpell(long hex) const
{
	if(m_monInfo.m_hasSpell == 0)
		return false;
	if(!g_combatManager->canCastSpells(getControllingSide(), 0))
		return false;
	if(!combatManager::validHex(static_cast<int>(hex)))
		return false;
	army * target = g_combatManager->m_cells[hex].getArmy();
	switch(m_creatureType)
	{
	case CREATURE_ARCHANGEL:
	case CREATURE_PIT_LORD:
		return canCastResurrect(hex);
	case CREATURE_MASTER_GENIE:
		return target && getValidCaliphSpells(target) > 0;
	case CREATURE_FAERIE_DRAGON:
		return target != nullptr && g_combatManager->validSpellTargetArmy(m_faerieDragonSpell, getControllingSide(), target, true, 1);
	case CREATURE_STORM_ELEMENTAL:
		return target != nullptr && g_combatManager->validSpellTargetArmy(SPELL_PROTECTION_FROM_AIR, getControllingSide(), target, true, 1);
	case CREATURE_ICE_ELEMENTAL:
		return target != nullptr && g_combatManager->validSpellTargetArmy(SPELL_PROTECTION_FROM_WATER, getControllingSide(), target, true, 1);
	case CREATURE_ENERGY_ELEMENTAL:
		return target != nullptr && g_combatManager->validSpellTargetArmy(SPELL_PROTECTION_FROM_FIRE, getControllingSide(), target, true, 1);
	case CREATURE_MAGMA_ELEMENTAL:
		return target != nullptr && g_combatManager->validSpellTargetArmy(SPELL_PROTECTION_FROM_EARTH, getControllingSide(), target, true, 1);
	case CREATURE_OGRE_MAGE:
		return target != nullptr && g_combatManager->validSpellTargetArmy(SPELL_BLOODLUST, getControllingSide(), target, true, 1);
	default:
		return false;
	}
}

static bool groupHasMelee(long group)
{
	long i = g_combatManager->m_numArmies[group];
	while(i-- > 0)
	{
		army * enemy = &g_combatManager->m_armies[group][i];
		if(!enemy->cannotAttack() && !enemy->canShoot(nullptr))
			return true;
	}
	return false;
}

static bool groupHasShooters(long group)
{
	long i = g_combatManager->m_numArmies[group];
	while(i-- > 0)
	{
		army * enemy = &g_combatManager->m_armies[group][i];
		if(!enemy->cannotAttack() && enemy->canShoot(nullptr))
			return true;
	}
	return false;
}

static bool groupHasDragons(long group)
{
	long i = g_combatManager->m_numArmies[group];
	while(i-- > 0)
	{
		army * enemy = &g_combatManager->m_armies[group][i];
		if(enemy->is(creatureKing1))
			return true;
	}
	return false;
}

bool isCreatureSpellUsefulOnTarget(int spell, const army * target)
{
	if(target->getSpellTime(spell))
		return false;
	long side = g_combatManager->m_currentSide;
	if(!g_combatManager->validSpellTargetArmy(spell, static_cast<int>(side), target, true, 1))
		return false;
	switch(spell)
	{
	case SPELL_PROTECTION_FROM_AIR:
	case SPELL_PROTECTION_FROM_FIRE:
	case SPELL_PROTECTION_FROM_WATER:
	case SPELL_PROTECTION_FROM_EARTH:
	case SPELL_ANTI_MAGIC:
	case SPELL_MAGIC_MIRROR:
	{
		hero * enemyHero = g_combatManager->m_heroes[1 - side];
		return enemyHero && enemyHero->isWieldingArtifact(ARTIFACT_SPELLBOOK);
	}
	case SPELL_CURE:
		return target->m_topCreatureDamage > 0;
	case SPELL_PRAYER:
		return !target->is(creatureDone);
	case SPELL_SLAYER:
		return groupHasDragons(1 - side);
	case SPELL_SHIELD:
	case SPELL_FIRE_SHIELD:
		return groupHasMelee(1 - side);
	case SPELL_AIR_SHIELD:
		return groupHasShooters(1 - side);
	case SPELL_PRECISION:
		return target->canShoot(nullptr);
	case SPELL_BLOODLUST:
		return !target->canShoot(nullptr);
	default:
		return true;
	}
}

bool isValidCaliphSpell(SpellID spell, const army * target)
{
	if(!(getSpellTraits(spell).m_flags & 0x800))
		return false;
	return isCreatureSpellUsefulOnTarget(spell, target);
}

long army::getValidCaliphSpells(const army * target) const
{
	long count = 0;
	for(SpellID spell = 10; spell < kNumSpells; spell++)
		if(isValidCaliphSpell(spell, target))
			count++;
	return count;
}

int army::getMagicMirrorChance() const
{
	int effect = 0;
	if(getSpellTime(SPELL_MAGIC_MIRROR) > 0)
		effect = static_cast<int>(m_backlashChance);
	if(m_creatureType == CREATURE_FAERIE_DRAGON)
	{
		int innate = akSpellTraits[SPELL_MAGIC_MIRROR].m_mastery_bonus[0];
		return effect < innate ? innate : effect;
	}
	return effect;
}

void army::considerAttack(const army * enemy, long value, long attackDistance)
{
	long turns;
	if(!getSpeed())
	{
		turns = 1;
	}
	else
	{
		turns = (attackDistance + getSpeed() - 1) / getSpeed();
		if(turns < 1)
			turns = 1;
	}
	if(turns == 1)
		AI_possible_targets |= (1u << enemy->index);
	if(AI_target)
	{
		long current = getAITargetTime();
		if(turns > current)
			return;
		if(turns == current && value <= AI_target_value)
			return;
	}
	AI_target = const_cast<army *>(enemy);
	AI_target_value = value;
	AI_target_distance = attackDistance;
}

long army::getMultiHeadDirections(long ourHex, const army * enemy, long enemyHex) const
{
	long mask = is(creatureDoubleWide) ? 0xff : 0x3f;
	if(m_creatureType == CREATURE_CERBERUS)
	{
		long direction = getAttackDirection(ourHex, enemy, enemyHex);
		if(direction >= 0)
		{
			mask = 1L << direction;
			mask |= 1L << getCounterClockwise(direction);
			mask |= 1L << getClockwise(direction);
		}
	}
	return mask;
}

long army::getAITargetTime(long speed) const
{
	if(canShoot(nullptr) || !speed)
		return 1;
	long turns = (AI_target_distance + speed - 1) / speed;
	return turns < 1 ? 1 : turns;
}

int army::getSpeed() const
{
	int speed = m_monInfo.speed;
	if(m_spellInfluence[SPELL_SLOW])
	{
		if(is(creatureSiegeWeapon))
			return 0;
		speed = static_cast<int>(speed * m_slowFactor);
		if(speed <= 0)
			speed = 1;
	}
	return speed;
}

// ============================================================================
// Free spell/damage functions
// ============================================================================

float getSpellWorkChance(SpellID spell, TCreatureType targetArmyType, const hero * const castingHero, const hero * const targetHero)
{
	const TCreatureTypeTraits * creatureRec = &getCreatureTraits(targetArmyType);
	unsigned int attrs = creatureRec->attributes;
	const TSpellTraits * spellRec = &getSpellTraits(spell);

	if(targetHero && spellRec->m_level <= 4 && targetHero->isWieldingArtifact(ARTIFACT_POWER_OF_THE_DRAGON_FATHER))
		return 0.0f;
	if(spell == SPELL_DISPEL)
	{
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_SPHERE_OF_PERMANENCE))
			return 0.0f;
		return 1.0f;
	}
	if((attrs & creatureSiegeWeapon) && (spellRec->m_flags & 0x1000))
		return 0.0f;
	if(targetArmyType == CREATURE_ARROW_TOWER)
		return 0.0f;

	switch(spell)
	{
	case SPELL_BLIND:
		if((targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_SECOND_SIGHT))
			|| targetArmyType == CREATURE_TROGLODYTE || targetArmyType == CREATURE_INFERNAL_TROGLODYTE
			|| (attrs & creatureUndead))
			return 0.0f;
		break;
	case SPELL_BERSERK:
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_DISPASSION))
			return 0.0f;
		break;
	case SPELL_LIGHTNING_BOLT:
	case SPELL_CHAIN_LIGHTNING:
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_NEGATIVITY))
			return 0.0f;
		break;
	case SPELL_HYPNOTIZE:
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_FREE_WILL))
			return 0.0f;
		break;
	case SPELL_FORGETFULNESS:
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_TOTAL_RECALL))
			return 0.0f;
		[[fallthrough]];
	case SPELL_PRECISION:
		if(!(attrs & creatureShootingArmy))
			return 0.0f;
		break;
	case SPELL_CURSE:
		if((attrs & creatureUndead) || creatureRec->damageHighBound == 0
			|| (targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_HOLINESS)))
			return 0.0f;
		break;
	case SPELL_RESURRECTION:
		if(attrs & creatureUndead)
			return 0.0f;
		break;
	case SPELL_BLESS:
		if(attrs & creatureUndead)
			return 0.0f;
		[[fallthrough]];
	case SPELL_FORTUNE:
	case SPELL_MISFORTUNE:
	case SPELL_SLAYER:
		if(creatureRec->damageHighBound == 0)
			return 0.0f;
		break;
	case SPELL_ANIMATE_DEAD:
		if(!(attrs & creatureUndead))
			return 0.0f;
		break;
	case SPELL_DEATH_RIPPLE:
		if((attrs & creatureUndead) || (targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_LIFE)))
			return 0.0f;
		break;
	case SPELL_DESTROY_UNDEAD:
		if(!(attrs & creatureUndead) || (targetHero && targetHero->isWieldingArtifact(ARTIFACT_PENDANT_OF_DEATH)))
			return 0.0f;
		break;
	case SPELL_MIRTH:
	case SPELL_SORROW:
		if(attrs & creatureNoMorale)
			return 0.0f;
		break;
	case SPELL_STONE:
		if(targetArmyType == CREATURE_TROGLODYTE || targetArmyType == CREATURE_INFERNAL_TROGLODYTE)
			return 0.0f;
		break;
	case SPELL_POISON:
		if(!(attrs & creatureAlive) || targetArmyType == CREATURE_STONE_GARGOYLE || targetArmyType == CREATURE_OBSIDIAN_GARGOYLE)
			return 0.0f;
		break;
	default:
		break;
	}

	float chance = 1.0f;
	if(!(castingHero && castingHero->isWieldingArtifact(ARTIFACT_ORB_OF_VULNERABILITY))
		&& !(targetHero && targetHero->isWieldingArtifact(ARTIFACT_ORB_OF_VULNERABILITY)))
	{
		if(isMindSpell(spell))
		{
			if((attrs & creatureImmuneToMindSpells)
				|| (targetHero && targetHero->isWieldingArtifact(ARTIFACT_BADGE_OF_COURAGE)))
				return 0.0f;
		}
		if((attrs & creatureImmuneToFireSpells) && (spellRec->m_school & eSchoolFire))
			return 0.0f;

		switch(targetArmyType)
		{
		case CREATURE_DWARF:
		case CREATURE_CRYSTAL_DRAGON:
			chance = 0.8f;
			break;
		case CREATURE_BATTLE_DWARF:
			chance = 0.6f;
			break;
		case CREATURE_AIR_ELEMENTAL:
		case CREATURE_STORM_ELEMENTAL:
			if(spell == SPELL_METEOR_SHOWER || spell == SPELL_BLIND)
				return 0.0f;
			break;
		case CREATURE_EARTH_ELEMENTAL:
		case CREATURE_MAGMA_ELEMENTAL:
			if(spell == SPELL_ARMAGEDDON || spell == SPELL_LIGHTNING_BOLT
				|| spell == SPELL_CHAIN_LIGHTNING || spell == SPELL_TITANS_LIGHTNING_BOLT)
				return 0.0f;
			break;
		case CREATURE_WATER_ELEMENTAL:
		case CREATURE_ICE_ELEMENTAL:
			if(spell == SPELL_ICE_BOLT || spell == SPELL_FROST_RING)
				return 0.0f;
			break;
		case CREATURE_GREEN_DRAGON:
		case CREATURE_RED_DRAGON:
		case CREATURE_AZURE_DRAGON:
			if(spellRec->m_level <= 3)
				return 0.0f;
			break;
		case CREATURE_GOLD_DRAGON:
			if(spellRec->m_level <= 4)
				return 0.0f;
			break;
		case CREATURE_BLACK_DRAGON:
		case CREATURE_MAGIC_ELEMENTAL:
			return 0.0f;
		default:
			break;
		}
		if(targetHero)
			chance -= 1.0f - targetHero->getMagicResistanceFactor();
	}
	if(spellRec->m_karma > 0)
		return 1.0f;
	if(chance < 0.0f)
		chance = 0.0f;
	return chance;
}

long modifySpellDamage(long damage, SpellID spell, TCreatureType creature)
{
	switch(creature)
	{
	case CREATURE_AIR_ELEMENTAL:
	case CREATURE_STORM_ELEMENTAL:
		if(spell == SPELL_ARMAGEDDON || spell == SPELL_LIGHTNING_BOLT
			|| spell == SPELL_CHAIN_LIGHTNING || spell == SPELL_TITANS_LIGHTNING_BOLT)
			damage *= 2;
		break;
	case CREATURE_FIRE_ELEMENTAL:
	case CREATURE_ENERGY_ELEMENTAL:
		if(spell == SPELL_ICE_BOLT || spell == SPELL_FROST_RING)
			damage *= 2;
		break;
	case CREATURE_EARTH_ELEMENTAL:
	case CREATURE_MAGMA_ELEMENTAL:
		if(spell == SPELL_METEOR_SHOWER)
			damage *= 2;
		break;
	case CREATURE_WATER_ELEMENTAL:
	case CREATURE_ICE_ELEMENTAL:
		if(spell == SPELL_FIREBALL || spell == SPELL_INFERNO || spell == SPELL_ARMAGEDDON)
			damage *= 2;
		break;
	case CREATURE_IRON_GOLEM:
		damage /= 4;
		break;
	case CREATURE_STONE_GOLEM:
		damage /= 2;
		break;
	case CREATURE_GOLD_GOLEM:
		damage = damage * 15 / 100;
		break;
	case CREATURE_DIAMOND_GOLEM:
		damage /= 20;
		break;
	default:
		break;
	}
	return damage;
}

TCreatureType getElementalType(SpellID spell)
{
	switch(spell)
	{
	case SPELL_SUMMON_FIRE_ELEMENTAL:  return CREATURE_FIRE_ELEMENTAL;
	case SPELL_SUMMON_EARTH_ELEMENTAL: return CREATURE_EARTH_ELEMENTAL;
	case SPELL_SUMMON_WATER_ELEMENTAL: return CREATURE_WATER_ELEMENTAL;
	case SPELL_SUMMON_AIR_ELEMENTAL:   return CREATURE_AIR_ELEMENTAL;
	default:                           return CREATURE_NONE;
	}
}

extern long aiGetValueOfArtifactRetail(const type_artifact & art, long playerId);

long aiGetValueOfArtifact(const type_artifact & art, long playerId)
{
	if(g_combatManager && g_combatManager->artifactValueHook)
		return g_combatManager->artifactValueHook(art, playerId);
	if(g_game && g_game->m_worldMap && playerId >= 0 && playerId < NUM_PLAYERS)
		return aiGetValueOfArtifactRetail(art, playerId);
	if(static_cast<int>(art.m_artifactId) >= 0 && static_cast<int>(art.m_artifactId) < ARTIFACT_COUNT)
		return akArtifactTraits[art.m_artifactId].m_cost / 2;
	return 0;
}

// ============================================================================
// combatManager
// ============================================================================

const combatManager::TWallTarget combatManager::s_wallTargets[WALL_TARGET_COUNT] = {
	{255, -1, 5},
	{29,  1,  6},
	{62,  4,  8},
	{96,  5,  9},
	{130, 7,  10},
	{182, 10, 12},
	{183, -1, 13},
	{254, -1, 14}
};

combatManager::combatManager()
{
	setupAdjacencyArray();
	generateMap();
}

void combatManager::setupAdjacencyArray()
{
	for(int hex = 0; hex < COMBAT_GRID_CELLS; hex++)
	{
		int row = gridY(hex);
		int column = gridX(hex);
		for(int direction = 0; direction < COMBAT_DIRECTION_COUNT; direction++)
		{
			if(inInvisibleColumn(hex))
			{
				m_adjacentCells[hex][direction] = -1;
				if(column == 0)
				{
					if(direction >= COMBAT_DIRECTION_3)
						continue;
				}
				else if(direction <= COMBAT_DIRECTION_2)
				{
					continue;
				}
			}

			int adjacent = -1;
			switch(direction)
			{
			case COMBAT_DIRECTION_0: adjacent = rowIsOdd(row) ? hex - 17 : hex - 16; break;
			case COMBAT_DIRECTION_1: adjacent = hex + 1; break;
			case COMBAT_DIRECTION_2: adjacent = rowIsOdd(row) ? hex + 17 : hex + 18; break;
			case COMBAT_DIRECTION_3: adjacent = rowIsOdd(row) ? hex + 16 : hex + 17; break;
			case COMBAT_DIRECTION_4: adjacent = hex - 1; break;
			case COMBAT_DIRECTION_5: adjacent = rowIsOdd(row) ? hex - 18 : hex - 17; break;
			}

			if(validHex(adjacent))
			{
				int adjacentColumn = gridX(adjacent);
				if(adjacentColumn != 0 && adjacentColumn != COMBAT_GRID_LAST_COLUMN)
				{
					m_adjacentCells[hex][direction] = static_cast<short>(adjacent);
					continue;
				}
			}
			m_adjacentCells[hex][direction] = -1;
		}
	}
}

void combatManager::generateMap()
{
	for(int y = 0; y < 11; y++)
	{
		for(int x = 0; x < 17; x++)
		{
			hexcell * cell = &getCell(x, y);
			cell->m_refX = static_cast<short>(x * 44 + (rowIsOdd(y) ? 22 : 44) + 14);
			cell->m_refY = static_cast<short>(y * 42 + 128);
			cell->m_armySide = -1;
			cell->m_armySlot = -1;
			cell->m_partOfDouble = -1;
			cell->m_obstacleIndex = -1;
			cell->m_attributes = 0;
			cell->m_bodiesInHex = 0;
			cell->m_validMove = 0;
			cell->m_frontMove = 0;
		}
	}
}

bool combatManager::inCastle(int index)
{
	return index >= g_castleWallColumns[gridY(index)];
}

bool combatManager::leftOfMoat(int index)
{
	return index < g_moatHexes[gridY(index)];
}

bool combatManager::isAdjacent(int first, int second) const
{
	if(validHex(first) && validHex(second))
	{
		for(int i = 0; i < COMBAT_DIRECTION_COUNT; i++)
			if(m_adjacentCells[first][i] == second)
				return true;
	}
	return false;
}

unsigned char combatManager::shotIsThroughWall(const army * shooter, int sourceIndex, int destIndex) const
{
	int side = shooter->getControllingSide();
	if(shooter->m_creatureType == CREATURE_MAGE
		|| shooter->m_creatureType == CREATURE_ARCH_MAGE
		|| shooter->m_creatureType == CREATURE_ENCHANTER
		|| shooter->m_creatureType == CREATURE_SHARPSHOOTER
		|| shooter->m_creatureType == CREATURE_ARROW_TOWER)
		return 0;
	if(inCastle(sourceIndex) || !inCastle(destIndex))
		return 0;
	if(m_heroes[side] != nullptr
		&& (m_heroes[side]->isWieldingArtifact(ARTIFACT_GOLDEN_BOW)
			|| m_heroes[side]->isWieldingArtifact(ARTIFACT_BOW_OF_THE_SHARPSHOOTER)))
		return 0;
	return inLineOfSight(sourceIndex, destIndex) ? 0 : 1;
}

bool combatManager::shotIsNotOptimal(const army * attacker, const army * defender) const
{
	int side = attacker->getControllingSide();
	if(m_heroes[side]
		&& (m_heroes[side]->isWieldingArtifact(ARTIFACT_GOLDEN_BOW)
			|| m_heroes[side]->isWieldingArtifact(ARTIFACT_BOW_OF_THE_SHARPSHOOTER)))
		return false;
	if(attacker->m_creatureType == CREATURE_ARROW_TOWER || attacker->m_creatureType == CREATURE_SHARPSHOOTER)
		return false;

	int source = attacker->is(creatureDoubleWide) ? attacker->getSecondGridIndex() : attacker->m_gridIndex;
	int dest = defender->m_gridIndex;
	if(getDistance(source, dest) <= 10)
		return false;
	if(!defender->is(creatureDoubleWide))
		return true;
	dest = defender->getSecondGridIndex();
	return getDistance(source, dest) > 10;
}

bool combatManager::inLineOfSight(int sourceIndex, int destIndex) const
{
	if(!m_fortificationLevel)
		return true;

	int sourceX = gridX(sourceIndex);
	int sourceY = gridY(sourceIndex);
	int deltaX = gridX(destIndex) - sourceX;
	int deltaY = gridY(destIndex) - sourceY;
	if(deltaY == 0 && deltaX == 0)
		return true;

	int absY = std::abs(deltaY);
	int absX = std::abs(deltaX);
	float stepX, stepY;
	int distance;
	if(absX > absY)
	{
		stepX = deltaX > 0 ? 1.0f : -1.0f;
		stepY = static_cast<float>(deltaY) / static_cast<float>(absX);
		distance = absX;
	}
	else
	{
		distance = absY;
		stepY = deltaY > 0 ? 1.0f : -1.0f;
		stepX = static_cast<float>(deltaX) / static_cast<float>(absY);
	}

	stepX /= 17.0f;
	stepY /= 17.0f;
	float x = static_cast<float>(sourceX);
	float y = static_cast<float>(sourceY);
	int samples = distance * COMBAT_GRID_ROW_STRIDE;
	for(int sample = 0; sample < samples; sample++)
	{
		x += stepX;
		y += stepY;
		int hex = getHexIndex(static_cast<int>(x), static_cast<int>(y));
		if(hex == COMBAT_HEX_GATE)
		{
			if(m_drawbridgeState == DRAWBRIDGE_UP)
				return false;
		}
		else
		{
			for(int wall = 0; wall < 11; wall++)
			{
				if(hex == g_castleWallColumns[wall])
				{
					if(m_cells[g_castleWallColumns[wall]].m_attributes & hexcell::blocked)
						return false;
				}
			}
		}
	}
	return true;
}

bool combatManager::enemyIsAdjacent(const army * currentArmy, int gridIndex, const army * excluded) const
{
	if(!validHex(gridIndex))
		return false;
	for(int i = 0; i < COMBAT_DIRECTION_COUNT; i++)
	{
		int hex = m_adjacentCells[gridIndex][i];
		if(hex >= 0)
		{
			army * a = m_cells[hex].getArmy();
			if(currentArmy->isEnemy(a) && a != excluded)
				return true;
		}
	}
	return false;
}

long combatManager::getDistance(long start, long stop)
{
	int sx = gridX(static_cast<int>(start));
	int sy = gridY(static_cast<int>(start));
	int tx = gridX(static_cast<int>(stop));
	int ty = gridY(static_cast<int>(stop));
	long a = (sy + 1) / 2 - (ty + 1) / 2 - sx + tx;
	long b = ty / 2 - sy / 2 - sx + tx;
	if((a < 0) == (b < 0))
		return retailMax(std::labs(a), std::labs(b));
	return std::labs(a) + std::labs(b);
}

unsigned char combatManager::doorCanBeLowered() const
{
	if(m_currentSide != 1)
		return 0;
	if(m_cells[COMBAT_HEX_GATE_MOAT].hasArmy() || m_cells[COMBAT_HEX_GATE_MOAT].m_bodiesInHex)
		return 0;
	if(m_cells[COMBAT_HEX_OUTER_MOAT].hasArmy() || m_cells[COMBAT_HEX_OUTER_MOAT].m_bodiesInHex)
		return 0;
	return 1;
}

bool combatManager::hexIsBlocked(int index) const
{
	if(m_fortificationLevel > 0 && (index == COMBAT_HEX_GATE || index == COMBAT_HEX_GATE_MOAT))
	{
		if(m_drawbridgeState == DRAWBRIDGE_UP && !doorCanBeLowered())
			return true;
	}
	else if(m_cells[index].m_attributes & hexcell::blocked)
		return true;
	return false;
}

bool combatManager::isInMoat(int hex, int * index)
{
	if(m_moatOn && validHex(hex))
	{
		for(int row = 0; row < 11; row++)
		{
			if(g_moatHexes[row] == hex && (m_drawbridgeState == DRAWBRIDGE_UP || hex != COMBAT_HEX_GATE_MOAT))
			{
				if(index) *index = row;
				return true;
			}
		}
		if(m_defendingTown && m_defendingTown->m_type == TOWN_FORTRESS)
		{
			for(int row = 0; row < 11; row++)
			{
				if(g_innerMoatHexes[row] == hex && (m_drawbridgeState == DRAWBRIDGE_UP || hex != COMBAT_HEX_OUTER_MOAT))
				{
					if(index) *index = row;
					return true;
				}
			}
		}
	}
	if(index) *index = -1;
	return false;
}

bool combatManager::isQuickCombat() const
{
	return true;
}

bool combatManager::isComputerAction() const
{
	return isComputerAction(getCurrentArmy());
}

bool combatManager::isComputerAction(const army * currentArmy) const
{
	if(g_goSolo)
		return true;
	if(m_autoCombatOn)
		return true;
	int side = currentArmy ? currentArmy->getControllingSide() : m_currentSide;
	return IsHuman[side] == 0;
}

bool combatManager::isOutsidePlacementBoundry(int group, int index) const
{
	if(group == 0)
		return gridX(index) > m_placementBoundaryDepth * 2 + 1;
	return gridX(index) < m_placementBoundaryDepth * 2 + 15;
}

bool combatManager::validWallTarget(TWallTargetId wall) const
{
	if((wall == eWallTargetUpperTower || wall == eWallTargetLowerTower) && m_fortificationLevel < eFortificationCastle)
		return false;
	if(wall == eWallTargetKeep && m_fortificationLevel < eFortificationCitadel)
		return false;
	return getWallStrength(wall) > 0;
}

long combatManager::getSurrenderCost() const
{
	long cost = 0;
	for(int slot = 0; slot < 20; ++slot)
	{
		const army * currentArmy = &m_armies[m_currentSide][slot];
		if(currentArmy->isActive()
			&& !currentArmy->is(creatureSummoned)
			&& currentArmy->m_numTroops > currentArmy->m_numTroopsBattleResurrected)
		{
			cost += (currentArmy->m_numTroops - currentArmy->m_numTroopsBattleResurrected)
				* getCreatureTraits(currentArmy->m_creatureType).cost[RESOURCE_GOLD];
		}
	}
	cost /= 2;
	if(m_heroes[m_currentSide])
		cost = static_cast<long>(cost * m_heroes[m_currentSide]->getSurrenderCostFactor());
	return cost;
}

// ============================================================================
// combatManager spell helpers
// ============================================================================

unsigned char combatManager::isValidTeleport(const army * thisArmy, long newHex)
{
	int oldHex = thisArmy->m_gridIndex;
	if(newHex == oldHex)
		return 0;
	if(!thisArmy->canFit(static_cast<int>(newHex), 0, nullptr))
		return 0;

	int mastery = m_heroes[m_currentSide] ? m_heroes[m_currentSide]->getSpellLevel(SPELL_TELEPORT, m_magicTerrain) : 0;
	unsigned char hasLineOfSight = inLineOfSight(oldHex, static_cast<int>(newHex)) ? 1 : 0;
	unsigned char crossesMoat = (m_moatOn && leftOfMoat(oldHex) != leftOfMoat(static_cast<int>(newHex))) ? 1 : 0;
	if(mastery < 2 && crossesMoat)
		return 0;
	if(mastery < 3 && !hasLineOfSight)
		return 0;
	return 1;
}

bool combatManager::validSpellTargetArmy(SpellID spellId, int castingSide, const army * targetArmy, bool firstTarget, long creatureSpell) const
{
	return spellCastWorkChance(spellId, castingSide, targetArmy, false, firstTarget, creatureSpell) > 0.0f;
}

army * combatManager::findResurrectionTarget(ESpellId spell, long group, long hex, bool creatureSpell)
{
	if(spell == SPELL_ANIMATE_DEAD)
		return findAnimateDeadTarget(static_cast<int>(group), static_cast<int>(hex));
	return findResurrectionTarget(static_cast<int>(group), static_cast<int>(hex), creatureSpell ? 1 : 0);
}

army * combatManager::findResurrectionTarget(int side, int hex, long creatureSpell)
{
	if(!validHex(hex))
		return nullptr;
	const hexcell & cell = m_cells[hex];
	if(cell.hasArmy())
	{
		army * target = cell.getArmy();
		if(target->getOwningSide() != side || !target->is(creatureAlive) || target->m_numTroops >= target->m_origNumTroops)
			return nullptr;
		return validSpellTargetArmy(SPELL_RESURRECTION, side, target, true, creatureSpell) ? target : nullptr;
	}
	if(cell.m_attributes & hexcell::blocked)
		return nullptr;
	for(int i = cell.m_bodiesInHex - 1; i >= 0; --i)
	{
		army * corpse = &m_armies[cell.m_deadArmySide[i]][cell.m_deadArmySlot[i]];
		if(cell.m_deadArmySide[i] != side || !corpse->is(creatureAlive))
			continue;
		if(cell.m_deadPartOfDouble[i] == 0 && validHex(hex + 1))
			if(m_cells[hex + 1].hasArmy() || (m_cells[hex + 1].m_attributes & hexcell::blocked))
				continue;
		if(cell.m_deadPartOfDouble[i] == 1 && validHex(hex - 1))
			if(m_cells[hex - 1].hasArmy() || (m_cells[hex - 1].m_attributes & hexcell::blocked))
				continue;
		if(validSpellTargetArmy(SPELL_RESURRECTION, side, corpse, true, creatureSpell))
			return corpse;
	}
	return nullptr;
}

army * combatManager::findDemonicResurrectionTarget(int side, int hex)
{
	if(!validHex(hex))
		return nullptr;
	const hexcell * cell = &m_cells[hex];
	if((cell->m_attributes & hexcell::blocked) || cell->hasArmy())
		return nullptr;
	for(int i = cell->m_bodiesInHex - 1; i >= 0; i--)
	{
		int deadSide = cell->m_deadArmySide[i];
		int deadSlot = cell->m_deadArmySlot[i];
		if(deadSide != side || !m_armies[deadSide][deadSlot].is(creatureAlive))
			continue;
		if(cell->m_deadPartOfDouble[i] == 0 && validHex(hex + 1))
			if(m_cells[hex + 1].hasArmy() || (m_cells[hex + 1].m_attributes & hexcell::blocked))
				continue;
		if(cell->m_deadPartOfDouble[i] == 1 && validHex(hex - 1))
			if(m_cells[hex - 1].hasArmy() || (m_cells[hex - 1].m_attributes & hexcell::blocked))
				continue;
		return &m_armies[deadSide][deadSlot];
	}
	return nullptr;
}

army * combatManager::findAnimateDeadTarget(int side, int hex)
{
	if(!validHex(hex))
		return nullptr;
	const hexcell * cell = &m_cells[hex];
	if(cell->hasArmy())
	{
		army * target = cell->getArmy();
		if(target->getOwningSide() != side || !target->is(creatureUndead) || target->m_numTroops >= target->m_origNumTroops)
			return nullptr;
		return validSpellTargetArmy(SPELL_ANIMATE_DEAD, side, target, true, 0) ? target : nullptr;
	}
	if(cell->m_attributes & hexcell::blocked)
		return nullptr;
	for(int i = cell->m_bodiesInHex - 1; i >= 0; --i)
	{
		army * corpse = &m_armies[cell->m_deadArmySide[i]][cell->m_deadArmySlot[i]];
		if(cell->m_deadArmySide[i] != side || !corpse->is(creatureUndead))
			continue;
		if(cell->m_deadPartOfDouble[i] == 0 && validHex(hex + 1))
			if(m_cells[hex + 1].hasArmy() || (m_cells[hex + 1].m_attributes & hexcell::blocked))
				continue;
		if(cell->m_deadPartOfDouble[i] == 1 && validHex(hex - 1))
			if(m_cells[hex - 1].hasArmy() || (m_cells[hex - 1].m_attributes & hexcell::blocked))
				continue;
		if(validSpellTargetArmy(SPELL_ANIMATE_DEAD, side, corpse, true, 0))
			return corpse;
	}
	return nullptr;
}

tagPOINT combatManager::hexToPoint(long hex)
{
	long col = gridX(static_cast<int>(hex));
	long row = gridY(static_cast<int>(hex));
	tagPOINT point;
	point.x = col - (row + 1) / 2;
	point.y = col + row / 2;
	return point;
}

long combatManager::pointToHex(tagPOINT point)
{
	long col = (point.x + point.y + 1) / 2;
	long row = point.y - point.x;
	if(col > 0 && col < COMBAT_GRID_LAST_COLUMN && row >= 0 && row < COMBAT_GRID_CELLS / COMBAT_GRID_ROW_STRIDE)
		return getHexIndex(static_cast<int>(col), static_cast<int>(row));
	return -1;
}

long combatManager::getDistance(tagPOINT start, tagPOINT stop)
{
	long dx = stop.x - start.x;
	long dy = stop.y - start.y;
	if((dx < 0) == (dy < 0))
		return retailMax(std::labs(dx), std::labs(dy));
	return std::labs(dx) + std::labs(dy);
}

void combatManager::markAreaEffect(long hex, long radius, unsigned char includeCenter, std::vector<long> & hexes)
{
	tagPOINT center = hexToPoint(hex);
	tagPOINT point;
	for(point.x = center.x - radius; point.x <= center.x + radius; point.x++)
	{
		for(point.y = center.y - radius; point.y <= center.y + radius; point.y++)
		{
			if(getDistance(point, center) > radius)
				continue;
			long marked = pointToHex(point);
			if(!validHex(static_cast<int>(marked)))
				continue;
			if(!includeCenter && marked == hex)
				continue;
			hexes.push_back(marked);
		}
	}
}

void combatManager::markBerserkAreaEffect(long hex, long mastery, std::vector<long> & hexes)
{
	long radius = g_berserkRadius[limitValue(mastery, 0L, 3L)];
	tagPOINT center = hexToPoint(hex);
	tagPOINT point;
	for(point.x = center.x - radius; point.x <= center.x + radius; point.x++)
	{
		for(point.y = center.y - radius; point.y <= center.y + radius; point.y++)
		{
			if(getDistance(point, center) > radius)
				continue;
			long marked = pointToHex(point);
			if(!validHex(static_cast<int>(marked)))
				continue;
			hexes.push_back(marked);
		}
	}
}

void combatManager::markAreaEffect(long hex, long radius, unsigned char includeCenter, std::vector<army *> & targets)
{
	std::vector<long> hexes;
	markAreaEffect(hex, radius, includeCenter, hexes);
	clearEffects();
	for(int i = static_cast<int>(hexes.size()) - 1; i >= 0; --i)
	{
		if(!validHex(static_cast<int>(hexes[static_cast<size_t>(i)])))
			continue;
		army * target = m_cells[hexes[static_cast<size_t>(i)]].getArmy();
		if(!target || target->is(creatureImmobilized) || m_effected[target->group][target->index])
			continue;
		m_effected[target->group][target->index] = true;
		targets.push_back(target);
	}
}

void combatManager::markBerserkAreaEffect(long hex, long mastery, std::vector<army *> & targets)
{
	std::vector<long> hexes;
	markBerserkAreaEffect(hex, mastery, hexes);
	clearEffects();
	for(int i = static_cast<int>(hexes.size()) - 1; i >= 0; --i)
	{
		if(!validHex(static_cast<int>(hexes[static_cast<size_t>(i)])))
			continue;
		army * target = m_cells[hexes[static_cast<size_t>(i)]].getArmy();
		if(!target || target->is(creatureImmobilized) || m_effected[target->group][target->index])
			continue;
		m_effected[target->group][target->index] = true;
		targets.push_back(target);
	}
}

void combatManager::markAreaEffect(SpellID spell, long hex, long mastery, std::vector<army *> & targets)
{
	if(spell == SPELL_BERSERK)
	{
		markBerserkAreaEffect(hex, mastery, targets);
		return;
	}
	long radius = (spell == SPELL_INFERNO) ? 2 : 1;
	unsigned char includeCenter = (spell != SPELL_FROST_RING) ? 1 : 0;
	markAreaEffect(hex, radius, includeCenter, targets);
}

int combatManager::getNextChainLightningTarget(army * lastTargetArmy, int /*useSRandom*/)
{
	int bestDist = 999999;
	int bestIndex = -1;
	int curX = lastTargetArmy->midX();
	int curY = lastTargetArmy->midY();
	for(int side = 0; side < 2; side++)
	{
		for(int i = 0; i < m_numArmies[side]; i++)
		{
			army * target = &m_armies[side][i];
			if(m_effected[side][i])
				continue;
			if(spellCastWorkChance(SPELL_CHAIN_LIGHTNING, 1 - side, target, false, true, 0) <= 0.0f)
				continue;
			int dx = std::abs(target->midX() - curX);
			int dy = std::abs(target->midY() - curY);
			int distance = static_cast<int>(std::sqrt(static_cast<double>(dy * dy + dx * dx)));
			if(distance < bestDist)
			{
				bestDist = distance;
				bestIndex = target->m_gridIndex;
			}
		}
	}
	return bestIndex;
}

void combatManager::clearEffects()
{
	std::memset(m_effected, 0, sizeof(m_effected));
}

long combatManager::computeSpellDamage(SpellID spell, long spellPower, long mastery, hero * castingHero, hero * targetHero, const army * target, unsigned char printResult) const
{
	const auto & tr = getSpellTraits(spell);
	long damage = tr.m_mastery_bonus[limitValue(mastery, 0L, 3L)] + tr.m_power_factor * spellPower;
	return modifySpellDamage(damage, spell, castingHero, targetHero, target, printResult);
}

long combatManager::modifySpellDamage(long baseDamage, SpellID spellType, const hero * castingHero, const hero * /*affectedHero*/, const army * targetArmy, unsigned char /*printResult*/) const
{
	long damage = baseDamage;
	if(castingHero)
		damage = castingHero->modifySpellDamage(spellType, static_cast<int>(baseDamage), targetArmy);
	if(targetArmy)
	{
		damage = ::RetailAI::shadow::modifySpellDamage(damage, spellType, targetArmy->m_creatureType);
		damage = modifySpellDamageForSpells(damage, spellType, targetArmy);
	}
	return damage;
}

long combatManager::modifySpellDamageForSpells(long damage, SpellID spell, const army * target) const
{
	if(!target)
		return damage;
	unsigned int school = getSpellTraits(spell).m_school;
	if((school & eSchoolEarth) && target->getSpellTime(SPELL_PROTECTION_FROM_EARTH))
		return static_cast<long>(static_cast<float>(damage) * target->m_protectionFromEarthFactor);
	if((school & eSchoolAir) && target->getSpellTime(SPELL_PROTECTION_FROM_AIR))
		return static_cast<long>(static_cast<float>(damage) * target->m_protectionFromAirFactor);
	if((school & eSchoolFire) && target->getSpellTime(SPELL_PROTECTION_FROM_FIRE))
		return static_cast<long>(static_cast<float>(damage) * target->m_protectionFromFireFactor);
	if((school & eSchoolWater) && target->getSpellTime(SPELL_PROTECTION_FROM_WATER))
		return static_cast<long>(static_cast<float>(damage) * target->m_protectionFromWaterFactor);
	return damage;
}

float combatManager::spellCastWorkChance(SpellID spell, long side, const army * target, bool redirected, bool firstTarget, long creatureSpell) const
{
	if(!target)
		return 0.0f;
	const hero * const castingHero = m_heroes[side];
	hero * targetHero = target->getController();
	TCreatureType creature = target->m_creatureType;
	const TSpellTraits * traits = &getSpellTraits(spell);

	if(m_magicTerrain == MAGIC_TERRAIN_CURSED_GROUND && traits->m_level > 1)
		return 0.0f;
	if(traits->m_level > 2)
	{
		if((m_heroes[0] && m_heroes[0]->isWieldingArtifact(g_artifactRecantersCloak))
			|| (m_heroes[1] && m_heroes[1]->isWieldingArtifact(g_artifactRecantersCloak)))
			return 0.0f;
	}
	if(spell == SPELL_DISPEL)
	{
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_SPHERE_OF_PERMANENCE))
			return 0.0f;
		int mastery = castingHero ? castingHero->getSpellLevel(SPELL_DISPEL, m_magicTerrain) : eMasteryNone;
		if(mastery < eMasteryAdvanced && target->getOwningSide() != side)
			return 0.0f;
		if(mastery < eMasteryExpert)
		{
			for(int i = 10; i < kNumSpellsAndCreatureEffects; i++)
				if(target->getSpellTime(i))
					return 1.0f;
			return 0.0f;
		}
		return 1.0f;
	}
	if(spell == SPELL_DISPEL_HELPFUL)
	{
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_SPHERE_OF_PERMANENCE))
			return 0.0f;
		for(int i = 10; i < kNumSpellsAndCreatureEffects; i++)
			if(target->getSpellTime(i) && akSpellTraits[i].m_karma > 0)
				return 1.0f;
		return 0.0f;
	}
	if(target->getSpellTime(SPELL_ANTI_MAGIC)
		&& traits->m_level < target->m_antiMagicSpellLevel
		&& !(traits->m_flags & 0x8))
		return 0.0f;
	if(target->is(creatureImmobilized) && spell != SPELL_RESURRECTION
		&& spell != SPELL_ANIMATE_DEAD && spell != SPELL_SACRIFICE)
		return 0.0f;
	if(target->m_allUnitsKilled)
		return 0.0f;
	if(spell == SPELL_SACRIFICE && !firstTarget && target->getControllingSide() != side)
		return 0.0f;

	int benefit = traits->m_karma;
	if(!redirected)
	{
		if(benefit < 0 && target->getOwningSide() == side && spell != SPELL_BERSERK)
			return 0.0f;
		if(benefit > 0 && target->getOwningSide() != side)
			return 0.0f;
	}

	switch(spell)
	{
	case SPELL_HYPNOTIZE:
	{
		int mastery = castingHero ? castingHero->getSpellLevel(SPELL_HYPNOTIZE, m_magicTerrain) : eMasteryNone;
		int value = m_spellPower[side] * akSpellTraits[SPELL_HYPNOTIZE].m_power_factor
			+ akSpellTraits[SPELL_HYPNOTIZE].m_mastery_bonus[mastery];
		if(castingHero)
			value += castingHero->getHeroSpellBonus(SPELL_HYPNOTIZE, target->m_monInfo.level, value);
		if(target->getSpellTime(SPELL_MAGIC_MIRROR) || target->m_monInfo.hitPoints * target->m_numTroops > value)
			return 0.0f;
		break;
	}
	case SPELL_ARMAGEDDON:
		if(targetHero && targetHero->isWieldingArtifact(ARTIFACT_ARMAGEDDONS_BLADE))
			return 0.0f;
		break;
	case SPELL_ANTI_MAGIC:
		if(target->is(creatureClone))
			return 0.0f;
		break;
	case SPELL_CLONE:
	{
		if(target->is(creatureClone) || target->m_mirrorDestIndex != -1)
			return 0.0f;
		int mastery = castingHero ? castingHero->getSpellLevel(SPELL_CLONE, m_magicTerrain) : eMasteryNone;
		if(target->m_monInfo.level + 1 > akSpellTraits[SPELL_CLONE].m_mastery_bonus[mastery])
			return 0.0f;
		break;
	}
	case SPELL_RESURRECTION:
	case SPELL_ANIMATE_DEAD:
	{
		int value = 0;
		if(creatureSpell == 1)
		{
			const army * caster = getCurrentArmy();
			value = (caster->m_creatureType == CREATURE_ARCHANGEL) ? caster->m_numTroops * 100 : caster->m_numTroops * 50;
		}
		else
		{
			int mastery = castingHero ? castingHero->getSpellLevel(spell, m_magicTerrain) : eMasteryNone;
			value = m_spellPower[side] * akSpellTraits[spell].m_power_factor + akSpellTraits[spell].m_mastery_bonus[mastery];
			if(castingHero)
				value += castingHero->getHeroSpellBonus(spell, target->m_monInfo.level, value);
		}
		if(target->m_numTroops >= target->m_origNumTroops || target->m_monInfo.hitPoints > value)
			return 0.0f;
		break;
	}
	case SPELL_SACRIFICE:
		if(!target->is(creatureAlive) || target->is(creatureSummoned))
			return 0.0f;
		if(firstTarget)
		{
			if(target->m_numTroops >= target->m_origNumTroops)
				return 0.0f;
		}
		else if(target->is(creatureUndead) || target->m_numTroops <= 0)
		{
			return 0.0f;
		}
		break;
	default:
		break;
	}

	float chance = getSpellWorkChance(spell, creature, castingHero, targetHero);
	if(benefit <= 0 && target->isInAura())
		return chance * 0.8f;
	return chance;
}

unsigned char combatManager::ableToSummonElemental(SpellID spell, long side)
{
	if(m_numArmies[side] >= 20)
		return 0;
	if(m_summonedElemental[side] == -1)
		return 1;
	return getElementalType(spell) == m_summonedElemental[side] ? 1 : 0;
}

} // namespace RetailAI::shadow
