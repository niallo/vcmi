/*
 * RetailAIPlayer.cpp, part of VCMI engine
 *
 * Direct port of retail Heroes III Complete Adventure AI player logic:
 * economy/demand/reserves, town building valuation & purchasing, hero hiring,
 * creature swapping & purchasing, 24 artifact effect evaluators & equip/swap,
 * army arrangement/splitting, danger zones, destination selection, and
 * movement/spell dispatch (homm3-decomp/src/ai_player.cpp).
 */
#include "StdInc.h"
#include "RetailAdventureAI.h"
#include "RetailDecompCompat.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>

namespace RetailAI::shadow
{

unsigned char g_oneUseEvents[ADVENTURE_OBJECT_TRAIT_COUNT] = {0};
long g_aiEventVisibilityValues[ADVENTURE_OBJECT_TRAIT_COUNT] = {0};
std::vector<type_artifact_effect *> g_constArtifactEffects[ARTIFACT_COUNT];

namespace
{

std::once_flag g_aiInitOnce;
std::vector<std::unique_ptr<type_artifact_effect>> g_artifactEffectOwners;

// Exact retail artifact effect definition stream (homm3-decomp/src/ai_player.cpp:39-176)
const int g_aiArtifactEffectDefinitions[637] = {
	2, 16, 5000, 6, 17, 0, 5, 17, 1, 4, 17, 2, 3, 17, 3, 2, 17, 4, 1, 17, 5, 1, 17, 6, 1, -1,
	7, 0, 1, -1,
	8, 0, 2, -1,
	9, 0, 3, -1,
	10, 0, 4, -1,
	11, 0, 5, -1,
	12, 0, 9, -1,
	13, 0, 1, -1,
	14, 0, 2, -1,
	15, 0, 3, -1,
	16, 0, 4, -1,
	17, 0, 5, -1,
	18, 0, 9, -1,
	19, 2, 1, -1,
	20, 2, 2, -1,
	21, 2, 3, -1,
	22, 2, 4, -1,
	23, 2, 5, -1,
	24, 2, 12, 1, -3, -1,
	25, 1, 1, -1,
	26, 1, 2, -1,
	27, 1, 3, -1,
	28, 1, 4, -1,
	29, 1, 5, -1,
	30, 1, 12, 2, -3, -1,
	31, 0, 2, 1, 1, 2, 1, -1,
	32, 0, 4, 1, 2, 2, 2, -1,
	33, 0, 6, 1, 3, 2, 3, -1,
	34, 0, 8, 1, 4, 2, 4, -1,
	35, 0, 10, 1, 5, 2, 5, -1,
	36, 0, 12, 1, 6, 2, 6, -1,
	37, 0, 2, -1,
	38, 0, 4, -1,
	39, 0, 6, -1,
	40, 0, 8, -1,
	41, 1, 1, 2, 1, -1,
	42, 1, 2, 2, 2, -1,
	43, 1, 3, 2, 3, -1,
	44, 1, 4, 2, 4, -1,
	45, 4, 1, 3, 1, -1,
	46, 4, 1, -1,
	47, 4, 1, -1,
	48, 4, 1, -1,
	49, 3, 1, -1,
	50, 3, 1, -1,
	51, 3, 1, -1,
	52, 5, 1, -1,
	53, 5, 1, -1,
	54, 6, 5, -1,
	55, 6, 10, -1,
	56, 6, 15, -1,
	57, 7, 1, -1,
	58, 7, 3, -1,
	59, 7, 5, -1,
	60, 19, 2, -1,
	61, 19, 5, -1,
	62, 19, 7, -1,
	63, 7, 1, -1,
	64, 7, 2, -1,
	65, 7, 3, -1,
	66, 7, 1, -1,
	67, 7, 2, -1,
	68, 7, 3, -1,
	98, 8, 25, -1,
	70, 8, 12, -1,
	71, 8, 25, -1,
	72, 8, 50, -1,
	73, 9, 2, -1,
	74, 9, 4, -1,
	75, 9, 6, -1,
	76, 10, 1, -1,
	77, 10, 2, -1,
	78, 10, 3, -1,
	79, 11, 1, 100, -1,
	80, 11, 8, 100, -1,
	81, 11, 2, 100, -1,
	82, 11, 4, 100, -1,
	83, 13, 3, -1,
	84, 14, -1,
	85, 15, -1,
	86, 12, 2, -1,
	87, 12, 1, -1,
	88, 12, 4, -1,
	89, 12, 8, -1,
	90, 7, 5, -1,
	91, 19, 5, -1,
	92, 7, 2, -1,
	93, 7, 10, -1,
	94, 7, 1, -1,
	95, 7, 1, -1,
	96, 7, 2, -1,
	97, 7, 5, -1,
	69, 7, 5, -1,
	99, 7, 10, -1,
	100, 7, 1, -1,
	101, 7, 10, -1,
	102, 7, 1, -1,
	103, 7, 5, -1,
	104, 7, 5, -1,
	105, 7, 1, -1,
	106, 7, 10, -1,
	107, 7, 1, -1,
	108, 7, 10, -1,
	109, 16, 1, 4, -1,
	110, 16, 1, 5, -1,
	111, 16, 1, 1, -1,
	112, 16, 1, 2, -1,
	113, 16, 1, 3, -1,
	114, 16, 1, 0, -1,
	115, 16, 1000, 6, -1,
	116, 16, 750, 6, -1,
	117, 16, 500, 6, -1,
	118, 17, 1, 5, -1,
	119, 17, 2, 4, -1,
	120, 17, 3, 3, -1,
	121, 17, 4, 2, -1,
	122, 17, 5, 1, -1,
	123, 8, 5, -1,
	124, 9, 20, -1,
	125, 7, 5, -1,
	126, 13, 0, -1,
	128, 0, 6, 1, 3, 2, 6, -1,
	127, 0, 10, -1,
	129, 20, -1,
	130, 21, -1,
	131, 22, -1,
	132, 7, 15, 0, 6, 19, 10, -1,
	133, 23, -1,
	134, 0, 12, 1, 6, 2, 6, 7, 10, -1,
	135, 18, 57, -1,
	136, 8, 12, -1,
	137, 19, 7, -1,
	138, 9, 10, -1,
	139, 10, 50, -1,
	140, 16, 4, 4, 16, 4, 5, 16, 4, 1, 16, 4, 3, -1,
	-100
};

const long g_constTeleportThresholds[6] = { 1000, 150, 100, 75, 50, 25 };

inline unsigned int getMapExtraWithMonster(type_point pt)
{
	if(!g_game || !g_game->m_worldMap)
		return 0;
	unsigned int flags = g_game->getMapExtra(pt);
	const NewmapCell * c = g_game->getCell(pt);
	if(c && c->m_isGuardedByMonster)
		flags |= MAP_EXTRA_MONSTER;
	return flags;
}

inline bool isPointInMap(type_point pt)
{
	return pt.m_x >= 0 && pt.m_x < g_mapWidth
		&& pt.m_y >= 0 && pt.m_y < g_mapHeight
		&& pt.m_z >= 0 && pt.m_z < (g_game ? g_game->getNumMapLevels() : 1);
}

// ============================================================================
// 24 Retail Artifact Effect Classes (homm3-decomp/src/ai_player.cpp:4537-5025)
// ============================================================================

class type_scouting_artifact : public type_artifact_effect
{
public:
	explicit type_scouting_artifact(long newBonus) : m_bonus(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		return owner->m_maxMovePoints * m_bonus / 100;
	}
	long m_bonus;
};

class type_combat_artifact : public type_artifact_effect
{
public:
	explicit type_combat_artifact(long newBonus) : m_bonus(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		return owner->m_army.getAIValue() * m_bonus / 100;
	}
	long m_bonus;
};

class type_might_artifact : public type_combat_artifact
{
public:
	explicit type_might_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		if(exact)
			return 0;
		return owner->m_army.getAIValue() * m_bonus / 40;
	}
};

class type_power_artifact : public type_combat_artifact
{
public:
	explicit type_power_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		if(exact)
			return 0;
		return owner->getValueOfPower() * m_bonus;
	}
};

class type_knowledge_artifact : public type_combat_artifact
{
public:
	explicit type_knowledge_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		if(exact)
			return 0;
		return owner->getValueOfKnowledge() * m_bonus;
	}
};

class type_base_necromancy_artifact : public type_combat_artifact
{
public:
	explicit type_base_necromancy_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char) const override
	{
		long effect = static_cast<long>((1.0f - owner->getNecromancyFactor(0)) * 100.0f);
		if(equipped)
		{
			if(effect > 0)
				effect = 0;
			effect += m_bonus;
		}
		else
		{
			effect = min(effect, m_bonus);
		}
		if(effect <= 0)
			return 0;
		return owner->m_army.getAIValue() * effect / 250;
	}
};

class type_necromancy_artifact : public type_base_necromancy_artifact
{
public:
	explicit type_necromancy_artifact(long newBonus) : type_base_necromancy_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(owner->m_skillLevel[eSecSkillNecromancy] == 0)
			return 0;
		return type_base_necromancy_artifact::getValue(owner, equipped, exact);
	}
};

class type_movement_artifact : public type_combat_artifact
{
public:
	explicit type_movement_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		return (owner->m_army.getAIValue() + 2500) * m_bonus / 100;
	}
};

class type_spellcaster_artifact : public type_combat_artifact
{
public:
	explicit type_spellcaster_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		if(owner->getValueOfPower() == 0 || owner->m_skillLevel[eSecSkillWisdom] == 0)
			return 0;
		return owner->m_army.getAIValue() * m_bonus / 100;
	}
};

class type_morale_artifact : public type_combat_artifact
{
public:
	explicit type_morale_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(exact)
			return 0;
		int morale = owner->getMorale(0, 0, 0);
		if(equipped)
			morale -= static_cast<int>(m_bonus);
		return static_cast<long>(aiValueOfMorale(morale, static_cast<int>(m_bonus)) * owner->m_army.getAIValue());
	}
};

class type_luck_artifact : public type_combat_artifact
{
public:
	explicit type_luck_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(exact)
			return 0;
		int luck = owner->getLuck(0, 0, 0);
		if(equipped)
			luck -= static_cast<int>(m_bonus);
		return static_cast<long>(aiValueOfLuck(luck, static_cast<int>(m_bonus)) * owner->m_army.getAIValue());
	}
};

class type_duration_artifact : public type_power_artifact
{
public:
	explicit type_duration_artifact(long newBonus) : type_power_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		if(exact)
			return 0;
		return owner->getValueOfDuration() * m_bonus;
	}
};

class type_school_artifact : public type_power_artifact
{
public:
	type_school_artifact(TSpellSchool newSchool, long newBonus) : type_power_artifact(newBonus), m_school(newSchool) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(exact)
			return 0;
		type_spellvalue caster(owner);
		if(!caster.canCastSpells())
			return 0;
		long power = owner->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER);
		long bestValue = 0;
		long baseValue;
		if(equipped)
		{
			baseValue = power;
			power = power * 100 / (m_bonus + 100);
		}
		else
		{
			baseValue = power * (m_bonus + 100) / 100;
		}
		for(SpellID spell = 0; spell < kNumSpells; ++spell)
		{
			if(!owner->spellIsAvailable(spell))
				continue;
			if(!(akSpellTraits[spell].m_school & m_school))
				continue;
			if(!(akSpellTraits[spell].m_flags & 0x200))
				continue;
			caster.setPower(power);
			long value = caster.getRawSpellValue(spell);
			caster.setPower(baseValue);
			value = caster.getRawSpellValue(spell) - value;
			bestValue = (m_bonus < 0) ? min(value, bestValue) : max(value, bestValue);
		}
		return bestValue;
	}
	TSpellSchool m_school;
};

class type_antimagic_artifact : public type_artifact_effect
{
public:
	explicit type_antimagic_artifact(long maxLevel) : m_bonus(maxLevel) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		long value = (m_bonus == 0) ? (owner->m_army.getAIValue() / 5) : (owner->m_army.getAIValue() / 8);
		if(exact || !equipped)
			return value;
		int m = owner->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER);
		return (m_bonus == 0) ? (value - m * 50) : (value - m * 25);
	}
	long m_bonus;
};

class type_antimorale_artifact : public type_artifact_effect
{
public:
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		long army = owner->m_army.getAIValue();
		long result = static_cast<long>(aiValueOfMorale(0, 2) * army);
		if(exact)
			return result;
		int morale = owner->getMorale(0, 0, 1);
		if(morale > 0)
			result = static_cast<long>(aiValueOfMorale(morale, -morale) * army + result);
		return result;
	}
};

class type_antiluck_artifact : public type_artifact_effect
{
public:
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		long army = owner->m_army.getAIValue();
		long result = static_cast<long>(aiValueOfLuck(0, 2) * army);
		if(exact)
			return result;
		int luck = owner->getLuck(0, 0, 1);
		if(luck > 0)
			result = static_cast<long>(aiValueOfLuck(luck, -luck) * army + result);
		return result;
	}
};

class type_tome_artifact : public type_combat_artifact
{
public:
	explicit type_tome_artifact(TSpellSchool newSchool) : type_combat_artifact(0), m_school(newSchool) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(exact)
			return 0;
		type_spellvalue caster(owner);
		if(!caster.canCastSpells())
			return 0;
		long bestValue = 0;
		for(SpellID spell = 0; spell < kNumSpells; ++spell)
		{
			if(owner->isInSpellbook(spell))
				continue;
			if(!equipped && owner->spellIsAvailable(spell))
				continue;
			if(!(akSpellTraits[spell].m_school & m_school))
				continue;
			bestValue = max(caster.getRawSpellValue(spell), bestValue);
		}
		return bestValue;
	}
	TSpellSchool m_school;
};

class type_income_artifact : public type_artifact_effect
{
public:
	type_income_artifact(long newAmount, EGameResource newResource) : m_amount(newAmount), m_resource(newResource) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		if(!ctx().aiPlayersPtr || owner->m_owner < 0 || owner->m_owner >= NUM_PLAYERS)
			return m_amount * getMarketValue(m_resource) * 3;
		return static_cast<long>(m_amount * ctx().aiPlayersPtr[owner->m_owner].getResourceValue(m_resource) * 3.0);
	}
	long m_amount;
	EGameResource m_resource;
};

class type_creature_growth_artifact : public type_artifact_effect
{
public:
	type_creature_growth_artifact(long newLevel, long newBonus) : m_bonus(newLevel), m_growthBonus(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char exact) const override
	{
		if(!g_game || owner->m_owner < 0 || owner->m_owner >= NUM_PLAYERS)
			return 0;
		long value = 0;
		const playerData & player = g_game->m_players[owner->m_owner];
		if(exact)
		{
			int townId = g_game->getTownId(owner->m_x, owner->m_y, owner->m_z);
			if(townId < 0)
				return 0;
			const town * currentTown = g_game->getTown(townId);
			if(!currentTown || !currentTown->hasBuilding(DWELLING_0_ID + static_cast<int>(m_bonus), true))
				return 0;
			if(currentTown->m_garrisonHeroId != owner->m_id)
				return 1;
			int dwelling = static_cast<int>(m_bonus);
			if(currentTown->hasBuilding(DWELLING_0_UPG_ID + dwelling, true))
				dwelling += TOWN_DWELLING_COUNT;
			TCreatureType creature = g_dwellingType[std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1)][dwelling];
			return getCreatureTraits(creature).AI_value * m_growthBonus;
		}
		for(int i = 0; i < player.m_numTowns; ++i)
		{
			const town * currentTown = g_game->getTown(player.m_townIds[i]);
			if(!currentTown || !currentTown->hasBuilding(DWELLING_0_ID + static_cast<int>(m_bonus), true))
				continue;
			int dwelling = static_cast<int>(m_bonus);
			if(currentTown->hasBuilding(DWELLING_0_UPG_ID + dwelling, true))
				dwelling += TOWN_DWELLING_COUNT;
			TCreatureType creature = g_dwellingType[std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1)][dwelling];
			value = max(value, static_cast<long>(getCreatureTraits(creature).AI_value * m_growthBonus));
		}
		return value;
	}
	long m_bonus;
	long m_growthBonus;
};

class type_spell_artifact : public type_artifact_effect
{
public:
	explicit type_spell_artifact(SpellID newSpell) : m_spell(newSpell) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(exact || owner->isInSpellbook(m_spell))
			return 0;
		if(!equipped && owner->spellIsAvailable(m_spell))
			return 0;
		type_spellvalue caster(owner);
		if(!caster.canCastSpells())
			return 0;
		return caster.getRawSpellValue(m_spell);
	}
	SpellID m_spell;
};

class type_shooter_bonus_artifact : public type_combat_artifact
{
public:
	explicit type_shooter_bonus_artifact(long newBonus) : type_combat_artifact(newBonus) {}
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		long total = 0;
		for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
		{
			int type = owner->m_army.m_armies[i];
			if(type != CREATURE_NONE && (getCreatureTraits(type).attributes & creatureShootingArmy))
				total += getCreatureTraits(type).AI_value * owner->m_army.m_numTroops[i];
		}
		return m_bonus * total / 100;
	}
};

class type_angelic_alliance_artifact : public type_might_artifact
{
public:
	type_angelic_alliance_artifact() : type_might_artifact(8) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(!g_game || owner->m_owner < 0 || owner->m_owner >= NUM_PLAYERS)
			return type_might_artifact::getValue(owner, equipped, exact);
		const auto & alliedAlignments = getAngelicAllianceAlignments();
		playerData * player = &g_game->m_players[owner->m_owner];
		long total = 0;
		for(int hi = 0; hi < player->m_numHeroes; ++hi)
		{
			const hero * currentHero = g_game->getHero(player->m_heroes[hi]);
			if(!currentHero) continue;
			for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
			{
				int creature = currentHero->m_army.m_armies[s];
				if(creature == CREATURE_NONE) continue;
				int alignment = g_game->getAlignment(creature);
				if(alignment >= 0 && alignment < TOWN_TYPE_COUNT && alliedAlignments.test(static_cast<size_t>(alignment)))
					total += getCreatureTraits(creature).AI_value * currentHero->m_army.m_numTroops[s];
			}
		}
		for(int ti = 0; ti < player->m_numTowns; ++ti)
		{
			const town * t = g_game->getTown(player->m_townIds[ti]);
			if(!t) continue;
			const armyGroup & townArmy = t->getArmy();
			for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
			{
				int creature = townArmy.m_armies[s];
				if(creature == CREATURE_NONE) continue;
				int alignment = g_game->getAlignment(creature);
				if(alignment >= 0 && alignment < TOWN_TYPE_COUNT && alliedAlignments.test(static_cast<size_t>(alignment)))
					total += getCreatureTraits(creature).AI_value * townArmy.m_numTroops[s];
			}
		}
		return type_might_artifact::getValue(owner, equipped, exact) + total * 5 / 100;
	}
};

class type_undead_king_cloak_artifact : public type_base_necromancy_artifact
{
public:
	type_undead_king_cloak_artifact() : type_base_necromancy_artifact(30) {}
	long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const override
	{
		if(owner->getSecondarySkill(eSecSkillNecromancy) == eMasteryNone)
			return type_base_necromancy_artifact::getValue(owner, equipped, exact);
		TCreatureType creature = CREATURE_WALKING_DEAD;
		switch(owner->getSecondarySkill(eSecSkillNecromancy))
		{
		case eMasteryBasic:    creature = CREATURE_WALKING_DEAD; break;
		case eMasteryAdvanced: creature = CREATURE_WIGHT; break;
		case eMasteryExpert:   creature = CREATURE_LICH; break;
		default: break;
		}
		float skelVal = std::max(1.0f, static_cast<float>(getCreatureTraits(CREATURE_SKELETON).AI_value));
		float mult = (static_cast<float>(getCreatureTraits(creature).AI_value) - skelVal) / skelVal;
		long value = type_base_necromancy_artifact::getValue(owner, equipped, exact);
		return static_cast<long>(value * mult);
	}
};

