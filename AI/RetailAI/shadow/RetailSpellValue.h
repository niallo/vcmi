/*
 * RetailSpellValue.h, part of VCMI engine
 *
 * Direct port of type_spellvalue and type_creature_value from
 * homm3-decomp/include/ai_spellvalue.h and include/ai_creature_value.h.
 */
#pragma once

#include "RetailShadowCore.h"

#include <vector>

namespace RetailAI::shadow
{

struct type_creature_value
{
	TCreatureType m_type = CREATURE_NONE;
	long m_amount = 0;
	long m_value = 0;

	bool operator>(const type_creature_value & other) const { return m_value > other.m_value; }
	bool operator<(const type_creature_value & other) const { return m_value < other.m_value; }
};

class type_spellvalue
{
public:
	explicit type_spellvalue(const hero * newHero);

	bool canCastSpells() const { return m_power > 0; }
	long getMana() const { return m_mana; }
	long getBestSpellValue(long bits) const;
	long getValueOfIncrease(long baseValue, long powerChange, long durationChange, long manaChange);
	long getRawSpellValue(SpellID spell) const;

	void setPower(long arg) { m_power = arg; }
	void setMana(long arg) { m_mana = arg; }
	void setStackValue(long arg) { m_stackValue = arg; }

protected:
	void fillCreatureValueList();
	long getDamageSpellValue(SpellID spell, TSkillMastery mastery, long timesCastable, long combatValue) const;
	long getEnchantmentValue(SpellID spell, TSkillMastery mastery, long timesCastable) const;
	long getSummoningValue(long damage, long timesCastable) const;
	long getMassDamageSpellValue(SpellID spell, TSkillMastery mastery, long timesCastable) const;

	const hero * m_ourHero = nullptr;
	long m_stackValue = 0;
	long m_power = 0;
	long m_duration = 0;
	long m_mana = 0;
	std::vector<type_creature_value> m_list;
};

long aiGetSpellValue(const hero * ourHero, SpellID spell);

} // namespace RetailAI::shadow
