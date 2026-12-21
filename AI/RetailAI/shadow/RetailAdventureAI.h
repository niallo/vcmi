/*
 * RetailAdventureAI.h, part of VCMI engine
 *
 * Direct port declarations for retail Heroes III Complete Adventure AI:
 * type_AI_player, type_AI_creature_swapper, type_AI_creature_purchaser,
 * HeroDestination, 24 type_artifact_effect subclasses, philAI, dialog/event
 * decision handlers, and Grail puzzle solver (ai_player.h, philai.h, puzzlewindow.cpp).
 */
#pragma once

#include "RetailAdventureCombat.h"
#include "RetailAdventureTypes.h"

#include <vector>

namespace RetailAI::shadow
{

// ============================================================================
// Adventure AI Core Structs & Classes (homm3-decomp/include/ai_player.h)
// ============================================================================

struct type_creature_source
{
	TCreatureType m_type = CREATURE_NONE;
	short * m_ptr = nullptr;
	short m_number = 0;
	unsigned char m_isFree = 0;

	type_creature_source() = default;
	type_creature_source(TCreatureType newType, short * newAmount, bool isFree)
		: m_type(newType)
		, m_ptr(newAmount)
		, m_number(newAmount ? *newAmount : 0)
		, m_isFree(isFree ? 1 : 0)
	{
	}
};

class type_AI_creature_swapper
{
protected:
	armyGroup * m_army = nullptr;
	armyGroup * m_adjacentArmy = nullptr;
	unsigned char m_hasAngelicAlliance = 0;
	short m_morale = 0;
	short m_alignmentCount = 0;
	unsigned char m_alignments[10] = {0};
	long m_armyValueIncrease = 0;
	short m_improvement = 0;

	int normalizeAlignment(int alignment) const;
	void getAlignments();
	void addCreatures(TCreatureType type, short amount, short slot);
	long chooseWeakestArmy(bool isShooter, bool checkAlignments);
	long doBestSwap(bool canTakeAll);
	void dumpExtraCreature();
	long valueOfAddingArmy(TCreatureType type, short count, short & slot, bool mustReplaceCreature);

public:
	type_AI_creature_swapper() = default;

	void doSwap(hero * currentHero, armyGroup * sourceArmy, hero * secondHero, unsigned char newHasAngelicAlliance);
	long getSwapValue(const hero * currentHero, const armyGroup * sourceArmy, const hero * secondHero, unsigned char newHasAngelicAlliance);
	long getArmyIncrease() const { return m_armyValueIncrease; }
};

class type_AI_creature_purchaser : public type_AI_creature_swapper
{
public:
	type_AI_creature_purchaser(long player, generator * currentGenerator);
	type_AI_creature_purchaser(long player, town * currentTown);
	type_AI_creature_purchaser(long player, TCreatureType type, short * amount, bool isFree);

	void set(town * currentTown);
	void set(TCreatureType newType, short * newAmount);

	void doPurchase(armyGroup * newArmy, short newMorale, armyGroup * newAdjacentArmy,
		long * const newFunds, bool allowTrade, unsigned char newHasAngelicAlliance);
	long getPurchaseValue(const armyGroup * newArmy, short newMorale, const armyGroup * newAdjacentArmy,
		const long * const newFunds, unsigned char newHasAngelicAlliance);
	void setSubtractMode(bool arg) { m_subtractCostMode = arg ? 1 : 0; }

	// Tracks actual purchased counts for VCMI action sink replay
	struct PurchasedRecord
	{
		TCreatureType m_type = CREATURE_NONE;
		int m_count = 0;
		int m_dwellingLevel = -1;
	};
	const std::vector<PurchasedRecord> & getPurchasedRecords() const { return m_purchased; }

protected:
	long doBestPurchase(bool tradeAllowed);

	long m_playerId = 0;
	long * m_funds = nullptr;
	unsigned char m_subtractCostMode = 1;
	std::vector<type_creature_source> m_creatures;
	std::vector<PurchasedRecord> m_purchased;
};

class type_AI_player
{
public:
	void init(short newTeam);
	static float getAttackBonus(short player);
	static void setAttackBonuses(float computerBonus, float humanBonus);

	void startTurn();
	void endTurn();
	void calculateDemand();
	void resetMagusHutValue();
	long getMagusHutValue() const { return m_magusHutValue; }
	void clearMagusHutValue() { m_magusHutValue = 0; }

