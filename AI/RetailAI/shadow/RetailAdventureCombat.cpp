/*
 * RetailAdventureCombat.cpp, part of VCMI engine
 *
 * Direct port of retail HoMM3 adventure-layer combat evaluator from
 * homm3-decomp/src/ai_combat.cpp (100% MAX matched in decomp).
 */
#include "StdInc.h"
#include "RetailAdventureCombat.h"
#include "RetailAdventureAI.h"
#include "RetailDecompCompat.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace RetailAI::shadow
{

namespace
{

const unsigned int g_aiSpellDirectDamage = 0x8000;
const unsigned int g_aiSpellOpeningDamage = 0x10000;
const unsigned int g_aiSpellMassDamage = 0x20000;
const unsigned int g_aiSpellEnchantment = 0x40000;
const unsigned int g_aiSpellResurrection = 0x80000;
const unsigned int g_aiSpellClassMask = 0x1f8000;

const unsigned int g_ctaFlying = 0x2;
const unsigned int g_ctaShooter = 0x4;
const unsigned int g_ctaNoMeleePenalty = 0x1000;
const unsigned int g_ctaDoubleRangedValue = 0x8000;

const double g_defenseEstimates[5] = { 0.5, 0.5, 1.0, 1.25, 1.25 };

} // namespace

long type_monster_data::getEnchantmentValue(type_spell_choice & choice, const hero * castingHero, const hero * targetHero) const
{
	if(m_totalValue == 0)
		return 0;
	long turns = choice.m_duration;
	if(turns > 5)
		turns = 5;
	long value = getSpellTraits(choice.m_spell).m_AI_value[choice.m_mastery];
	float chance = getSpellWorkChance(choice.m_spell, m_type, castingHero, targetHero);
	return static_cast<long>(value * turns * m_totalValue * chance / 500.0);
}

void type_monster_data::castEnchantment(long spellValue, unsigned char increase)
{
	if(m_totalValue <= 0)
		return;
	double previous = m_totalValue * m_combatValuePerHit;
	if(previous <= 0.0)
		return;
	int64_t perCreature = static_cast<int64_t>(m_value) * spellValue / m_totalValue;
	if(increase)
	{
		m_totalValue += spellValue;
		m_value += static_cast<long>(perCreature);
	}
	else
	{
		m_totalValue = max(0L, m_totalValue - spellValue);
		m_value = max(1L, m_value - static_cast<long>(perCreature));
	}
	m_combatValuePerHit = m_totalValue / previous;
}

long type_monster_data::getResurrectionValue(type_spell_choice & choice, const hero * castingHero) const
{
	if(m_originalNumber <= m_number || m_value <= 0)
		return 0;
	if(getSpellWorkChance(choice.m_spell, m_type, castingHero, castingHero) == 0.0f)
		return 0;
	long value = choice.getMasteryValue() + getSpellTraits(choice.m_spell).m_power_factor * choice.m_power;
	if(castingHero)
		value += castingHero->getHeroSpellBonus(choice.m_spell, getCreatureTraits(m_type).level, value);
	long resurrected = min(static_cast<long>(value * m_combatValuePerHit) / m_value, m_originalNumber - m_number);
	return resurrected * m_value;
}

void type_monster_data::castResurrection(type_spell_choice & choice, const hero * castingHero)
{
	if(m_value <= 0)
		return;
	long resurrected = getResurrectionValue(choice, castingHero) / m_value;
	m_number += resurrected;
	m_totalValue += resurrected * m_value;
}

long type_monster_data::getSpellDamage(SpellID spell, const hero * castingHero, const hero * targetHero, long damage) const
{
	if(m_totalValue == 0)
		return 0;
	damage = static_cast<long>(getSpellWorkChance(spell, m_type, castingHero, targetHero) * damage);
	if(damage == 0)
		return 0;
	damage = modifySpellDamage(damage, spell, m_type);
	if(damage == 0)
		return 0;
	if(castingHero)
		damage = castingHero->modifySpellDamage(spell, static_cast<int>(damage), nullptr);
	if(damage == 0)
		return 0;
	damage = static_cast<long>(damage * m_combatValuePerHit);
	return min(damage, m_totalValue);
}

long type_monster_data::takeDamage(long damage)
{
	if(m_totalValue < damage || m_value <= 0)
	{
		damage = m_totalValue;
		m_totalValue = 0;
		m_number = 0;
	}
	else
	{
		m_totalValue -= damage;
		m_number = (m_totalValue + m_value - 1) / m_value;
	}
	return damage;
}

type_AI_combat_data::type_AI_combat_data(
	const hero * newHero, const armyGroup * newArmy,
	double baseModifier, const hero * enemyHero,
	const town * enemyTown, NewmapCell * mapCell)
{
	m_currentHero = const_cast<hero *>(newHero);
	m_currentArmy = const_cast<armyGroup *>(newArmy);
	checkWallArcheryPenalty(enemyTown);
	m_enemyHero = const_cast<hero *>(enemyHero);

	m_mana = newHero ? m_currentHero->m_mana : 0;

	m_canCastSpells = 1;
	if(!m_currentHero || !m_currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
		m_canCastSpells = 0;
	if(m_currentHero && m_currentHero->isWieldingArtifact(ARTIFACT_ORB_OF_INHIBITION))
		m_canCastSpells = 0;

	m_magicTerrain = -1;
	if(mapCell)
	{
		switch(mapCell->getSpecialTerrain())
		{
		case MAGIC_PLAINS:  m_magicTerrain = MAGIC_TERRAIN_MAGIC_PLAINS; break;
		case LUCID_POOLS:   m_magicTerrain = MAGIC_TERRAIN_LUCID_POOLS; break;
		case FIERY_FIELDS:  m_magicTerrain = MAGIC_TERRAIN_FIERY_FIELDS; break;
		case ROCKLANDS:     m_magicTerrain = MAGIC_TERRAIN_ROCKLANDS; break;
		case MAGIC_CLOUDS:  m_magicTerrain = MAGIC_TERRAIN_MAGIC_CLOUDS; break;
		case CURSED_GROUND:
			m_magicTerrain = MAGIC_TERRAIN_CURSED_GROUND;
			if(g_game && g_game->m_gameVersion >= 2)
				break;
			[[fallthrough]];
		case GARRISON:
			m_canCastSpells = 0;
			break;
		default:
			break;
		}
	}

	if(m_enemyHero && m_enemyHero->isWieldingArtifact(ARTIFACT_ORB_OF_INHIBITION))
		m_canCastSpells = 0;
	initializeCreatures(baseModifier, m_enemyHero);
}

void type_AI_combat_data::initializeCreatures(double baseModifier, const hero * enemyHero)
{
	type_monster_data unit;
	double forceModifier = baseModifier;

	m_tacticsAdvantage = 0;
	if(m_currentHero)
		m_tacticsAdvantage = m_currentHero->getSecondarySkill(eSecSkillBattleTactics);
	if(enemyHero)
	{
		m_tacticsAdvantage -= enemyHero->getSecondarySkill(eSecSkillBattleTactics);
		if(m_tacticsAdvantage < 0)
			m_tacticsAdvantage = 0;
	}

	if(m_currentHero)
	{
		long attack = m_currentHero->getPrimarySkill(0);
		long defense = m_currentHero->getPrimarySkill(1);
		if(enemyHero)
		{
			long enemyDefense = enemyHero->getPrimarySkill(1);
			attack -= min(attack, enemyDefense);
			long enemyAttack = enemyHero->getPrimarySkill(0);
			defense -= min(defense, enemyAttack);
		}
		forceModifier = std::sqrt(attack * 0.05 + 1.0)
			* std::sqrt(defense * 0.05 + 1.0)
			* baseModifier;
	}

	double archeryModifier = m_currentHero ? (m_currentHero->getArcheryFactor() / 5.0) : 0.2;
	long speedBonus = m_currentHero ? m_currentHero->getCombatSpeedBonus() : 0;

	m_totalCombatValue = 0;
	if(!m_currentArmy)
		return;

	for(long i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; i++)
	{
		int creatureId = m_currentArmy->m_armies[i];
		if(creatureId == CREATURE_NONE || m_currentArmy->m_numTroops[i] <= 0)
			continue;

		TCreatureType creature = static_cast<TCreatureType>(creatureId);
		const TCreatureTypeTraits & traits = getCreatureTraits(creatureId);
		double hitPoints = std::max(1, traits.hitPoints);
		if(m_currentHero)
			hitPoints += m_currentHero->getHitPointBonus(creatureId);

		long speed = std::max(1L, static_cast<long>(traits.speed) + speedBonus);
		unsigned int attributes = traits.attributes;

		unit.m_index = i;
		unit.m_type = creature;
		unit.m_number = m_currentArmy->m_numTroops[i];
		unit.m_originalNumber = unit.m_number;
		unit.m_speed = speed;
		unit.m_value = std::max(1L, static_cast<long>(
			std::sqrt(hitPoints / std::max(1, traits.hitPoints))
			* std::max(1, traits.baseFightValue) * forceModifier));
		unit.m_totalValue = unit.m_value * unit.m_number;
		unit.m_catagory = getCatagory(creature, speed);
		unit.m_combatValuePerHit = static_cast<double>(unit.m_value) / hitPoints;
		unit.m_meleeModifier = 0.2;
		unit.m_finalMeleeModifier = 1.0;
		unit.m_rangedModifier = 0.0;

		if(unit.m_catagory == const_ranged)
		{
			if(!(attributes & g_ctaNoMeleePenalty))
			{
				unit.m_meleeModifier = 0.1;
				unit.m_finalMeleeModifier = 0.7;
			}
			unit.m_rangedModifier = archeryModifier;
			if(attributes & g_ctaDoubleRangedValue)
				unit.m_rangedModifier *= 2.0;
			if(m_wallArcheryPenalty && creature != CREATURE_ARCH_MAGE)
				unit.m_rangedModifier /= 2.0;
		}

		m_totalCombatValue += unit.m_totalValue;
		m_creatures.push_back(unit);
	}

	std::sort(m_creatures.begin(), m_creatures.end());
}

void type_AI_combat_data::checkWallArcheryPenalty(const town * enemyTown)
{
	m_wallArcheryPenalty = 0;
	m_wallSpeedLimit = 0;
	if(!enemyTown)
		return;
	if(enemyTown->hasBuilding(CASTLE_FORT_ID, false))
	{
		m_wallArcheryPenalty = 1;
		m_wallSpeedLimit = 4;
	}
	if(enemyTown->hasBuilding(CASTLE_CITADEL_ID, false))
	{
		m_wallArcheryPenalty = 1;
		m_wallSpeedLimit = 5;
	}
	if(enemyTown->hasBuilding(CASTLE_CASTLE_ID, false))
	{
		m_wallArcheryPenalty = 1;
		m_wallSpeedLimit = 6;
	}
	if(m_currentHero)
	{
		if(m_currentHero->spellIsAvailable(SPELL_EARTHQUAKE))
		{
			m_wallArcheryPenalty = 0;
			m_wallSpeedLimit = 0;
		}
		if(m_wallSpeedLimit > 0)
		{
			m_wallSpeedLimit = static_cast<short>(m_wallSpeedLimit - m_currentHero->getSecondarySkill(eSecSkillSiegeBallistics));
			if(m_wallSpeedLimit < 2)
				m_wallSpeedLimit = 2;
		}
	}
	if(m_wallSpeedLimit > 4)
		m_wallSpeedLimit = 4;
}

type_speed_catagory type_AI_combat_data::getCatagory(TCreatureType creature, long speed) const
{
	unsigned int attributes = getCreatureTraits(creature).attributes;
	if(attributes & g_ctaShooter)
		return const_ranged;
	if(speed <= 0)
		return const_slow;
	long catagory = (speed + 2 * (7 - m_tacticsAdvantage)) / speed;
	if(catagory > const_slow)
		catagory = const_slow;
	if(m_wallSpeedLimit > catagory && !(attributes & g_ctaFlying))
		catagory = m_wallSpeedLimit;
	return static_cast<type_speed_catagory>(catagory);
}

void type_AI_combat_data::adjustArmy(unsigned char /*dismissHero*/)
{
	if(!m_currentArmy)
		return;
	if(m_totalCombatValue <= 0)
	{
		for(short i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; i++)
			m_currentArmy->dismiss(i);
		return;
	}
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		const type_monster_data & unit = m_creatures[static_cast<size_t>(i)];
		if(unit.m_index < 0 || unit.m_index >= armyGroup::ARMY_GROUP_SLOT_COUNT)
			continue;
		if(unit.m_number <= 0)
			m_currentArmy->dismiss(unit.m_index);
		else
			m_currentArmy->m_numTroops[unit.m_index] = unit.m_number;
	}
}

long type_AI_combat_data::getFastestSpeed() const
{
	long fastest = 0;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
		if(m_creatures[static_cast<size_t>(i)].m_number > 0)
			fastest = max(fastest, m_creatures[static_cast<size_t>(i)].m_speed);
	return fastest;
}

long type_AI_combat_data::getNextChainLightningTarget(long excluded, const type_AI_combat_data & defender, long start, long damage) const
{
	if(damage == 0)
		return -1;
	long i;
	for(i = start; i-- > 0;)
	{
		if(excluded & (1L << i))
			continue;
		if(defender.m_creatures[static_cast<size_t>(i)].getSpellDamage(SPELL_CHAIN_LIGHTNING, m_currentHero, defender.m_currentHero, damage) > 0)
			break;
	}
	if(i >= 0)
		return i;
	for(i = start; static_cast<size_t>(++i) < defender.m_creatures.size();)
	{
		if(excluded & (1L << i))
			continue;
		if(defender.m_creatures[static_cast<size_t>(i)].getSpellDamage(SPELL_CHAIN_LIGHTNING, m_currentHero, defender.m_currentHero, damage) > 0)
			break;
	}
	if(static_cast<size_t>(i) < defender.m_creatures.size())
		return i;
	return -1;
}

void type_AI_combat_data::getChainLightningValue(type_spell_choice & choice, const type_AI_combat_data & defender, long damage) const
{
	long excluded = 1L << choice.m_target;
	long target = choice.m_target;
	for(long i = 0; i < 3; i++)
	{
		damage /= 2;
		target = getNextChainLightningTarget(excluded, defender, target, damage);
		if(target < 0)
			break;
		choice.m_value += defender.m_creatures[static_cast<size_t>(target)].getSpellDamage(
			choice.m_spell, m_currentHero, defender.m_currentHero, damage);
		excluded |= 1L << target;
	}
}

void type_AI_combat_data::getAreaValue(type_spell_choice & choice, const type_AI_combat_data & defender, long damage, long extraTargets) const
{
	long targetIndex = defender.m_creatures[static_cast<size_t>(choice.m_target)].m_index;
	for(size_t i = 0; i < defender.m_creatures.size(); i++)
	{
		if(std::labs(targetIndex - defender.m_creatures[i].m_index) != 1)
			continue;
		long value = defender.m_creatures[i].getSpellDamage(choice.m_spell, m_currentHero, defender.m_currentHero, damage);
		if(value <= 0)
			continue;
		choice.m_value += value;
		if(--extraTargets == 0)
			break;
	}
}

void type_AI_combat_data::getDamageSpellValue(type_spell_choice & choice, const type_AI_combat_data & defender) const
{
	long damage = choice.getMasteryValue() + getSpellTraits(choice.m_spell).m_power_factor * choice.m_power;
	for(long i = static_cast<long>(defender.m_creatures.size()); i-- > 0;)
	{
		long value = defender.m_creatures[static_cast<size_t>(i)].getSpellDamage(choice.m_spell, m_currentHero, defender.m_currentHero, damage);
		if(value > choice.m_value)
		{
			choice.m_target = i;
			choice.m_value = value;
		}
	}
	if(choice.m_value <= 0)
		return;
	switch(choice.m_spell)
	{
	case SPELL_CHAIN_LIGHTNING:
		getChainLightningValue(choice, defender, damage);
		break;
	case SPELL_FROST_RING:
	case SPELL_FIREBALL:
	case SPELL_METEOR_SHOWER:
		getAreaValue(choice, defender, damage, 1);
		break;
	case SPELL_INFERNO:
		getAreaValue(choice, defender, damage, 2);
		break;
	default:
		break;
	}
}

void type_AI_combat_data::castChainLightning(type_spell_choice & choice, type_AI_combat_data & defender, long damage) const
{
	long excluded = 1L << choice.m_target;
	long target = choice.m_target;
	for(long i = 0; i < 3; i++)
	{
		damage /= 2;
		target = getNextChainLightningTarget(excluded, defender, target, damage);
		if(target < 0)
			break;
		long value = defender.m_creatures[static_cast<size_t>(target)].getSpellDamage(
			choice.m_spell, m_currentHero, defender.m_currentHero, damage);
		value = defender.m_creatures[static_cast<size_t>(target)].takeDamage(value);
		defender.m_totalCombatValue -= value;
		excluded |= 1L << target;
	}
}

void type_AI_combat_data::castAreaEffect(type_spell_choice & choice, type_AI_combat_data & defender, long damage, long extraTargets) const
{
	long targetIndex = defender.m_creatures[static_cast<size_t>(choice.m_target)].m_index;
	for(size_t i = 0; i < defender.m_creatures.size(); i++)
	{
		if(std::labs(targetIndex - defender.m_creatures[i].m_index) != 1)
			continue;
		long value = defender.m_creatures[i].getSpellDamage(choice.m_spell, m_currentHero, defender.m_currentHero, damage);
		if(value <= 0)
			continue;
		defender.m_totalCombatValue -= defender.m_creatures[i].takeDamage(value);
		if(--extraTargets == 0)
			break;
	}
}

void type_AI_combat_data::castDamageSpell(type_spell_choice & choice, type_AI_combat_data & defender) const
{
	if(choice.m_target < 0 || static_cast<size_t>(choice.m_target) >= defender.m_creatures.size())
		return;
	long damage = choice.getMasteryValue() + getSpellTraits(choice.m_spell).m_power_factor * choice.m_power;
	long value = defender.m_creatures[static_cast<size_t>(choice.m_target)].getSpellDamage(
		choice.m_spell, m_currentHero, defender.m_currentHero, damage);
	defender.m_totalCombatValue -= defender.m_creatures[static_cast<size_t>(choice.m_target)].takeDamage(value);
	switch(choice.m_spell)
	{
	case SPELL_CHAIN_LIGHTNING:
		castChainLightning(choice, defender, damage);
		break;
	case SPELL_FROST_RING:
	case SPELL_FIREBALL:
	case SPELL_METEOR_SHOWER:
		castAreaEffect(choice, defender, damage, 1);
		break;
	case SPELL_INFERNO:
		castAreaEffect(choice, defender, damage, 2);
		break;
	default:
		break;
	}
}

unsigned char type_AI_combat_data::hasCreature(TCreatureType creature) const
{
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
		if(m_creatures[static_cast<size_t>(i)].m_type == creature && m_creatures[static_cast<size_t>(i)].m_number > 0)
			return 1;
	return 0;
}

long type_AI_combat_data::getMassDamageValue(type_spell_choice & choice, const hero * castingHero) const
{
	long value = 0;
	long damage = choice.getMasteryValue() + getSpellTraits(choice.m_spell).m_power_factor * choice.m_power;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
		value += m_creatures[static_cast<size_t>(i)].getSpellDamage(choice.m_spell, castingHero, m_currentHero, damage);
	return value;
}

void type_AI_combat_data::getMassDamageValue(type_spell_choice & choice, type_AI_combat_data & defender) const
{
	long ownDamage = getMassDamageValue(choice, m_currentHero);
	long defenderDamage = defender.getMassDamageValue(choice, m_currentHero);
	if(ownDamage < m_totalCombatValue && ownDamage < defenderDamage)
		choice.m_value = defenderDamage - ownDamage;
}

void type_AI_combat_data::castMassDamageSpell(type_spell_choice & choice, const hero * castingHero)
{
	long value = 0;
	long damage = choice.getMasteryValue() + getSpellTraits(choice.m_spell).m_power_factor * choice.m_power;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		value += m_creatures[static_cast<size_t>(i)].getSpellDamage(choice.m_spell, castingHero, m_currentHero, damage);
		value = m_creatures[static_cast<size_t>(i)].takeDamage(value);
		m_totalCombatValue -= value;
	}
}

