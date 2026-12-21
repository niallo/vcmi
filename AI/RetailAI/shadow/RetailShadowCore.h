/*
 * RetailShadowCore.h, part of VCMI engine
 *
 * Shadow mirror structs for retail Heroes III Complete combat/game objects
 * (armyGroup, hero, town, playerData, game, hexcell, army, combatManager,
 * searchArray, pathCell). All live inside namespace RetailAI::shadow.
 */
#pragma once

#include "../RetailContext.h"
#include "RetailTraits.h"
#include "RetailTypes.h"

#include <deque>
#include <functional>
#include <vector>

namespace RetailAI::shadow
{

class army;
class hero;
class town;
class playerData;
class game;
class combatManager;
class searchArray;
class hexcell;
struct type_AI_combat_parameters;

struct armyGroup
{
	int m_armies[ARMY_GROUP_SLOT_COUNT] = {-1, -1, -1, -1, -1, -1, -1};
	int m_numTroops[ARMY_GROUP_SLOT_COUNT] = {0, 0, 0, 0, 0, 0, 0};

	unsigned char isMember(TCreatureType monType) const;
	long getAIValue() const;
	long getCreatureTotal(TCreatureType monType) const;
	int getNumArmies() const;
};

class hero
{
public:
	short m_mana = 0;
	HeroId m_id = 0;
	signed char m_owner = -1;
	int m_experience = 0;
	short m_level = 1;
	short m_x = -1;
	short m_y = -1;
	short m_z = -1;
	int m_movePoints = 0;
	int m_maxMovePoints = 0;
	int m_flags = 0;
	TSkillMastery m_flightLevel = eMasteryNone;
	TSkillMastery m_waterWalkLevel = eMasteryNone;
	TSkillMastery m_identifyLevel = eMasteryNone;
	int m_patrolX = -1;
	int m_patrolY = -1;
	int m_patrolRadius = -1;
	bool m_isSleeping = false;
	bool m_targetIsCritical = false;
	type_point m_pathTarget;
	int m_targetDistance = 0;

	armyGroup m_army;
	signed char m_skillLevel[kNumSecSkills] = {0};
	type_artifact m_equipped[kNumAllArtifactSlots];
	type_artifact m_backpack[HERO_BACKPACK_CAPACITY];
	unsigned char m_availableSpells[kNumSpells] = {0};
	signed char m_stats[kNumPrimarySkills] = {0, 0, 0, 0};

	// Adventure AI per-turn cached valuations
	double m_turnExperienceToRvRatio = 0.0;
	long m_bounty = 0;

	type_point getLocation() const { return type_point(m_x, m_y, m_z); }
	type_artifact getArtifact(TArtifactSlot slot) const { return m_equipped[slot]; }
	type_artifact getBackpack(long slot) const { return m_backpack[slot]; }
	TSkillMastery getSecondarySkill(TSecondarySkill skill) const
	{
		if(skill < 0 || skill >= kNumSecSkills)
			return eMasteryNone;
		return static_cast<TSkillMastery>(m_skillLevel[skill]);
	}
	bool spellIsAvailable(int spell) const
	{
		return spell >= 0 && spell < kNumSpells && m_availableSpells[spell] != 0;
	}
	int getPrimarySkill(int which) const
	{
		if(which < 0 || which >= kNumPrimarySkills)
			return 0;
		return m_stats[which] < 0 ? 0 : m_stats[which];
	}
	bool hasArmy(TCreatureType monType) const { return m_army.isMember(monType) != 0; }
	int getMaxMana() const;
	int getSpecialTerrain() const;