class type_elixir_of_life_artifact : public type_artifact_effect
{
public:
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		long total = 0;
		for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
		{
			int type = owner->m_army.m_armies[i];
			if(type != CREATURE_NONE && (getCreatureTraits(type).attributes & creatureAlive))
				total += getCreatureTraits(type).AI_value * owner->m_army.m_numTroops[i];
		}
		return total / 8;
	}
};

class type_statue_of_legion_artifact : public type_artifact_effect
{
public:
	long getValue(const hero * owner, unsigned char, unsigned char) const override
	{
		if(!g_game || owner->m_owner < 0 || owner->m_owner >= NUM_PLAYERS)
			return 0;
		long total = 0;
		const playerData * player = &g_game->m_players[owner->m_owner];
		for(int ti = 0; ti < player->m_numTowns; ++ti)
		{
			const town * currentTown = g_game->getTown(player->m_townIds[ti]);
			if(!currentTown) continue;
			for(int d = 0; d < TOWN_DWELLING_COUNT; ++d)
			{
				if(!(currentTown->getBuildingMask() & g_bitNumber[DWELLING_0_ID + d]))
					continue;
				int slot = d;
				if(currentTown->getBuildingMask() & g_bitNumber[DWELLING_0_UPG_ID + d])
					slot += TOWN_DWELLING_COUNT;
				TCreatureType creature = g_dwellingType[std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1)][slot];
				long growth = getCreatureTraits(creature).growthRate + currentTown->getCastleGrowthBonus(creature);
				total += getCreatureTraits(creature).AI_value * growth / 2;
			}
		}
		return total;
	}
};

void initOnceImpl()
{
	ensureAdventureTablesInitialized();

	static const int kConstOneUseEvents[] = {
		5, 6, 9, 10, 12, 13, 16, 22, 24, 29, 37, 39,
		42, 48, 53, 54, 55, 57, 58, 59, 60, 62, 63, 79,
		80, 81, 82, 84, 85, 86, 93, 99, 101, 105, 108, 109,
		112, 0
	};
	static const int kConstVisibilityValues[] = {
		2, 1, 4, 100, 5, 200, 6, 400, 8, 100, 10, 500,
		11, 1, 12, 10, 13, 1000, 14, 1, 15, 1, 16, 10,
		17, 10, 20, 10, 22, 1, 23, 100, 24, 10, 25, 10,
		28, 1, 29, 5, 30, 1, 31, 1, 32, 100, 35, 1,
		36, 1000, 37, 200, 38, 1, 39, 1, 41, 400, 42, 10,
		43, 50, 45, 100, 47, 50, 48, 10, 49, 10, 51, 100,
		52, 1, 53, 20, 55, 10, 56, 1, 57, 10, 58, 100,
		60, 100, 61, 100, 62, 200, 63, 10, 64, 1, 78, 10,
		79, 10, 81, 20, 82, 10, 83, 10, 84, 10, 85, 10,
		86, 10, 88, 10, 89, 10, 90, 10, 93, 10, 94, 10,
		96, 1, 98, 200, 100, 50, 101, 20, 102, 100, 104, 50,
		105, 1, 106, 1, 107, 50, 108, 10, 109, 10, 110, 1,
		111, 50, 112, 10, 113, 50, 0, 0
	};

	std::memset(g_oneUseEvents, 0, sizeof(g_oneUseEvents));
	for(int i = 0; kConstOneUseEvents[i]; ++i)
		g_oneUseEvents[kConstOneUseEvents[i]] = 1;

	std::memset(g_aiEventVisibilityValues, 0, sizeof(g_aiEventVisibilityValues));
	for(int i = 0; kConstVisibilityValues[i]; ++i)
	{
		int ev = kConstVisibilityValues[i++];
		if(ev >= 0 && ev < ADVENTURE_OBJECT_TRAIT_COUNT)
			g_aiEventVisibilityValues[ev] = kConstVisibilityValues[i];
	}

	const int * def = g_aiArtifactEffectDefinitions;
	while(*def >= 0)
	{
		int artId = *def++;
		if(artId < 0 || artId >= ARTIFACT_COUNT)
			break;
		auto & effects = g_constArtifactEffects[artId];
		effects.clear();
		while(*def >= 0)
		{
			auto kind = static_cast<EArtifactEffectKind>(*def++);
			std::unique_ptr<type_artifact_effect> eff;
			switch(kind)
			{
			case ARTIFACT_EFFECT_MIGHT:             eff = std::make_unique<type_might_artifact>(*def++); break;
			case ARTIFACT_EFFECT_POWER:             eff = std::make_unique<type_power_artifact>(*def++); break;
			case ARTIFACT_EFFECT_KNOWLEDGE:         eff = std::make_unique<type_knowledge_artifact>(*def++); break;
			case ARTIFACT_EFFECT_MORALE:            eff = std::make_unique<type_morale_artifact>(*def++); break;
			case ARTIFACT_EFFECT_LUCK:              eff = std::make_unique<type_luck_artifact>(*def++); break;
			case ARTIFACT_EFFECT_SCOUTING:          eff = std::make_unique<type_scouting_artifact>(*def++); break;
			case ARTIFACT_EFFECT_NECROMANCY:        eff = std::make_unique<type_necromancy_artifact>(*def++); break;
			case ARTIFACT_EFFECT_COMBAT:            eff = std::make_unique<type_combat_artifact>(*def++); break;
			case ARTIFACT_EFFECT_MOVEMENT:          eff = std::make_unique<type_movement_artifact>(*def++); break;
			case ARTIFACT_EFFECT_SPELLCASTER:       eff = std::make_unique<type_spellcaster_artifact>(*def++); break;
			case ARTIFACT_EFFECT_DURATION:          eff = std::make_unique<type_duration_artifact>(*def++); break;
			case ARTIFACT_EFFECT_SCHOOL:
			{
				auto school = static_cast<TSpellSchool>(*def++);
				eff = std::make_unique<type_school_artifact>(school, *def++);
				break;
			}
			case ARTIFACT_EFFECT_ANTIMAGIC:         eff = std::make_unique<type_antimagic_artifact>(*def++); break;
			case ARTIFACT_EFFECT_ANTIMORALE:        eff = std::make_unique<type_antimorale_artifact>(); break;
			case ARTIFACT_EFFECT_ANTILUCK:          eff = std::make_unique<type_antiluck_artifact>(); break;
			case ARTIFACT_EFFECT_TOME:              eff = std::make_unique<type_tome_artifact>(static_cast<TSpellSchool>(*def++)); break;
			case ARTIFACT_EFFECT_INCOME:
			{
				long amount = *def++;
				eff = std::make_unique<type_income_artifact>(amount, static_cast<EGameResource>(*def++));
				break;
			}
			case ARTIFACT_EFFECT_CREATURE_GROWTH:
			{
				long level = *def++;
				eff = std::make_unique<type_creature_growth_artifact>(level, *def++);
				break;
			}
			case ARTIFACT_EFFECT_SPELL:             eff = std::make_unique<type_spell_artifact>(static_cast<SpellID>(*def++)); break;
			case ARTIFACT_EFFECT_SHOOTER_BONUS:     eff = std::make_unique<type_shooter_bonus_artifact>(*def++); break;
			case ARTIFACT_EFFECT_ANGELIC_ALLIANCE:  eff = std::make_unique<type_angelic_alliance_artifact>(); break;
			case ARTIFACT_EFFECT_UNDEAD_KING_CLOAK: eff = std::make_unique<type_undead_king_cloak_artifact>(); break;
			case ARTIFACT_EFFECT_ELIXIR_OF_LIFE:    eff = std::make_unique<type_elixir_of_life_artifact>(); break;
			case ARTIFACT_EFFECT_STATUE_OF_LEGION:  eff = std::make_unique<type_statue_of_legion_artifact>(); break;
			default: break;
			}
			if(eff)
			{
				effects.push_back(eff.get());
				g_artifactEffectOwners.push_back(std::move(eff));
			}
		}
		++def;
	}
}

// ============================================================================
// Town Threat & Garrison Purchaser Helpers (ai_player.cpp:250-397)
// ============================================================================

unsigned char canTakeTown(const hero * attackingHero, const town * defendingTown)
{
	if(!attackingHero || !defendingTown || !g_game)
		return 0;
	armyGroup attackingArmy = attackingHero->m_army;
	armyGroup defendingArmy = defendingTown->getArmy();
	NewmapCell * cell = g_game->getCell(defendingTown->getLocation());
	type_AI_combat_data attacker(attackingHero, &attackingArmy, 1.25, nullptr, defendingTown, cell);
	type_AI_combat_data defender(nullptr, &defendingArmy, 0.75, attackingHero, nullptr, cell);
	attacker.simulateCombat(defender);
	return attacker.getTotal() > 0 ? 1 : 0;
}

class type_town_threat_checker
{
public:
	int m_currentPlayerId;
	explicit type_town_threat_checker(int newPlayer) : m_currentPlayerId(newPlayer) {}
	virtual ~type_town_threat_checker() = default;

	void checkTowns()
	{
		if(!g_game || !g_searchArray)
			return;
		clearMarks();
		for(int playerId = 0; playerId < NUM_PLAYERS; ++playerId)
		{
			const playerData & player = g_game->m_players[playerId];
			if(!g_game->onSameTeam(playerId, m_currentPlayerId) && !g_game->m_playerDisabled[playerId])
			{
				for(int hi = 0; hi < player.m_numHeroes; ++hi)
				{
					hero * enemyHero = g_game->getHero(player.m_heroes[hi]);
					if(!enemyHero || !enemyHero->isOnMap())
						continue;
					long mobility = enemyHero->getMobility(0) + 800;
					type_point start = enemyHero->getLocation();
					type_point target(-1, -1, -1);
					enemyHero->m_bounty = 0;
					g_searchArray->seedPosition(enemyHero, start, target, static_cast<int>(mobility),
						enemyHero->m_inBoat ? 1 : 0, const_AI_enemy_search, static_cast<int>(mobility), 0);
					markTowns(enemyHero, g_searchArray);
				}
			}
		}
	}

	virtual void clearMarks() const
	{
		for(auto & t : g_game->m_towns)
			t.m_threateningHeroes = 0;
	}
	virtual unsigned char isMarked(const town * /*ourTown*/) const { return 0; }
	virtual void markTown(town * ourTown) const { ++ourTown->m_threateningHeroes; }

protected:
	void markTowns(hero * enemyHero, searchArray * currentSearchArray)
	{
		playerData & player = g_game->m_players[m_currentPlayerId];
		if(player.m_numTowns <= 0)
			return;
		for(int ti = 0; ti < player.m_numTowns; ++ti)
		{
			town * ourTown = g_game->getTown(player.m_townIds[ti]);
			if(!ourTown || isMarked(ourTown))
				continue;
			pathCell * pc = currentSearchArray->getCell(ourTown->getLocation(), false);
			if(pc && pc->m_visited && canTakeTown(enemyHero, ourTown))
			{
				enemyHero->m_bounty = 5000000 / player.m_numTowns;
				markTown(ourTown);
			}
		}
	}
};

class type_garrison_purchaser : public type_town_threat_checker
{
public:
	explicit type_garrison_purchaser(int newPlayer) : type_town_threat_checker(newPlayer) {}
	void clearMarks() const override {}
	unsigned char isMarked(const town * /*ourTown*/) const override { return 0; }
	void markTown(town * ourTown) const override
	{
		type_AI_creature_purchaser purchaser(m_currentPlayerId, ourTown);
		playerData * player = &g_game->m_players[m_currentPlayerId];
		unsigned char hasAlliance = player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
		purchaser.setSubtractMode(false);
		purchaser.doPurchase(&ourTown->getArmy(), 3, nullptr, player->m_resources, true, hasAlliance);
		if(ctx().actionSink && !purchaser.getPurchasedRecords().empty())
		{
			int dstObjId = ourTown->m_vcmiObjectId;
			if(ourTown->m_garrisonHeroId >= 0)
			{
				if(const hero * gh = g_game->getHero(ourTown->m_garrisonHeroId))
					if(gh->m_vcmiObjectId >= 0)
						dstObjId = gh->m_vcmiObjectId;
			}
			for(const auto & rec : purchaser.getPurchasedRecords())
				ctx().actionSink->recruitCreatures(ourTown->m_vcmiObjectId, dstObjId, rec.m_type, rec.m_count, rec.m_dwellingLevel);
			ctx().actionSink->resyncFromVCMI();
		}
	}
};

long findMagusHutValue(long playerId, unsigned char exploreMode)
{
	if(!g_game || !g_game->m_worldMap)
		return 0;
	long value = 0;
	type_point point;
	for(point.m_z = 0; point.m_z < g_game->getNumMapLevels(); ++point.m_z)
	{
		for(point.m_x = 0; point.m_x < g_mapWidth; ++point.m_x)
		{
			for(point.m_y = 0; point.m_y < g_mapHeight; ++point.m_y)
			{
				NewmapCell * cell = g_game->getCell(point);
				if(cell && cell->m_type == EYE_OF_MAGI && cell->m_isTrigger)
					value += aiValueOfObservatory(point, playerId, 10);
			}
		}
	}
	if(exploreMode && value > 0)
		return 1000000;
	return value;
}

long sumPlayerDwellings(long playerId)
{
	long value = 0;
	const playerData & player = g_game->m_players[playerId];
	for(int ti = 0; ti < player.m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player.m_townIds[ti]);
		if(!currentTown) continue;
		for(int d = 0; d < 14; ++d)
		{
			long growth = currentTown->getGrowthRate(d);
			if(growth > 0)
			{
				TCreatureType creature = g_dwellingType[std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1)][d];
				value += getCreatureTraits(creature).AI_value * growth;
			}
		}
	}
	return value;
}

void fillProhibitedArray(playerData * player, bool * prohibited)
{
	int income[NUM_RESOURCES];
	int resources[NUM_RESOURCES];
	for(int i = 0; i < NUM_RESOURCES; ++i)
		income[i] = static_cast<int>(player->m_ai.m_turnProductionResource[i] * 7);

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown) continue;
		for(int d = 0; d < 14; ++d)
		{
			short growth = currentTown->getGrowthRate(d);
			if(growth > 0)
			{
				TCreatureType creature = g_dwellingType[std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1)][d];
				getMonsterCost(creature, resources);
				for(int r = 0; r < NUM_RESOURCES; ++r)
					income[r] -= resources[r] * growth;
			}
		}
	}

	long localGrowth = 0;
	long humanStrength = 0;
	if(g_game->m_setup.m_difficulty == 0 && !g_game->isHumanAlly(ctx().netLocalGamePos))
	{
		for(int p = 0; p < NUM_PLAYERS; ++p)
			if(!g_game->m_playerDisabled[p] && g_game->isHuman(p))
				humanStrength = max(humanStrength, sumPlayerDwellings(p));
		localGrowth = sumPlayerDwellings(ctx().netLocalGamePos);
	}

	for(int cre = 0; cre < kNumCreatureTypes; ++cre)
	{
		prohibited[cre] = false;
		getMonsterCost(cre, resources);
		for(int r = 0; r < 6; ++r)
		{
			if(resources[r] > 0 && income[r] <= 0)
				prohibited[cre] = true;
		}
		if(g_game->m_setup.m_difficulty == 0 && !g_game->isHumanAlly(ctx().netLocalGamePos))
		{
			const auto & tr = getCreatureTraits(cre);
			if(tr.level == TOWN_DWELLING_COUNT - 1)
				prohibited[cre] = true;
			if(tr.growthRate * tr.AI_value + localGrowth > humanStrength)
				prohibited[cre] = true;
		}
	}
}

int maxBuyableCreatures(const long * funds, TCreatureType type, int limit)
{
	int resources[NUM_RESOURCES];
	getMonsterCost(type, resources);
	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		if(resources[r] > 0)
		{
			int affordable = (funds[r] > 0) ? static_cast<int>(funds[r] / resources[r]) : 0;
			if(affordable < limit)
				limit = affordable;
		}
	}
	return limit;
}

long valueOfDwelling(const town * currentTown, short dwelling, const bool * prohibited, int * extraCost)
{
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	TCreatureType creature = g_dwellingType[tType][dwelling];
	if(prohibited[creature])
		return -1;
	const auto & traits = getCreatureTraits(creature);
	long growth = traits.growthRate;
	if(g_game->m_day >= 5)
		growth = currentTown->getCastleGrowthBonus(creature) + 2 * growth;
	for(int i = 0; i < NUM_RESOURCES; ++i)
		extraCost[i] += traits.cost[i] * static_cast<int>(growth);
	return traits.AI_value * growth;
}

long valueOfDwellingUpgrade(const town * currentTown, short dwelling, int * extraCost)
{
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	short baseDwelling = static_cast<short>(dwelling - 7);
	TCreatureType creature = g_dwellingType[tType][baseDwelling];
	TCreatureType upgraded = g_dwellingType[tType][dwelling];
	long amount = currentTown->m_population[baseDwelling];
	if(g_game->m_day >= 5)
		amount += currentTown->getGrowthRate(baseDwelling);
	const auto & baseTraits = getCreatureTraits(creature);
	const auto & upgradedTraits = getCreatureTraits(upgraded);
	for(int i = 0; i < NUM_RESOURCES; ++i)
		extraCost[i] += (upgradedTraits.cost[i] - baseTraits.cost[i]) * static_cast<int>(amount);
	return (upgradedTraits.AI_value - baseTraits.AI_value) * amount;
}

int valueOfCastleUpgrade(const town * currentTown, int * extraCost)
{
	long value = 0;
	const auto & vc = g_game->m_mapHeader.m_victoryCondition;
	if(vc.m_type == VICTORY_UPGRADE_TOWN
		&& vc.m_targetPos == currentTown->getLocation()
		&& !currentTown->hasBuilding(CASTLE_FORT_ID + vc.m_castleLevel, true))
		value = 5000000;
	if(g_game->m_day >= 5)
	{
		int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
		for(short d = 0; d < 14; ++d)
		{
			if(currentTown->getGrowthRate(d) > 0)
			{
				TCreatureType creature = g_dwellingType[tType][d];
				const auto & traits = getCreatureTraits(creature);
				for(int i = 0; i < NUM_RESOURCES; ++i)
					extraCost[i] += traits.cost[i];
				value += traits.AI_value;
			}
		}
	}
	return static_cast<int>(value);
}

const type_horde_effect * getHordeEffectForTown(const town * currentTown, type_building_id building)
{
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	for(int slot = 0; slot < TOWN_HORDE_SLOTS; ++slot)
	{
		if(g_hordeBuildings[slot] == building)
		{
			const auto & eff = g_constHordeEffects[tType][slot];
			return (eff.m_creature != CREATURE_NONE) ? &eff : nullptr;
		}
	}
	return nullptr;
}

long valueOfHorde(const town * currentTown, type_building_id building, const bool * prohibited, int * extraCost)
{
	const type_horde_effect * horde = getHordeEffectForTown(currentTown, building);
	if(!horde || prohibited[horde->m_creature])
		return -1;
	const auto & traits = getCreatureTraits(horde->m_creature);
	for(int i = 0; i < NUM_RESOURCES; ++i)
		extraCost[i] += horde->m_bonus * traits.cost[i];
	return traits.AI_value * horde->m_bonus;
}