void type_AI_combat_data::getEnchantmentValue(type_spell_choice & choice, const hero * castingHero) const
{
	unsigned char mass = !spellTargetsASingleArmy(choice.m_spell, choice.m_mastery);
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		const type_monster_data & monster = m_creatures[static_cast<size_t>(i)];
		long value = monster.getEnchantmentValue(choice, castingHero, m_currentHero);
		if(mass)
		{
			choice.m_value += value;
		}
		else if(choice.m_value < value)
		{
			choice.m_target = i;
			choice.m_value = value;
		}
	}
}

void type_AI_combat_data::getEnchantmentValue(type_spell_choice & choice, type_AI_combat_data & defender) const
{
	if(!defender.m_canCastSpells
		&& (choice.m_spell == SPELL_DISPEL
			|| choice.m_spell == SPELL_ANTI_MAGIC
			|| choice.m_spell == SPELL_PROTECTION_FROM_AIR
			|| choice.m_spell == SPELL_PROTECTION_FROM_FIRE
			|| choice.m_spell == SPELL_PROTECTION_FROM_WATER
			|| choice.m_spell == SPELL_PROTECTION_FROM_EARTH
			|| choice.m_spell == SPELL_MAGIC_MIRROR
			|| choice.m_spell == SPELL_CURE))
		return;

	if(choice.m_spell == SPELL_DISPEL)
	{
		getEnchantmentValue(choice, m_currentHero);
		if(choice.m_mastery < eMasteryAdvanced)
			return;
		type_spell_choice ourChoice = choice;
		defender.getEnchantmentValue(choice, m_currentHero);
		if(choice.m_mastery != eMasteryAdvanced)
			return;
		if(ourChoice.m_value >= choice.m_value)
			return;
		choice.m_secondTargetHex = choice.m_target;
		choice.m_target = -1;
		return;
	}

	if(getSpellTraits(choice.m_spell).m_karma > 0)
		getEnchantmentValue(choice, m_currentHero);
	else
		defender.getEnchantmentValue(choice, m_currentHero);
}