	bool isWieldingArtifact(int artifactId) const;
	float getArcheryFactor() const;
	float getOffenseFactor() const;
	float getDefenseFactor() const;
	float getSurrenderCostFactor() const;
	float getMagicResistanceFactor() const;
	float getExperienceBonusFactor() const;
	float getSorceryFactor() const;
	float getIntelligenceFactor() const;
	float getFirstAidFactor() const;
	int getSpellDurationBonus() const;
	TSkillMastery getSpellLevel(SpellID spell, int magicTerrain) const;
	TSkillMastery getSpellLevel(SpellID spell) const;
	TSkillMastery getSpellSchoolLevel(TSpellSchool schoolMask, int magicTerrain) const;
	TSpellSchool getHighestSchool(TSpellSchool schoolMask) const;
	int getManaCost(int whichSpell, const armyGroup * enemy = nullptr, int magicTerrain = MAGIC_TERRAIN_INVALID) const;
	long modifySpellDamage(SpellID spell, int damage, const army * targetArmy) const;
	int getHeroSpellBonus(SpellID spellId, int targetLevel, int value) const;
	long getCombatSpeedBonus() const;
	long getHitPointBonus(int creatureType) const;
	void applyCreatureStatBonuses(int creatureType, TCreatureTypeTraits * traits) const;
	float getCombatValueModifier() const;
	short getPrimarySkillTotal() const;
};

class town
{
public:
	int m_id = -1;
	signed char m_owner = -1;
	char m_type = TOWN_CASTLE;
	short m_x = -1;
	short m_y = -1;
	short m_z = -1;
	int64_t m_populationMask = 0;
	int64_t m_fullBuildingMask = 0;
	int64_t m_legalBuildings = 0;
	int m_garrisonHeroId = -1;
	int m_visitingHeroId = -1;
	armyGroup m_garrisonArmy;
	int m_creaturePool[2][TOWN_DWELLING_COUNT] = {{0}};
	bool m_builtThisTurn = false;
	std::vector<int> m_threateningHeroes;

	bool hasBuilding(int buildingId, bool checkIncluded = true) const
	{
		if(buildingId < 0 || buildingId >= 64)
			return false;
		int64_t mask = checkIncluded ? m_fullBuildingMask : m_populationMask;
		return (mask & g_bitNumber[buildingId]) != 0;
	}
	bool isLegalBuilding(type_building_id building) const
	{
		int b = static_cast<int>(building);
		if(b < 0 || b >= 64)
			return false;
		return (g_bitNumber[b] & m_legalBuildings) != 0;
	}
	void calcNumLevelArchers(int * numArchers, int * archerLevel) const;
	static TTerrainType getNativeTerrain(int type)
	{
		if(type < -1 || type >= TOWN_TYPE_COUNT)
			return TERRAIN_NONE;
		return g_townNativeTerrains[type + 1];
	}
};

class playerData
{
public:
	signed char m_numHeroes = 0;
	HeroId m_heroes[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	signed char m_numTowns = 0;
	signed char m_townIds[0x48] = {};
	long m_resources[NUM_RESOURCES] = {0};
	unsigned char m_isHuman = 0;
	int m_quickCombat = 0;
	int m_personality = 0; // 0=Warrior, 1=Builder, 2=Explorer
	type_point m_puzzleGuess;

	bool isHuman() const { return m_isHuman != 0; }
};

struct SGameSetupOptions
{
	signed char m_difficulty = 1; // 0..4
};

struct SVictoryCondition
{
	EVictoryConditionType m_type = VICTORY_STANDARD;
	HeroId m_heroId = -1;
};

struct NewSMapHeader
{
	SVictoryCondition m_victoryCondition;
};

class game
{
public:
	int m_gameVersion = 2; // SoD/Complete
	bool m_isTutorial = false;
	int m_numMapLevels = 1;
	SGameSetupOptions m_setup;
	NewSMapHeader m_mapHeader;
	playerData m_players[NUM_PLAYERS];
	std::vector<town> m_towns;
	hero m_heroes[HERO_COUNT];

	bool isHuman(int gamePos) const
	{
		if(gamePos < 0 || gamePos >= NUM_PLAYERS)
			return false;
		return m_players[gamePos].isHuman();
	}
	town * getTown(int townId)
	{
		if(townId < 0 || townId >= static_cast<int>(m_towns.size()))
			return nullptr;
		return &m_towns[static_cast<size_t>(townId)];
	}
	const town * getTown(int townId) const
	{
		if(townId < 0 || townId >= static_cast<int>(m_towns.size()))
			return nullptr;
		return &m_towns[static_cast<size_t>(townId)];
	}
	hero * getHero(int heroId)
	{
		if(heroId < 0 || heroId >= HERO_COUNT)
			return nullptr;
		return &m_heroes[heroId];
	}
	int getNumMapLevels() const { return m_numMapLevels; }
	int getAlignment(int creature) const;
	TCreatureType upgradedCreatureType(TCreatureType base) const;
};

class hexcell
{
public:
	enum TAttributes
	{
		obstacleOrigin = 0x01,
		blocked = 0x02,
		quicksand = 0x04,
		landMine = 0x08,
		fireWall = 0x10,
		stoneWall = 0x20,
		obstacleMask = obstacleOrigin | blocked | quicksand | landMine | fireWall | stoneWall,
		magicObstacleMask = quicksand | landMine | fireWall | stoneWall
	};

