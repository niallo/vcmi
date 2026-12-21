/*
 * RetailBattleAI.h, part of VCMI engine
 *
 * VCMI CBattleGameInterface implementation backed by the ported retail HoMM3
 * tactical combat AI (Shadow-State Adapter). Supports concurrent BattleIDs.
 */
#pragma once

#include "RetailBattleAdapter.h"
#include "lib/callback/CBattleGameInterface.h"

#include <map>
#include <memory>

namespace RetailAI
{

class DLL_EXPORT RetailBattleAI : public CBattleGameInterface
{
public:
	RetailBattleAI();
	~RetailBattleAI() override;

	void initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB) override;
	void initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB, AutocombatPreferences autocombatPreferences) override;

	void battleStart(const BattleID & battleID, const CCreatureSet * army1, const CCreatureSet * army2, int3 tile, const CGHeroInstance * hero1, const CGHeroInstance * hero2, BattleSide side, bool replayAllowed) override;
	void battleEnd(const BattleID & battleID, const BattleResult * br, QuestionID queryID) override;
	void battleNewRound(const BattleID & battleID) override;
	void actionFinished(const BattleID & battleID, const BattleAction & action) override;

	void activeStack(const BattleID & battleID, const CStack * stack) override;
	void yourTacticPhase(const BattleID & battleID, int distance) override;

	/// Direct decision helper useful for tests and embedded evaluation
	BattleAction evaluateStackAction(const BattleID & battleID, const CStack * stack, bool allowSpell = true, bool allowRetreat = true);

	/// Optional hook supplied by RetailAdventureAI for retail artifact valuation during surrender/retreat
	void setArtifactValueHook(std::function<long(const shadow::type_artifact &, long)> hook);

private:
	CombatSession & getOrCreateSession(const BattleID & battleID, BattleSide side);

	std::shared_ptr<Environment> env;
	std::shared_ptr<CBattleCallback> cb;
	AutocombatPreferences autocombatPreferences;
	std::map<BattleID, std::unique_ptr<CombatSession>> sessions;
	std::function<long(const shadow::type_artifact &, long)> artifactValueHook;
};

} // namespace RetailAI