long valueOfHordeUpgrade(const town * currentTown, type_building_id building, const bool * prohibited, int * extraCost)
{
	const type_horde_effect * horde = getHordeEffectForTown(currentTown, building);
	if(!horde || currentTown->hasBuilding(static_cast<int>(building) - 1, false) || prohibited[horde->m_creature])
		return -1;
	const auto & traits = getCreatureTraits(horde->m_creature);
	for(int i = 0; i < NUM_RESOURCES; ++i)
		extraCost[i] += horde->m_bonus * traits.cost[i];
	return traits.AI_value * horde->m_bonus;
}

long valueOfHall(const town * currentTown, type_building_id building)
{
	long value = 0;
	if(currentTown->m_threateningHeroes > 0)
		return -1;
	const auto & vc = g_game->m_mapHeader.m_victoryCondition;
	if(vc.m_type == VICTORY_UPGRADE_TOWN
		&& vc.m_targetPos == currentTown->getLocation()
		&& static_cast<int>(building) >= vc.m_hallLevel + HALL_TOWN_ID)
		value = 5000000;
	const playerData & player = g_game->m_players[currentTown->m_owner];
	switch(building)
	{
	case HALL_VILLAGE_ID:
	case HALL_TOWN_ID:    return static_cast<long>(player.m_ai.m_resourceValue[GOLD] * 3500.0 + value);
	case HALL_CITY_ID:    return static_cast<long>(player.m_ai.m_resourceValue[GOLD] * 7000.0 + value);
	case HALL_CAPITOL_ID: return static_cast<long>(player.m_ai.m_resourceValue[GOLD] * 14000.0 + value);
	default:              return value;
	}
}

long valueOfSilo(const town * currentTown, const playerData * player)
{
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	return 7 * aiResourceCost(player, g_siloIncome[tType]);
}

long valueOfBuilding(town * currentTown, type_building_id building, const bool * prohibitedCreatures, int * extraCost)
{
	playerData * player = &g_game->m_players[currentTown->m_owner];
	switch(building)
	{
	case CASTLE_CITADEL_ID:
	case CASTLE_CASTLE_ID:
		return valueOfCastleUpgrade(currentTown, extraCost);
	case HALL_VILLAGE_ID:
	case HALL_TOWN_ID:
	case HALL_CITY_ID:
	case HALL_CAPITOL_ID:
		return valueOfHall(currentTown, building);
	case MARKETPLACE_SILO_ID:
		return currentTown->m_threateningHeroes ? -1 : valueOfSilo(currentTown, player);
	case HORDE_ID:
	case HORDE_2_ID:
		return currentTown->m_threateningHeroes ? -1 : valueOfHorde(currentTown, building, prohibitedCreatures, extraCost);
	case HORDE_UPG_ID:
	case HORDE_2_UPG_ID:
		return currentTown->m_threateningHeroes ? -1 : valueOfHordeUpgrade(currentTown, building, prohibitedCreatures, extraCost);
	case DWELLING_0_ID: case DWELLING_1_ID: case DWELLING_2_ID: case DWELLING_3_ID:
	case DWELLING_4_ID: case DWELLING_5_ID: case DWELLING_6_ID:
		return currentTown->m_threateningHeroes ? -1 : valueOfDwelling(currentTown, static_cast<short>(building - DWELLING_0_ID), prohibitedCreatures, extraCost);
	case DWELLING_0_UPG_ID: case DWELLING_1_UPG_ID: case DWELLING_2_UPG_ID: case DWELLING_3_UPG_ID:
	case DWELLING_4_UPG_ID: case DWELLING_5_UPG_ID: case DWELLING_6_UPG_ID:
		return currentTown->m_threateningHeroes ? -1 : valueOfDwellingUpgrade(currentTown, static_cast<short>(building - DWELLING_0_ID), extraCost);
	default:
		switch(currentTown->m_type)
		{
		case TOWN_RAMPART:
			if(building == EXTRA_1_ID)
			{
				if(g_game->m_day == DAY_OF_WEEK_SUNDAY)
					return static_cast<long>(player->m_resources[GOLD] * player->m_ai.m_resourceValue[GOLD] / 10.0);
			}
			else if(building == SPECIAL_BUILDING_ID)
			{
				return 2 * player->m_ai.m_averageResourceValue;
			}
			break;
		case TOWN_TOWER:
			if(building == EXTRA_0_ID)
				return 100;
			break;
		case TOWN_STRONGHOLD:
			if(building == SPECIAL_BUILDING_ID && currentTown->m_threateningHeroes && currentTown->m_garrisonHeroId >= 0)
				return 5000;
			break;
		case TOWN_NECROPOLIS:
			if(building == EXTRA_0_ID)
			{
				long value = 0;
				for(int i = 0; i < player->m_numHeroes; ++i)
				{
					const hero * h = g_game->getHero(player->m_heroes[i]);
					if(h && h->m_heroClass == classNecromancer)
						value += 1000;
				}
				return value;
			}
			else if(building == SPECIAL_BUILDING_ID)
			{
				return 10;
			}
			break;
		case TOWN_FORTRESS:
			if((building == EXTRA_0_ID || building == EXTRA_1_ID) && currentTown->m_threateningHeroes)
				return currentTown->getArmy().getAIValue() / 20;
			break;
		default:
			break;
		}
		return 0;
	}
}

int64_t getRequirements(const town * currentTown, type_building_id building)
{
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	int64_t requirements = g_bitNumber[building];
	int64_t seen = 0;
	int k = static_cast<int>(building);
	while(k < MAX_BUILDING_TYPE)
	{
		if(requirements & g_bitNumber[k])
		{
			if(!currentTown->isLegalBuilding(static_cast<type_building_id>(k)))
				return 0;
			seen |= g_bitNumber[k];
			requirements |= g_hierarchyMask[tType][k];
			requirements &= ~currentTown->getBuildingMask();
			requirements &= ~seen;
			k = 0;
		}
		else
		{
			++k;
		}
	}
	return seen;
}

void getFullCost(const town * currentTown, int * result, int64_t requirements)
{
	for(int k = 0; k < MAX_BUILDING_TYPE; ++k)
	{
		if(requirements & g_bitNumber[k])
		{
			const int * costs = currentTown->getBuildCostArray(k);
			for(int i = 0; i < NUM_RESOURCES; ++i)
				result[i] += costs[i];
		}
	}
}

void markValues(long * fullValue, long totalValue, int64_t requirements)
{
	for(int k = 0; k < MAX_BUILDING_TYPE; ++k)
	{
		if(requirements & g_bitNumber[k])
			fullValue[k] += totalValue;
	}
}

void moveCreatures(armyGroup * army, TCreatureType type, short amount)
{
	if(!army)
		return;
	if(army->add(type, amount, -1))
		return;
	long weakestValue = -getCreatureTraits(type).AI_value * amount;
	short weakestSlot = -1;
	for(short candidate = 0; candidate < armyGroup::ARMY_GROUP_SLOT_COUNT; ++candidate)
	{
		if(army->m_armies[candidate] == CREATURE_NONE)
			continue;
		long value = -getCreatureTraits(army->m_armies[candidate]).AI_value * army->m_numTroops[candidate];
		if(value > weakestValue)
		{
			weakestValue = value;
			weakestSlot = candidate;
		}
	}
	if(weakestSlot < 0)
		return;
	army->dismiss(weakestSlot);
	army->add(type, amount, weakestSlot);
}

short calculateImprovement(const hero * currentHero, const hero * secondHero)
{
	short improvement = currentHero->getPrimarySkillTotal();
	if(secondHero)
		improvement = static_cast<short>(improvement - secondHero->getPrimarySkillTotal());
	return improvement < 0 ? 0 : improvement;
}

long splitArmy(armyGroup * currentArmy, short index, long limit, short openSlots)
{
	if(limit <= 0)
		return 0;
	auto type = static_cast<TCreatureType>(currentArmy->m_armies[index]);
	int pieces = static_cast<int>(getCreatureTraits(type).AI_value * currentArmy->m_numTroops[index] / limit);
	if(pieces > openSlots + 1)
		pieces = openSlots + 1;
	if(pieces > currentArmy->m_numTroops[index])
		pieces = currentArmy->m_numTroops[index];
	if(pieces <= 1)
		return 0;
	int remaining = pieces;
	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		if(currentArmy->m_armies[slot] == CREATURE_NONE)
		{
			long per = currentArmy->m_numTroops[index] / remaining;
			currentArmy->add(type, static_cast<int>(per), slot);
			currentArmy->m_numTroops[index] -= static_cast<int>(per);
			--remaining;
			if(remaining <= 1)
				return pieces - 1;
		}
	}
	return pieces - 1;
}

void splitArmies(hero * currentHero, const hero * enemyHero, const armyGroup & enemy)
{
	armyGroup & currentArmy = currentHero->m_army;
	int openSlots = 7 - currentArmy.getNumArmies();
	if(openSlots <= 0)
		return;
	long enemyMaxValue = 0;
	int enemyShooterCount = 0;
	long enemyShooterValue = 0;
	float ratio = (enemyHero ? enemyHero->getCombatValueModifier() : 1.0f) / std::max(0.01f, currentHero->getCombatValueModifier());

	for(int k = 0; k < armyGroup::ARMY_GROUP_SLOT_COUNT; ++k)
	{
		int type = enemy.m_armies[k];
		if(type == CREATURE_NONE || enemy.m_numTroops[k] <= 0)
			continue;
		long value = static_cast<long>(enemy.m_numTroops[k] * getCreatureTraits(type).AI_value * ratio);
		if(getCreatureTraits(type).attributes & creatureShootingArmy)
		{
			++enemyShooterCount;
			enemyShooterValue += value;
		}
		if(value > enemyMaxValue)
			enemyMaxValue = value;
	}
	if(enemyMaxValue <= 0)
		return;

	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		int type = currentArmy.m_armies[slot];
		if(type != CREATURE_NONE && (getCreatureTraits(type).attributes & creatureShootingArmy))
		{
			openSlots -= static_cast<int>(splitArmy(&currentArmy, static_cast<short>(slot), enemyMaxValue * 5, static_cast<short>(openSlots)));
			if(openSlots <= 0)
				return;
		}
	}

	if(enemyShooterCount == 0 || enemyShooterValue <= 0)
		return;
	long heroShooterValue = 0;
	long walkerCount = 0;
	for(int m = 0; m < armyGroup::ARMY_GROUP_SLOT_COUNT; ++m)
	{
		int type = currentArmy.m_armies[m];
		if(type == CREATURE_NONE)
			continue;
		if(getCreatureTraits(type).attributes & creatureShootingArmy)
			heroShooterValue += currentArmy.m_numTroops[m] * getCreatureTraits(type).AI_value;
		else
			++walkerCount;
	}
	if(heroShooterValue >= enemyShooterValue)
		return;
	int splitsNeeded = static_cast<int>((enemyShooterCount - heroShooterValue * enemyShooterCount / enemyShooterValue + 1) / 2 - walkerCount);
	if(splitsNeeded <= 0)
		return;
	if(splitsNeeded < openSlots)
		openSlots = splitsNeeded;
	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		int type = currentArmy.m_armies[slot];
		if(type == CREATURE_NONE || (getCreatureTraits(type).attributes & creatureShootingArmy))
			continue;
		openSlots -= static_cast<int>(splitArmy(&currentArmy, static_cast<short>(slot), enemyMaxValue, static_cast<short>(openSlots)));
		if(openSlots <= 0)
			return;
	}
}

void markDangerZonesForEnemy(const hero * ourHero, hero * enemyHero, long * dangerZones)
{
	if(!ourHero || !enemyHero || !enemyHero->isOnMap() || !g_searchArray)
		return;
	long value = aiValueOfCombat(ourHero, enemyHero, enemyHero->m_army, nullptr, nullptr);
	if(value < 0)
	{
		int mobility = enemyHero->getMobility(0) + 300;
		type_point start = enemyHero->getLocation();
		type_point target(-1, -1, -1);
		g_searchArray->seedPosition(enemyHero, start, target, mobility,
			enemyHero->m_inBoat ? 1 : 0, const_AI_enemy_search, mobility, 0);
		for(long vi = g_searchArray->getVisitedCount(); vi-- > 0;)
		{
			const type_point & pt = g_searchArray->getVisitedCell(vi)->m_point;
			if(value >= -500000000)
				getDangerCell(dangerZones, pt) += value;
			else
				getDangerCell(dangerZones, pt) = -1000000000;
		}
	}
}

long markDestinations(hero * currentHero, long maxDistance, searchArray * currentSearchArray,
	unsigned short * friendlyDistances, type_search_type searchType)
{
	long levelSize = static_cast<long>(g_mapWidth) * static_cast<long>(g_mapHeight);
	searchArray friendlySearch;
	long movePoints = currentHero->m_movePoints;
	long heroDanger = currentSearchArray->getDangerValue(currentHero->getLocation());

	currentSearchArray->seedPosition(currentHero, currentHero->getLocation(), type_point(-1, -1, -1),
		static_cast<int>(maxDistance), currentHero->m_inBoat ? 1 : 0, searchType, static_cast<int>(movePoints), 0);

	playerData * curPlayer = ctx().currentPlayerPtr;
	if(!curPlayer)
		return heroDanger;

	for(int i = 0; i < curPlayer->m_numHeroes; ++i)
	{
		hero * friendly = g_game->getHero(curPlayer->m_heroes[i]);
		if(!friendly || friendly == currentHero || !friendly->isOnMap())
			continue;
		pathCell * friendCell = currentSearchArray->getCell(friendly->getLocation(), false);
		if(!friendCell || !friendCell->m_visited)
			continue;

		type_point point = friendly->m_pathTarget;
		unsigned short extraCost = 0;
		if(!isPointInMap(point))
		{
			point = friendly->getLocation();
		}
		else
		{
			extraCost = static_cast<unsigned short>(std::max(0, friendly->m_targetDistance));
			if(extraCost > friendly->m_movePoints)
				extraCost = 0;
			else
				extraCost = static_cast<unsigned short>(extraCost - friendly->m_movePoints);
		}
		NewmapCell * targetCell = g_game->getCell(point);
		if(!targetCell)
			continue;
		friendlySearch.seedPosition(friendly, point, type_point(-1, -1, -1),
			friendly->m_maxMovePoints, targetCell->m_groundSet == eTerrainWater ? 1 : 0,
			const_AI_allied_search, friendly->m_maxMovePoints, 0);

		for(long j = friendlySearch.getVisitedCount(); j-- > 0;)
		{
			pathCell * visited = friendlySearch.getVisitedCell(j);
			if(currentHero->isInPatrolRadius(visited->m_point))
			{
				long index = visited->m_point.m_z * levelSize + visited->m_point.m_y * g_mapWidth + visited->m_point.m_x;
				unsigned short cost = static_cast<unsigned short>(std::min<long>(65535L, static_cast<long>(visited->m_cost) + extraCost));
				if(cost < friendlyDistances[index])
					friendlyDistances[index] = cost;
			}
		}
	}
	return heroDanger;
}

void checkHolyGrail(const hero * currentHero, const searchArray * currentSearchArray,
	std::vector<HeroDestination> & destinations, const unsigned short * friendlyDistances)
{
	playerData * player = &g_game->m_players[currentHero->m_owner];
	if(!isPointInMap(player->m_puzzleGuess))
		return;
	HeroDestination point;
	point.m_point = player->m_puzzleGuess;
	point.m_isCritical = 0;
	pathCell * guessCell = currentSearchArray->getCell(point.m_point, false);
	if(!guessCell || !guessCell->m_visited)
		return;
	NewmapCell * mapCell = g_game->getCell(point.m_point);
	if(!mapCell)
		return;
	if((mapCell->m_type == HERO && mapCell->m_isTrigger) && mapCell->m_extraInfo != currentHero->m_id)
		return;
	if(!currentHero->isInPatrolRadius(point.m_point))
		return;
	point.m_moveCost = guessCell->m_cost;
	long idx = (static_cast<long>(point.m_point.m_z) * g_mapHeight + point.m_point.m_y) * g_mapWidth + point.m_point.m_x;
	if(point.m_moveCost > friendlyDistances[idx])
		return;
	if(g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_BUILD_GRAIL)
		point.m_value = 5000000;
	else
		point.m_value = aiGetValueOfArtifact(type_artifact(ARTIFACT_HOLY_GRAIL), currentHero->m_owner);
	point.m_moveCost = max(point.m_moveCost, static_cast<long>(currentHero->getMobility(0) + currentHero->m_movePoints));
	if(point.m_value > 0)
		destinations.push_back(point);
}

long findAllDestinations(hero * currentHero, searchArray * currentSearchArray,
	std::vector<HeroDestination> & destinations, long maxDistance,
	unsigned char hiringHero, unsigned char allowSpells, unsigned char exploreMode)
{
	long levelSize = static_cast<long>(g_mapWidth) * static_cast<long>(g_mapHeight);
	long levelCells = static_cast<long>(g_game->getNumMapLevels()) * levelSize;
	std::vector<unsigned short> friendlyDistances(static_cast<size_t>(levelCells), 0xffff);

	type_search_type searchType = allowSpells ? const_AI_search : const_AI_alternate_search;
	long currentValue = markDestinations(currentHero, maxDistance, currentSearchArray, friendlyDistances.data(), searchType);

	unsigned char protectingTown = 0;
	int townId = g_game->getTownId(currentHero->m_x, currentHero->m_y, currentHero->m_z);
	if(townId >= 0)
	{
		town * currentTown = g_game->getTown(townId);
		if(currentTown && currentTown->m_threateningHeroes > 0)
		{
			protectingTown = 1;
			if(currentTown->m_threateningHeroes > 1)
				return currentValue;
		}
	}

	const playerData * curPlayer = ctx().currentPlayerPtr;
	for(long j = currentSearchArray->getVisitedCount(); j-- > 0;)
	{
		if(ctx().actionSink && ctx().actionSink->isCancelled())
			break;
		pathCell * cell = currentSearchArray->getVisitedCell(j);
		if(!allowSpells && cell->m_cost < cell->m_adjustedCost)
			continue;
		NewmapCell * mapCell = g_game->getCell(cell->m_point);
		if(!mapCell)
			continue;
		if(!mapCell->m_isTrigger)
		{
			if((getMapExtraWithMonster(cell->m_point) & ctx().curPlayerBit)
				|| !curPlayer || curPlayer->m_numTowns == 0)
				continue;
		}
		if(!currentHero->isInPatrolRadius(cell->m_point))
			continue;

		// Respect simultaneous-turn contact restrictions
		if(ctx().actionSink && mapCell->m_isTrigger && mapCell->m_owner >= 0
			&& !g_game->onSameTeam(mapCell->m_owner, currentHero->m_owner)
			&& !ctx().actionSink->isContactAllowed(mapCell->m_owner))
			continue;

		HeroDestination point;
		point.m_isCritical = 0;
		if(protectingTown)
		{
			if(mapCell->m_type != HERO)
				continue;
			hero * other = g_game->getHero(mapCell->m_extraInfo);
			if(!other || g_game->onSameTeam(other->m_owner, currentHero->m_owner))
				continue;
			if(static_cast<int>(cell->m_cost) > currentHero->m_movePoints)
				continue;
			point.m_isCritical = 1;
		}

		point.m_point = cell->m_point;
		point.m_moveCost = cell->m_cost;
		if(point.m_point == currentHero->getLocation())
			continue;

		int objType = std::clamp(mapCell->m_type, 0, ADVENTURE_OBJECT_TRAIT_COUNT - 1);
		long fIdx = point.m_point.m_z * levelSize + point.m_point.m_y * g_mapWidth + point.m_point.m_x;
		if(g_oneUseEvents[objType] && point.m_moveCost > friendlyDistances[static_cast<size_t>(fIdx)])
			continue;

		point.m_moveCost = cell->m_adjustedCost;
		if(hiringHero)
			point.m_moveCost = 10000;

		if(!(getMapExtraWithMonster(point.m_point) & ctx().curPlayerBit) && curPlayer && curPlayer->m_numTowns > 0)
		{
			point.m_value = exploreMode ? 100000 : 100;
		}
		else
		{
			point.m_value = aiValueOfEvent(currentHero, point.m_point, point.m_moveCost);
			if(point.m_value <= 0 && (point.m_value != 0 || currentValue >= 0))
				continue;
		}
		destinations.push_back(point);
	}

	if(!protectingTown)
		checkHolyGrail(currentHero, currentSearchArray, destinations, friendlyDistances.data());
	return currentValue;
}