	short m_refX = 0;
	short m_refY = 0;
	int m_attributes = 0;
	int m_obstacleIndex = -1;
	signed char m_armySide = -1;
	signed char m_armySlot = -1;
	signed char m_partOfDouble = -1;
	int m_bodiesInHex = 0;
	signed char m_deadArmySide[14] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
	signed char m_deadArmySlot[14] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
	signed char m_deadPartOfDouble[14] = {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
	unsigned char m_validMove = 0;
	unsigned char m_frontMove = 0;

	bool hasArmy() const { return m_armySide >= 0; }
	army * getArmy() const;
	army * getDeadArmy(int i) const;
};

class army
{
public:
	int groupToAttack = -1;
	int indexToAttack = -1;
	int targetCellIndex = -1;
	int m_mirrorDestIndex = -1;
	TCreatureType m_creatureType = CREATURE_NONE;
	int m_gridIndex = -1;
	int m_facing = FACING_ATTACKER;
	int m_numTroops = 0;
	int m_numTroopsBattleResurrected = 0;
	int m_topCreatureDamage = 0;
	int m_origNumTroops = 0;
	int m_baseSpeed = 0;
	int m_origHitPoints = 1;
	int m_luckStatus = 0;
	TCreatureTypeTraits m_monInfo;
	unsigned char m_allUnitsKilled = 0;
	int group = 0;
	int index = 0;
	int m_imageHeight = 0;
	int m_expectedMoveOrder = 0;
	int m_numSpellInfluences = 0;
	int m_spellInfluence[kNumSpellsAndCreatureEffects] = {0};
	int m_spellLevel[kNumSpellsAndCreatureEffects] = {0};
	std::deque<int> m_spellInfluenceQueue;
	int m_retaliationCount = 1;

	// Spell-effect parameters
	int m_blessAmount = 0;
	int m_curseAmount = 0;
	int m_antiMagicSpellLevel = 0;
	int m_bloodlustAmount = 0;
	int m_precisionAmount = 0;
	int m_weaknessPenalty = 0;
	int m_toughskinBonus = 0;
	int m_prayerBonus = 0;
	int m_slayerLevel = 0;
	float m_frenzyFactor = 0.0f;
	float m_blindFactor = 0.5f;
	float m_fireShieldStrength = 0.0f;
	float m_poisonPenalty = 1.0f;
	float m_protectionFromAirFactor = 1.0f;
	float m_protectionFromFireFactor = 1.0f;
	float m_protectionFromWaterFactor = 1.0f;
	float m_protectionFromEarthFactor = 1.0f;
	float m_shieldFactor = 1.0f;
	float m_airShieldFactor = 1.0f;
	unsigned char m_residualBlindness = 0;
	unsigned char m_residualParalyze = 0;
	int m_forgetfulnessLevel = 0;
	float m_slowFactor = 1.0f;
	int m_tailwindBonus = 0;
	int m_diseaseDefensePenalty = 0;
	int m_diseaseAttackPenalty = 0;
	unsigned char m_onNativeTerrain = 0;
	int m_faerieDragonSpell = SPELL_MAGIC_ARROW;
	unsigned int m_backlashChance = 0;

	int m_morale = 0;
	int m_luck = 0;
	std::vector<army *> m_boundArmies;
	std::vector<army *> m_binders;
	std::vector<army *> m_auraClients;
	std::vector<army *> m_auraSources;

	// VCMI back-reference (not touched by retail algorithms)
	int vcmiUnitId = -1;

	// AI scratch fields
	int AI_expected_damage = 0;
	army * AI_target = nullptr;
	long AI_target_value = 0;
	long AI_target_distance = 0;
	unsigned AI_possible_targets = 0;

	void initClean();
	void initialize(TCreatureType type, int amount, int ownerSide, int slotIndex, const hero * ownerHero = nullptr);
	void initialize(TCreatureType type, int amount, const hero * ownerHero, int ownerSide, int slotIndex, int /*unused*/)
	{
		initialize(type, amount, ownerSide, slotIndex, ownerHero);
	}