void type_AI_combat_data::castEnchantment(type_spell_choice & choice, const hero * castingHero, unsigned char increase)
{
	long value;
	if(spellTargetsASingleArmy(choice.m_spell, choice.m_mastery))
	{
		if(choice.m_target >= 0 && static_cast<size_t>(choice.m_target) < m_creatures.size())
		{
			value = m_creatures[static_cast<size_t>(choice.m_target)].getEnchantmentValue(choice, castingHero, m_currentHero);
			m_creatures[static_cast<size_t>(choice.m_target)].castEnchantment(value, increase);
		}
		return;
	}
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		value = m_creatures[static_cast<size_t>(i)].getEnchantmentValue(choice, castingHero, m_currentHero);
		if(value > 0)
			m_creatures[static_cast<size_t>(i)].castEnchantment(value, increase);
	}
}

void type_AI_combat_data::castEnchantment(type_spell_choice & choice, type_AI_combat_data & defender)
{
	if(choice.m_spell == SPELL_DISPEL)
	{
		if(choice.m_mastery < eMasteryExpert)
		{
			if(choice.m_target < 0)
			{
				if(choice.m_secondTargetHex >= 0)
				{
					choice.m_target = choice.m_secondTargetHex;
					defender.castEnchantment(choice, m_currentHero, 0);
				}
			}
			else
			{
				castEnchantment(choice, m_currentHero, 1);
			}
		}
		else
		{
			castEnchantment(choice, m_currentHero, 1);
			defender.castEnchantment(choice, m_currentHero, 0);
		}
	}
	else if(getSpellTraits(choice.m_spell).m_karma > 0)
	{
		castEnchantment(choice, m_currentHero, 1);
	}
	else
	{
		defender.castEnchantment(choice, m_currentHero, 0);
	}
}

