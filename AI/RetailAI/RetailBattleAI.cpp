/*
 * RetailBattleAI.cpp, part of VCMI engine
 *
 * VCMI CBattleGameInterface implementation backed by the ported retail HoMM3
 * tactical combat AI (Shadow-State Adapter).
 */
#include "StdInc.h"
#include "RetailBattleAI.h"

#include "lib/CStack.h"
#include "lib/battle/CPlayerBattleCallback.h"
#include "lib/callback/CBattleCallback.h"

namespace RetailAI
{

RetailBattleAI::RetailBattleAI() = default;
RetailBattleAI::~RetailBattleAI() = default;

void RetailBattleAI::initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB)
{
	env = std::move(ENV);
	cb = std::move(CB);
	autocombatPreferences = AutocombatPreferences();
}

void RetailBattleAI::initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB, AutocombatPreferences prefs)
{
	env = std::move(ENV);
	cb = std::move(CB);
	autocombatPreferences = prefs;
}

void RetailBattleAI::setArtifactValueHook(std::function<long(const shadow::type_artifact &, long)> hook)
{
	artifactValueHook = std::move(hook);
}

CombatSession & RetailBattleAI::getOrCreateSession(const BattleID & battleID, BattleSide side)
{
	auto it = sessions.find(battleID);
	if(it == sessions.end())
	{
		auto sess = std::make_unique<CombatSession>();
		sess->mySide = side;
		// Deterministic per-battle seed derived from BattleID
		sess->ctx.rngState = 0x08156a03u ^ (static_cast<uint32_t>(battleID.getNum()) * 2654435761u);
		sess->artifactValueHook = artifactValueHook;
		auto [inserted, _] = sessions.emplace(battleID, std::move(sess));
		return *inserted->second;
	}
	if(side != BattleSide::NONE)
		it->second->mySide = side;
	if(artifactValueHook)
		it->second->artifactValueHook = artifactValueHook;
	return *it->second;
}

void RetailBattleAI::battleStart(const BattleID & battleID, const CCreatureSet *, const CCreatureSet *, int3, const CGHeroInstance *, const CGHeroInstance *, BattleSide side, bool)
{
	auto & sess = getOrCreateSession(battleID, side);
	sess.heroCastBeforeUnit.reset();
	sess.lastRound = -1;
	sess.tacticsActionsTaken = 0;
}

void RetailBattleAI::battleEnd(const BattleID & battleID, const BattleResult *, QuestionID)
{
	sessions.erase(battleID);
}

void RetailBattleAI::battleNewRound(const BattleID & battleID)
{
	auto it = sessions.find(battleID);
	if(it != sessions.end())
	{
		it->second->heroCastBeforeUnit.reset();
		it->second->lastRound++;
	}
}

void RetailBattleAI::actionFinished(const BattleID & battleID, const BattleAction & action)
{
	auto it = sessions.find(battleID);
	if(it != sessions.end() && action.isUnitAction())
		it->second->heroCastBeforeUnit.reset();
}

void RetailBattleAI::yourTacticPhase(const BattleID & battleID, int distance)
{
	auto battleCb = cb->getBattle(battleID);
	if(!battleCb)
		return;

	BattleSide side = battleCb->battleGetTacticsSide();
	auto & sess = getOrCreateSession(battleID, side);
	BattleAction action = RetailBattleAdapter::decideTacticsAction(*battleCb, side, distance, sess);
	cb->battleMakeTacticAction(battleID, action);
}

BattleAction RetailBattleAI::evaluateStackAction(const BattleID & battleID, const CStack * stack, bool allowSpell, bool allowRetreat)
{
	auto battleCb = cb->getBattle(battleID);
	if(!battleCb || !stack)
		return BattleAction::makeEndTacticsPhase(BattleSide::ATTACKER);

	BattleSide side = battleCb->battleGetMySide();
	if(side == BattleSide::ALL_KNOWING || side == BattleSide::NONE)
		side = stack->isHypnotized() ? battleCb->otherSide(stack->unitSide()) : stack->unitSide();

	auto & sess = getOrCreateSession(battleID, side);

	// 1. Consider casting a hero spell first (unless we already cast before this unit activation)
	bool alreadyCast = sess.heroCastBeforeUnit.has_value() && *sess.heroCastBeforeUnit == stack->unitId();
	if(allowSpell && !alreadyCast && autocombatPreferences.enableSpellsUsage && !stack->hasBonusOfType(BonusType::SIEGE_WEAPON) && !stack->isTurret())
	{
		auto spellAction = RetailBattleAdapter::decideHeroSpell(*battleCb, stack, side, sess);
		if(spellAction.has_value())
		{
			sess.heroCastBeforeUnit = stack->unitId();
			return *spellAction;
		}
	}

	sess.heroCastBeforeUnit.reset();
	return RetailBattleAdapter::decideUnitAction(*battleCb, stack, side, allowRetreat, sess);
}

void RetailBattleAI::activeStack(const BattleID & battleID, const CStack * stack)
{
	if(!stack || !cb)
		return;

	BattleAction action = evaluateStackAction(battleID, stack, true, true);
	if(action.actionType == BattleActionID::HERO_SPELL)
		cb->battleMakeSpellAction(battleID, action);
	else
		cb->battleMakeUnitAction(battleID, action);
}

} // namespace RetailAI
