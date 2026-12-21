/*
 * RetailAdventureAdapter.h, part of VCMI engine
 *
 * Shadow-State Adapter bridging VCMI's CCallback / CGameState / IGameActionCallback
 * to the ported retail HoMM3 adventure AI (philAI, type_AI_player, searchArray,
 * game, NewfullMap, hero, town, playerData).
 */
#pragma once

#include "RetailContext.h"
#include "shadow/RetailAdventureAI.h"

#include "lib/GameConstants.h"
#include "lib/int3.h"

#include <atomic>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

class CCallback;
class CGHeroInstance;
class CGTownInstance;
class CArmedInstance;
class CCreatureSet;
class CGObjectInstance;

namespace RetailAI
{

struct RetailAdventureSession
{
	shadow::RetailContext ctx;
	shadow::game gameState;
	shadow::searchArray search;
	shadow::type_AI_player aiPlayers[shadow::NUM_PLAYERS];
	shadow::philAI phil;
	std::unique_ptr<shadow::NewfullMap> worldMap;

	std::atomic<bool> cancelFlag{false};
	bool mapExamined = false;

	// Persistent retail AI state preserved across shadow syncs & save/load
	int persistedPersonality[shadow::NUM_PLAYERS] = { -1, -1, -1, -1, -1, -1, -1, -1 };
	shadow::type_point persistedPuzzleGuess[shadow::NUM_PLAYERS];
	std::unordered_map<int, shadow::type_point> persistedHeroTarget;     // vcmiHeroId -> m_pathTarget
	std::unordered_map<int, int> persistedHeroTargetDistance;            // vcmiHeroId -> m_targetDistance
	std::unordered_map<int, bool> persistedHeroSleeping;                 // vcmiHeroId -> m_isSleeping
	std::unordered_map<int, int> persistedTownThreat;                    // vcmiTownId -> m_threateningHeroes

	// Bidirectional shadow <-> VCMI ID tables (rebuilt on every syncFromVCMI)
	std::vector<ObjectInstanceID> shadowHeroToVcmi;
	std::unordered_map<int, int> vcmiToShadowHero;

	std::vector<ObjectInstanceID> shadowTownToVcmi;
	std::unordered_map<int, int> vcmiToShadowTown;

	std::vector<ObjectInstanceID> shadowMineToVcmi;
	std::unordered_map<int, int> vcmiToShadowMine;

	std::vector<ObjectInstanceID> shadowGarrisonToVcmi;
	std::unordered_map<int, int> vcmiToShadowGarrison;

	std::vector<ObjectInstanceID> shadowGeneratorToVcmi;
	std::unordered_map<int, int> vcmiToShadowGenerator;

	std::vector<ObjectInstanceID> shadowBlackMarketToVcmi;
	std::vector<ObjectInstanceID> shadowUniversityToVcmi;
	std::vector<ObjectInstanceID> shadowSeerHutToVcmi;

	ObjectInstanceID activeHeroVcmiId;

	RetailAdventureSession();
	void bindContext(shadow::IRetailAdventureActionSink * sink = nullptr);

	/// Capture current shadow persistent fields (hero targets/sleep, town threats, personality, puzzle guesses)
	/// into the persisted maps so they survive the next syncFromVCMI and saveLocalState.
	void capturePersistentState();

	ObjectInstanceID getVcmiHeroId(int shadowHeroId) const;
	int getShadowHeroId(ObjectInstanceID vcmiId) const;
	ObjectInstanceID getVcmiTownId(int shadowTownId) const;
	int getShadowTownId(ObjectInstanceID vcmiId) const;
	ObjectInstanceID getVcmiGarrisonId(int shadowGarrisonId) const;
	ObjectInstanceID getVcmiGeneratorId(int shadowGeneratorId) const;
};

class VCMIAdventureActionSink : public shadow::IRetailAdventureActionSink
{
public:
	VCMIAdventureActionSink(
		CCallback & cb,
		PlayerColor myPlayer,
		RetailAdventureSession & session,
		std::function<void()> waitTillFreeFn,
		std::function<void(ObjectInstanceID)> armSelectedObjectFn = nullptr,
		std::function<void(ObjectInstanceID, int3)> armTeleportTargetFn = nullptr,
		std::function<void(ObjectInstanceID)> setActiveHeroFn = nullptr);

