/*
 * RetailSpellValue.cpp, part of VCMI engine
 *
 * Direct port of type_spellvalue from homm3-decomp/src/philai.cpp.
 */
#include "StdInc.h"
#include "RetailSpellValue.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace RetailAI::shadow
{

namespace
{
const struct
{
	double m_castCurve;
	double m_threshold;
	double m_slope;
	double m_intercept;
} g_spellValueCurve[14] = {
	{ 0.0,  4.8,   0.0,   4.0   },
	{ 0.83, 1.557, 0.5,   1.6   },
	{ 1.53, 0.752, 0.987, 0.842 },
	{ 2.11, 0.433, 1.452, 0.492 },
	{ 2.59, 0.275, 1.888, 0.303 },
	{ 2.99, 0.186, 2.291, 0.192 },
	{ 3.33, 0.131, 2.657, 0.124 },
	{ 3.6,  0.095, 2.986, 0.081 },
	{ 3.84, 0.071, 3.277, 0.053 },
	{ 4.03, 0.054, 3.353, 0.035 },
	{ 4.19, 0.041, 3.755, 0.023 },
	{ 4.33, 0.032, 3.947, 0.016 },
	{ 4.44, 0.025, 4.112, 0.01  },
	{ 4.53, 0.0,   4.53,  0.0   }
};
} // namespace

type_spellvalue::type_spellvalue(const hero * newHero)
	: m_ourHero(newHero)
{
	if(!newHero || !newHero->isWieldingArtifact(ARTIFACT_SPELLBOOK) || newHero->isWieldingArtifact(ARTIFACT_ORB_OF_INHIBITION))
	{
		m_power = 0;
		m_duration = 0;
		m_mana = 0;
		m_stackValue = 0;
	}
	else
	{
		m_stackValue = newHero->m_army.getAIValue();
		m_power = newHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER);
		m_duration = m_power + newHero->getSpellDurationBonus();
		m_mana = newHero->getMaxMana();
		fillCreatureValueList();
	}
}

void type_spellvalue::fillCreatureValueList()
{
	type_creature_value creature;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		creature.m_type = static_cast<TCreatureType>(m_ourHero->m_army.m_armies[i]);
		if(creature.m_type != CREATURE_NONE && m_ourHero->m_army.m_numTroops[i] > 0)
		{
			creature.m_amount = m_ourHero->m_army.m_numTroops[i];
			creature.m_value = getCreatureTraits(creature.m_type).AI_value * creature.m_amount;
			m_list.push_back(creature);
		}
	}
	std::sort(m_list.begin(), m_list.end(), std::greater<type_creature_value>());
}

long type_spellvalue::getSummoningValue(long damage, long timesCastable) const
{
	if(m_stackValue <= 0)
		return 0;
	double damageRatio = static_cast<double>(damage * 10) / static_cast<double>(m_stackValue);
	if(damageRatio > 0.9)
		damageRatio = 0.9;
	if(timesCastable >= 14)
		timesCastable = 13;
	if(timesCastable < 0)
		timesCastable = 0;
	double knowledgeLimit = damageRatio * g_spellValueCurve[timesCastable].m_castCurve;
	if(knowledgeLimit > 3.9)
		knowledgeLimit = 3.9;
	return static_cast<long>(static_cast<double>(m_stackValue) * knowledgeLimit);
}

long type_spellvalue::getValueOfIncrease(long baseValue, long powerChange, long durationChange, long manaChange)
{
	m_power += powerChange;
	m_duration += durationChange;
	m_mana += manaChange;
	long increased = getBestSpellValue(SPELL_VALUE_CLASS_MASK);
	m_power -= powerChange;
	m_duration -= durationChange;
	m_mana -= manaChange;
	return increased - baseValue;
}

long type_spellvalue::getDamageSpellValue(SpellID spell, TSkillMastery mastery, long timesCastable, long combatValue) const
{
	if(combatValue <= 0)
		return 0;
	const auto & tr = getSpellTraits(spell);
	long damage = tr.m_AI_value[mastery] * (m_power + mastery);
	if(spell == SPELL_TITANS_LIGHTNING_BOLT)
		damage = akSpellTraits[SPELL_TITANS_LIGHTNING_BOLT].m_mastery_bonus[0];
	damage = m_ourHero->modifySpellDamage(spell, static_cast<int>(damage), nullptr);

	double ratio = static_cast<double>(damage * 10) / static_cast<double>(combatValue);
	if(timesCastable >= 14)
		timesCastable = 13;
	if(timesCastable < 0)
		timesCastable = 0;

	long row = 0;
	while(row < 13 && ratio < g_spellValueCurve[row].m_threshold)
		row++;

	double byRatio = ratio * g_spellValueCurve[row].m_slope + g_spellValueCurve[row].m_intercept;
	double byCount = ratio * g_spellValueCurve[timesCastable].m_castCurve;
	if(byRatio > byCount)
		return static_cast<long>(static_cast<double>(combatValue) * byCount);
	return static_cast<long>(static_cast<double>(combatValue) * byRatio);
}