	long getResourceValue(const int * resources) const;
	double getResourceValue(EGameResource resource) const
	{
		int idx = static_cast<int>(resource);
		return (idx >= 0 && idx < NUM_RESOURCES) ? m_resourceValue[idx] : 1.0;
	}

	void buyCreatures(hero * currentHero, town * currentTown);
	void buyMageGuild(hero * currentHero, town * currentTown);
	bool hireHeroes();
	void tradeResources(const int * cost, long number);

protected:
	bool buildMarkets(int * supply);
	void calculateReserve();
	bool canTradeResources(const int * cost, int * supply, std::vector<long> & tradeQty);
	bool checkTradeSupply(const int * cost, long number, int * supply, std::vector<long> & tradeQty);
	void doResourceTrade(int * supply);
	long getTotalValue(long basicValue, int * cost);
	bool purchaseBuilding(bool * prohibitedCreatures);
	void purchaseBuildings();
	void makeGift(long playerId);

	short m_team = 0;
	long m_magusHutValue = 0;
	long m_reservedFunds[NUM_RESOURCES] = {0};
	long m_resourceSupply[NUM_RESOURCES] = {0};
	long m_resourceDemand[NUM_RESOURCES] = {0};
	double m_resourceValue[NUM_RESOURCES] = {125.0, 250.0, 125.0, 250.0, 250.0, 250.0, 1.0};
};

struct HeroDestination
{
	type_point m_point;
	long m_value = 0;
	long m_moveCost = 0;
	unsigned char m_isNearby = 0;
	unsigned char m_isCritical = 0;
};

class philAI
{
public:
	enum
	{
		ONE_ACTIVE_HERO = 1,
		TWO_ACTIVE_HEROES = 2,
		THREE_ACTIVE_HEROES = 3,
		AI_HERO_MOVE_SLEEP_DAY = 7
	};