	bool isCancelled() const override;
	bool isContactAllowed(int otherPlayerId) const override;
	void resyncFromVCMI() override;

	bool moveHero(int heroId, shadow::type_point dest, const std::vector<shadow::type_point> & retailPath, bool allowSpells) override;
	bool castAdventureSpell(int heroId, shadow::SpellID spell, shadow::type_point targetPos, int targetTownVcmiId = -1) override;
	bool digForGrail(int heroId) override;

	bool buyBuilding(int townId, int retailBuildingId) override;
	bool hireHero(int townId, int recruitSlot) override;
	bool swapGarrisonHero(int townId) override;
	bool recruitCreatures(int sourceVcmiObjId, int dstVcmiObjId, shadow::TCreatureType creature, int count, int level = -1) override;
	bool upgradeCreature(int armedVcmiObjId, int slot, shadow::TCreatureType upgradedType) override;
	bool buyWarMachineOrSpellbook(int heroId, shadow::TArtifact artifactId) override;
	bool tradeResources(int sellRes, int buyRes, int sellAmount) override;
	bool buildBoat(int shipyardVcmiObjId) override;

	bool syncHeroArmyArrangement(int heroId, const shadow::armyGroup & desiredArmy) override;
	bool syncArmySwap(int dstVcmiObjId, int srcVcmiObjId, const shadow::armyGroup & desiredDst, const shadow::armyGroup & desiredSrc) override;
	bool syncHeroArtifacts(int heroId, const shadow::hero & desiredHero) override;
	bool syncArtifactSwap(int srcHeroId, int dstHeroId, const shadow::hero & desiredSrc, const shadow::hero & desiredDst) override;

private:
	CCallback & cb;
	PlayerColor myPlayer;
	RetailAdventureSession & session;
	std::function<void()> waitTillFreeFn;
	std::function<void(ObjectInstanceID)> armSelectedObjectFn;
	std::function<void(ObjectInstanceID, int3)> armTeleportTargetFn;
	std::function<void(ObjectInstanceID)> setActiveHeroFn;

	void waitTillFree();
	bool reconcileSingleArmy(const CArmedInstance * vcmiArmy, const shadow::armyGroup & desired);
	bool reconcileTwoArmies(const CArmedInstance * dstArmy, const CArmedInstance * srcArmy,
		const shadow::armyGroup & desiredDst, const shadow::armyGroup & desiredSrc);
	bool reconcileHeroArtifacts(const CGHeroInstance * vcmiHero, const shadow::hero & desiredHero,
		const CGHeroInstance * partnerHero = nullptr);
};

class RetailAdventureAdapter
{
public:
	/// Populates the complete shadow adventure world from VCMI's CCallback / CGameState.
	static void syncFromVCMI(
		CCallback & cb,
		PlayerColor myPlayer,
		RetailAdventureSession & session,
		const CGHeroInstance * activeHero = nullptr);

	/// Populate a single shadow hero from a live VCMI CGHeroInstance.
	static void populateShadowHero(
		const CCallback & cb,
		const CGHeroInstance * h,
		int shadowHeroId,
		shadow::hero & out);

	/// Populate a shadow armyGroup from a VCMI CCreatureSet.
	static void populateShadowArmy(const CCreatureSet & src, shadow::armyGroup & out);

	/// Map VCMI Obj::Type to retail TAdventureObjectType (with safe fallback for modded objects).
	static int mapVcmiObjToRetailType(MapObjectID id, MapObjectSubID subId);

	/// Map VCMI TerrainId to retail TTerrainType.
	static int mapVcmiTerrainToRetail(TerrainId terrainId);

	/// Load / save retail persistent AI state in PlayerState::playerLocalSettings["retailAI"].
	static void loadLocalState(CCallback & cb, PlayerColor myPlayer, RetailAdventureSession & session);
	static void saveLocalState(CCallback & cb, PlayerColor myPlayer, const RetailAdventureSession & session);
};

} // namespace RetailAI
