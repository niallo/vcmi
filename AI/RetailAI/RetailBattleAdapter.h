/*
 * RetailBattleAdapter.h, part of VCMI engine
 *
 * Shadow-State Adapter bridging VCMI's CBattleInfoCallback / CStack / BattleAction
 * to the ported retail HoMM3 combatManager / army / searchArray shadow state.
 */
#pragma once

#include "RetailContext.h"
#include "shadow/RetailCombatAI.h"

#include "lib/battle/BattleAction.h"
#include "lib/battle/CBattleInfoCallback.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class CStack;
class CGHeroInstance;
class CGTownInstance;

namespace RetailAI
{

struct CombatSession
{
	shadow::RetailContext ctx;
	shadow::game gameState;
	shadow::combatManager combat;
	shadow::searchArray search;
	shadow::town defendedTown;
	shadow::hero sideHeroes[2];
	shadow::armyGroup sideArmyGroups[2];

	BattleSide mySide = BattleSide::NONE;
	std::optional<uint32_t> heroCastBeforeUnit;
	int lastRound = -1;
	int tacticsActionsTaken = 0;
	std::function<long(const shadow::type_artifact &, long)> artifactValueHook;

	CombatSession();
	void bindContext();
};

class RetailBattleAdapter
{
public:
	/// Populates the shadow combatManager/game/heroes/town/armies/hexcells from VCMI state.
	static void snapshotFromVCMI(
		const CBattleInfoCallback & cb,
		const CStack * activeStack,
		BattleSide controllingSide,
		bool tacticsPhase,
		int tacticsDistance,
		CombatSession & session,
		std::function<long(const shadow::type_artifact &, long)> artifactValueHook = nullptr);

	/// Decides a hero spell action (if retail doSpellAI chooses to cast) without blocking.
	static std::optional<BattleAction> decideHeroSpell(
		const CBattleInfoCallback & cb,
		const CStack * activeStack,
		BattleSide side,
		CombatSession & session);

	/// Decides a tactics-phase placement action (or END_TACTIC_PHASE).
	static BattleAction decideTacticsAction(
		const CBattleInfoCallback & cb,
		BattleSide side,
		int tacticsDistance,
		CombatSession & session);

	/// Decides a unit action (melee/ranged/move/wait/defend/creature-spell/catapult/first-aid/retreat/surrender).
	static BattleAction decideUnitAction(
		const CBattleInfoCallback & cb,
		const CStack * activeStack,
		BattleSide side,
		bool allowRetreatSurrender,
		CombatSession & session);

	/// Translates shadow::combatManager's 4-field mailbox (m_nextAction*) into a legal VCMI BattleAction.
	static BattleAction translateMailboxToAction(
		const CBattleInfoCallback & cb,
		const CStack * activeStack,
		BattleSide side,
		bool tacticsPhase,
		const shadow::combatManager & cm);

	/// Maps a VCMI EWallPart to its retail wall section index and vice-versa.
	static BattleHex retailWallTargetHexToVCMIHex(const CBattleInfoCallback & cb, int retailTargetHex);
};

} // namespace RetailAI