	bool is(unsigned flag) const { return (m_monInfo.attributes & flag) != 0; }
	int getOwningSide() const { return group; }
	int getControllingSide() const { return m_spellInfluence[SPELL_HYPNOTIZE] ? (1 - group) : group; }
	int getSpellTime(int spell) const
	{
		if(spell < 0 || spell >= kNumSpellsAndCreatureEffects)
			return 0;
		return m_spellInfluence[spell];
	}
	TSkillMastery getSpellLevel(int spell) const
	{
		if(spell < 0 || spell >= kNumSpellsAndCreatureEffects)
			return eMasteryNone;
		return static_cast<TSkillMastery>(m_spellLevel[spell]);
	}
	bool isActive() const { return m_numTroops > 0 && !is(creatureImmobilized); }
	bool isInAura() const { return !m_auraSources.empty(); }
	bool isIncapacitated() const
	{
		return m_spellInfluence[SPELL_BLIND] > 0
			|| m_spellInfluence[SPELL_STONE] > 0
			|| m_spellInfluence[SPELL_PARALYZE] > 0;
	}
	bool cannotAttack() const
	{
		return !isActive() || isIncapacitated() || (is(creatureSiegeWeapon) && m_creatureType != CREATURE_BALLISTA);
	}
	bool canRetaliate(const army & attacker) const
	{
		if(attacker.is(creatureFreeAttack))
			return false;
		if(isIncapacitated())
			return false;
		if(is(creatureSiegeWeapon))
			return false;
		return m_retaliationCount > 0 || m_creatureType == CREATURE_ROYAL_GRIFFIN;
	}
	bool canCastResurrect() const
	{
		return m_monInfo.m_hasSpell > 0
			&& (m_creatureType == CREATURE_ARCHANGEL || m_creatureType == CREATURE_PIT_LORD);
	}
	int getMorale(unsigned char /*ignoreSpells*/ = 0) const { return m_morale; }
	int getLuck(unsigned char /*ignoreSpells*/ = 0) const { return m_luck; }
	int offsetToFront(int dir) const { return m_facing == FACING_ATTACKER ? dir : -dir; }
	bool needToTurn(int direction) const
	{
		if(m_facing == FACING_ATTACKER)
			return direction >= COMBAT_DIRECTION_3 && direction <= COMBAT_DIRECTION_5;
		return direction >= COMBAT_DIRECTION_0 && direction <= COMBAT_DIRECTION_2;
	}
	void clearAIValues()
	{
		AI_target = nullptr;
		AI_target_value = 0;
		AI_target_distance = 0;
		AI_possible_targets = 0;
	}
	int getAIExpectedDamage() const { return AI_expected_damage; }
	army * getAITarget() const { return AI_target; }
	long getAITargetValue() const { return AI_target_value; }
	long getAITargetTime() const { return getAITargetTime(getSpeed()); }
	unsigned getAIPossibleTargets() const { return AI_possible_targets; }

	long getClockwise(long dir) const;
	long getCounterClockwise(long dir) const;
	long getAdjustedAttack(const army * enemy, bool rangedAttack) const;
	long getAttackModifier(const army * enemy, bool rangedAttack) const;
	long getAdjustedDefense(const army * enemy, bool frenzyIncluded) const;
	long getDefenseModifier() const;
	double getDefenseDamageModifier(unsigned char rangedAttack) const { (void)rangedAttack; return 1.0; }
	hero * getController() const;
	hero * getOwner() const;
	double getAverageDamage() const;
	long getAverageDamage(const army & enemy, bool rangedAttack, long amount, bool limitDamage, long distance) const;
	bool isEnemy(const army * arg) const;
	bool canShoot(const army * excluded = nullptr) const;
	bool enemyIsAdjacent(const army * excluded = nullptr) const;
	double getUnitCombatValue(long lowestAttack, long lowestDefense, bool ranged, const army * excluded) const;
	long getTotalCombatValue(long lowestAttack, long lowestDefense) const;
	long getLossCombatValue(long lowestAttack, long lowestDefense, bool ranged, long damage, bool killsOnly) const;
	long getTotalHitPoints(bool simulated) const;
	void setAIExpectedDamage(long arg);
	float getFireShieldStrength() const;
	int computeAttackerBonus(int baseDamage, bool isShooting, army * defender, bool announce, long distance) const;
	int computeAttackerDamageBonuses(int baseDamage, bool isShooting, army * defender, bool simulateOnly, long distance) const;
	int computeDefenderDamageBonuses(int baseDamage) const { (void)baseDamage; return 0; }
	double computeAttackerDamageReduction(const army * defender, bool isShooting) const;
	double computeDefenderDamageReduction(bool isShooting) const;
	long getEstimatedDamage(const army * target, long amount, bool ranged, long distance) const;
	long adjustDamage(army * enemy, long baseDamage, bool isShot, bool simulated, long distance, long * fireDamage) const;
	void adjustHitpoints();
	void cancelIndividualSpell(int spell);
	void getBerserkTargets(std::vector<army *> & armies) const;
	void goBerserk();
	long getAttackDirection(long ourHex, const army * enemy, long enemyHex) const;
	long getAttackDirection(long ourHex, const army * enemy) const;
	int midY() const;
	int midX() const;
	int getSecondGridIndex() const;
	bool isAdjacent(int hex) const;
	bool isAdjacent(const army & otherArmy) const;
	int canFit(int destIndex, int allowShifting, int * newDestIndex) const;
	long getResurrectionSize(const army * target) const;
	bool canCastResurrect(long hex) const;
	bool canCastSpell(long hex) const;
	long getValidCaliphSpells(const army * target) const;
	int getMagicMirrorChance() const;
	void considerAttack(const army * enemy, long value, long attackDistance);
	long getMultiHeadDirections(long ourHex, const army * enemy, long enemyHex) const;
	long getAITargetTime(long speed) const;
	int getSpeed() const;