void markStrategicMap(hero * currentHero, long * strategicMap, const std::vector<HeroDestination> & destinations)
{
	searchArray localSearch;
	long levelSize = static_cast<long>(g_mapWidth) * static_cast<long>(g_mapHeight);

	for(const auto & point : destinations)
	{
		NewmapCell * cell = g_game->getCell(point.m_point);
		if(!cell)
			continue;
		int type = std::clamp(cell->m_type, 0, ADVENTURE_OBJECT_TRAIT_COUNT - 1);
		if(!(getMapExtraWithMonster(point.m_point) & ctx().curPlayerBit))
		{
			strategicMap[point.m_point.m_z * levelSize + point.m_point.m_y * g_mapWidth + point.m_point.m_x] += point.m_value;
			continue;
		}

		unsigned char wasTrigger = cell->m_isTrigger;
		bool blocks = akAdvObjectTypeTraits[type].m_blocksLanding != 0;
		if(blocks)
			cell->m_isTrigger = 0;

		tagRECT rect;
		rect.left = max(0L, static_cast<long>(point.m_point.m_x) - 5);
		rect.top = max(0L, static_cast<long>(point.m_point.m_y) - 5);
		rect.right = min(static_cast<long>(point.m_point.m_x) + 6, static_cast<long>(g_mapWidth));
		rect.bottom = min(static_cast<long>(point.m_point.m_y) + 6, static_cast<long>(g_mapHeight));
		localSearch.setRectangle(rect);
		localSearch.seedPosition(currentHero, point.m_point, type_point(-1, -1, -1), 500,
			cell->m_groundSet == eTerrainWater ? 1 : 0, const_AI_treasure_search, 59999, 0);

		short nearbyCost = 0;
		if(blocks)
		{
			cell->m_isTrigger = wasTrigger;
			short topX = static_cast<short>(max(0L, static_cast<long>(point.m_point.m_x) - 1));
			short topY = static_cast<short>(max(0L, static_cast<long>(point.m_point.m_y) - 1));
			short stopX = static_cast<short>(min(static_cast<long>(point.m_point.m_x) + 2, static_cast<long>(g_mapWidth)));
			short stopY = static_cast<short>(min(static_cast<long>(point.m_point.m_y) + 2, static_cast<long>(g_mapHeight)));
			type_point pt;
			pt.m_z = point.m_point.m_z;
			for(pt.m_x = topX; pt.m_x < stopX; ++pt.m_x)
			{
				for(pt.m_y = topY; pt.m_y < stopY; ++pt.m_y)
				{
					pathCell * nearby = localSearch.getCell(pt, false);
					if(nearby && nearby->m_cost > nearbyCost)
						nearbyCost = static_cast<short>(nearby->m_cost);
				}
			}
		}

		for(long j = localSearch.getVisitedCount(); j-- > 0;)
		{
			pathCell * visited = localSearch.getVisitedCell(j);
			long value = (visited->m_cost <= nearbyCost)
				? point.m_value
				: (point.m_value * 300 / (visited->m_cost - nearbyCost + 300));
			strategicMap[visited->m_point.m_z * levelSize + visited->m_point.m_y * g_mapWidth + visited->m_point.m_x] += value;
		}
	}
}

void unblockLith(hero * currentHero, HeroDestination & destination, long & bestDistance)
{
	NewmapCell * cell = g_game->getCell(currentHero->getLocation());
	if(!cell || !cell->m_isTrigger)
		return;
	if(cell->m_type == TOWN)
	{
		town * t = g_game->getTown(cell->m_extraInfo);
		if(t && t->m_owner == currentHero->m_owner)
			return;
	}
	if(cell->m_type == SANCTUARY)
		return;

	long closest = 0;
	type_point point;
	point.m_z = currentHero->m_z;
	for(int dir = 0; dir < MAP_DIRECTION_COUNT; ++dir)
	{
		point.m_x = static_cast<short>(currentHero->m_x + g_normalDirTable[dir].m_x);
		point.m_y = static_cast<short>(currentHero->m_y + g_normalDirTable[dir].m_y);
		if(!isPointInMap(point))
			continue;
		const NewmapCell * nc = g_game->getCell(point);
		if(!nc || nc->m_isTrigger || (getMapExtraWithMonster(point) & MAP_EXTRA_MONSTER))
			continue;
		pathCell * pc = g_searchArray->getCell(point, false);
		if(!pc || !pc->m_visited)
			continue;
		if(destination.m_point.m_x >= 0 && closest <= pc->m_cost)
			continue;
		if(g_searchArray->getDangerValue(point) < 0)
			continue;
		closest = pc->m_cost;
		destination.m_point = point;
		destination.m_isCritical = 0;
		bestDistance = 0;
	}
}

int netValueOfLocation(hero * currentHero, HeroDestination & destination, long * strategicMap,
	pathCell * currentPathCell, searchArray * currentSearchArray)
{
	type_point point = destination.m_point;
	NewmapCell * cell = g_game->getCell(point);
	if(!cell)
		return 0;
	int type = std::clamp(cell->m_type, 0, ADVENTURE_OBJECT_TRAIT_COUNT - 1);
	if(cell->m_isTrigger && akAdvObjectTypeTraits[type].m_blocksLanding && (getMapExtraWithMonster(point) & ctx().curPlayerBit))
	{
		if(isPointInMap(currentPathCell->m_lastPoint))
		{
			point = currentPathCell->m_lastPoint;
			destination.m_moveCost -= currentPathCell->m_cost;
			if(pathCell * prevCell = currentSearchArray->getCell(point, false))
			{
				currentPathCell = prevCell;
				destination.m_moveCost += currentPathCell->m_cost;
			}
		}
	}

	long value = getDangerCell(strategicMap, point) + currentPathCell->m_barrierValue;
	if(currentPathCell->m_dangerValue <= -500000000 && value >= 5000000)
		currentPathCell->m_dangerValue = -2500000;
	if(value >= -500000000)
		value += currentPathCell->m_dangerValue;

	type_point monsterPos;
	if(!akAdvObjectTypeTraits[type].m_blocksLanding)
	{
		point = destination.m_point;
		if(g_game->findAdjacentMonster(point, monsterPos, point))
		{
			if(currentPathCell->m_monster != monsterPos && value >= -500000000)
				value += aiValueOfEvent(currentHero, monsterPos, destination.m_moveCost);
		}
	}

	if(destination.m_point == currentHero->m_pathTarget)
	{
		value = (value < 0) ? static_cast<long>(static_cast<float>(value) / 1.5f)
			: static_cast<long>(static_cast<float>(value) * 1.5f);
		value += 20;
		if(currentHero->m_targetIsCritical)
			destination.m_isCritical = 1;
		return static_cast<int>(value);
	}

	int factor = random(1, 25) + 75;
	if(value <= 0)
		value = static_cast<long>(100.0 / factor * value);
	else
	{
		value = factor * value / 100;
		if(value < 1)
			value = 1;
	}
	return static_cast<int>(value);
}

long totalArtifactValue(hero * candidate, long playerId)
{
	long total = 0;
	for(int slot = 0; slot < HERO_BACKPACK_CAPACITY; ++slot)
		total += aiGetValueOfArtifact(candidate->getBackpack(slot), playerId);
	for(int slot = 0; slot < kNumAllArtifactSlots; ++slot)
		total += aiGetValueOfArtifact(candidate->getArtifact(static_cast<TArtifactSlot>(slot)), playerId);
	return total;
}

town * getShipyardTown(const playerData * player, long x, long y, long z)
{
	for(int i = 0; i < player->m_numTowns; ++i)
	{
		town * t = g_game->getTown(player->m_townIds[i]);
		if(t && t->m_boatX == x && t->m_boatY == y && t->m_z == z)
			return t;
	}
	return nullptr;
}

int getMapShipyardVcmiId(const playerData * player, long x, long y, long z)
{
	for(const auto & pt : player->m_shipyards)
	{
		if(pt.m_z == z)
		{
			const NewmapCell * cell = g_game->getCell(pt);
			if(cell && cell->m_shipyardBoatX == x && cell->m_shipyardBoatY == y)
				return cell->m_vcmiObjectId;
		}
	}
	return -1;
}

long valueOfHiring(town * currentTown, hero * candidate, searchArray & currentSearchArray)
{
	short playerId = currentTown->m_owner;
	playerData * player = &g_game->m_players[playerId];
	armyGroup heroArmy = candidate->m_army;
	armyGroup townArmy = currentTown->getArmy();
	type_AI_creature_purchaser purchaser(playerId, currentTown);

	// Temporarily suppress action sink during speculative hiring simulation
	IRetailAdventureActionSink * savedSink = ctx().actionSink;
	ctx().actionSink = nullptr;

	candidate->m_turnExperienceToRvRatio = 0.0;
	candidate->m_owner = static_cast<signed char>(playerId);
	long savedResources[NUM_RESOURCES];
	std::memcpy(savedResources, player->m_resources, sizeof(savedResources));
	short savedPop[14];
	std::memcpy(savedPop, currentTown->m_population, sizeof(savedPop));
	player->m_resources[GOLD] -= g_heroGoldCost;

	unsigned char hasAlliance = (candidate->isWieldingArtifact(ARTIFACT_ANGELIC_ALLIANCE)
		|| player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE)) ? 1 : 0;
	purchaser.doSwap(candidate, &townArmy, nullptr, hasAlliance);
	purchaser.doPurchase(&candidate->m_army, static_cast<short>(candidate->getMorale(0, 0, 1)),
		&townArmy, player->m_resources, false, hasAlliance);

	std::vector<HeroDestination> destinations;
	short savedX = candidate->m_x, savedY = candidate->m_y, savedZ = candidate->m_z;
	bool savedOnMap = candidate->m_onMap;
	candidate->m_x = currentTown->m_x;
	candidate->m_y = currentTown->m_y;
	candidate->m_z = currentTown->m_z;
	candidate->m_onMap = true;
	findAllDestinations(candidate, &currentSearchArray, destinations, 0x7fff, 1, 0, 0);

	std::vector<pathCell *> monsters;
	long totalValue = 0;
	for(const auto & destination : destinations)
	{
		pathCell * cell = currentSearchArray.getCell(destination.m_point, false);
		NewmapCell * mapCell = g_game->getCell(destination.m_point);
		if(!cell || !mapCell) continue;
		if(mapCell->m_type == HERO && mapCell->m_isTrigger)
		{
			const hero * h = g_game->getHero(mapCell->m_extraInfo);
			if(h && h->m_owner == playerId)
			{
				cell->m_barrierValue = destination.m_value;
				continue;
			}
		}
		if(cell->m_barrierValue < 0 && cell->m_monster.m_x < 255 && isPointInMap(cell->m_monster))
		{
			pathCell * monsterCell = currentSearchArray.getCell(cell->m_monster, false);
			if(monsterCell)
			{
				if(monsterCell->m_visited)
				{
					monsters.push_back(monsterCell);
					monsterCell->m_visited = 0;
				}
				monsterCell->m_barrierValue += destination.m_value;
			}
		}
		else
		{
			totalValue += destination.m_value;
		}
	}
	for(pathCell * monsterCell : monsters)
	{
		if(monsterCell->m_barrierValue > 0)
			totalValue += monsterCell->m_barrierValue;
	}

	long heroesTouched = 1;
	long bestHeroValue = 0;
	for(int hi = 0; hi < player->m_numHeroes; ++hi)
	{
		const hero * other = g_game->getHero(player->m_heroes[hi]);
		if(!other || !other->isOnMap() || other->m_z != candidate->m_z)
			continue;
		pathCell * cell = currentSearchArray.getCell(other->getLocation(), false);
		if(cell && cell->m_visited)
		{
			++heroesTouched;
			long val = cell->m_barrierValue;
			if(cell->m_monster.m_x < 255 && isPointInMap(cell->m_monster))
			{
				pathCell * mc = currentSearchArray.getCell(cell->m_monster, false);
				if(mc && mc->m_barrierValue < 0)
					val += mc->m_barrierValue;
			}
			if(val > bestHeroValue)
				bestHeroValue = val;
		}
	}

	candidate->m_owner = -1;
	candidate->m_army = heroArmy;
	candidate->m_x = savedX;
	candidate->m_y = savedY;
	candidate->m_z = savedZ;
	candidate->m_onMap = savedOnMap;
	std::memcpy(player->m_resources, savedResources, sizeof(savedResources));
	std::memcpy(currentTown->m_population, savedPop, sizeof(savedPop));
	ctx().actionSink = savedSink;
	return (bestHeroValue + totalValue) / heroesTouched;
}

bool considerHiring(long playerId, hero * candidate)
{
	playerData & player = g_game->m_players[playerId];
	long total = totalArtifactValue(candidate, playerId);
	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		int type = candidate->m_army.m_armies[slot];
		if(type != CREATURE_NONE && candidate->m_army.m_numTroops[slot] > 0)
		{
			const int * creatureCost = getCreatureTraits(type).cost;
			double troops = candidate->m_army.m_numTroops[slot];
			for(int r = 0; r < NUM_RESOURCES; ++r)
				total = static_cast<long>(creatureCost[r] * player.m_ai.m_resourceValue[r] * troops + total);
		}
	}

	town * bestTown = nullptr;
	searchArray currentSearchArray;
	long bestValue = static_cast<long>(static_cast<double>(player.m_numHeroes) * player.m_ai.m_resourceValue[GOLD] * g_heroGoldCost);
	if(bestValue > total && player.m_resources[GOLD] < player.m_numHeroes * g_heroGoldCost)
		return false;

	for(int i = 0; i < player.m_numTowns; ++i)
	{
		town * currentTown = g_game->getTown(player.m_townIds[i]);
		if(!currentTown || currentTown->m_visitingHeroId >= 0)
			continue;
		long value = total;
		if(!currentTown->hasBuilding(TAVERN_ID, true))
		{
			if(!currentTown->canBuild(TAVERN_ID) || !canBuyTownBuilding(currentTown, TAVERN_ID))
				continue;
			value -= aiResourceCost(playerId, currentTown->getBuildCostArray(TAVERN_ID));
		}
		value += valueOfHiring(currentTown, candidate, currentSearchArray);
		if(value > bestValue)
		{
			bestValue = value;
			bestTown = currentTown;
		}
	}
	if(!bestTown)
		return false;
	if(!bestTown->hasBuilding(TAVERN_ID, true))
	{
		if(!bestTown->buyBuilding(TAVERN_ID))
			return false;
		if(player.m_resources[GOLD] < g_heroGoldCost)
			return false;
	}
	return bestTown->hire(candidate, static_cast<int>(playerId));
}

