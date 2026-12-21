/*
 * RetailAdventureCombat.h, part of VCMI engine
 *
 * Direct port of retail HoMM3 adventure-layer combat strength estimator
 * (homm3-decomp/include/ai_combat.h & src/ai_combat.cpp).
 */
#pragma once

#include "RetailAdventureTypes.h"
#include "RetailCombatAI.h"

#include <vector>

namespace RetailAI::shadow
{

enum type_speed_catagory
{
	const_ranged = 0,
	const_very_fast = 1,
	const_fast = 2,
	const_average = 3,
	const_slow = 4,
	const_max_catagories = 5,
	SPEED_CATAGORY_SHOOTER = const_ranged
};

struct type_monster_data
{
	long m_index = 0;
	TCreatureType m_type = CREATURE_NONE;
	long m_number = 0;
	long m_originalNumber = 0;
	long m_speed = 0;
	double m_meleeModifier = 0.2;
	double m_finalMeleeModifier = 1.0;
	double m_rangedModifier = 0.0;
	double m_combatValuePerHit = 1.0;
	type_speed_catagory m_catagory = const_slow;
	long m_value = 0;
	long m_totalValue = 0;

	long getSpellDamage(SpellID spell, const hero * castingHero, const hero * targetHero, long damage) const;
	long getEnchantmentValue(type_spell_choice & choice, const hero * castingHero, const hero * targetHero) const;
	long getResurrectionValue(type_spell_choice & choice, const hero * castingHero) const;
	void castEnchantment(long spellValue, unsigned char increase);
	void castResurrection(type_spell_choice & choice, const hero * castingHero);
	long takeDamage(long damage);

	bool operator<(const type_monster_data & arg) const { return m_value < arg.m_value; }
};

class type_AI_combat_data
{
public:
	std::vector<type_monster_data> m_creatures;
	long m_magicTerrain = -1;
	long m_mana = 0;
	unsigned char m_canCastSpells = 0;
	long m_totalCombatValue = 0;
	long m_tacticsAdvantage = 0;
	hero * m_currentHero = nullptr;
	armyGroup * m_currentArmy = nullptr;
	hero * m_enemyHero = nullptr;
	unsigned char m_wallArcheryPenalty = 0;
	short m_wallSpeedLimit = 0;

	type_AI_combat_data(const hero * newHero, const armyGroup * newArmy,
		double baseModifier, const hero * enemyHero,
		const town * enemyTown, NewmapCell * mapCell);
	type_AI_combat_data(const type_AI_combat_data & other) = default;

	long getMana() const { return m_mana; }
	armyGroup * getArmy() const { return m_currentArmy; }
	long getTotal() const { return m_totalCombatValue; }
	hero * getHero() const { return m_currentHero; }

	void adjustArmy(unsigned char dismissHero);
	void doAftermath(type_AI_combat_data & defender, town * enemyTown);
	void simulateCombat(type_AI_combat_data & defender);

protected:
	void castAreaEffect(type_spell_choice & choice, type_AI_combat_data & defender, long damage, long extraTargets) const;
	void castChainLightning(type_spell_choice & choice, type_AI_combat_data & defender, long damage) const;
	void castDamageSpell(type_spell_choice & choice, type_AI_combat_data & defender) const;
	void castEnchantment(type_spell_choice & choice, const hero * castingHero, unsigned char increase);
	void castEnchantment(type_spell_choice & choice, type_AI_combat_data & defender);
	void castMassDamageSpell(type_spell_choice & choice, const hero * castingHero);
	void getSummoningValue(type_spell_choice & choice) const;
	void castSummoning(type_spell_choice & choice);
	void castSpell(type_AI_combat_data & defender, type_speed_catagory round);
	void castSpells(type_AI_combat_data & defender, type_speed_catagory round);
	void checkWallArcheryPenalty(const town * enemyTown);
	bool chooseMelee(const type_AI_combat_data & enemy, type_speed_catagory currentRound) const;
	void doMeleeCombat(type_speed_catagory attackerSpeed, type_AI_combat_data & defender);
	void doMeleeCombat(type_AI_combat_data & defender);
	void doGeneralMelee(type_AI_combat_data & defender);
	void doRangedCombat(type_AI_combat_data & defender);
	void getAreaValue(type_spell_choice & choice, const type_AI_combat_data & defender, long damage, long extraTargets) const;
	long getAttack(type_speed_catagory speedLimit, unsigned char shootersBlocked) const;
	void getDamageSpellValue(type_spell_choice & choice, const type_AI_combat_data & defender) const;
	type_speed_catagory getCatagory(TCreatureType creature, long speed) const;
	void getChainLightningValue(type_spell_choice & choice, const type_AI_combat_data & defender, long damage) const;
	void getEnchantmentValue(type_spell_choice & choice, const hero * castingHero) const;
	void getEnchantmentValue(type_spell_choice & choice, type_AI_combat_data & defender) const;
	long getFastestSpeed() const;
	long getFinalMeleeValue() const;
	long getMassDamageValue(type_spell_choice & choice, const hero * castingHero) const;
	void getMassDamageValue(type_spell_choice & choice, type_AI_combat_data & defender) const;
	long getNextChainLightningTarget(long excluded, const type_AI_combat_data & defender, long start, long damage) const;
	unsigned char hasCreature(TCreatureType creature) const;
	long inflictCatagoryDamage(long damage, type_speed_catagory catagory);
	void inflictDamage(long damage, long blockerSpeed);
	long inflictMeleeDamage(long damage, long start, long speedLimit);
	void initializeCreatures(double baseModifier, const hero * enemyHero);
	void kill();
};

void createSkeletons(const hero * currentHero, const armyGroup * deadArmy, armyGroup & destination);
bool aiQuickCombat(hero * attackingHero, hero * defendingHero, armyGroup & defendingArmy, town * defendingTown, NewmapCell * cell);
void aiAutoCombat(hero * attackingHero, hero * defendingHero, armyGroup & attackingArmy, armyGroup & defendingArmy, const town * defendingTown, NewmapCell * cell);
long aiValueOfCombat(const hero * attackingHero, const hero * defendingHero, const armyGroup & defendingArmy, const town * defendingTown, NewmapCell * cell);
long aiValueOfCombat(const hero * attackingHero, TCreatureType type, long size, NewmapCell * cell);
long aiApproximateStrength(const hero * currentHero);
long aiApproximateStrength(const hero * currentHero, const armyGroup & currentArmy);
float valueOfExperience(const hero * currentHero, const armyGroup & currentArmy);

} // namespace RetailAI::shadow
