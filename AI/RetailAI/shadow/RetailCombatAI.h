/*
 * RetailCombatAI.h, part of VCMI engine
 *
 * Direct port of homm3-decomp/include/ai_tactical.h inside namespace RetailAI::shadow.
 */
#pragma once

#include "RetailShadowCore.h"

namespace RetailAI::shadow
{

struct type_AI_enemy_data
{
	const army * m_enemy = nullptr;
	long m_damage = 0;
	long m_count = 0;
	long m_totalDamage = 0;
};

struct type_enchant_data
{
	ESpellId m_spell = SPELL_NONE;
	TSkillMastery m_mastery = eMasteryNone;
	long m_power = 0;
	long m_duration = 0;
	unsigned char m_checkResistance = 1;

	type_enchant_data() = default;
	type_enchant_data(ESpellId newSpell, TSkillMastery newMastery, long newPower, long newDuration);
	long getMasteryValue() const;
};

struct type_spell_choice : public type_enchant_data
{
	long m_target = -1;
	long m_secondTargetHex = -1;
	long m_value = 0;
	unsigned char m_castNow = 0;

	type_spell_choice();
	type_spell_choice(ESpellId newSpell, TSkillMastery newMastery, long newPower, long newDuration);
};

struct type_AI_combat_parameters
{
	long m_lowestAttack = 0;
	long m_lowestDefense = 0;
	bool m_killsOnly = false;
	bool m_simulated = false;
	long m_friendlyCombatValue = 0;
	long m_enemyCombatValue = 0;
	long m_awakeFriendlyValue = 0;
	long m_awakeEnemyValue = 0;
	long m_roundsLeft = 1;
	long m_ourGroup = 0;
	long m_enemyGroup = 1;

	type_AI_combat_parameters(const combatManager * combat, long side);
	long getExchangeEffect(const army & currentArmy, const army & enemy, long distance) const;
	long getEnemyGroup() const { return m_enemyGroup; }
	long getGroup() const { return m_ourGroup; }
	long getRangedAttackValue(const army & currentArmy, const army & enemy) const;
	long getSimpleAttackEffect(const army & currentArmy, long ourTotal, const army & enemy, long enemyTotal, bool ranged, long distance) const;
	long getSimpleAttackEffect(const army & currentArmy, const army & enemy, bool ranged, long distance) const;
	void simulateAttack(const army & currentArmy, long & ourHits, const army & enemy, long & enemyHits, bool ranged, long distance) const;
	void simulateSingleAttack(const army & currentArmy, long & ourHits, const army & enemy, long & enemyHits, bool ranged, long distance) const;
};

struct type_AI_attack_hex_chooser
{
	const army * attacker = nullptr;
protected:
	long speed = 0;
public:
	const army * enemy = nullptr;
	searchArray * search_array = nullptr;
	const long * enemy_attacks = nullptr;
	long retaliation_strength = 0;
	long our_strength = 0;
protected:
	long best_value = 0;
	long best_hex = -1;
public:
	long best_attack_time = 0;
	const type_AI_combat_parameters * estimate = nullptr;

	type_AI_attack_hex_chooser(const army * attack_army, const army * enemy_army,
		const long * enemy_attack_array, searchArray * search_data,
		const type_AI_combat_parameters * data);
	unsigned char findAttackHex();
	long getAttackTime(const pathCell * cell) const;
	long getAttackTime() const { return best_attack_time; }
	long getBestHex() const { return best_hex; }
	long getHexValue() const { return best_value; }

protected:
	void checkAdjacentHexes(long enemyHex, long startDirection, long stopDirection);
	long getHexAttackValue(long hex, long & checked);
};

struct type_AI_spellcaster
{
	virtual ~type_AI_spellcaster();
	hero * m_ourHero = nullptr;
protected:
	hero * m_enemyHero = nullptr;
public:
	long m_side = 0;
	long m_enemySide = 1;
	long m_enemyCanAttack = 0;
	long m_canBeAttacked = 0;
	unsigned char m_winLikely = 0;
	unsigned char m_isCreatureSpell = 0;
	type_AI_combat_parameters m_estimate;
	type_AI_spellcaster * m_enemyCaster = nullptr;
	unsigned char m_ownsEnemyCaster = 0;
	type_AI_enemy_data melee_enemies[20];
	type_AI_enemy_data ranged_enemies[20];