	philAI() = default;
	void doAI(int whichPlayer);
	void getTurnAIVars(int whichPlayer);
};

// ============================================================================
// Artifact Effect Hierarchy (24 retail classes from ai_player.h)
// ============================================================================

enum EArtifactEffectKind
{
	ARTIFACT_EFFECT_MIGHT = 0,
	ARTIFACT_EFFECT_POWER = 1,
	ARTIFACT_EFFECT_KNOWLEDGE = 2,
	ARTIFACT_EFFECT_MORALE = 3,
	ARTIFACT_EFFECT_LUCK = 4,
	ARTIFACT_EFFECT_SCOUTING = 5,
	ARTIFACT_EFFECT_NECROMANCY = 6,
	ARTIFACT_EFFECT_COMBAT = 7,
	ARTIFACT_EFFECT_MOVEMENT = 8,
	ARTIFACT_EFFECT_SPELLCASTER = 9,
	ARTIFACT_EFFECT_DURATION = 10,
	ARTIFACT_EFFECT_SCHOOL = 11,
	ARTIFACT_EFFECT_TOME = 12,
	ARTIFACT_EFFECT_ANTIMAGIC = 13,
	ARTIFACT_EFFECT_ANTIMORALE = 14,
	ARTIFACT_EFFECT_ANTILUCK = 15,
	ARTIFACT_EFFECT_INCOME = 16,
	ARTIFACT_EFFECT_CREATURE_GROWTH = 17,
	ARTIFACT_EFFECT_SPELL = 18,
	ARTIFACT_EFFECT_SHOOTER_BONUS = 19,
	ARTIFACT_EFFECT_ANGELIC_ALLIANCE = 20,
	ARTIFACT_EFFECT_UNDEAD_KING_CLOAK = 21,
	ARTIFACT_EFFECT_ELIXIR_OF_LIFE = 22,
	ARTIFACT_EFFECT_STATUE_OF_LEGION = 23
};

class type_artifact_effect
{
public:
	type_artifact_effect() = default;
	virtual ~type_artifact_effect() = default;
	virtual long getValue(const hero * owner, unsigned char equipped, unsigned char exact) const = 0;
};

extern unsigned char g_oneUseEvents[ADVENTURE_OBJECT_TRAIT_COUNT];
extern long g_aiEventVisibilityValues[ADVENTURE_OBJECT_TRAIT_COUNT];
extern std::vector<type_artifact_effect *> g_constArtifactEffects[ARTIFACT_COUNT];

// ============================================================================
// Free Functions (ai_player.cpp, philai.cpp, findpath.cpp, puzzlewindow.cpp)
// ============================================================================

// Thread-safe one-time initialization of immutable artifact effect & object tables
void aiEnsureInitialized();
void aiInitializeContextPlayers();

// Adventure pathfinding helpers (RetailAdventurePath.cpp)
int calcTerrainCost(const NewmapCell * cell, int dir, int pointsLeft, long pathfinding,
	long endRoad, long flying, long waterWalking, long nativeTerrain, unsigned char hasNomad);
bool checkAdjacentMonster(const hero * currentHero, pathCell & entryPoint, type_search_type searchType);
long & getDangerCell(long * map, type_point pt);

// Artifact & army management (RetailAIPlayer.cpp)
long aiGetValueOfArtifact(type_artifact artifact, const hero * owner, unsigned char equipped, unsigned char exact);
long aiGetValueOfArtifactRetail(const type_artifact & artifact, long playerId);
long aiGetEquipValue(type_artifact artifact, const hero * ourHero, unsigned char exact);
void aiEquipArtifacts(hero * ourHero);
void aiSwapArtifacts(hero * source, hero * dest);
void aiConsolidateArmy(armyGroup & currentArmy);
void aiArrangeArmy(armyGroup & currentArmy);
void aiArrangeArmyForCombat(hero * currentHero, const hero * enemyHero, const armyGroup & enemy);

// Adventure strategic planning (RetailAIPlayer.cpp)
void aiMarkDangerZones(hero * currentHero, long * dangerZones);
long aiValueOfObservatory(type_point origin, long playerId, long range);
int aiChooseDestination(hero * currentHero, long maxDistance, HeroDestination & bestPoint,
	long & bestRawValue, bool allowSpells, bool exploreMode);
void aiAttemptMove(hero * currentHero, HeroDestination & bestPoint, long & bestRawValue, bool exploreMode);
long aiGetShipCost(const hero * ourHero, type_point point);
void aiBuildShip(const hero * ourHero, long x, long y, long z);
bool canBuyTownBuilding(const town * currTown, int buildingId);

// Economy & event valuation (RetailPhilAI.cpp)
int aiResourceCost(const playerData * player, const int * resources);
int aiResourceCost(long playerId, const int * resources);
void tradePlayerResources(int playerId, const int * costs, int flag);
void aiSetHeroBonuses(hero * ourHero);
void aiExamineMap();
long aiValueOfEvent(const hero * currentHero, type_point point, long & moveCost);
long aiValueOfEvent(const hero * currentHero, type_point point);
double aiValueOfMorale(int currentMorale, int increase);
double aiValueOfLuck(int currentLuck, int increase);

// Dialog & visit decisions (RetailPhilAI.cpp)
TSecondarySkill aiChooseSecondarySkill(const hero * ourHero, TSecondarySkill first, TSecondarySkill second, unsigned char complexChoice);
TPrimarySkill aiChooseMagicSkill(const hero * currentHero);
unsigned char aiChooseResourceOrExperience(const hero * currentHero, EGameResource resource, int amount, int experience);
unsigned char aiBribeMonsters(const hero * currentHero, NewmapCell * cell, TCreatureType type, short amount, long goldCost);
void aiJoinDecision(hero * currentHero, TCreatureType creature, short amount);
void aiRecruitRefugees(hero * currentHero, TCreatureType type, short * number);
int aiVisitSirens(const hero * currentHero, armyGroup & army);
void aiFriendlyHeroMeeting(hero * currentHero, hero * secondHero);
void aiEnterTown(hero * currentHero, town * currentTown);
void aiEnterGarrison(hero * currentHero, garrison * ourGarrison);
void aiPurchaseCreatures(hero * currentHero, generator * currentGenerator);
void aiVisitBlackMarket(hero * currentHero, TBlackMarket * blackMarket);
void aiVisitHillFort(hero * currentHero);
void aiVisitUniversity(hero * currentHero, type_university * university);
void aiVisitWarFactory(hero * currentHero);
long getSkillValueForAI(const hero * ourHero, TSecondarySkill skill, unsigned char complexChoice);
unsigned char wantsSkillForAI(const hero * ourHero, TSecondarySkill skill, unsigned char complexChoice);

// Grail puzzle solver (RetailPhilAI.cpp — from puzzlewindow.cpp)
type_point aiAttemptPuzzleGuess(long player);

} // namespace RetailAI::shadow