long type_spellvalue::getMassDamageSpellValue(SpellID spell, TSkillMastery mastery, long timesCastable) const
{
	long total = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; i++)
	{
		int creature = m_ourHero->m_army.m_armies[i];
		if(creature != CREATURE_NONE && m_ourHero->m_army.m_numTroops[i] > 0)
		{
			double chance = getSpellWorkChance(spell, static_cast<TCreatureType>(creature), m_ourHero, nullptr);
			total = static_cast<long>(
				static_cast<double>(getCreatureTraits(creature).AI_value)
				* static_cast<double>(m_ourHero->m_army.m_numTroops[i])
				* (1.0 - chance)
				+ static_cast<double>(total));
		}
	}
	if(total == 0)
		return 0;

	long value = total - m_stackValue;
	value += getDamageSpellValue(spell, mastery, timesCastable, total);
	return value < 0 ? 0 : value;
}

long type_spellvalue::getEnchantmentValue(SpellID spell, TSkillMastery mastery, long timesCastable) const
{
	const TSpellTraits * traits = &getSpellTraits(spell);
	unsigned char coversWholeArmy = !spellTargetsASingleArmy(spell, mastery);
	long totalDuration = m_duration * timesCastable;
	if(coversWholeArmy)
	{
		timesCastable = static_cast<long>(m_list.size());
		if(totalDuration > 7)
			totalDuration = 7;
	}
	else if(totalDuration < 7)
	{
		timesCastable = 1;
	}
	else
	{
		timesCastable = totalDuration / 7;
		if(timesCastable > m_duration)
			timesCastable = m_duration;
		totalDuration = 7;
	}

	long total = 0;
	for(long i = 0; i < static_cast<long>(m_list.size()) && i < timesCastable; i++)
	{
		if(traits->m_karma > 0 && getSpellWorkChance(spell, m_list[static_cast<size_t>(i)].m_type, m_ourHero, nullptr) == 0.0f)
			continue;
		total += traits->m_AI_value[mastery] * m_list[static_cast<size_t>(i)].m_value * totalDuration;
	}
	return total / 700;
}

long type_spellvalue::getRawSpellValue(SpellID spell) const
{
	const TSpellTraits * traits = &getSpellTraits(spell);
	TSkillMastery mastery = m_ourHero->getSpellLevel(spell);
	int cost = m_ourHero->getManaCost(spell, nullptr, MAGIC_TERRAIN_INVALID);
	if(cost > m_mana)
		return 0;

	long timesCastable = cost > 0 ? m_mana / cost : 1000;
	switch(traits->m_flags & SPELL_VALUE_CLASS_MASK)
	{
	case SPELL_VALUE_DAMAGE:
		return getDamageSpellValue(spell, mastery, timesCastable, m_stackValue);
	case SPELL_VALUE_DAMAGE_ONCE:
		return getDamageSpellValue(spell, mastery, 1, m_stackValue);
	case SPELL_VALUE_MASS_DAMAGE:
		return getMassDamageSpellValue(spell, mastery, timesCastable);
	case SPELL_VALUE_ENCHANTMENT:
		return getEnchantmentValue(spell, mastery, timesCastable);
	case SPELL_VALUE_SUMMONING:
	{
		long damage = traits->m_AI_value[mastery] * (m_power + mastery);
		return getSummoningValue(damage, timesCastable);
	}
	case SPELL_VALUE_SPECIAL:
		return static_cast<long>(
			(std::sqrt(static_cast<double>(timesCastable)) * 0.001 + 0.009)
			* static_cast<double>(traits->m_AI_value[mastery] * m_stackValue));
	default:
		return 1;
	}
}

long type_spellvalue::getBestSpellValue(long bits) const
{
	if(!m_ourHero || m_power == 0)
		return 0;
	long best = 0;
	bool capped = m_ourHero->isWieldingArtifact(g_artifactRecantersCloak);
	for(int spell = 0; spell < kNumSpells; spell++)
	{
		if(!m_ourHero->spellIsAvailable(spell))
			continue;
		if(!(akSpellTraits[spell].m_flags & bits))
			continue;
		if(capped && akSpellTraits[spell].m_level > 2)
			continue;
		long value = getRawSpellValue(spell);
		if(value > best)
			best = value;
	}
	return best;
}

long aiGetSpellValue(const hero * ourHero, SpellID spell)
{
	type_spellvalue value(ourHero);
	if(!value.canCastSpells())
		return 0;
	long raw = value.getRawSpellValue(spell);
	long damageClass = getSpellTraits(spell).m_flags & SPELL_VALUE_ANY_DAMAGE;
	if(damageClass == 0)
		return raw;
	long best = value.getBestSpellValue(damageClass);
	if(best > raw)
		return 0;
	return raw - best;
}

} // namespace RetailAI::shadow