	type_AI_spellcaster(combatManager * combat, long side, unsigned char creatureSpell);
	type_AI_spellcaster(type_AI_spellcaster * parent, combatManager * combat, long side, unsigned char creatureSpell);
	long getCaliphValue(const army * target) const;
	long getOgreMageValue(const army * target) const;

protected:
	void initialize(combatManager * combat, long side);
	void checkSimulation();
	unsigned char isLastAction() const;
	type_AI_enemy_data worst_enemies[20];

public:
	long getFaerieDragonSpellValue(long hex, long power, SpellID spell);

protected:
	void considerChainLightning(type_spell_choice & choice) const;
	long getAgeValue(const army * enemy, type_enchant_data caster) const;
	long getAirProtectionValue(const army * ourArmy, type_enchant_data caster) const;
	long getAirShieldValue(const army * ourArmy, type_enchant_data caster) const;
	long getAntimagicValue(const army * ourArmy, type_enchant_data caster) const;
	long getAreaEffectValue(SpellID spell, long baseDamage, TSkillMastery mastery, long hex) const;
	long getAttackBoostValue(const army * ourArmy, const army * enemy, long oldDamage, long duration, double increase) const;
	long getAttackBoostValue(const army * ourArmy, const army * enemy, long duration, double increase) const;
	long getAttackSkillValue(const army * ourArmy, const army * enemy, long duration, long bonus) const;
	long getBacklashValue(const army * ourArmy, type_enchant_data caster) const;
	long getBerserkValue(const army * enemy, type_enchant_data caster) const;
	long getBlessValue(const army * ourArmy, type_enchant_data caster) const;
	long getBloodLustValue(const army * ourArmy, type_enchant_data caster) const;
	long getBlindValue(const army * enemy, type_enchant_data caster) const;
	long getCancelValue(army * currentArmy, unsigned char badSpellsOnly) const;
	long getChainLightningValue(long power, TSkillMastery mastery, army * target) const;
	long getCloneValue(const army * ourArmy, type_enchant_data caster) const;
	long getCounterstrokeValue(const army * ourArmy, type_enchant_data caster) const;
	long getCureValue(const army * ourArmy, type_enchant_data caster) const;
	long getCurseValue(const army * enemy, type_enchant_data caster) const;
	long getDamageValue(SpellID spell, long baseDamage, const hero * targetHero, const army * target) const;
	long getDamageSpellValue(const army * enemy, type_enchant_data caster) const;
	long getDefenseBoostValue(const army * ourArmy, const army * enemy, long duration, double increase) const;
	long getDefenseSkillValue(const army * ourArmy, long duration, long bonus) const;
	long getDiseaseValue(const army * enemy, type_enchant_data caster) const;
	long getDispelValue(const army * ourArmy, type_enchant_data caster) const;
	double getDuration(long turns, unsigned char movedThisTurn) const;
	long getDisruptiveRayValue(const army * enemy, type_enchant_data caster) const;
	long getEarthProtectionValue(const army * ourArmy, type_enchant_data caster) const;
	long getFireProtectionValue(const army * ourArmy, type_enchant_data caster) const;
	long getFireShieldValue(const army * ourArmy, type_enchant_data caster) const;
	long getForgetfulnessValue(const army * enemy, type_enchant_data caster) const;
	long getFortuneValue(const army * ourArmy, type_enchant_data caster) const;
	long getFrenzyValue(const army * ourArmy, type_enchant_data caster) const;
	long getHasteValue(const army * ourArmy, type_enchant_data caster) const;
	long getHypnotizeValue(const army * enemy, type_enchant_data caster) const;
	long getMassDamageEffect(long enemyDamage, long friendlyDamage) const;
	long getMirthValue(const army * ourArmy, type_enchant_data caster) const;
	long getMisfortuneValue(const army * enemy, type_enchant_data caster) const;
	long getMoveOrderChangeValue(const army * ourArmy) const;
	long getMuckAndMireValue(const army * enemy, type_enchant_data caster) const;
	long getPoisonValue(const army * enemy, type_enchant_data caster) const;
	long getPrayerValue(const army * ourArmy, type_enchant_data caster) const;
	long getPrecisionValue(const army * ourArmy, type_enchant_data caster) const;
	long getProtectionValue(const army * ourArmy, TSpellSchool school, long level, long duration, long amount) const;
	long getShieldValue(const army * ourArmy, type_enchant_data caster) const;
	long getSlayerValue(const army * ourArmy, type_enchant_data caster) const;
	long getSorrowValue(const army * enemy, type_enchant_data caster) const;
	long getSpeedValue(const army * ourArmy, long increase, long duration) const;
	long getToughSkinValue(const army * ourArmy, type_enchant_data caster) const;
	long getTraitorValue(const army * enemy, const army * target) const;
	long getWaterProtectionValue(const army * ourArmy, type_enchant_data caster) const;
	long getWeaknessValue(const army * enemy, type_enchant_data caster) const;
	unsigned char shouldAttackNow(const army & enemy) const;
	long unimplemented(const army * enemy, type_enchant_data caster) const;

	typedef long (type_AI_spellcaster::*TEnchantValue)(const army *, type_enchant_data) const;

public:
	bool castSpell(bool retreating);

protected:
	void considerAreaEffect(type_spell_choice & choice) const;
	void considerEarthquake(type_spell_choice & choice) const;
	void considerEnchantment(type_spell_choice & choice, long group) const;
	void considerResurrect(type_spell_choice & choice) const;
	void considerSacrifice(type_spell_choice & choice, const army * healedArmy, long targetHex) const;
	void considerSacrifice(type_spell_choice & choice) const;
	void considerSingleEnchantment(type_spell_choice & choice, long group) const;
	void considerSpell(type_spell_choice & choice) const;
	void considerSummon(type_spell_choice & choice) const;
	void considerMassDamage(type_spell_choice & choice) const;
	void considerTeleport(type_spell_choice & choice) const;
	void findEnemyAttacks();
	TEnchantValue getEnchantmentFunction(SpellID spell) const;
	long getGroupDamageValue(SpellID spell, long baseDamage, long group, hero * targetHero) const;
	void setMeleeEnemies();
	void setWorstEnemies();
	void addEnemy(type_AI_enemy_data & sum, const army * ourArmy, const army * enemy, bool ranged);
	unsigned char spellsNotRequired() const;
};

double aiValueOfMorale(long morale, long change);
double aiValueOfLuck(long luck, long change);
long aiGetAttackDamage(const army & currentArmy, long ourHits, const army & enemy, bool ranged, long distance);

} // namespace RetailAI::shadow