long getFullValue(const hero * ourHero)
{
	type_spellvalue caster(ourHero);
	long value = 0;
	for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
	{
		int creature = ourHero->m_army.m_armies[i];
		if(creature != CREATURE_NONE && ourHero->m_army.m_numTroops[i] > 0)
		{
			unsigned char hasAlliance = (ourHero->m_owner >= 0 && g_game)
				? (g_game->m_players[ourHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0)
				: (ourHero->isWieldingArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0);
			int morale = ourHero->m_army.getArmyMorale(i, ourHero, nullptr, -1, hasAlliance, 1);
			int luck = ourHero->m_army.getArmyLuck(i, ourHero, nullptr, -1, 1);
			value = static_cast<long>(
				(aiValueOfMorale(0, morale) + 1.0)
				* (aiValueOfLuck(0, luck) + 1.0)
				* (getCreatureTraits(creature).AI_value * ourHero->m_army.m_numTroops[i])
				+ value);
		}
	}
	value = static_cast<long>(value * ourHero->getCombatValueModifier());
	value += caster.getBestSpellValue(SPELL_VALUE_CLASS_MASK ^ SPELL_VALUE_SPECIAL);
	value += caster.getBestSpellValue(SPELL_VALUE_SPECIAL);

	for(int slot = 0; slot < kNumAllArtifactSlots; ++slot)
	{
		type_artifact art = ourHero->getArtifact(static_cast<TArtifactSlot>(slot));
		if(art.m_artifactId != ARTIFACT_NONE)
			value += aiGetValueOfArtifact(art, ourHero, 1, 1);
	}
	return value;
}

long removeNegativeArtifacts(hero * ourHero)
{
	long bestValue = getFullValue(ourHero);
	if(ourHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
		return bestValue;
	for(int slot = 0; slot < 17; ++slot)
	{
		type_artifact art = ourHero->getArtifact(static_cast<TArtifactSlot>(slot));
		if(art.m_artifactId != ARTIFACT_NONE)
		{
			ourHero->removeArtifact(slot);
			long value = getFullValue(ourHero);
			if(value <= bestValue)
			{
				ourHero->equipArtifact(art, slot);
			}
			else
			{
				ourHero->addToBackpack(art, -1);
				bestValue = value;
				if(ourHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
					return bestValue;
			}
		}
	}
	return bestValue;
}

unsigned char addArtifact(hero * ourHero, type_artifact artifact, long * baseValue,
	hero * sourceHero, long sourceSlot, long * sourceValue, long bestChange)
{
	if(ourHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
		return 0;

	int bestSlot = 19;
	long bestValue = *baseValue;
	long bestSourceValue = sourceValue ? *sourceValue : 0;
	unsigned char bestIsSwap = 0;

	for(int slot = 0; slot < 17; ++slot)
	{
		if(!ourHero->canReplaceArtifactInSlot(artifact.m_artifactId, slot))
			continue;
		type_artifact oldArtifact = ourHero->getArtifact(static_cast<TArtifactSlot>(slot));
		long value = 0;
		unsigned char isSwap = 0;
		long newSourceValue = sourceValue ? *sourceValue : 0;

		if(oldArtifact.m_artifactId != ARTIFACT_NONE)
		{
			ourHero->removeArtifact(slot);
			if(sourceHero && sourceValue && sourceHero->canReplaceArtifactInSlot(oldArtifact.m_artifactId, static_cast<int>(sourceSlot)))
			{
				sourceHero->equipArtifact(oldArtifact, static_cast<int>(sourceSlot));
				newSourceValue = getFullValue(sourceHero);
				if(newSourceValue > *sourceValue)
				{
					value = newSourceValue - *sourceValue;
					isSwap = 1;
				}
				sourceHero->removeArtifact(static_cast<int>(sourceSlot));
			}
		}

		ourHero->equipArtifact(artifact, slot);
		long newValue = getFullValue(ourHero);
		value += newValue - *baseValue;
		ourHero->removeArtifact(slot);
		if(oldArtifact.m_artifactId != ARTIFACT_NONE)
			ourHero->equipArtifact(oldArtifact, slot);

		if(value > bestChange)
		{
			bestValue = newValue;
			bestChange = value;
			bestSlot = slot;
			bestSourceValue = newSourceValue;
			bestIsSwap = isSwap;
		}
		if(oldArtifact.m_artifactId == ARTIFACT_NONE)
			break;
	}

	if(bestSlot >= 19)
		return 0;

	type_artifact oldArtifact = ourHero->getArtifact(static_cast<TArtifactSlot>(bestSlot));
	if(oldArtifact.m_artifactId != ARTIFACT_NONE)
	{
		ourHero->removeArtifact(bestSlot);
		if(bestIsSwap && sourceHero && sourceValue)
		{
			sourceHero->equipArtifact(oldArtifact, static_cast<int>(sourceSlot));
			*sourceValue = bestSourceValue;
		}
		else
		{
			ourHero->addToBackpack(oldArtifact, -1);
		}
	}
	ourHero->equipArtifact(artifact, bestSlot);
	*baseValue = bestValue;
	return 1;
}

void buildPathSteps(hero * currentHero, searchArray * currentSearchArray,
	std::vector<pathCell> & path, HeroDestination & destination)
{
	path.clear();
	currentSearchArray->buildPath(currentHero, 99999);
	long i = currentSearchArray->getPathSteps();
	if(i == 0)
	{
		currentHero->m_movePoints = 0;
		return;
	}
	while(i-- > 0)
	{
		const pathCell * pc = currentSearchArray->getStepCell(i);
		if(pc->m_flying
			&& (std::abs(pc->m_point.m_x - pc->m_lastPoint.m_x) > 1
				|| std::abs(pc->m_point.m_y - pc->m_lastPoint.m_y) > 1
				|| pc->m_point.m_z != pc->m_lastPoint.m_z))
		{
			destination.m_point = pc->m_lastPoint;
			currentHero->m_pathTarget = pc->m_lastPoint;
			return;
		}
		path.push_back(*pc);
	}
}

unsigned char checkMoveSpell(hero * currentHero, const std::vector<pathCell> & path,
	long step, SpellID spell, unsigned char alreadyActive)
{
	size_t i = static_cast<size_t>(step);
	for(; i < path.size(); ++i)
		if(path[i].m_canStop)
			break;
	if(i == path.size())
	{
		if(step == 0)
			currentHero->m_movePoints = 0;
		return 0;
	}
	long moveCost = path[i].m_cost;
	if(step > 0)
		moveCost -= path[static_cast<size_t>(step - 1)].m_cost;
	if(currentHero->m_movePoints < moveCost)
	{
		if(step == 0)
			currentHero->m_movePoints = 0;
		return 0;
	}
	if(!alreadyActive && ctx().actionSink)
	{
		if(ctx().actionSink->castAdventureSpell(currentHero->m_id, spell, currentHero->getLocation()))
			ctx().actionSink->resyncFromVCMI();
	}
	return 1;
}

unsigned char attemptTeleport(hero * currentHero, const std::vector<pathCell> & path, long step)
{
	if(step < 0 || static_cast<size_t>(step) >= path.size())
		return 0;
	if(!path[static_cast<size_t>(step)].m_lastCanStop)
		return 0;
	if(!currentHero->spellIsAvailable(SPELL_DIMENSION_DOOR))
		return 0;
	if(currentHero->getSpecialTerrain() == MAGIC_TERRAIN_CURSED_GROUND)
		return 0;

	int manaCost = currentHero->getManaCost(SPELL_DIMENSION_DOOR);
	if(manaCost + 20 > currentHero->m_mana)
		return 0;

	TSkillMastery mastery = currentHero->getSpellLevel(SPELL_DIMENSION_DOOR);
	if(currentHero->m_dWalkSpellsCast >= akSpellTraits[SPELL_DIMENSION_DOOR].m_mastery_bonus[mastery])
	{
		if(path[static_cast<size_t>(step)].m_dimensionDoor)
		{
			if(step == 0)
				currentHero->m_movePoints = 0;
			return 1;
		}
		return 0;
	}

	long castsRemaining = std::clamp<long>((currentHero->m_mana - 20) / std::max(1, manaCost), 1, 6);
	const NewmapCell * targetCell = g_game->getCell(currentHero->getTarget());
	bool atManaSource = targetCell && (targetCell->m_type == MAGIC_WELL || targetCell->m_type == MAGIC_SPRING);
	long threshold = g_constTeleportThresholds[castsRemaining - 1] * currentHero->m_maxMovePoints / 100;
	if(atManaSource && castsRemaining > 1)
		threshold = 200;

	unsigned char inBoat = currentHero->m_inBoat ? 1 : 0;
	long pathIndex = step - 1;
	long destinationIndex = -1;
	type_point startPoint = currentHero->getLocation();
	long bestSavings = 0;

	do
	{
		unsigned char willTeleport = 0;
		long startCost = (pathIndex < 0) ? 200 : (path[static_cast<size_t>(pathIndex)].m_cost + 200);
		long savings = 0;
		long candidateDestination = -1;
		for(long i = pathIndex + 1; i < static_cast<long>(path.size()); ++i)
		{
			const auto & pc = path[static_cast<size_t>(i)];
			if(pc.m_dimensionDoor)
				willTeleport = 1;
			if(!pc.m_canStop)
				continue;
			if(std::abs(pc.m_point.m_x - startPoint.m_x) > 9
				|| std::abs(pc.m_point.m_y - startPoint.m_y) > 8
				|| pc.m_point.m_z != startPoint.m_z)
				continue;
			const NewmapCell * c = g_game->getCell(pc.m_point);
			if(c && c->m_isTrigger)
				continue;
			if(pc.m_inBoat != inBoat)
				continue;

			savings = static_cast<long>(pc.m_cost) - startCost;
			if(atManaSource && savings > 0 && static_cast<size_t>(i + 2) == path.size())
				willTeleport = 1;
			if(!willTeleport && savings < threshold)
				continue;
			candidateDestination = i;
		}

		if(pathIndex < step && candidateDestination < 0)
			return 0;

		if(destinationIndex < 0 || savings > bestSavings)
		{
			if(pathIndex >= step)
				return 0;
			bestSavings = savings;
			destinationIndex = candidateDestination;
		}

		for(++pathIndex; pathIndex < destinationIndex; ++pathIndex)
		{
			const auto & pc = path[static_cast<size_t>(pathIndex)];
			if(!pc.m_canStop || pc.m_dimensionDoor)
			{
				pathIndex = destinationIndex;
				break;
			}
			if(pc.m_point.m_z == startPoint.m_z && pc.m_inBoat == inBoat)
			{
				startPoint = pc.m_point;
				break;
			}
		}
	} while(pathIndex < destinationIndex);

	if(destinationIndex < 0)
		return 0;

	type_point destination = path[static_cast<size_t>(destinationIndex)].m_point;
	if(ctx().actionSink)
	{
		if(ctx().actionSink->castAdventureSpell(currentHero->m_id, SPELL_DIMENSION_DOOR, destination))
		{
			ctx().actionSink->resyncFromVCMI();
			return 1;
		}
		return 0;
	}
	currentHero->m_x = destination.m_x;
	currentHero->m_y = destination.m_y;
	currentHero->m_z = destination.m_z;
	currentHero->useSpell(manaCost);
	++currentHero->m_dWalkSpellsCast;
	return 1;
}

} // namespace

// ============================================================================
// Public Initialization & Utilities
// ============================================================================

void aiEnsureInitialized()
{
	std::call_once(g_aiInitOnce, initOnceImpl);
}

void aiInitializeContextPlayers()
{
	aiEnsureInitialized();
	if(ctx().aiPlayersPtr)
	{
		for(short i = 0; i < NUM_PLAYERS; ++i)
			ctx().aiPlayersPtr[i].init(i);
	}
}

bool canBuyTownBuilding(const town * currTown, int buildingId)
{
	if(!currTown || !g_game || currTown->m_owner < 0 || currTown->m_owner >= NUM_PLAYERS)
		return false;
	const playerData & player = g_game->m_players[currTown->m_owner];
	const int * cost = currTown->getBuildCostArray(buildingId);
	for(int r = 0; r < NUM_RESOURCES; ++r)
		if(player.m_resources[r] < cost[r])
			return false;
	return true;
}

// ============================================================================
// type_AI_player Implementation
// ============================================================================

void type_AI_player::init(short newTeam)
{
	m_team = newTeam;
	m_magusHutValue = 0;
	std::memset(m_reservedFunds, 0, sizeof(m_reservedFunds));
	std::memset(m_resourceSupply, 0, sizeof(m_resourceSupply));
	std::memset(m_resourceDemand, 0, sizeof(m_resourceDemand));
	const double kDefaultResVal[NUM_RESOURCES] = { 125.0, 250.0, 125.0, 250.0, 250.0, 250.0, 1.0 };
	std::memcpy(m_resourceValue, kDefaultResVal, sizeof(m_resourceValue));
}

float type_AI_player::getAttackBonus(short player)
{
	if(player < 0 || !g_game)
		return 0.0f;
	if(g_game->isHuman(player))
		return ctx().attackHumanBonus;
	return ctx().attackComputerBonus;
}

void type_AI_player::setAttackBonuses(float computerBonus, float humanBonus)
{
	ctx().attackComputerBonus = computerBonus;
	ctx().attackHumanBonus = humanBonus;
}

long type_AI_player::getResourceValue(const int * resources) const
{
	long value = 0;
	for(int r = 0; r < NUM_RESOURCES; ++r)
		value = static_cast<long>(value + resources[r] * m_resourceValue[r]);
	return value;
}

void type_AI_player::calculateDemand()
{
	if(!g_game || m_team < 0 || m_team >= NUM_PLAYERS)
		return;
	playerData * player = &g_game->m_players[m_team];
	std::memset(m_resourceSupply, 0, sizeof(m_resourceSupply));
	std::memset(m_resourceDemand, 0, sizeof(m_resourceDemand));

	for(int r = 0; r < NUM_RESOURCES; ++r)
		m_resourceSupply[r] = player->m_resources[r] + 2 * player->m_ai.m_turnProductionResource[r];

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown) continue;
		int64_t buildMask = currentTown->getBuildableMask();
		for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
		{
			if(g_bitNumber[b] & buildMask)
			{
				const int * buildCost = currentTown->getBuildCostArray(b);
				for(int r = 0; r < NUM_RESOURCES; ++r)
					m_resourceDemand[r] = max(m_resourceDemand[r], static_cast<long>(buildCost[r]));
			}
		}
	}

	std::vector<type_creature_value> creatures(kNumCreatureTypes);
	for(int ci = 0; ci < kNumCreatureTypes; ++ci)
	{
		creatures[static_cast<size_t>(ci)].m_type = static_cast<TCreatureType>(ci);
		creatures[static_cast<size_t>(ci)].m_amount = 0;
	}

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown) continue;
		int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
		for(int d = 0; d < 14; ++d)
		{
			long amt = currentTown->m_population[d];
			if(g_game->m_day >= 5)
				amt += currentTown->getGrowthRate(d);
			if(amt > 0)
			{
				TCreatureType cre = g_dwellingType[tType][d];
				if(cre >= 0 && cre < kNumCreatureTypes)
					creatures[static_cast<size_t>(cre)].m_amount += amt;
			}
		}
	}

	for(int ci = 0; ci < kNumCreatureTypes; ++ci)
		creatures[static_cast<size_t>(ci)].m_value = creatures[static_cast<size_t>(ci)].m_amount * getCreatureTraits(ci).AI_value;

	std::sort(creatures.begin(), creatures.end(), std::greater<type_creature_value>());
	for(size_t vi = 0; vi < 3 && vi < creatures.size(); ++vi)
	{
		const auto & c = creatures[vi];
		const auto & tr = getCreatureTraits(c.m_type);
		for(int r = 0; r < NUM_RESOURCES; ++r)
			m_resourceDemand[r] += tr.cost[r] * c.m_amount;
	}

	int markets = 0;
	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * t = g_game->getTown(player->m_townIds[ti]);
		if(t && t->isLegalBuilding(MARKETPLACE_ID))
			++markets;
	}
	markets = limit(markets, 1, 10);
	double efficiency = g_tradingPostEfficiency[markets];

	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		double avgVal;
		if(m_resourceDemand[r] == 0)
		{
			avgVal = efficiency;
		}
		else if(m_resourceDemand[r] <= m_resourceSupply[r])
		{
			double totalVal = static_cast<double>(m_resourceDemand[r])
				+ static_cast<double>(m_resourceSupply[r] - m_resourceDemand[r]) * efficiency;
			avgVal = m_resourceSupply[r] > 0 ? (totalVal / m_resourceSupply[r]) : efficiency;
		}
		else
		{
			avgVal = static_cast<double>(m_resourceDemand[r]);
			if(m_resourceSupply[r] > 1)
				avgVal /= static_cast<double>(m_resourceSupply[r]);
			if(avgVal > 1.0 / efficiency)
				avgVal = 1.0 / efficiency;
		}
		m_resourceValue[r] = avgVal * getMarketValue(static_cast<EGameResource>(r));
		player->m_ai.m_resourceValue[r] = m_resourceValue[r];
	}

	int resourceTotal = 0;
	for(int r = 0; r < 6; ++r)
		resourceTotal += static_cast<int>(m_resourceValue[r]);
	player->m_ai.m_averageResourceValue = resourceTotal / 5;
}

void type_AI_player::calculateReserve()
{
	if(!g_game || m_team < 0 || m_team >= NUM_PLAYERS)
		return;
	playerData * player = &g_game->m_players[m_team];
	std::memset(m_reservedFunds, 0, sizeof(m_reservedFunds));
	int cost[NUM_RESOURCES];
	long totalCost[NUM_RESOURCES];
	std::vector<type_creature_value> creatures;

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown) continue;
		creatures.clear();
		int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
		for(int d = 0; d < 14; ++d)
		{
			if(currentTown->m_population[d] > 0)
			{
				type_creature_value info;
				info.m_type = g_dwellingType[tType][d];
				info.m_amount = currentTown->m_population[d];
				info.m_value = info.m_amount * getCreatureTraits(info.m_type).AI_value;
				creatures.push_back(info);
			}
		}
		std::sort(creatures.begin(), creatures.end());
		std::memset(totalCost, 0, sizeof(totalCost));
		for(int ci = static_cast<int>(creatures.size()) - 1; ci >= 0 && ci >= static_cast<int>(creatures.size()) - 2; --ci)
		{
			getMonsterCost(creatures[static_cast<size_t>(ci)].m_type, cost);
			for(int r = 0; r < NUM_RESOURCES; ++r)
				totalCost[r] += cost[r] * creatures[static_cast<size_t>(ci)].m_amount;
		}
		for(int r = 0; r < NUM_RESOURCES; ++r)
			if(totalCost[r] > m_reservedFunds[r])
				m_reservedFunds[r] = totalCost[r];
	}
}

void type_AI_player::startTurn()
{
	if(!g_game || m_team < 0 || m_team >= NUM_PLAYERS)
		return;
	playerData * player = &g_game->m_players[m_team];

	for(int i = 0; i < player->m_numHeroes; ++i)
	{
		if(hero * h = g_game->getHero(player->m_heroes[i]))
		{
			h->m_targetIsCritical = false;
			h->m_isSleeping = false;
		}
	}
	for(int j = 0; j < player->m_numTowns; ++j)
	{
		const town * t = g_game->getTown(player->m_townIds[j]);
		if(t && t->m_garrisonHeroId >= 0)
		{
			if(hero * h = g_game->getHero(t->m_garrisonHeroId))
			{
				h->m_targetIsCritical = false;
				h->m_isSleeping = false;
			}
		}
	}

	g_game->calculateProduction();
	m_magusHutValue = findMagusHutValue(m_team, (g_game->m_setup.m_difficulty > 0 && player->m_numTowns > 0) ? 1 : 0);

	type_garrison_purchaser garrisonPurchaser(m_team);
	garrisonPurchaser.checkTowns();
	type_town_threat_checker threatChecker(m_team);
	threatChecker.checkTowns();

	calculateReserve();
	calculateDemand();
	player->guessGrailLocation(m_team);
}

void type_AI_player::resetMagusHutValue()
{
	m_magusHutValue = findMagusHutValue(m_team, 0);
}

void type_AI_player::endTurn()
{
	if(!g_game || m_team < 0 || m_team >= NUM_PLAYERS)
		return;
	playerData * player = &g_game->m_players[m_team];
	g_game->calculateProduction();

	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		m_reservedFunds[r] -= player->m_ai.m_turnProductionResource[r];
		if(m_reservedFunds[r] < 0)
			m_reservedFunds[r] = 0;
	}

	type_garrison_purchaser purchaser(m_team);
	purchaser.checkTowns();
	type_town_threat_checker checker(m_team);
	checker.checkTowns();

	purchaseBuildings();
	hireHeroes();
	calculateDemand();
}

void type_AI_player::makeGift(long /*playerId*/)
{
	// Resource gifting between allies is omitted unless explicitly wired via VCMI SendResources
}

long type_AI_player::getTotalValue(long basicValue, int * cost)
{
	const playerData * player = &g_game->m_players[m_team];
	unsigned char tradeNeeded = 0;
	for(int i = 0; i < NUM_RESOURCES; ++i)
	{
		if(cost[i] > player->m_resources[i] && player->m_ai.m_turnProductionResource[i] == 0)
			tradeNeeded = 1;
	}
	if(tradeNeeded)
	{
		int supply[NUM_RESOURCES];
		std::vector<long> tradeQty;
		if(!checkTradeSupply(cost, 1, supply, tradeQty))
			return -1;
		if(!canTradeResources(cost, supply, tradeQty))
			return -1;
	}
	long totalCost = getResourceValue(cost);
	if(totalCost <= 0)
		return basicValue * 1000;
	return basicValue * 1000 / totalCost;
}

bool type_AI_player::checkTradeSupply(const int * cost, long number, int * supply, std::vector<long> & tradeQty)
{
	unsigned char tradeNeeded = 0;
	unsigned char supplyAvailable = 0;
	const playerData * player = &g_game->m_players[m_team];
	tradeQty.push_back(number);

	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		supply[r] = static_cast<int>(player->m_resources[r] - cost[r] * number);
		if(supply[r] < 0 && cost[r] > 0)
		{
			tradeNeeded = 1;
			long lim = player->m_resources[r] / cost[r] + 1;
			tradeQty.push_back(lim);
		}
		else
		{
			int reserve = std::max(20, static_cast<int>(m_reservedFunds[r]));
			supply[r] -= reserve;
			int available = static_cast<int>(m_resourceSupply[r] - m_resourceDemand[r]);
			if(supply[r] > available)
				supply[r] = available;
			if(supply[r] <= 0)
				supply[r] = 0;
			else
				supplyAvailable = 1;
		}
	}
	if(!tradeNeeded || !supplyAvailable)
		return false;

	std::sort(tradeQty.begin(), tradeQty.end());
	tradeQty.erase(std::unique(tradeQty.begin(), tradeQty.end()), tradeQty.end());
	return true;
}