void type_AI_combat_data::getSummoningValue(type_spell_choice & choice) const
{
	switch(choice.m_spell)
	{
	case SPELL_RESURRECTION:
	case SPELL_ANIMATE_DEAD:
		for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
		{
			const type_monster_data & monster = m_creatures[static_cast<size_t>(i)];
			long value = monster.getResurrectionValue(choice, m_currentHero);
			if(value > choice.m_value)
			{
				choice.m_value = value;
				choice.m_target = i;
			}
		}
		break;
	default:
		break;
	}
}

void type_AI_combat_data::castSummoning(type_spell_choice & choice)
{
	if((choice.m_spell == SPELL_RESURRECTION || choice.m_spell == SPELL_ANIMATE_DEAD)
		&& choice.m_target >= 0 && static_cast<size_t>(choice.m_target) < m_creatures.size())
	{
		m_creatures[static_cast<size_t>(choice.m_target)].castResurrection(choice, m_currentHero);
	}
}

void type_AI_combat_data::castSpell(type_AI_combat_data & defender, type_speed_catagory round)
{
	if(m_totalCombatValue <= 0 || m_mana <= 0 || !m_canCastSpells || !m_currentHero)
		return;

	type_spell_choice bestChoice;
	unsigned char recantersCloak = 0;
	if(m_currentHero->isWieldingArtifact(g_artifactRecantersCloak))
		recantersCloak = 1;
	if(m_enemyHero && m_enemyHero->isWieldingArtifact(g_artifactRecantersCloak))
		recantersCloak = 1;

	long spellPower = m_currentHero->getPrimarySkill(2);
	long spellDuration = spellPower + m_currentHero->getSpellDurationBonus();
	long bestManaCost = 0;

	for(SpellID spell = 10; spell < hero::NUM_SPELLS; spell++)
	{
		if(!m_currentHero->spellIsAvailable(spell))
			continue;
		const auto & tr = getSpellTraits(spell);
		if(tr.m_level > 1 && m_magicTerrain == MAGIC_TERRAIN_CURSED_GROUND)
			continue;
		if(tr.m_level > 2 && recantersCloak)
			continue;

		TSkillMastery mastery = m_currentHero->getSpellLevel(spell, static_cast<int>(m_magicTerrain));
		long manaCost = m_currentHero->getManaCost(spell, defender.m_currentArmy, static_cast<int>(m_magicTerrain));
		if(manaCost > m_mana)
			continue;

		type_spell_choice choice(static_cast<ESpellId>(spell), mastery, spellPower, spellDuration);
		switch(tr.m_flags & g_aiSpellClassMask)
		{
		case g_aiSpellDirectDamage:
			getDamageSpellValue(choice, defender);
			break;
		case g_aiSpellOpeningDamage:
			if(round == const_very_fast)
				getDamageSpellValue(choice, defender);
			break;
		case g_aiSpellMassDamage:
			getMassDamageValue(choice, defender);
			break;
		case g_aiSpellEnchantment:
			getEnchantmentValue(choice, defender);
			break;
		case g_aiSpellResurrection:
			getSummoningValue(choice);
			break;
		default:
			break;
		}

		if(choice.m_value > bestChoice.m_value)
		{
			bestChoice = choice;
			bestManaCost = manaCost;
		}
	}

	if(bestChoice.m_spell == SPELL_NONE)
		return;

	m_mana -= bestManaCost;
	if(defender.m_currentHero && defender.hasCreature(CREATURE_FAMILIAR))
		defender.m_mana += bestManaCost / 5;

	switch(getSpellTraits(bestChoice.m_spell).m_flags & g_aiSpellClassMask)
	{
	case g_aiSpellDirectDamage:
	case g_aiSpellOpeningDamage:
		castDamageSpell(bestChoice, defender);
		return;
	case g_aiSpellMassDamage:
		castMassDamageSpell(bestChoice, m_currentHero);
		defender.castMassDamageSpell(bestChoice, m_currentHero);
		return;
	case g_aiSpellEnchantment:
		castEnchantment(bestChoice, defender);
		return;
	case g_aiSpellResurrection:
		castSummoning(bestChoice);
		return;
	default:
		return;
	}
}