	// Path methods (RetailPath.cpp)
	int findPath(int fpTargetCellIndex, int maxMoves, unsigned char moveUnlimited, unsigned char literalTarget);
	unsigned char validPath(int destIndex, unsigned char literalTest);
	unsigned getAttackMask(int currIndex, int criteria, int literalTargetIndex) const;
	int validAttack(int currIndex, int direction, int criteria, int literalIndex, int * testCellIndex) const;
	int getAdjacentCellIndex(int currIndex, int direction) const;
	long getAdjacentHex(long hex, long direction) const;
	long getAdjacentHex(long direction) const { return getAdjacentHex(m_gridIndex, direction); }
	int getBestDirection(int currIndex, int destIndex, int currMask);
};

struct pathCell
{
	type_point m_point;
	unsigned int m_visited : 1;
	unsigned int m_isTrigger : 1;
	unsigned int m_inBoat : 1;
	unsigned int m_magicForbidden : 1;
	unsigned int m_flying : 1;
	unsigned int m_waterWalking : 1;
	unsigned int m_townPortal : 1;
	unsigned int m_dimensionDoor : 1;
	unsigned int m_castleGate : 1;
	unsigned int m_startAtTrigger : 1;
	unsigned int m_canStop : 1;
	unsigned int m_lastCanStop : 1;
	unsigned int m_direction : 4;
	int m_deltaX : 5;
	int m_deltaY : 5;
	unsigned int m_flightCost : 6;
	type_point m_lastPoint;
	type_point m_monster;
	long m_barrierValue = 0;
	long m_dangerValue = 0;
	unsigned short m_cost = 0;
	unsigned short m_adjustedCost = 0;
	unsigned short m_moveLeft = 0;

	pathCell()
	{
		m_visited = 0;
		m_isTrigger = 0;
		m_inBoat = 0;
		m_magicForbidden = 0;
		m_flying = 0;
		m_waterWalking = 0;
		m_townPortal = 0;
		m_dimensionDoor = 0;
		m_castleGate = 0;
		m_startAtTrigger = 0;
		m_canStop = 0;
		m_lastCanStop = 0;
		m_direction = 0;
		m_deltaX = 0;
		m_deltaY = 0;
		m_flightCost = 0;
	}
};

class searchArray
{
public:
	tagRECT m_validRectangle = {0, 0, 0, 0};

	searchArray();
	~searchArray();
	void init();
	void close();