bool type_AI_player::canTradeResources(const int * cost, int * supply, std::vector<long> & tradeQty)
{
	long markets = 0;
	unsigned char canBuildMarket = 0;
	const playerData * player = &g_game->m_players[m_team];
	if(supply[WOOD] >= 0 && player->m_ai.m_turnProductionResource[WOOD] > 0)
		canBuildMarket = 1;

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown) continue;
		if(currentTown->hasBuilding(MARKETPLACE_ID, true))
			++markets;
		else if(canBuildMarket && currentTown->canBuild(MARKETPLACE_ID))
			++markets;
	}
	markets = min(markets, 10L);
	if(markets == 0)
		return false;

	double efficiency = g_tradingPostEfficiency[markets];
	long marketValue = 0;
	std::vector<long> baseCost(tradeQty.size(), 0);
	std::vector<long> unitCost(tradeQty.size(), 0);

	for(int i = 0; i < NUM_RESOURCES; ++i)
	{
		if(supply[i] > 0)
		{
			marketValue = static_cast<long>(getMarketValue(static_cast<EGameResource>(i)) * supply[i] * efficiency + marketValue);
		}
		else if(supply[i] != 0)
		{
			long onHand = player->m_resources[i];
			long value = getMarketValue(static_cast<EGameResource>(i));
			for(size_t j = 0; j < tradeQty.size(); ++j)
			{
				if(tradeQty[j] * cost[i] > onHand)
				{
					baseCost[j] += (tradeQty[j] * cost[i] - onHand) * value;
					unitCost[j] += cost[i] * value;
				}
			}
		}
	}

	int j = static_cast<int>(baseCost.size()) - 1;
	for(; j >= 0; --j)
	{
		if(baseCost[static_cast<size_t>(j)] <= marketValue)
			break;
	}
	if(j < 0)
		return false;
	if(j == static_cast<int>(tradeQty.size()) - 1)
		return true;

	long qty = tradeQty[static_cast<size_t>(j)];
	if(j + 1 < static_cast<int>(tradeQty.size()) && tradeQty[static_cast<size_t>(j)] + 1 < tradeQty[static_cast<size_t>(j + 1)]
		&& unitCost[static_cast<size_t>(j)] > 0)
	{
		qty += (marketValue - baseCost[static_cast<size_t>(j)]) / unitCost[static_cast<size_t>(j)];
		if(qty >= tradeQty[static_cast<size_t>(j + 1)])
			qty = tradeQty[static_cast<size_t>(j + 1)] - 1;
	}
	long remaining = tradeQty.back() - qty;
	for(int k = 0; k < NUM_RESOURCES; ++k)
	{
		if(supply[k] < 0)
		{
			supply[k] += static_cast<int>(cost[k] * remaining);
			if(supply[k] > 0)
				supply[k] = 0;
		}
	}
	return true;
}

bool type_AI_player::buildMarkets(int * supply)
{
	playerData * player = &g_game->m_players[m_team];
	bool built = false;
	if(supply[WOOD] < 0 || player->m_ai.m_turnProductionResource[WOOD] <= 0)
		return false;
	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(currentTown && !currentTown->hasBuilding(MARKETPLACE_ID, true) && currentTown->canBuild(MARKETPLACE_ID))
		{
			if(!canBuyTownBuilding(currentTown, MARKETPLACE_ID))
				return built;
			if(currentTown->buyBuilding(MARKETPLACE_ID))
				built = true;
		}
	}
	return built;
}

void type_AI_player::doResourceTrade(int * supply)
{
	int marketCount = 0;
	playerData * player = &g_game->m_players[m_team];
	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		const town * t = g_game->getTown(player->m_townIds[ti]);
		if(t && t->hasBuilding(MARKETPLACE_ID, true))
			++marketCount;
	}
	marketCount = min(marketCount, 10);
	if(marketCount == 0)
		return;

	double efficiency = g_tradingPostEfficiency[marketCount];
	for(int source = 0; source < NUM_RESOURCES; ++source)
	{
		if(supply[source] <= 0)
			continue;
		for(int dest = 0; dest < NUM_RESOURCES; ++dest)
		{
			if(supply[dest] >= 0)
				continue;
			double ratio = getTradeRatio(static_cast<EGameResource>(source), static_cast<EGameResource>(dest), efficiency);
			if(ratio <= 0.0)
				continue;
			long traded = static_cast<long>(0.99999 - supply[dest] * ratio);
			long limitAmt = static_cast<long>(static_cast<long>(supply[source] / ratio) * ratio);
			if(traded > limitAmt)
				traded = limitAmt;
			if(traded <= 0)
				continue;

			if(ctx().actionSink)
			{
				if(ctx().actionSink->tradeResources(source, dest, static_cast<int>(traded)))
					ctx().actionSink->resyncFromVCMI();
			}
			else
			{
				player->m_resources[source] -= traded;
				long gained = static_cast<long>(traded / ratio);
				player->m_resources[dest] += gained;
			}
			supply[source] -= static_cast<int>(traded);
			supply[dest] += static_cast<int>(traded / ratio);
			if(supply[dest] > 0)
				supply[dest] = 0;
			if(supply[source] <= 0)
				break;
		}
	}
	calculateDemand();
}

void type_AI_player::tradeResources(const int * cost, long number)
{
	std::vector<long> tradeQty;
	int supply[NUM_RESOURCES];
	if(!checkTradeSupply(cost, number, supply, tradeQty))
		return;
	if(!canTradeResources(cost, supply, tradeQty))
		return;
	if(buildMarkets(supply))
	{
		tradeQty.clear();
		if(!checkTradeSupply(cost, number, supply, tradeQty))
			return;
		if(!canTradeResources(cost, supply, tradeQty))
			return;
	}
	doResourceTrade(supply);
}

bool type_AI_player::purchaseBuilding(bool * prohibitedCreatures)
{
	int extraCosts[MAX_BUILDING_TYPE][NUM_RESOURCES];
	long fullValue[MAX_BUILDING_TYPE];
	long basicValue[MAX_BUILDING_TYPE];
	long bestValue = 0;
	town * bestTown = nullptr;
	int bestBuilding = MAX_BUILDING_TYPE;
	int cost[NUM_RESOURCES];
	playerData * player = &g_game->m_players[m_team];

	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		town * currentTown = g_game->getTown(player->m_townIds[ti]);
		if(!currentTown || g_game->townAlreadyBuiltOn(currentTown->m_id))
			continue;
		int64_t buildMask = currentTown->getBuildableMask();

		std::memset(extraCosts, 0, sizeof(extraCosts));
		for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
		{
			if(!currentTown->isLegalBuilding(static_cast<type_building_id>(b))
				|| currentTown->hasBuilding(b, true)
				|| b == HOLY_GRAIL_ID)
			{
				basicValue[b] = -1;
				continue;
			}
			basicValue[b] = valueOfBuilding(currentTown, static_cast<type_building_id>(b), prohibitedCreatures, extraCosts[b]);
		}

		std::memset(fullValue, 0, sizeof(fullValue));
		for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
		{
			if(basicValue[b] <= 0)
				continue;
			int64_t reqs = getRequirements(currentTown, static_cast<type_building_id>(b));
			if(reqs == 0)
				continue;
			getFullCost(currentTown, extraCosts[b], reqs);
			long totalValue = getTotalValue(basicValue[b], extraCosts[b]);
			if(totalValue < 0)
				continue;
			markValues(fullValue, totalValue, reqs);
		}

		for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
		{
			if((buildMask & g_bitNumber[b]) && fullValue[b] > bestValue)
			{
				bestValue = fullValue[b];
				bestTown = currentTown;
				bestBuilding = b;
			}
		}
	}

	if(!bestTown)
		return false;

	bestTown->getBuildingCost(bestBuilding, cost);
	tradeResources(cost, 1);
	if(g_game->townAlreadyBuiltOn(bestTown->m_id))
		return false;
	if(bestBuilding >= HALL_VILLAGE_ID && bestBuilding <= MARKETPLACE_SILO_ID)
	{
		if(!canBuyTownBuilding(bestTown, bestBuilding))
			return false;
	}
	else
	{
		for(int i = 0; i < NUM_RESOURCES; ++i)
			if(m_reservedFunds[i] + cost[i] > player->m_resources[i])
				return false;
	}
	if(!bestTown->buyBuilding(bestBuilding))
		return false;
	calculateDemand();
	return true;
}

void type_AI_player::purchaseBuildings()
{
	bool prohibitedCreatures[kNumCreatureTypes];
	fillProhibitedArray(&g_game->m_players[m_team], prohibitedCreatures);
	int guard = 0;
	while(guard++ < 32 && purchaseBuilding(prohibitedCreatures))
	{
		if(ctx().actionSink && ctx().actionSink->isCancelled())
			break;
	}
}

void type_AI_player::buyCreatures(hero * currentHero, town * currentTown)
{
	if(!currentHero || !currentTown)
		return;
	playerData * player = &g_game->m_players[m_team];
	type_AI_creature_purchaser purchaser(currentHero->m_owner, currentTown);

	hero * garrisonHero = (currentTown->m_garrisonHeroId >= 0) ? g_game->getHero(currentTown->m_garrisonHeroId) : nullptr;
	unsigned char alliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;

	armyGroup origTownArmy = currentTown->getArmy();
	armyGroup origHeroArmy = currentHero->m_army;
	purchaser.doSwap(currentHero, &currentTown->getArmy(), garrisonHero, alliance);
	if(ctx().actionSink && (std::memcmp(&origHeroArmy, &currentHero->m_army, sizeof(armyGroup)) != 0))
	{
		int srcObjId = garrisonHero ? garrisonHero->m_vcmiObjectId : currentTown->m_vcmiObjectId;
		if(ctx().actionSink->syncArmySwap(currentHero->m_vcmiObjectId, srcObjId, currentHero->m_army, currentTown->getArmy()))
			ctx().actionSink->resyncFromVCMI();
	}

	purchaser.setSubtractMode(false);
	purchaser.doPurchase(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
		&currentTown->getArmy(), player->m_resources, true, alliance);
	if(ctx().actionSink && !purchaser.getPurchasedRecords().empty())
	{
		for(const auto & rec : purchaser.getPurchasedRecords())
			ctx().actionSink->recruitCreatures(currentTown->m_vcmiObjectId, currentHero->m_vcmiObjectId, rec.m_type, rec.m_count, rec.m_dwellingLevel);
		ctx().actionSink->resyncFromVCMI();
	}

	if(g_game->townAlreadyBuiltOn(currentTown->m_id))
		return;
	if(!g_game->m_setup.m_difficulty && !g_game->isHumanAlly(ctx().netLocalGamePos))
		return;

	long funds[NUM_RESOURCES];
	long bestValue = 0;
	type_building_id bestBuilding = DWELLING_0_ID;
	int64_t buildMask = currentTown->getBuildableMask();
	short morale = static_cast<short>(currentHero->getMorale(0, 0, 1));
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);

	for(int b = DWELLING_0_ID; b <= DWELLING_6_ID; ++b)
	{
		if(buildMask & g_bitNumber[b])
		{
			TCreatureType creature = g_dwellingType[tType][b - DWELLING_0_ID];
			const int * cost = currentTown->getBuildCostArray(b);
			bool affordable = true;
			for(int r = 0; r < NUM_RESOURCES; ++r)
			{
				funds[r] = player->m_resources[r] - cost[r];
				if(funds[r] < 0)
					affordable = false;
			}
			if(affordable)
			{
				short amount = static_cast<short>(getCreatureTraits(creature).growthRate);
				purchaser.set(creature, &amount);
				long value = purchaser.getPurchaseValue(&currentHero->m_army, morale, &currentTown->getArmy(), funds, alliance);
				if(value > bestValue)
				{
					bestValue = value;
					bestBuilding = static_cast<type_building_id>(b);
				}
			}
		}
	}

	if(bestValue > 0 && currentTown->buyBuilding(bestBuilding))
	{
		purchaser.set(currentTown);
		purchaser.doPurchase(&currentHero->m_army, morale, &currentTown->getArmy(), player->m_resources, true, alliance);
		if(ctx().actionSink && !purchaser.getPurchasedRecords().empty())
		{
			for(const auto & rec : purchaser.getPurchasedRecords())
				ctx().actionSink->recruitCreatures(currentTown->m_vcmiObjectId, currentHero->m_vcmiObjectId, rec.m_type, rec.m_count, rec.m_dwellingLevel);
			ctx().actionSink->resyncFromVCMI();
		}
	}
}

void type_AI_player::buyMageGuild(hero * currentHero, town * currentTown)
{
	if(!currentHero || !currentTown)
		return;
	int building = currentTown->m_mageLevel;
	if(building >= 5 || building >= currentHero->m_skillLevel[eSecSkillWisdom] + 2 || !currentTown->canBuild(building))
		return;
	if((currentHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) < 3 || currentHero->getPrimarySkill(PRIMARY_SKILL_KNOWLEDGE) < 3)
		&& (building > 0 || currentHero->spellIsAvailable(SPELL_CURE) || currentHero->spellIsAvailable(SPELL_DISPEL)))
		return;

	if(building > 0 || m_resourceSupply[WOOD] < m_resourceDemand[WOOD] || m_resourceSupply[ORE] < m_resourceDemand[ORE])
	{
		const playerData * player = &g_game->m_players[m_team];
		for(int ti = 0; ti < player->m_numTowns; ++ti)
		{
			const town * other = g_game->getTown(player->m_townIds[ti]);
			if(other && other->m_mageLevel > building
				&& other->m_mageLevel < currentHero->m_skillLevel[eSecSkillWisdom] + 2
				&& other->canBuild(other->m_mageLevel))
				return;
		}
	}

	int cost[NUM_RESOURCES];
	currentTown->getBuildingCost(building, cost);
	tradeResources(cost, 1);
	if(canBuyTownBuilding(currentTown, building) && !g_game->townAlreadyBuiltOn(currentTown->m_id))
		currentTown->buyBuilding(building);
}

bool type_AI_player::hireHeroes()
{
	playerData * player = &g_game->m_players[m_team];
	if(player->m_numHeroes >= playerData::HERO_SLOT_COUNT)
		return false;
	if(player->m_resources[GOLD] < g_heroGoldCost)
		return false;
	int diff = std::clamp<int>(g_game->m_setup.m_difficulty, 0, 4);
	if(player->m_numHeroes >= g_heroLimits[diff])
		return false;

	long globalHeroes = 0;
	for(int p = 0; p < NUM_PLAYERS; ++p)
		if(!g_game->m_playerDisabled[p] && !g_game->isHuman(p))
			globalHeroes += g_game->m_players[p].m_numHeroes;
	if(player->m_numHeroes > 0 && globalHeroes >= g_globalLimits[diff])
		return false;

	hero * first = (player->m_recruits[0] >= 0) ? g_game->getHero(player->m_recruits[0]) : nullptr;
	hero * second = (player->m_recruits[1] >= 0) ? g_game->getHero(player->m_recruits[1]) : nullptr;
	long firstValue = first ? totalArtifactValue(first, m_team) : 0;
	long secondValue = second ? totalArtifactValue(second, m_team) : 0;

	if(first && (!second || secondValue <= firstValue))
	{
		if(!second || secondValue < firstValue)
			return considerHiring(m_team, first);
		if(second->getPrimarySkillTotal() > first->getPrimarySkillTotal())
			return considerHiring(m_team, second);
		return considerHiring(m_team, first);
	}
	if(!second)
		return false;
	return considerHiring(m_team, second);
}

// ============================================================================
// type_AI_creature_swapper & type_AI_creature_purchaser
// ============================================================================

int type_AI_creature_swapper::normalizeAlignment(int alignment) const
{
	if(m_hasAngelicAlliance && alignment >= 0 && alignment < TOWN_TYPE_COUNT)
	{
		const auto & allied = getAngelicAllianceAlignments();
		if(allied.test(static_cast<size_t>(alignment)))
		{
			int first = 0;
			while(first < TOWN_TYPE_COUNT && !allied.test(static_cast<size_t>(first)))
				++first;
			return first;
		}
	}
	return alignment;
}

void type_AI_creature_swapper::getAlignments()
{
	m_alignmentCount = static_cast<short>(m_army->getAlignments(m_alignments));
	if(!m_hasAngelicAlliance)
		return;
	for(int a = 0; a < TOWN_TYPE_COUNT; ++a)
	{
		if(m_alignments[a + 1] != 0)
		{
			int other = normalizeAlignment(a);
			if(other != a)
			{
				if(m_alignments[other + 1] > 0)
					--m_alignmentCount;
				m_alignments[other + 1] = static_cast<unsigned char>(m_alignments[other + 1] + m_alignments[a + 1]);
				m_alignments[a + 1] = 0;
			}
		}
	}
}

void type_AI_creature_swapper::addCreatures(TCreatureType type, short amount, short slot)
{
	auto oldType = static_cast<TCreatureType>(m_army->m_armies[slot]);
	m_armyValueIncrease += getCreatureTraits(type).AI_value * amount;
	if(oldType != type && oldType != CREATURE_NONE)
	{
		short oldAmount = static_cast<short>(m_army->m_numTroops[slot]);
		m_armyValueIncrease -= getCreatureTraits(oldType).AI_value * oldAmount;
		moveCreatures(m_adjacentArmy, oldType, oldAmount);
		m_army->dismiss(slot);
	}
	m_army->add(type, amount, slot);
}

long type_AI_creature_swapper::chooseWeakestArmy(bool isShooter, bool checkAlignments)
{
	long shooterCount = 0;
	for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
	{
		int type = m_army->m_armies[s];
		if(type != CREATURE_NONE && (getCreatureTraits(type).attributes & creatureShootingArmy))
			++shooterCount;
	}
	bool replaceShooter = isShooter && shooterCount > 3;
	bool preserveShooter = !isShooter && shooterCount == 1;
	long weakestSlot = -1;
	long weakestValue = 0;

	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		int type = m_army->m_armies[slot];
		if(type == CREATURE_NONE)
			continue;
		const auto & traits = getCreatureTraits(type);
		if(checkAlignments)
		{
			int align = g_game ? g_game->getAlignment(type) : traits.townType;
			int grouped = normalizeAlignment(align);
			if(grouped + 1 >= 0 && grouped + 1 < 10 && m_alignments[grouped + 1] != 1)
				continue;
		}
		if(replaceShooter && !(traits.attributes & creatureShootingArmy))
			continue;
		if(preserveShooter && (traits.attributes & creatureShootingArmy))
			continue;
		long value = m_army->m_numTroops[slot] * traits.AI_value;
		if(weakestSlot < 0 || value < weakestValue)
		{
			weakestValue = value;
			weakestSlot = slot;
		}
	}
	return weakestSlot;
}