void type_AI_combat_data::castSpells(type_AI_combat_data & defender, type_speed_catagory round)
{
	if(getFastestSpeed() < defender.getFastestSpeed())
	{
		defender.castSpell(*this, round);
		castSpell(defender, round);
	}
	else
	{
		castSpell(defender, round);
		defender.castSpell(*this, round);
	}
}

long type_AI_combat_data::inflictCatagoryDamage(long damage, type_speed_catagory catagory)
{
	for(size_t i = 0; i < m_creatures.size(); i++)
	{
		if(m_creatures[i].m_catagory != catagory)
			continue;
		damage -= m_creatures[i].takeDamage(damage);
		if(damage == 0)
			return 0;
	}
	return damage;
}

long type_AI_combat_data::inflictMeleeDamage(long damage, long start, long speedLimit)
{
	long sum = 0;
	for(size_t i = 0; i < m_creatures.size(); i++)
		if(m_creatures[i].m_catagory >= start && m_creatures[i].m_catagory <= speedLimit)
			sum += m_creatures[i].m_totalValue;
	if(sum <= 0)
		return damage;
	for(size_t i = 0; i < m_creatures.size(); i++)
	{
		if(m_creatures[i].m_catagory < start || m_creatures[i].m_catagory > speedLimit)
			continue;
		long hits = m_creatures[i].m_totalValue;
		if(hits <= 0)
			continue;
		long share = static_cast<long>(static_cast<double>(hits) * damage / sum);
		sum -= hits;
		damage -= m_creatures[i].takeDamage(share);
		if(damage <= 0 || sum <= 0)
			break;
	}
	return damage;
}