	pathCell * getHex(long x) const
	{
		if(!m_cellData || x < 0 || x >= m_cellCapacity)
			return nullptr;
		return &m_cellData[x];
	}
	void clearPath() { m_result.clear(); }
	long getPathSteps() const { return static_cast<long>(m_result.size()); }
	unsigned char getStep(long i) const { return static_cast<unsigned char>(m_result[static_cast<size_t>(i)]->m_direction); }
	const pathCell * getStepCell(long i) const { return m_result[static_cast<size_t>(i)]; }
	bool isMoat(short hex) const
	{
		if(!m_isMoatSlowed || hex < 0 || hex >= COMBAT_GRID_CELLS)
			return false;
		return m_isMoatSlowed[hex];
	}
	long getTravelTime(const army * currentArmy, long hex) const;
	void lowerDoor();
	bool findCombatPath(const army * currentArmy, long currentGroup, long destination, bool inPlacementPhase, long limit, long baseSpeed);
	void markTeleport(const army * currentArmy, long currentGroup);
	void seedCombatPosition(const army * thisArmy, long currentGroup, long limit, bool inPlacementPhase, long baseSpeed);

private:
	unsigned char validMoveAdjacent(const army * currentArmy, int hex);
	unsigned char validMoveAdjacent(const army * currentArmy, const army & enemy);
	bool buildCombatPath(const army * currentArmy, int startHex, int endHex, int destination);
	bool checkEnemyArmies(long hex, long cost, long currentGroup, long destination);
	void markEnemy(const army * enemy, long hex, long cost);
	void pushCombatPoint(long hex, long lastHex, long cost, long direction, long flightCost);
	void setMoat(const army * currentArmy, long currentGroup);

	pathCell * m_cellData = nullptr;
	long m_cellCapacity = 0;
	bool * m_isMoatSlowed = nullptr;
	std::vector<pathCell> m_queue;
	std::vector<pathCell *> m_result;
};

class combatManager
{
public:
	struct TObstacle
	{
		signed char m_owner = -1;
		unsigned char m_isVisible = 1;
		int m_damage = 0;
		bool isVisible(int side) const { return side == m_owner || m_isVisible != 0; }
	};

	struct TWallTarget
	{
		short m_targetHex = -1;
		short m_blockedRow = -1;
		TWallSection m_wall = 0;

		int getBlockedHex() const
		{
			return m_blockedRow != -1 ? g_castleWallColumns[m_blockedRow] : -1;
		}
	};

	static const TWallTarget s_wallTargets[WALL_TARGET_COUNT];

	// 4-field command mailbox
	int m_nextAction = 0;
	int m_nextActionExtra = -1;
	int m_nextActionGridIndex = -1;
	int m_nextActionGridIndex2 = -1;

	hexcell m_cells[COMBAT_GRID_CELLS];
	int m_terrainType = eTerrainSand;
	int m_drawbridgeState = DRAWBRIDGE_UP;
	unsigned char m_moatOn = 0;
	unsigned char m_moatIsWide = 0;
	int m_magicTerrain = MAGIC_TERRAIN_INVALID;
	unsigned char m_onAntiMagicGarrison = 0;
	town * m_defendingTown = nullptr;
	hero * m_heroes[2] = {nullptr, nullptr};
	int m_spellPower[2] = {0, 0};
	unsigned char m_playDoh[2] = {0, 0};
	bool m_effected[2][20] = {{false}};
	unsigned char IsHuman[2] = {0, 0};
	int m_playerIds[2] = {-1, -1};
	int m_spellsCast[2] = {0, 0};
	int m_numArmies[2] = {0, 0};
	armyGroup * m_armyGroups[2] = {nullptr, nullptr};
	army m_armies[2][21];
	int m_summonedElemental[2] = {-1, -1};
	int m_thisNetHasControl = 1;
	int m_actingSide = 0;
	int m_actingSlot = 0;
	int m_currentSide = 0;
	int m_autoCombatOn = 0;
	army * m_lastMovedArmy = nullptr;
	TFortificationLevel m_fortificationLevel = eFortificationNone;
	short m_adjacentCells[COMBAT_GRID_CELLS][COMBAT_DIRECTION_COUNT] = {{0}};
	std::vector<TObstacle> m_obstacles;
	bool m_creaturePlacement = false;
	int m_placementBoundaryDepth = 0;
	unsigned char m_inSecondPhase = 0;
	int m_wallLevel[kNumWallSections] = {0};

	// Optional hook to Adventure AI artifact valuer (falls back to cost/2 in standalone battles)
	std::function<long(const type_artifact &, long)> artifactValueHook;

	combatManager();