long type_AI_creature_swapper::valueOfAddingArmy(TCreatureType type, short count, short & slot, bool mustReplaceCreature)
{
	const auto & traits = getCreatureTraits(type);
	long value = traits.AI_value * count;
	bool badMorale = false;
	long moraleArmyValue = 0;

	int rawAlign = g_game ? g_game->getAlignment(type) : traits.townType;
	int alignment = normalizeAlignment(rawAlign);
	if(alignment + 1 >= 0 && alignment + 1 < 10 && m_alignments[alignment + 1] == 0 && m_army->getNumArmies() > 0)
	{
		int minimumMorale = (rawAlign == TOWN_NECROPOLIS) ? 2 : 1;
		if(m_army->getMorale(nullptr, nullptr, 0, 0, 0, m_hasAngelicAlliance, 0) + m_morale < minimumMorale)
		{
			for(int idx = 0; idx < armyGroup::ARMY_GROUP_SLOT_COUNT; ++idx)
			{
				int cur = m_army->m_armies[idx];
				if(cur != CREATURE_NONE
					&& !(getCreatureTraits(cur).attributes & creatureNoMorale)
					&& cur != CREATURE_MINOTAUR && cur != CREATURE_MINOTAUR_KING)
					moraleArmyValue += getCreatureTraits(cur).AI_value * m_army->m_numTroops[idx];
			}
			if(!(traits.attributes & creatureNoMorale) && type != CREATURE_MINOTAUR && type != CREATURE_MINOTAUR_KING)
				moraleArmyValue += value;
			badMorale = moraleArmyValue >= value * 10;
		}
	}

	int slowestSpeed = 20;
	for(int idx = 0; idx < armyGroup::ARMY_GROUP_SLOT_COUNT; ++idx)
	{
		int cur = m_army->m_armies[idx];
		if(cur != CREATURE_NONE)
			slowestSpeed = min(slowestSpeed, getCreatureTraits(cur).speed);
	}
	if(slowestSpeed > traits.speed)
	{
		long oldMove = g_moveConstantsLand[std::clamp(slowestSpeed, 0, 20)];
		long newMove = g_moveConstantsLand[std::clamp(traits.speed, 0, 20)];
		long armyValue = m_army->getAIValue() + 500;
		value += static_cast<long>(static_cast<double>(newMove) * armyValue / static_cast<double>(oldMove) - static_cast<double>(armyValue));
	}

	slot = -1;
	for(int idx = 0; idx < armyGroup::ARMY_GROUP_SLOT_COUNT; ++idx)
	{
		if(m_army->m_armies[idx] == type)
		{
			slot = static_cast<short>(idx);
			return mustReplaceCreature ? -1 : value;
		}
	}

	if(!badMorale && !mustReplaceCreature && (m_army->getNumArmies() < 6 || !m_adjacentArmy))
	{
		for(int idx = 0; idx < armyGroup::ARMY_GROUP_SLOT_COUNT; ++idx)
		{
			if(m_army->m_armies[idx] == CREATURE_NONE)
			{
				slot = static_cast<short>(idx);
				return value;
			}
		}
	}

	slot = static_cast<short>(chooseWeakestArmy((traits.attributes & creatureShootingArmy) != 0, badMorale));
	if(slot < 0)
		return 0;
	return value - getCreatureTraits(m_army->m_armies[slot]).AI_value * m_army->m_numTroops[slot];
}

void type_AI_creature_swapper::dumpExtraCreature()
{
	if(!m_adjacentArmy || m_adjacentArmy->getNumArmies() == armyGroup::ARMY_GROUP_SLOT_COUNT || m_army->getNumArmies() <= 1)
		return;
	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		auto type = static_cast<TCreatureType>(m_army->m_armies[slot]);
		if(type == CREATURE_NONE)
			continue;
		if(m_adjacentArmy->getNumArmies() == armyGroup::ARMY_GROUP_SLOT_COUNT || m_army->getNumArmies() <= 1)
			return;
		int count = m_army->m_numTroops[slot];
		m_army->dismiss(slot);
		getAlignments();
		short addSlot = -1;
		if(valueOfAddingArmy(type, static_cast<short>(count), addSlot, false) <= 0)
		{
			m_adjacentArmy->add(type, count, -1);
			if(m_adjacentArmy->getNumArmies() == armyGroup::ARMY_GROUP_SLOT_COUNT || m_army->getNumArmies() <= 1)
				return;
		}
		else
		{
			m_army->m_armies[slot] = type;
			m_army->m_numTroops[slot] = count;
		}
	}
}

long type_AI_creature_swapper::doBestSwap(bool canTakeAll)
{
	long bestValue = 0;
	short bestArmySlot = -1;
	short bestSourceSlot = -1;
	short bestAmount = 0;
	getAlignments();

	for(short source = 0; source < armyGroup::ARMY_GROUP_SLOT_COUNT; ++source)
	{
		auto type = static_cast<TCreatureType>(m_adjacentArmy->m_armies[source]);
		if(type == CREATURE_NONE || m_adjacentArmy->m_numTroops[source] <= 0)
			continue;
		short count = static_cast<short>(m_adjacentArmy->m_numTroops[source]);
		short slot = -1;
		long value = 0;
		if(canTakeAll)
		{
			value = valueOfAddingArmy(type, count, slot, false);
		}
		else
		{
			value = valueOfAddingArmy(type, count, slot, true);
			if(count > 1)
			{
				short reducedSlot = -1;
				long reducedValue = valueOfAddingArmy(type, static_cast<short>(count - 1), reducedSlot, false);
				if(reducedValue > value)
				{
					count = static_cast<short>(count - 1);
					value = reducedValue;
					slot = reducedSlot;
				}
			}
		}
		long weighted = m_improvement * value / 40;
		if(weighted > bestValue)
		{
			bestValue = weighted;
			bestArmySlot = slot;
			bestSourceSlot = source;
			bestAmount = count;
		}
	}

	if(bestValue <= 0 || bestSourceSlot < 0 || bestArmySlot < 0)
		return bestValue;

	auto swapType = static_cast<TCreatureType>(m_adjacentArmy->m_armies[bestSourceSlot]);
	if(static_cast<short>(m_adjacentArmy->m_numTroops[bestSourceSlot]) == bestAmount)
		m_adjacentArmy->dismiss(bestSourceSlot);
	else
		m_adjacentArmy->m_numTroops[bestSourceSlot] -= bestAmount;
	addCreatures(swapType, bestAmount, bestArmySlot);
	return bestValue;
}

void type_AI_creature_swapper::doSwap(hero * currentHero, armyGroup * sourceArmy, hero * secondHero, unsigned char newHasAngelicAlliance)
{
	m_hasAngelicAlliance = newHasAngelicAlliance;
	m_army = &currentHero->m_army;
	m_adjacentArmy = sourceArmy;
	m_morale = static_cast<short>(currentHero->getMorale(0, 0, 1));
	m_improvement = calculateImprovement(currentHero, secondHero);
	m_armyValueIncrease = 0;
	aiConsolidateArmy(*m_army);
	dumpExtraCreature();
	int guard = 0;
	while(guard++ < 16 && doBestSwap(m_adjacentArmy && m_adjacentArmy->getNumArmies() > 1) > 0) {}
	aiArrangeArmy(*m_army);
}

long type_AI_creature_swapper::getSwapValue(const hero * currentHero, const armyGroup * sourceArmy,
	const hero * secondHero, unsigned char newHasAngelicAlliance)
{
	long value = 0;
	armyGroup localArmy(currentHero->m_army);
	armyGroup localSource(*sourceArmy);
	m_hasAngelicAlliance = newHasAngelicAlliance;
	m_army = &localArmy;
	m_adjacentArmy = &localSource;
	m_morale = static_cast<short>(currentHero->getMorale(0, 0, 1));
	m_improvement = calculateImprovement(currentHero, secondHero);
	m_armyValueIncrease = 0;

	aiConsolidateArmy(localArmy);
	dumpExtraCreature();
	long swapValue = 0;
	int guard = 0;
	do
	{
		swapValue = doBestSwap(m_adjacentArmy->getNumArmies() > 1);
		value += swapValue;
	} while(swapValue > 0 && ++guard < 16);
	return value;
}

type_AI_creature_purchaser::type_AI_creature_purchaser(long player, generator * currentGenerator)
	: m_playerId(player)
{
	if(!currentGenerator)
		return;
	for(int i = 0; i < 4; ++i)
	{
		TCreatureType type = currentGenerator->m_creatureTypes[i];
		if(type != CREATURE_NONE)
			m_creatures.emplace_back(type, &currentGenerator->m_creatureCounts[i], getCreatureTraits(type).level == 0);
	}
}

type_AI_creature_purchaser::type_AI_creature_purchaser(long player, town * currentTown)
	: m_playerId(player)
{
	if(currentTown)
		set(currentTown);
}

type_AI_creature_purchaser::type_AI_creature_purchaser(long player, TCreatureType type, short * amount, bool isFree)
	: m_playerId(player)
{
	m_creatures.emplace_back(type, amount, isFree);
}

void type_AI_creature_purchaser::set(town * currentTown)
{
	m_creatures.clear();
	if(!currentTown)
		return;
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	for(int d = 0; d < 14; ++d)
	{
		TCreatureType type = g_dwellingType[tType][d];
		if(currentTown->m_population[d] > 0)
			m_creatures.emplace_back(type, &currentTown->m_population[d], false);
	}
}

void type_AI_creature_purchaser::set(TCreatureType newType, short * newAmount)
{
	m_creatures.clear();
	m_creatures.emplace_back(newType, newAmount, false);
}

long type_AI_creature_purchaser::doBestPurchase(bool tradeAllowed)
{
	short slot = -1;
	int resourceCost[NUM_RESOURCES];
	long bestValue = 0;
	short bestNumber = 0;
	short bestSource = -1;
	short bestSlot = -1;

	getAlignments();
	for(size_t si = 0; si < m_creatures.size(); ++si)
	{
		TCreatureType type = m_creatures[si].m_type;
		short available = m_creatures[si].m_number;
		if(available <= 0)
			continue;

		long number = 0;
		if(m_creatures[si].m_isFree)
		{
			number = available;
		}
		else
		{
			getMonsterCost(type, resourceCost);
			if(tradeAllowed && ctx().aiPlayersPtr && m_playerId >= 0 && m_playerId < NUM_PLAYERS)
				ctx().aiPlayersPtr[m_playerId].tradeResources(resourceCost, available);
			number = maxBuyableCreatures(m_funds, type, available);
		}

		if(number > 0)
		{
			long value = valueOfAddingArmy(type, static_cast<short>(number), slot, false);
			if(value > 0 && slot >= 0)
			{
				if(m_subtractCostMode && !m_creatures[si].m_isFree)
				{
					long costValue = aiResourceCost(m_playerId, resourceCost) * number;
					if(costValue > value * 3 / 4)
						costValue = value * 3 / 4;
					value -= costValue;
				}
				if(value > bestValue)
				{
					bestSource = static_cast<short>(si);
					bestValue = value;
					bestSlot = slot;
					bestNumber = static_cast<short>(number);
				}
			}
		}
	}

	if(bestValue > 0 && bestSource >= 0 && bestSlot >= 0)
	{
		auto & src = m_creatures[static_cast<size_t>(bestSource)];
		TCreatureType type = src.m_type;
		if(!src.m_isFree)
		{
			getMonsterCost(type, resourceCost);
			bestNumber = static_cast<short>(maxBuyableCreatures(m_funds, type, src.m_number));
			for(int r = 0; r < NUM_RESOURCES; ++r)
				m_funds[r] -= resourceCost[r] * bestNumber;
		}
		if(bestNumber > 0)
		{
			addCreatures(type, bestNumber, bestSlot);
			src.m_number = static_cast<short>(src.m_number - bestNumber);
			m_purchased.push_back({ type, bestNumber, getCreatureTraits(type).level });
		}
	}
	return bestValue;
}

void type_AI_creature_purchaser::doPurchase(armyGroup * newArmy, short newMorale, armyGroup * newAdjacentArmy,
	long * const newFunds, bool allowTrade, unsigned char newHasAngelicAlliance)
{
	if(!newArmy || !newFunds)
		return;
	m_army = newArmy;
	m_adjacentArmy = newAdjacentArmy;
	m_morale = newMorale;
	m_funds = newFunds;
	m_hasAngelicAlliance = newHasAngelicAlliance;
	m_armyValueIncrease = 0;
	m_purchased.clear();

	aiConsolidateArmy(*newArmy);
	dumpExtraCreature();
	int guard = 0;
	while(guard++ < 16 && doBestPurchase(allowTrade) > 0) {}

	for(auto & src : m_creatures)
		if(src.m_ptr)
			*src.m_ptr = src.m_number;
}

long type_AI_creature_purchaser::getPurchaseValue(const armyGroup * newArmy, short newMorale,
	const armyGroup * newAdjacentArmy, const long * const newFunds, unsigned char newHasAngelicAlliance)
{
	if(!newArmy || !newFunds)
		return 0;
	armyGroup localArmy(*newArmy);
	armyGroup localAdjacentArmy;
	long localFunds[NUM_RESOURCES];
	std::memcpy(localFunds, newFunds, sizeof(localFunds));
	auto savedCreatures = m_creatures;

	m_army = &localArmy;
	m_morale = newMorale;
	m_funds = localFunds;
	m_hasAngelicAlliance = newHasAngelicAlliance;
	m_armyValueIncrease = 0;
	if(newAdjacentArmy)
	{
		localAdjacentArmy = *newAdjacentArmy;
		m_adjacentArmy = &localAdjacentArmy;
	}
	else
	{
		m_adjacentArmy = nullptr;
	}

	aiConsolidateArmy(*m_army);
	dumpExtraCreature();
	long value = 0;
	long purchase = 0;
	int guard = 0;
	do
	{
		purchase = doBestPurchase(false);
		value += purchase;
	} while(purchase > 0 && ++guard < 16);

	m_creatures = savedCreatures;
	m_purchased.clear();
	return value;
}

// ============================================================================
// Army Arrangement & Artifact Management
// ============================================================================

void aiConsolidateArmy(armyGroup & currentArmy)
{
	for(int first = 0; first < armyGroup::ARMY_GROUP_SLOT_COUNT - 1; ++first)
	{
		int type = currentArmy.m_armies[first];
		if(type == CREATURE_NONE)
			continue;
		for(int dup = first + 1; dup < armyGroup::ARMY_GROUP_SLOT_COUNT; ++dup)
		{
			if(currentArmy.m_armies[dup] == type)
			{
				currentArmy.m_numTroops[first] += currentArmy.m_numTroops[dup];
				currentArmy.dismiss(dup);
			}
		}
	}
}

void aiArrangeArmy(armyGroup & currentArmy)
{
	std::vector<type_creature_value> values;
	for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
	{
		int type = currentArmy.m_armies[i];
		if(type != CREATURE_NONE && currentArmy.m_numTroops[i] > 0)
		{
			type_creature_value entry;
			entry.m_type = static_cast<TCreatureType>(type);
			entry.m_amount = currentArmy.m_numTroops[i];
			entry.m_value = getCreatureTraits(type).speed;
			values.push_back(entry);
			currentArmy.dismiss(i);
		}
	}
	std::sort(values.begin(), values.end());

	int slot = 0;
	for(int si = static_cast<int>(values.size()) - 1; si >= 0; --si)
	{
		const auto & entry = values[static_cast<size_t>(si)];
		if(getCreatureTraits(entry.m_type).attributes & creatureShootingArmy)
		{
			currentArmy.add(entry.m_type, static_cast<int>(entry.m_amount), slot);
			slot += 2;
			if(slot >= armyGroup::ARMY_GROUP_SLOT_COUNT)
				slot = 1;
		}
	}

	int freeSlot = 0;
	for(const auto & entry : values)
	{
		if(!(getCreatureTraits(entry.m_type).attributes & creatureShootingArmy))
		{
			while(freeSlot < armyGroup::ARMY_GROUP_SLOT_COUNT && currentArmy.m_armies[freeSlot] != CREATURE_NONE)
				++freeSlot;
			if(freeSlot < armyGroup::ARMY_GROUP_SLOT_COUNT)
				currentArmy.add(entry.m_type, static_cast<int>(entry.m_amount), freeSlot);
		}
	}
}

void aiArrangeArmyForCombat(hero * currentHero, const hero * enemyHero, const armyGroup & enemy)
{
	if(!currentHero)
		return;
	aiConsolidateArmy(currentHero->m_army);
	splitArmies(currentHero, enemyHero, enemy);
	aiArrangeArmy(currentHero->m_army);
}

long aiGetValueOfArtifact(type_artifact artifact, const hero * owner, unsigned char equipped, unsigned char exact)
{
	aiEnsureInitialized();
	if(artifact.m_artifactId == ARTIFACT_NONE || !owner)
		return 0;

	long value = 0;
	switch(artifact.m_artifactId)
	{
	case ARTIFACT_SPELL_SCROLL:
		if(owner->isInSpellbook(artifact.m_extra))
			return 0;
		if(!equipped && owner->spellIsAvailable(artifact.m_extra))
			return 0;
		return aiGetSpellValue(owner, artifact.m_extra);

	case ARTIFACT_HOLY_GRAIL:
	case ARTIFACT_CATAPULT:
		break;

	case ARTIFACT_BALLISTA:
	{
		value = static_cast<long>(std::sqrt(static_cast<double>(owner->getPrimarySkill(PRIMARY_SKILL_ATTACK) + 1)) * 500.0);
		value += value * owner->getSecondarySkill(eSecSkillBattlefieldBallistics) / 2;
		long armyValue = owner->m_army.getAIValue() * (owner->getPrimarySkillTotal() + 40) / 40;
		return (armyValue + value > 0) ? (armyValue * value / (armyValue + value)) : 0;
	}

	case ARTIFACT_AMMO_CART:
		for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
		{
			int cre = owner->m_army.m_armies[i];
			if(cre != CREATURE_NONE && (getCreatureTraits(cre).attributes & creatureShootingArmy))
				value += getCreatureTraits(cre).AI_value * owner->m_army.m_numTroops[i] / 40;
		}
		return value;

	case ARTIFACT_FIRST_AID_TENT:
	{
		int firstAid = static_cast<int>(owner->getFirstAidFactor() * 25.0f);
		for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
		{
			int cre = owner->m_army.m_armies[i];
			if(cre != CREATURE_NONE)
			{
				const auto & traits = getCreatureTraits(cre);
				if(firstAid >= traits.hitPoints)
					value = max(value, static_cast<long>(traits.AI_value));
				else if(traits.hitPoints > 0)
					value = max(value, static_cast<long>(traits.AI_value * firstAid / traits.hitPoints));
			}
		}
		return value;
	}

	default:
		break;
	}

	int artId = static_cast<int>(artifact.m_artifactId);
	if(artId < 0 || artId >= ARTIFACT_COUNT)
		return getArtifactTraits(artId).m_cost / 2;

	if(g_game)
	{
		auto vt = g_game->m_mapHeader.m_victoryCondition.m_type;
		if((vt == VICTORY_ACQUIRE_ARTIFACT || vt == VICTORY_TRANSPORT_ARTIFACT)
			&& g_game->m_mapHeader.m_victoryCondition.m_artifactNum == artId)
			value = 5000000;
	}

	for(const auto * eff : g_constArtifactEffects[artId])
		value += eff->getValue(owner, equipped, exact);

	int combination = akArtifactTraits[artId].m_comboType;
	if(combination >= 0 && combination < 12)
	{
		const auto & components = g_combinationArtifacts[combination].m_components;
		for(int comp = 0; comp < ARTIFACT_COUNT; ++comp)
		{
			if(components[static_cast<size_t>(comp)])
			{
				for(const auto * eff : g_constArtifactEffects[comp])
					value += eff->getValue(owner, equipped, exact);
			}
		}
	}
	return value;
}

long aiGetEquipValue(type_artifact artifact, const hero * ourHero, unsigned char exact)
{
	if(!ourHero || artifact.m_artifactId == ARTIFACT_NONE)
		return 0;
	int slot = 0;
	for(; slot < kNumAllArtifactSlots; ++slot)
	{
		if(ourHero->canEquipArtifactInEmptySlot(artifact.m_artifactId, slot))
			break;
	}
	long value = max(aiGetValueOfArtifact(artifact, ourHero, 0, exact), 0L);
	if(slot >= kNumAllArtifactSlots)
	{
		long replacedValue = 0;
		for(int equippedSlot = 0; equippedSlot < kNumAllArtifactSlots; ++equippedSlot)
		{
			if(ourHero->canReplaceArtifactInSlot(artifact.m_artifactId, equippedSlot))
				replacedValue = aiGetValueOfArtifact(ourHero->getArtifact(static_cast<TArtifactSlot>(equippedSlot)), ourHero, 1, exact);
		}
		value = max(0L, value - replacedValue);
	}
	return value;
}