void type_AI_combat_data::kill()
{
	m_totalCombatValue = 0;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		m_creatures[static_cast<size_t>(i)].m_number = 0;
		m_creatures[static_cast<size_t>(i)].m_totalValue = 0;
	}
}

void type_AI_combat_data::inflictDamage(long damage, long blockerSpeed)
{
	m_totalCombatValue -= damage;
	if(m_totalCombatValue <= 0)
	{
		kill();
		return;
	}
	damage = inflictMeleeDamage(damage, 1, blockerSpeed);
	if(damage != 0)
		inflictMeleeDamage(damage, 0, 4);
}

long type_AI_combat_data::getAttack(type_speed_catagory speedLimit, unsigned char shootersBlocked) const
{
	long value = 0;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
	{
		const auto & c = m_creatures[static_cast<size_t>(i)];
		if(c.m_catagory > speedLimit)
			continue;
		if(!shootersBlocked && c.m_catagory == SPEED_CATAGORY_SHOOTER)
			value = static_cast<long>(c.m_number * c.m_value * c.m_rangedModifier + value);
		else
			value = static_cast<long>(c.m_number * c.m_value * c.m_meleeModifier + value);
	}
	return value;
}

long type_AI_combat_data::getFinalMeleeValue() const
{
	long value = 0;
	for(long i = static_cast<long>(m_creatures.size()); i-- > 0;)
		value = static_cast<long>(m_creatures[static_cast<size_t>(i)].m_totalValue * m_creatures[static_cast<size_t>(i)].m_finalMeleeModifier + value);
	return value;
}

void type_AI_combat_data::doRangedCombat(type_AI_combat_data & defender)
{
	long ourAttack = getAttack(const_ranged, 0);
	long theirAttack = defender.getAttack(const_ranged, 0);
	inflictDamage(theirAttack, 0);
	defender.inflictDamage(ourAttack, 0);
}

void type_AI_combat_data::doMeleeCombat(type_speed_catagory attackerSpeed, type_AI_combat_data & defender)
{
	long ourAttack = getAttack(attackerSpeed, 0);
	long theirAttack = defender.getAttack(const_slow, 1);
	inflictDamage(theirAttack, attackerSpeed);
	defender.inflictDamage(ourAttack, 0);
}

void type_AI_combat_data::doMeleeCombat(type_AI_combat_data & defender)
{
	long ourAttack = getAttack(const_slow, 1);
	long theirAttack = defender.getAttack(const_slow, 1);
	inflictDamage(theirAttack, 0);
	defender.inflictDamage(ourAttack, 0);
}