	static bool validHex(int hex) { return hex >= 0 && hex < COMBAT_GRID_CELLS; }
	static int getHexIndex(int x, int y) { return y * COMBAT_GRID_ROW_STRIDE + x; }
	static bool rowIsOdd(int y) { return (y & 1) != 0; }
	static int gridY(int index) { return index / COMBAT_GRID_ROW_STRIDE; }
	static int gridX(int index) { return index % COMBAT_GRID_ROW_STRIDE; }
	static bool inInvisibleColumn(int index)
	{
		int x = gridX(index);
		return x == 0 || x == COMBAT_GRID_LAST_COLUMN;
	}
	hexcell & getCell(int x, int y) { return m_cells[getHexIndex(x, y)]; }
	long getWallStrength(TWallTargetId target) const { return m_wallLevel[s_wallTargets[target].m_wall]; }
	army * getCurrentArmy() { return &m_armies[m_actingSide][m_actingSlot]; }
	const army * getCurrentArmy() const { return &m_armies[m_actingSide][m_actingSlot]; }
	bool isInSecondPhase() const { return m_inSecondPhase != 0; }
	TObstacle & getObstacle(int index) { return m_obstacles[static_cast<size_t>(index)]; }
	void turnOffHighlighter(bool /*drawIt*/) {}
	void resetMouse() {}

	// Geometry / grid / siege helpers (RetailShadowCore.cpp)
	void setupAdjacencyArray();
	void generateMap();
	static bool inCastle(int index);
	static bool leftOfMoat(int index);
	bool isAdjacent(int first, int second) const;
	unsigned char shotIsThroughWall(const army * shooter, int sourceIndex, int destIndex) const;
	bool shotIsNotOptimal(const army * attacker, const army * defender) const;
	bool inLineOfSight(int sourceIndex, int destIndex) const;
	bool enemyIsAdjacent(const army * currentArmy, int gridIndex, const army * excluded) const;
	static long getDistance(long start, long stop);
	unsigned char doorCanBeLowered() const;
	bool hexIsBlocked(int index) const;
	bool isInMoat(int hex, int * index = nullptr);
	bool isQuickCombat() const;
	bool isComputerAction() const;
	bool isComputerAction(const army * currentArmy) const;
	bool isOutsidePlacementBoundry(int group, int index) const;
	bool validWallTarget(TWallTargetId wall) const;
	long getSurrenderCost() const;

	// Spell helpers (RetailShadowCore.cpp)
	unsigned char isValidTeleport(const army * thisArmy, long newHex);
	bool validSpellTargetArmy(SpellID spellId, int castingSide, const army * targetArmy, bool firstTarget, long creatureSpell) const;
	army * findResurrectionTarget(int side, int hex, long creatureSpell);
	army * findResurrectionTarget(ESpellId spell, long group, long hex, bool creatureSpell);
	army * findDemonicResurrectionTarget(int side, int hex);
	army * findAnimateDeadTarget(int side, int hex);
	static tagPOINT hexToPoint(long hex);
	static long pointToHex(tagPOINT point);
	static long getDistance(tagPOINT start, tagPOINT stop);
	void markAreaEffect(long hex, long radius, unsigned char includeCenter, std::vector<long> & hexes);
	void markBerserkAreaEffect(long hex, long mastery, std::vector<long> & hexes);
	void markAreaEffect(long hex, long radius, unsigned char includeCenter, std::vector<army *> & targets);
	void markBerserkAreaEffect(long hex, long mastery, std::vector<army *> & targets);
	void markAreaEffect(SpellID spell, long hex, long mastery, std::vector<army *> & targets);
	int getNextChainLightningTarget(army * lastTargetArmy, int useSRandom);
	void clearEffects();
	long computeSpellDamage(SpellID spell, long spellPower, long mastery, hero * castingHero, hero * targetHero, const army * target, unsigned char printResult) const;
	long modifySpellDamage(long baseDamage, SpellID spellType, const hero * castingHero, const hero * affectedHero, const army * targetArmy, unsigned char printResult) const;
	long modifySpellDamageForSpells(long damage, SpellID spell, const army * target) const;
	float spellCastWorkChance(SpellID spell, long side, const army * target, bool redirected, bool firstTarget, long creatureSpell) const;
	unsigned char ableToSummonElemental(SpellID spell, long side);