long aiGetValueOfArtifactRetail(const type_artifact & artifact, long playerId)
{
	aiEnsureInitialized();
	if(artifact.m_artifactId == ARTIFACT_NONE || !g_game || playerId < 0 || playerId >= NUM_PLAYERS)
		return 0;
	const playerData & player = g_game->m_players[playerId];
	long best = 10;
	for(int i = 0; i < player.m_numHeroes; ++i)
	{
		const hero * h = g_game->getHero(player.m_heroes[i]);
		if(!h) continue;
		long value = aiGetEquipValue(artifact, h, 0);
		if(value > best)
			best = value;
	}
	return best;
}

void aiEquipArtifacts(hero * ourHero)
{
	if(!ourHero)
		return;
	aiEnsureInitialized();
	long baseValue = removeNegativeArtifacts(ourHero);
	int backpackSlot = ourHero->getLastBackpackIndex() + 1;
	while(backpackSlot-- > 0)
	{
		type_artifact art = ourHero->getBackpack(backpackSlot);
		if(art.m_artifactId != ARTIFACT_NONE && addArtifact(ourHero, art, &baseValue, nullptr, 19, nullptr, 0))
			ourHero->removeBackpackArtifact(backpackSlot);
	}
	if(ctx().actionSink)
	{
		if(ctx().actionSink->syncHeroArtifacts(ourHero->m_id, *ourHero))
			ctx().actionSink->resyncFromVCMI();
	}
}

void aiSwapArtifacts(hero * source, hero * dest)
{
	if(!source || !dest || source == dest)
		return;
	aiEnsureInitialized();
	long sourceValue = removeNegativeArtifacts(source);
	long destValue = removeNegativeArtifacts(dest);

	for(int slot = 0; slot < 17; ++slot)
	{
		type_artifact art = source->getArtifact(static_cast<TArtifactSlot>(slot));
		if(art.m_artifactId != ARTIFACT_NONE)
		{
			source->removeArtifact(slot);
			long newSourceValue = getFullValue(source);
			if(addArtifact(dest, art, &destValue, source, slot, &newSourceValue, sourceValue - newSourceValue))
				sourceValue = newSourceValue;
			else
				source->equipArtifact(art, slot);
		}
	}

	int backpackSlot = source->getLastBackpackIndex() + 1;
	while(backpackSlot-- > 0)
	{
		type_artifact art = source->getBackpack(backpackSlot);
		if(art.m_artifactId != ARTIFACT_NONE && addArtifact(dest, art, &destValue, nullptr, 19, nullptr, 0))
			source->removeBackpackArtifact(backpackSlot);
	}
	if(ctx().actionSink)
	{
		if(ctx().actionSink->syncArtifactSwap(source->m_id, dest->m_id, *source, *dest))
			ctx().actionSink->resyncFromVCMI();
	}
}

// ============================================================================
// Strategic Map, Observatory, Ship Cost, Destination Selection & Movement
// ============================================================================

void aiMarkDangerZones(hero * currentHero, long * dangerZones)
{
	if(!currentHero || !dangerZones || !g_game)
		return;
	for(int playerId = 0; playerId < NUM_PLAYERS; ++playerId)
	{
		const playerData & player = g_game->m_players[playerId];
		if(!g_game->onSameTeam(playerId, currentHero->m_owner) && !g_game->m_playerDisabled[playerId])
		{
			for(int hi = 0; hi < player.m_numHeroes; ++hi)
				markDangerZonesForEnemy(currentHero, g_game->getHero(player.m_heroes[hi]), dangerZones);
		}
	}
}

long aiValueOfObservatory(type_point origin, long playerId, long range)
{
	aiEnsureInitialized();
	if(!g_game || !g_game->m_worldMap)
		return 0;
	long value = 0;
	unsigned char playerBit = static_cast<unsigned char>(1u << playerId);
	double distance = static_cast<double>(range) + 0.5;
	long left = max(static_cast<long>(origin.m_x) - range, 0L);
	long right = min(static_cast<long>(origin.m_x) + range + 1, static_cast<long>(g_mapWidth));
	long top = max(static_cast<long>(origin.m_y) - range, 0L);
	long bottom = min(static_cast<long>(origin.m_y) + range + 1, static_cast<long>(g_mapHeight));

	type_point pt;
	pt.m_z = origin.m_z;
	for(pt.m_y = static_cast<short>(top); pt.m_y < bottom; ++pt.m_y)
	{
		for(pt.m_x = static_cast<short>(left); pt.m_x < right; ++pt.m_x)
		{
			double dx = pt.m_x - origin.m_x;
			double dy = pt.m_y - origin.m_y;
			if(std::sqrt(dx * dx + dy * dy) > distance)
				continue;
			if(g_game->getMapExtra(pt) & playerBit)
				continue;
			++value;
			const NewmapCell * cell = g_game->getCell(pt);
			if(cell && cell->m_isTrigger && cell->m_type >= 0 && cell->m_type < ADVENTURE_OBJECT_TRAIT_COUNT)
				value += g_aiEventVisibilityValues[cell->m_type];
		}
	}
	return value;
}

long aiGetShipCost(const hero * ourHero, type_point point)
{
	if(!ourHero || !g_game)
		return -200000;
	const playerData * player = &g_game->m_players[ourHero->m_owner];
	town * shipyardTown = getShipyardTown(player, point.m_x, point.m_y, point.m_z);
	int cost[NUM_RESOURCES] = {0};
	if(!shipyardTown)
	{
		if(getMapShipyardVcmiId(player, point.m_x, point.m_y, point.m_z) < 0)
			return -200000;
	}
	else if(!shipyardTown->hasBuilding(DOCK_ID, true))
	{
		shipyardTown->getBuildingCost(DOCK_ID, cost);
	}
	cost[WOOD] += 10;
	cost[GOLD] += 1000;
	return -aiResourceCost(player, cost);
}

void aiBuildShip(const hero * ourHero, long x, long y, long z)
{
	if(!ourHero || !g_game)
		return;
	if(ourHero->belongsToHuman() && !g_goSolo)
		return;
	playerData * player = &g_game->m_players[ourHero->m_owner];
	town * shipyardTown = getShipyardTown(player, x, y, z);
	int shipyardObjId = -1;
	if(!shipyardTown)
	{
		shipyardObjId = getMapShipyardVcmiId(player, x, y, z);
		if(shipyardObjId < 0)
			return;
	}
	else
	{
		if(!shipyardTown->hasBuilding(DOCK_ID, true) && !shipyardTown->buyBuilding(DOCK_ID))
			return;
		shipyardObjId = shipyardTown->m_vcmiObjectId;
	}
	if(player->m_resources[WOOD] < 10 || player->m_resources[GOLD] < 1000)
		return;
	if(ctx().actionSink && shipyardObjId >= 0)
	{
		if(ctx().actionSink->buildBoat(shipyardObjId))
			ctx().actionSink->resyncFromVCMI();
		return;
	}
	player->m_resources[GOLD] -= 1000;
	player->m_resources[WOOD] -= 10;
}

int aiChooseDestination(hero * currentHero, long maxDistance, HeroDestination & bestPoint,
	long & bestRawValue, bool allowSpells, bool exploreMode)
{
	aiEnsureInitialized();
	if(!currentHero || !g_game || !g_searchArray)
		return 0;

	std::vector<HeroDestination> destinations;
	long mapCells = static_cast<long>(g_game->getNumMapLevels()) * g_mapWidth * g_mapHeight;
	long rawValue = findAllDestinations(currentHero, g_searchArray, destinations, maxDistance, 0, allowSpells ? 1 : 0, exploreMode ? 1 : 0);

	std::vector<long> strategicMap(static_cast<size_t>(std::max(1L, mapCells)), 0);
	markStrategicMap(currentHero, strategicMap.data(), destinations);

	type_point start = currentHero->getLocation();
	long nearbyCost = currentHero->m_maxMovePoints * 21 / 100;
	long bestDistance = 0x7fff;
	unsigned char noTowns = (g_game->m_players[ctx().netLocalGamePos].m_numTowns == 0) ? 1 : 0;
	bestPoint.m_isCritical = 0;

	if(bestPoint.m_point.m_x < 0)
	{
		bestPoint.m_isNearby = 0;
		if(rawValue < 0)
		{
			bestPoint.m_value = 0;
		}
		else
		{
			bestPoint.m_value = 1;
			if(!g_searchArray->limitWasReached())
				unblockLith(currentHero, bestPoint, bestDistance);
		}
	}
	else
	{
		bestDistance = bestPoint.m_moveCost;
		rawValue = bestRawValue;
		if(bestDistance > 100)
			rawValue = rawValue * 100 / bestDistance;
		pathCell * bestCell = g_searchArray->getCell(bestPoint.m_point, false);
		bestPoint.m_isNearby = (bestCell && (bestCell->m_lastPoint == start || bestCell->m_cost <= nearbyCost || bestPoint.m_moveCost <= nearbyCost)) ? 1 : 0;
		if(!bestCell || bestCell->m_adjustedCost > bestCell->m_cost || rawValue < 0 || !noTowns)
			bestPoint.m_isNearby = 0;
	}

	for(auto point : destinations)
	{
		if(bestPoint.m_value > 0 && point.m_value == 0)
			continue;
		pathCell * currentPathCell = g_searchArray->getCell(point.m_point, false);
		if(!currentPathCell)
			continue;
		unsigned char isNearby = 0;
		if(currentPathCell->m_lastPoint == start)
		{
			const NewmapCell * lastCell = g_game->getCell(currentPathCell->m_lastPoint);
			if(lastCell && lastCell->m_isTrigger)
				isNearby = 1;
		}
		if(currentPathCell->m_cost <= nearbyCost || point.m_moveCost <= nearbyCost)
			isNearby = 1;
		if(currentPathCell->m_adjustedCost > currentPathCell->m_cost || !noTowns)
			isNearby = 0;

		long candidateRaw = netValueOfLocation(currentHero, point, strategicMap.data(), currentPathCell, g_searchArray);
		long value = candidateRaw;
		if(candidateRaw > 0)
		{
			if(point.m_moveCost > 100)
				value = candidateRaw * 100 / point.m_moveCost;
			if(value < 1)
				value = 1;
		}
		else if(candidateRaw < 0)
		{
			isNearby = 0;
		}

		if(point.m_value == 0 && value <= rawValue)
			continue;
		if(!point.m_isCritical && ((bestPoint.m_value == 0 && point.m_value == 0) || (bestPoint.m_value > 0 && point.m_value > 0)))
		{
			if(!bestPoint.m_isNearby)
			{
				if(!isNearby && value <= rawValue)
					continue;
			}
			else
			{
				if(!isNearby)
					continue;
				if(bestDistance < currentPathCell->m_cost)
					continue;
				if(bestDistance == currentPathCell->m_cost && value <= rawValue)
					continue;
			}
		}

		bestPoint = point;
		bestDistance = currentPathCell->m_cost;
		bestRawValue = candidateRaw;
		bestPoint.m_isNearby = isNearby;
		rawValue = value;
		if(bestPoint.m_isCritical)
			break;
	}

	if(bestDistance > currentHero->m_movePoints)
		bestDistance -= currentHero->m_movePoints;
	else
		bestDistance = 0;
	currentHero->m_pathTarget = bestPoint.m_point;
	currentHero->m_targetIsCritical = bestPoint.m_isCritical != 0;
	currentHero->m_targetDistance = static_cast<int>(bestDistance);
	return static_cast<int>(rawValue);
}

void aiAttemptMove(hero * currentHero, HeroDestination & bestPoint, long & /*bestRawValue*/, bool /*exploreMode*/)
{
	if(!currentHero || !g_game || !g_searchArray)
		return;

	// Retail Grail dig check (ai_player.cpp:3992)
	if(ctx().currentPlayerPtr && ctx().currentPlayerPtr->m_puzzleGuess == currentHero->getLocation()
		&& currentHero->getLocation() == currentHero->getTarget())
	{
		if(currentHero->m_movePoints == currentHero->m_maxMovePoints)
		{
			if(ctx().actionSink)
			{
				ctx().actionSink->digForGrail(currentHero->m_id);
				ctx().actionSink->resyncFromVCMI();
			}
			else
			{
				currentHero->m_movePoints = 0;
			}
		}
		else
		{
			currentHero->m_movePoints = 0;
		}
		return;
	}

	std::vector<pathCell> path;
	buildPathSteps(currentHero, g_searchArray, path, bestPoint);
	if(path.empty())
	{
		currentHero->m_movePoints = 0;
		return;
	}

	// Town Portal on step 0
	if(path[0].m_townPortal)
	{
		int townId = g_game->getTownId(path[0].m_point.m_x, path[0].m_point.m_y, path[0].m_point.m_z);
		int townVcmiId = (townId >= 0 && g_game->getTown(townId)) ? g_game->getTown(townId)->m_vcmiObjectId : -1;
		if(ctx().actionSink)
		{
			if(ctx().actionSink->castAdventureSpell(currentHero->m_id, SPELL_TOWN_PORTAL, path[0].m_point, townVcmiId))
				ctx().actionSink->resyncFromVCMI();
			else
				currentHero->m_movePoints = 0;
		}
		else
		{
			currentHero->m_x = path[0].m_point.m_x;
			currentHero->m_y = path[0].m_point.m_y;
			currentHero->m_z = path[0].m_point.m_z;
			currentHero->useSpell(currentHero->getManaCost(SPELL_TOWN_PORTAL));
			int movePenalty = (currentHero->getSpellLevel(SPELL_TOWN_PORTAL) == eMasteryExpert) ? 200 : 300;
			currentHero->m_movePoints = max(0, currentHero->m_movePoints - movePenalty);
		}
		return;
	}

	// Castle Gate on step 0
	if(path[0].m_castleGate)
	{
		int srcTownId = g_game->getTownId(currentHero->m_x, currentHero->m_y, currentHero->m_z);
		int dstTownId = g_game->getTownId(path[0].m_point.m_x, path[0].m_point.m_y, path[0].m_point.m_z);
		if(srcTownId >= 0 && g_game->getTown(srcTownId) && !g_game->getTown(srcTownId)->hasBuilding(EXTRA_1_ID, true))
			g_game->getTown(srcTownId)->buyBuilding(EXTRA_1_ID);
		if(dstTownId >= 0 && g_game->getTown(dstTownId) && !g_game->getTown(dstTownId)->hasBuilding(EXTRA_1_ID, true))
			g_game->getTown(dstTownId)->buyBuilding(EXTRA_1_ID);
	}

	// Dimension Door check (exact retail thresholds)
	if(attemptTeleport(currentHero, path, 0))
		return;

	// Fly / Water Walk activation if needed on step 0
	if(path[0].m_flying && !checkMoveSpell(currentHero, path, 0, SPELL_FLY, currentHero->isFlying(0) ? 1 : 0))
		return;
	if(path[0].m_waterWalking && !checkMoveSpell(currentHero, path, 0, SPELL_WATER_WALK,
		(currentHero->isFlying(0) || currentHero->canWalkOnWater(0)) ? 1 : 0))
		return;

	// Summon Boat / Build Ship before stepping onto water
	if(path[0].m_inBoat && !currentHero->m_inBoat)
	{
		const NewmapCell * waterCell = g_game->getCell(path[0].m_point);
		if(waterCell && !(waterCell->m_type == BOAT && waterCell->m_isTrigger))
		{
			if(currentHero->canSummonBoat())
			{
				if(ctx().actionSink)
				{
					ctx().actionSink->castAdventureSpell(currentHero->m_id, SPELL_SUMMON_BOAT, path[0].m_point);
					ctx().actionSink->resyncFromVCMI();
				}
				return;
			}
			if(waterCell->m_canBuildShip)
				aiBuildShip(currentHero, path[0].m_point.m_x, path[0].m_point.m_y, path[0].m_point.m_z);
		}
	}

	// Pre-combat army arrangement if destination is a hostile encounter (retail events::DoCombat -> aiArrangeArmyForCombat)
	const NewmapCell * finalCell = g_game->getCell(path.back().m_point);
	if(finalCell && finalCell->m_isTrigger
		&& (finalCell->m_type == MONSTER || finalCell->m_type == HERO || finalCell->m_type == TOWN || finalCell->m_type == GARRISON))
	{
		armyGroup enemyArmy;
		const hero * enemyHero = nullptr;
		bool isHostile = false;
		if(finalCell->m_type == MONSTER && finalCell->m_monsterType != CREATURE_NONE)
		{
			enemyArmy = armyGroup(finalCell->m_monsterType, finalCell->m_monsterCount);
			isHostile = true;
		}
		else if(finalCell->m_type == HERO)
		{
			enemyHero = g_game->getHero(finalCell->m_extraInfo);
			if(enemyHero && !g_game->onSameTeam(enemyHero->m_owner, currentHero->m_owner))
			{
				enemyArmy = enemyHero->m_army;
				isHostile = true;
			}
		}
		else if(finalCell->m_type == TOWN)
		{
			const town * t = g_game->getTown(finalCell->m_extraInfo);
			if(t && !g_game->onSameTeam(t->m_owner, currentHero->m_owner))
			{
				enemyArmy = t->getArmy();
				if(t->m_garrisonHeroId >= 0)
					enemyHero = g_game->getHero(t->m_garrisonHeroId);
				isHostile = true;
			}
		}
		else if(finalCell->m_type == GARRISON)
		{
			const garrison * g = g_game->getGarrison(finalCell->m_extraInfo);
			if(g && !g_game->onSameTeam(g->m_playerOwner, currentHero->m_owner))
			{
				enemyArmy = g->m_garrisonArmy;
				isHostile = true;
			}
		}
		if(isHostile && enemyArmy.hasCreatures())
		{
			armyGroup before = currentHero->m_army;
			aiArrangeArmyForCombat(currentHero, enemyHero, enemyArmy);
			if(ctx().actionSink && std::memcmp(&before, &currentHero->m_army, sizeof(armyGroup)) != 0)
			{
				if(ctx().actionSink->syncHeroArmyArrangement(currentHero->m_id, currentHero->m_army))
					ctx().actionSink->resyncFromVCMI();
			}
		}
	}

	// Build point sequence up to this turn's reach or full target for VCMI action sink
	std::vector<type_point> retailPathPoints;
	retailPathPoints.reserve(path.size());
	for(const auto & pc : path)
		retailPathPoints.push_back(pc.m_point);

	if(ctx().actionSink)
	{
		bool progressed = ctx().actionSink->moveHero(currentHero->m_id, bestPoint.m_point, retailPathPoints, true);
		ctx().actionSink->resyncFromVCMI();
		if(!progressed)
		{
			// Hero could not advance toward this target — put to sleep this turn to prevent infinite loops
			if(hero * refreshed = g_game->getHero(currentHero->m_id))
				refreshed->m_isSleeping = true;
		}
		else
		{
			if(hero * refreshed = g_game->getHero(currentHero->m_id))
			{
				const NewmapCell * landed = g_game->getCell(refreshed->getLocation());
				if(landed && landed->m_type == HUT_OF_MAGI && landed->m_isTrigger && ctx().aiPlayersPtr)
					ctx().aiPlayersPtr[refreshed->m_owner].clearMagusHutValue();
				aiSetHeroBonuses(refreshed);
			}
		}
		return;
	}

	// Offline shadow simulation (unit tests without VCMI sink)
	long spent = 0;
	for(const auto & pc : path)
	{
		long stepCost = static_cast<long>(pc.m_cost) - spent;
		if(stepCost > currentHero->m_movePoints)
		{
			currentHero->m_movePoints = 0;
			break;
		}
		currentHero->m_movePoints -= static_cast<int>(stepCost);
		spent = pc.m_cost;
		currentHero->m_x = pc.m_point.m_x;
		currentHero->m_y = pc.m_point.m_y;
		currentHero->m_z = pc.m_point.m_z;
	}
	aiSetHeroBonuses(currentHero);
}

} // namespace RetailAI::shadow