void type_AI_combat_data::doGeneralMelee(type_AI_combat_data & defender)
{
	float attacker = static_cast<float>(getFinalMeleeValue());
	float target = static_cast<float>(defender.getFinalMeleeValue());
	if(attacker == 0.0f || target == 0.0f)
		return;
	float ratio;
	if(attacker > target)
	{
		defender.kill();
		ratio = target / attacker + 0.05f;
		inflictDamage(static_cast<long>(ratio * target), 0);
	}
	else
	{
		kill();
		ratio = attacker / target + 0.05f;
		defender.inflictDamage(static_cast<long>(ratio * attacker), 0);
	}
}

bool type_AI_combat_data::chooseMelee(const type_AI_combat_data & enemy, type_speed_catagory currentRound) const
{
	long index;
	for(index = static_cast<long>(m_creatures.size()); index-- > 0;)
	{
		const auto & c = m_creatures[static_cast<size_t>(index)];
		if(c.m_catagory > currentRound)
			continue;
		if(c.m_catagory == SPEED_CATAGORY_SHOOTER)
			continue;
		if(c.m_number > 0)
			break;
	}
	if(index < 0)
		return false;

	long bestValue = 0;
	long bestIndex = const_slow;
	for(long meleeRound = const_slow; meleeRound >= currentRound; meleeRound--)
	{
		type_AI_combat_data localData(*this);
		type_AI_combat_data localEnemy(enemy);

		for(long round = currentRound; round < meleeRound; round++)
		{
			if(localData.getTotal() <= 0 || localEnemy.getTotal() <= 0)
				break;
			localData.castSpells(localEnemy, static_cast<type_speed_catagory>(round));
			localData.doRangedCombat(localEnemy);
		}
		for(long round = meleeRound; round < const_slow; round++)
		{
			if(localData.getTotal() <= 0 || localEnemy.getTotal() <= 0)
				break;
			localData.castSpells(localEnemy, static_cast<type_speed_catagory>(round));
			localData.doMeleeCombat(static_cast<type_speed_catagory>(round), localEnemy);
		}

		localData.doGeneralMelee(localEnemy);
		long value = localData.getTotal();
		if(value == 0)
			value = -localEnemy.getTotal();
		if(meleeRound == const_slow || bestValue < value)
		{
			bestValue = value;
			bestIndex = meleeRound;
		}
	}
	return static_cast<short>(bestIndex) == currentRound;
}

void type_AI_combat_data::simulateCombat(type_AI_combat_data & defender)
{
	for(long round = 1; round < 4; round++)
	{
		if(getTotal() <= 0 || defender.getTotal() <= 0)
			break;
		unsigned char weMelee = chooseMelee(defender, static_cast<type_speed_catagory>(round));
		unsigned char theyMelee = defender.chooseMelee(*this, static_cast<type_speed_catagory>(round));
		castSpells(defender, static_cast<type_speed_catagory>(round));
		if(weMelee)
		{
			if(theyMelee)
				doMeleeCombat(defender);
			else
				doMeleeCombat(static_cast<type_speed_catagory>(round), defender);
		}
		else if(theyMelee)
		{
			defender.doMeleeCombat(*this);
		}
		else
		{
			doRangedCombat(defender);
		}
	}
	doGeneralMelee(defender);
}

void createSkeletons(const hero * currentHero, const armyGroup * deadArmy, armyGroup & destination)
{
	if(!currentHero || !deadArmy)
		return;
	float factor = currentHero->getNecromancyFactor(1);
	if(factor <= 0.0f)
		return;
	factor += 0.02f;
	TCreatureType skeleton = currentHero->getNecromancyCreature();
	long total = 0;
	long skeletonHitPoints = std::max(1, getCreatureTraits(skeleton).hitPoints);
	float skeletonHitPointsF = static_cast<float>(skeletonHitPoints);
	for(long i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; i++)
	{
		long creature = deadArmy->m_armies[i];
		long count = deadArmy->m_numTroops[i];
		if(creature == CREATURE_NONE || count <= 0)
			continue;
		long hitPoints = getCreatureTraits(creature).hitPoints;
		if(hitPoints > skeletonHitPoints)
			hitPoints = skeletonHitPoints;
		long raised = static_cast<long>(static_cast<float>(hitPoints * count) * factor / skeletonHitPointsF);
		if(raised > count)
			raised = count;
		total += raised;
	}
	if(total < 1)
		total = 1;
	destination.add(skeleton, static_cast<int>(total), -1);
}

void type_AI_combat_data::doAftermath(type_AI_combat_data & defender, town * enemyTown)
{
	armyGroup * defeatedArmy = defender.getArmy();
	hero * defeatedHero = defender.getHero();
	if(m_currentHero)
		m_currentHero->m_mana = static_cast<short>(m_mana);
	if(defeatedHero)
		defeatedHero->m_mana = static_cast<short>(defender.m_mana);
	adjustArmy(0);
	defender.adjustArmy(0);
	if(m_totalCombatValue > 0 && m_currentHero && defeatedArmy && m_currentArmy)
		createSkeletons(m_currentHero, defeatedArmy, *m_currentArmy);
	(void)enemyTown;
}

bool aiQuickCombat(hero * attackingHero, hero * defendingHero, armyGroup & defendingArmy, town * defendingTown, NewmapCell * cell)
{
	float attackerModifier = random(75, 125) / 100.0f;
	float defenderModifier = random(75, 125) / 100.0f;
	type_AI_combat_data attacker(attackingHero, &attackingHero->m_army, attackerModifier, defendingHero, defendingTown, cell);
	type_AI_combat_data defender(defendingHero, &defendingArmy, defenderModifier, attackingHero, nullptr, cell);
	attacker.simulateCombat(defender);
	if(attacker.getTotal() > 0)
	{
		attacker.doAftermath(defender, defendingTown);
		return true;
	}
	defender.doAftermath(attacker, nullptr);
	return false;
}