	// Tactical combat AI methods (RetailCombatCore.cpp — ported from ai.cpp, cmbtmgr.cpp, command.cpp)
	int chooseBallistaTarget(int targetGroup, int attackSkill, int averageDamage);
	void chooseArrowTowerAction();
	bool automateCatapult();
	bool automateFirstAidTent();
	unsigned char failedSiege();
	bool aiCheckRetreat();
	long getTotalCombatValue(long side, long lowestAttack, long lowestDefense, bool includeCripples) const;
	long chooseShooterTarget(const army * currentArmy, type_AI_combat_parameters & data, long & bestValue) const;
	unsigned char chooseCyclopsAction(long bestValue, long side, type_AI_combat_parameters & estimate);
	void chooseShooterAction(const army * currentArmy, bool simulated, long side);
	void findMoveOrder(std::vector<army *> * result);
	long getAttackChange(const army * currentArmy, const army * enemy, type_AI_combat_parameters & data);
	unsigned char moveToward(const army * currentArmy, long targetHex, const long * enemyAttacks, unsigned char considerWaiting);
	bool canCastSpells(long side, bool heroSpell) const;
	long getAreaEffect(long side, const army * ourArmy, long markedEnemies, const type_AI_combat_parameters & estimate) const;
	void markFriendlyArmies(const army * ourArmy, long * enemyAttacks, long markedEnemies, const type_AI_combat_parameters & estimate) const;
	void markMultiheadedEnemy(const army * ourArmy, const army * enemy, long * enemyAttacks, long limitValue, searchArray * currentSearchArray, const type_AI_combat_parameters & estimate) const;
	void markEnemyAttacks(const army * ourArmy, long * enemyAttacks, long & dangerousEnemies, const type_AI_combat_parameters & estimate) const;
	unsigned char chooseDefenseHex(const army * currentArmy, const army * client, long * bestHex, long * openHexes, searchArray * currentSearchArray);
	unsigned char attemptShooterDefense(const army * currentArmy, searchArray * currentSearchArray, const type_AI_combat_parameters * estimate);
	unsigned char chooseToRun(const army * ourArmy, const long * enemyAttacks, const searchArray * currentSearchArray);
	unsigned char hasRangedAdvantage(type_AI_combat_parameters & data);
	unsigned char chooseCreatureSpell(const army * currentArmy, long & bestValue, type_AI_combat_parameters & estimate);
	bool chooseFaerieDragonSpellTarget(const army * currentArmy, long & bestValue, type_AI_combat_parameters & estimate);
	bool chooseResurrectAction(const army * currentArmy, long & bestValue, type_AI_combat_parameters & estimate);
	unsigned char chooseSpellAction(const army * currentArmy, long * bestValue, type_AI_combat_parameters * estimate);
	unsigned char shouldStayInCastle(type_AI_combat_parameters * estimate);
	void markFirewalls(const army * currentArmy, long * enemyAttacks, type_AI_combat_parameters * estimate);
	void markMoat(const army * currentArmy, long * enemyAttacks, type_AI_combat_parameters * estimate);
	bool chooseMeleeTarget(const army * currentArmy, bool teleport, long & actionValue, type_AI_combat_parameters & estimate);
	long chooseMeleeAction(const army * currentArmy, bool teleport, bool simulated, long side);
	void placeShooter(const army * currentArmy);
	void doCompAI(int whichGroup);
	void berserkAttack(army * currentArmy, const army * target);
	long computeFireShieldDamage(long damage, const army * attacker, const army * target, long targetHits) const;
	void simulateMeleeAttack(army * currentArmy, long hex, army * target, long enemyHex, long ourGroup);
	void simulateMeleeAttack(army * currentArmy, army * target, long ourGroup);
	long simulateActions(std::vector<army *> & list, long i, long ourGroup);
	void simulateCombat(long ourGroup, unsigned char checkingSurrender);
	void findAITargets(long ourGroup, const army * currentArmy, unsigned char meleeOnly, const type_AI_combat_parameters * data, searchArray * currentSearchArray);
	unsigned char doSpellAI();
};

// Free functions from armygrp.cpp, army.cpp, spells.cpp, path.cpp
float getSpellWorkChance(SpellID spell, TCreatureType targetArmyType, const hero * const castingHero, const hero * const targetHero);
long modifySpellDamage(long damage, SpellID spell, TCreatureType creature);
TCreatureType getElementalType(SpellID spell);
unsigned char isNaturalEnemy(TCreatureType attacker, TCreatureType defender);
bool isCreatureSpellUsefulOnTarget(int spell, const army * target);
bool isValidCaliphSpell(SpellID spell, const army * target);
int getAdjacentCellIndexNoArmy(int currIndex, int direction);
int oppositeDirection(int direction);
long aiGetValueOfArtifact(const type_artifact & art, long playerId);

} // namespace RetailAI::shadow