void aiAutoCombat(hero * attackingHero, hero * defendingHero, armyGroup & attackingArmy, armyGroup & defendingArmy, const town * defendingTown, NewmapCell * cell)
{
	float attackerLuck = random(75, 125) / 100.0f;
	float defenderModifier = random(75, 125) / 100.0f;
	type_AI_combat_data attacker(attackingHero, &attackingArmy, attackerLuck, defendingHero, defendingTown, cell);
	type_AI_combat_data defender(defendingHero, &defendingArmy, defenderModifier, attackingHero, nullptr, cell);
	attacker.simulateCombat(defender);
	attacker.adjustArmy(0);
	defender.adjustArmy(0);
	if(attackingHero)
		attackingHero->m_mana = static_cast<short>(attacker.getMana());
	if(defendingHero)
		defendingHero->m_mana = static_cast<short>(defender.getMana());
}

float valueOfExperience(const hero * currentHero, const armyGroup & currentArmy)
{
	if(!currentHero)
		return 0.0f;
	double armyVal = static_cast<double>(currentArmy.getAIValue());
	double expInc = std::max(1000.0, static_cast<double>(currentHero->getExperienceIncrement()));
	// Retail experience-to-value ratio: 1 level adds ~2.5% combat strength to the hero's army + base value
	double levelWorth = (armyVal * 0.05) + 500.0;
	return static_cast<float>(levelWorth / expInc);
}

long aiValueOfCombat(const hero * attackingHero, const hero * defendingHero, const armyGroup & defendingArmy, const town * defendingTown, NewmapCell * cell)
{
	if(!attackingHero)
		return -1000000000;

	armyGroup localArmy = attackingHero->m_army;
	double aggression = attackingHero->getAggression();
	armyGroup localDefender = defendingArmy;
	double defenderLuck = 1.25;
	unsigned char humanCombat = 0;

	if(g_game && g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_DEFEAT_HERO
		&& g_game->m_mapHeader.m_victoryCondition.m_heroId == attackingHero->m_id)
		aggression *= 0.5;

	if(attackingHero->belongsToHuman())
		humanCombat = 1;
	if(defendingHero && defendingHero->belongsToHuman())
		humanCombat = 1;
	if((defendingTown && defendingTown->m_owner >= 0 && g_game && g_game->isHuman(defendingTown->m_owner)) || humanCombat)
	{
		int diff = g_game ? std::clamp<int>(g_game->m_setup.m_difficulty, 0, 4) : 1;
		defenderLuck = g_defenseEstimates[diff];
	}

	type_AI_combat_data attacker(attackingHero, &localArmy, aggression, defendingHero, defendingTown, cell);
	type_AI_combat_data defender(defendingHero, &localDefender, defenderLuck, attackingHero, nullptr, cell);
	attacker.simulateCombat(defender);
	if(attacker.getTotal() <= 0)
		return -1000000000;

	attacker.adjustArmy(0);
	long experience = g_game ? g_game->experienceValueOfStack(&defendingArmy, nullptr) : 0;
	experience = static_cast<long>(static_cast<float>(experience) * attackingHero->getExperienceBonusFactor());
	long value = static_cast<long>(valueOfExperience(attackingHero, localArmy) * experience);

	createSkeletons(attackingHero, &defendingArmy, localArmy);
	long originalValue = attackingHero->m_army.getAIValue();
	long armyLoss = originalValue - localArmy.getAIValue();
	value -= armyLoss;
	if(value < 0 && armyLoss * 4 < originalValue)
		value = 0;

	if(defendingHero || defendingTown)
	{
		short defenderPlayer = -1;
		if(defendingHero)
			defenderPlayer = defendingHero->m_owner;
		if(defendingTown)
			defenderPlayer = defendingTown->m_owner;
		value = static_cast<long>(static_cast<float>(defendingArmy.getAIValue())
			* type_AI_player::getAttackBonus(defenderPlayer) + static_cast<float>(value));

		if(defendingHero && g_game)
		{
			if(g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_DEFEAT_HERO
				&& g_game->m_mapHeader.m_victoryCondition.m_heroId == defendingHero->m_id
				&& g_game->m_mapHeader.m_victoryCondition.appliesToPlayer(ctx().netLocalGamePos))
				value += 5000000;
			if(g_game->m_mapHeader.m_lossCondition.m_type == 2
				&& g_game->m_mapHeader.m_lossCondition.m_heroId == defendingHero->m_id)
				value += 5000000;
		}
	}
	return value;
}

long aiValueOfCombat(const hero * attackingHero, TCreatureType type, long size, NewmapCell * cell)
{
	armyGroup monsters(type, static_cast<int>(size));
	return aiValueOfCombat(attackingHero, nullptr, monsters, nullptr, cell);
}

long aiApproximateStrength(const hero * currentHero)
{
	if(!currentHero)
		return 0;
	return aiApproximateStrength(currentHero, currentHero->m_army);
}

long aiApproximateStrength(const hero * currentHero, const armyGroup & currentArmy)
{
	long value = currentArmy.getAIValue();
	if(!currentHero)
		return value;
	return static_cast<long>(currentHero->getCombatValueModifier() * value);
}

} // namespace RetailAI::shadow
