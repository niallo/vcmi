/*
 * RetailBattleAITest.cpp, part of VCMI engine
 *
 * Unit and integration tests for RetailBattleAI (Shadow-State Adapter).
 */
#include "StdInc.h"

#include "../server/battles/BattleTestFixture.h"

#include "AI/RetailAI/RetailBattleAI.h"
#include "lib/CStack.h"
#include "lib/GameLibrary.h"
#include "lib/battle/BattleAction.h"
#include "lib/battle/BattleInfo.h"
#include "lib/battle/BattleLayout.h"
#include "lib/battle/CPlayerBattleCallback.h"
#include "lib/callback/AIFactory.h"
#include "lib/callback/CBattleCallback.h"
#include "lib/callback/IGameEventsReceiver.h"
#include "lib/gameState/CGameState.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/modding/IdentifierStorage.h"
#include "lib/modding/ModScope.h"
#include "lib/spells/CSpell.h"
#include "server/CGameHandler.h"
#include "server/activities/ActivityProcessor.h"
#include "server/activities/BattleActivities.h"
#include "server/battles/BattleProcessor.h"

namespace test
{

/// Captures actions emitted by CBattleGameInterface (RetailBattleAI or BattleAI)
class TestBattleCallback : public CBattleCallback
{
public:
	using CBattleCallback::CBattleCallback;

	std::optional<BattleAction> lastAction;

	void battleMakeUnitAction(const BattleID &, const BattleAction & action) override
	{
		lastAction = action;
	}

	void battleMakeSpellAction(const BattleID &, const BattleAction & action) override
	{
		lastAction = action;
	}

	void battleMakeTacticAction(const BattleID &, const BattleAction & action) override
	{
		lastAction = action;
	}

	std::optional<BattleAction> makeSurrenderRetreatDecision(const BattleID &, const BattleStateInfoForRetreat &) override
	{
		return std::nullopt;
	}
};

class RetailBattleAITest : public BattleTestFixture
{
public:
	void SetUp() override
	{
		BattleTestFixture::SetUp();
		startGame();
		startBattle();
		gameHandler->activities->addActivity(std::make_shared<BattleActivity>(gameHandler.get(), battle()));
		battle()->stacks.clear();
	}

	std::pair<std::shared_ptr<RetailAI::RetailBattleAI>, std::shared_ptr<TestBattleCallback>>
	makeRetailAI(BattleSide side, bool enableSpells = true)
	{
		PlayerColor owner = battle()->sideToPlayer(side);
		auto cb = std::make_shared<TestBattleCallback>(owner, nullptr);
		cb->onBattleStarted(battle());
		auto ai = std::make_shared<RetailAI::RetailBattleAI>();
		AutocombatPreferences prefs;
		prefs.enableSpellsUsage = enableSpells;
		ai->initBattleInterface(gameHandler, cb, prefs);
		ai->battleStart(BattleID(0), nullptr, nullptr, int3(4, 4, 0),
			battle()->battleGetFightingHero(BattleSide::ATTACKER),
			battle()->battleGetFightingHero(BattleSide::DEFENDER),
			side, false);
		return {ai, cb};
	}

	BattleAction askRetailAction(const CStack * stack, bool allowSpell = true, bool allowRetreat = false)
	{
		BattleSide side = stack->isHypnotized()
			? (stack->unitSide() == BattleSide::ATTACKER ? BattleSide::DEFENDER : BattleSide::ATTACKER)
			: stack->unitSide();
		auto [ai, cb] = makeRetailAI(side, allowSpell);
		return ai->evaluateStackAction(BattleID(0), stack, allowSpell, allowRetreat);
	}

	void setupHeroForCasting(CGHeroInstance * hero, const std::vector<SpellID> & spells, int spellPower = 10, int mastery = 2)
	{
		if(!hero->hasSpellbook())
			giveArtifact(hero, ArtifactID::SPELLBOOK, ArtifactPosition::SPELLBOOK);
		for(const auto & sp : spells)
			hero->addSpellToSpellbook(sp);
		hero->setPrimarySkill(PrimarySkill::SPELL_POWER, spellPower, ChangeValueMode::ABSOLUTE);
		hero->setPrimarySkill(PrimarySkill::KNOWLEDGE, spellPower, ChangeValueMode::ABSOLUTE);
		hero->mana = 999;
		setMagicMastery(hero, mastery);
	}

	/// Drives a complete battle between two battle AI instances through VCMI's real CGameHandler,
	/// asserting every action is accepted (legal) and the battle terminates cleanly.
	int runFullBattle(
		const std::string & attackerAIName,
		const std::string & defenderAIName,
		int maxActions = 400,
		bool allowSpells = true)
	{
		auto attackerCb = std::make_shared<TestBattleCallback>(battle()->sideToPlayer(BattleSide::ATTACKER), nullptr);
		auto defenderCb = std::make_shared<TestBattleCallback>(battle()->sideToPlayer(BattleSide::DEFENDER), nullptr);
		attackerCb->onBattleStarted(battle());
		defenderCb->onBattleStarted(battle());

		auto attackerAI = AIFactory::createBattleAI(attackerAIName);
		auto defenderAI = AIFactory::createBattleAI(defenderAIName);
		EXPECT_NE(attackerAI, nullptr);
		EXPECT_NE(defenderAI, nullptr);

		AutocombatPreferences prefs;
		prefs.enableSpellsUsage = allowSpells;
		attackerAI->initBattleInterface(gameHandler, attackerCb, prefs);
		defenderAI->initBattleInterface(gameHandler, defenderCb, prefs);

		const CGHeroInstance * attHero = battle()->battleGetFightingHero(BattleSide::ATTACKER);
		const CGHeroInstance * defHero = battle()->battleGetFightingHero(BattleSide::DEFENDER);
		attackerAI->battleStart(BattleID(0), nullptr, nullptr, int3(4, 4, 0), attHero, defHero, BattleSide::ATTACKER, false);
		defenderAI->battleStart(BattleID(0), nullptr, nullptr, int3(4, 4, 0), attHero, defHero, BattleSide::DEFENDER, false);

		int actionsExecuted = 0;
		int lastRound = battle()->getRound();

		while(server.battleResults.empty() && actionsExecuted < maxActions)
		{
			if(gameState()->currentBattles.empty())
				break;

			if(battle()->getRound() != lastRound)
			{
				lastRound = battle()->getRound();
				attackerAI->battleNewRound(BattleID(0));
				defenderAI->battleNewRound(BattleID(0));
			}

			if(battle()->tacticDistance > 0)
			{
				BattleSide tSide = battle()->tacticsSide;
				auto & ai = (tSide == BattleSide::ATTACKER) ? attackerAI : defenderAI;
				auto & cb = (tSide == BattleSide::ATTACKER) ? attackerCb : defenderCb;
				cb->lastAction.reset();
				ai->yourTacticPhase(BattleID(0), battle()->tacticDistance);
				EXPECT_TRUE(cb->lastAction.has_value()) << "AI did not emit a tactics action";
				if(!cb->lastAction.has_value())
					break;
				bool ok = act(*cb->lastAction);
				EXPECT_TRUE(ok) << "Illegal tactics action type=" << static_cast<int>(cb->lastAction->actionType);
				if(!ok)
					break;
				actionsExecuted++;
				continue;
			}

			const CStack * active = battle()->getStack(battle()->activeStack);
			if(!active)
				break;

			PlayerColor controller = battle()->battleGetOwner(active);
			BattleSide ctrlSide = (controller == battle()->sideToPlayer(BattleSide::ATTACKER))
				? BattleSide::ATTACKER
				: BattleSide::DEFENDER;
			auto & ai = (ctrlSide == BattleSide::ATTACKER) ? attackerAI : defenderAI;
			auto & cb = (ctrlSide == BattleSide::ATTACKER) ? attackerCb : defenderCb;

			cb->lastAction.reset();
			ai->activeStack(BattleID(0), active);
			EXPECT_TRUE(cb->lastAction.has_value()) << "AI did not emit a battle action for stack " << active->creatureId().getNum();
			if(!cb->lastAction.has_value())
				break;

			BattleAction chosen = *cb->lastAction;
			bool ok = act(chosen);
			EXPECT_TRUE(ok)
				<< "Illegal BattleAction from " << (ctrlSide == BattleSide::ATTACKER ? attackerAIName : defenderAIName)
				<< " actionType=" << static_cast<int>(chosen.actionType)
				<< " creature=" << active->creatureId().getNum()
				<< " round=" << battle()->getRound();
			if(!ok)
				break;
			if(!battle() || battle()->battleIsFinished())
			{
				actionsExecuted++;
				break;
			}

			attackerAI->actionFinished(BattleID(0), chosen);
			defenderAI->actionFinished(BattleID(0), chosen);
			actionsExecuted++;
		}

		return actionsExecuted;
	}
};

TEST_F(RetailBattleAITest, FactoryRegistersRetailBattleAI)
{
	auto ai = AIFactory::createBattleAI("RetailBattleAI");
	EXPECT_NE(ai, nullptr);
}

TEST_F(RetailBattleAITest, MeleeTargetingAttacksReachableEnemy)
{
	auto * swordsman = addStack(BattleSide::ATTACKER, creatureByName("core:swordsman"), BattleHex(6, 5), 20);
	auto * marksman = addStack(BattleSide::DEFENDER, creatureByName("core:marksman"), BattleHex(9, 5), 25);
	addStack(BattleSide::DEFENDER, creatureByName("core:peasant"), BattleHex(9, 8), 5);
	beginCombat();

	BattleAction action = askRetailAction(swordsman, false, false);
	EXPECT_EQ(action.actionType, BattleActionID::MELEE_ATTACK);
	ASSERT_GE(action.target.size(), 2u);
	EXPECT_EQ(action.target[1].hexValue, marksman->getPosition());
	EXPECT_TRUE(act(action));
}

TEST_F(RetailBattleAITest, RangedTargetingAndBlockedShooter)
{
	auto * marksman = addStack(BattleSide::ATTACKER, creatureByName("core:marksman"), BattleHex(2, 5), 30);
	auto * griffin = addStack(BattleSide::DEFENDER, creatureByName("core:griffin"), BattleHex(14, 5), 10);
	beginCombat();

	// Unblocked shooter shoots the enemy
	BattleAction shootAction = askRetailAction(marksman, false, false);
	EXPECT_EQ(shootAction.actionType, BattleActionID::RANGED_ATTACK);
	ASSERT_FALSE(shootAction.target.empty());
	EXPECT_EQ(shootAction.target[0].hexValue, griffin->getPosition());
	EXPECT_TRUE(act(shootAction));

	// Now place an enemy adjacent to marksman so shooting is blocked
	auto * blocker = addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(3, 5), 15);
	endRound();

	BattleAction blockedAction = askRetailAction(marksman, false, false);
	EXPECT_NE(blockedAction.actionType, BattleActionID::RANGED_ATTACK);
	EXPECT_EQ(blockedAction.actionType, BattleActionID::MELEE_ATTACK);
	EXPECT_EQ(blockedAction.target[1].hexValue, blocker->getPosition());
	EXPECT_TRUE(act(blockedAction));
}

TEST_F(RetailBattleAITest, AoEShooterTargetsEnemyCluster)
{
	auto * lich = addStack(BattleSide::ATTACKER, creatureByName("core:powerLich"), BattleHex(2, 5), 15);
	addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(13, 5), 30);
	addStack(BattleSide::DEFENDER, creatureByName("core:archer"), BattleHex(14, 5), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:swordsman"), BattleHex(13, 6), 15);
	beginCombat();

	BattleAction action = askRetailAction(lich, false, false);
	EXPECT_EQ(action.actionType, BattleActionID::RANGED_ATTACK);
	EXPECT_TRUE(act(action));
}

TEST_F(RetailBattleAITest, TwoHexCreatureMeleeAttack)
{
	auto * cavalier = addStack(BattleSide::ATTACKER, creatureByName("core:cavalier"), BattleHex(4, 5), 10);
	auto * pikeman = addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(10, 5), 30);
	ASSERT_TRUE(cavalier->doubleWide());
	beginCombat();

	BattleAction action = askRetailAction(cavalier, false, false);
	EXPECT_EQ(action.actionType, BattleActionID::MELEE_ATTACK);
	ASSERT_GE(action.target.size(), 2u);
	EXPECT_EQ(action.target[1].hexValue, pikeman->getPosition());
	EXPECT_TRUE(act(action));
}

class RetailBattleAISiegeTest : public RetailBattleAITest
{
public:
	void SetUp() override
	{
		BattleTestFixture::SetUp();
		startGame();
		startSiege();
		gameHandler->activities->addActivity(std::make_shared<BattleActivity>(gameHandler.get(), battle()));
		battle()->stacks.clear();
	}
};

TEST_F(RetailBattleAISiegeTest, SiegeCatapultAndCyclopsTargetWalls)
{
	auto * catapult = addStack(BattleSide::ATTACKER, CreatureID::CATAPULT, BattleHex(1, 7), 1);
	auto * cyclops = addStack(BattleSide::ATTACKER, CreatureID(95), BattleHex(2, 5), 12);
	addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(2, 3), 25);
	addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(15, 5), 25);
	beginCombat();

	BattleAction catAction = askRetailAction(catapult, false, false);
	EXPECT_EQ(catAction.actionType, BattleActionID::CATAPULT);
	EXPECT_TRUE(act(catAction));

	BattleAction cycAction = askRetailAction(cyclops, false, false);
	EXPECT_EQ(cycAction.actionType, BattleActionID::RANGED_ATTACK);
	EXPECT_TRUE(act(cycAction));
}

TEST_F(RetailBattleAITest, FirstAidTentHealsWoundedAlly)
{
	auto * tent = addStack(BattleSide::ATTACKER, CreatureID::FIRST_AID_TENT, BattleHex(1, 9), 1);
	auto * dragon = addStack(BattleSide::ATTACKER, creatureByName("core:greenDragon"), BattleHex(5, 5), 5);
	addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(14, 5), 10);
	beginCombat();

	injure(dragon, 80);

	BattleAction action = askRetailAction(tent, false, false);
	EXPECT_EQ(action.actionType, BattleActionID::HEAL);
	EXPECT_TRUE(act(action));
}

TEST_F(RetailBattleAITest, TacticsPhasePlacesShooterAndEndsCleanly)
{
	addStack(BattleSide::ATTACKER, creatureByName("core:marksman"), BattleHex(2, 5), 20);
	addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(3, 4), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(14, 5), 20);

	battle()->tacticDistance = 5;
	battle()->tacticsSide = BattleSide::ATTACKER;

	auto [ai, cb] = makeRetailAI(BattleSide::ATTACKER, false);
	int steps = 0;
	while(battle()->tacticDistance > 0 && steps < 25)
	{
		cb->lastAction.reset();
		ai->yourTacticPhase(BattleID(0), battle()->tacticDistance);
		ASSERT_TRUE(cb->lastAction.has_value());
		ASSERT_TRUE(act(*cb->lastAction));
		steps++;
	}
	EXPECT_EQ(battle()->tacticDistance, 0);
}

TEST_F(RetailBattleAITest, HeroSpellDamageAndHeroCastBeforeUnitGuard)
{
	setupHeroForCasting(attackerSideHero, {SpellID::LIGHTNING_BOLT}, 12, 3);
	auto * pikeman = addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(2, 5), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:griffin"), BattleHex(13, 5), 25);
	beginCombat();
	battle()->activeStack = pikeman->unitId();

	auto [ai, cb] = makeRetailAI(BattleSide::ATTACKER, true);

	// 1st activeStack call for pikeman -> should cast Lightning Bolt
	cb->lastAction.reset();
	ai->activeStack(BattleID(0), pikeman);
	ASSERT_TRUE(cb->lastAction.has_value());
	EXPECT_EQ(cb->lastAction->actionType, BattleActionID::HERO_SPELL);
	EXPECT_EQ(cb->lastAction->spell, SpellID::LIGHTNING_BOLT);
	EXPECT_TRUE(act(*cb->lastAction));

	// 2nd activeStack call for the SAME pikeman -> heroCastBeforeUnit guard forces unit action
	battle()->activeStack = pikeman->unitId();
	cb->lastAction.reset();
	ai->activeStack(BattleID(0), pikeman);
	ASSERT_TRUE(cb->lastAction.has_value());
	EXPECT_NE(cb->lastAction->actionType, BattleActionID::HERO_SPELL);
	EXPECT_TRUE(act(*cb->lastAction));
}

TEST_F(RetailBattleAITest, HeroSpellMassBuffAndSummon)
{
	// Mass Haste against a strong opponent so retail does not skip buffs as unnecessary (m_winLikely == 0)
	setupHeroForCasting(attackerSideHero, {SpellID::HASTE}, 8, 3);
	auto * p1 = addStack(BattleSide::ATTACKER, creatureByName("core:swordsman"), BattleHex(2, 3), 25);
	addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(2, 7), 40);
	addStack(BattleSide::DEFENDER, creatureByName("core:crusader"), BattleHex(10, 5), 30);
	addStack(BattleSide::DEFENDER, creatureByName("core:marksman"), BattleHex(14, 5), 35);
	beginCombat();
	battle()->activeStack = p1->unitId();

	BattleAction hasteAction = askRetailAction(p1, true, false);
	EXPECT_EQ(hasteAction.actionType, BattleActionID::HERO_SPELL);
	EXPECT_EQ(hasteAction.spell, SpellID::HASTE);
	EXPECT_TRUE(act(hasteAction));
}

class RetailBattleAISummonTest : public RetailBattleAITest
{
public:
	void SetUp() override
	{
		BattleTestFixture::SetUp();
		startGame();
		// Put real hero army stacks (not BattleTestFixture::addStack which marks them SUMMONED_SLOT_PLACEHOLDER)
		attackerSideHero->setCreature(SlotID(0), creatureByName("core:swordsman"), 10);
		defenderSideHero->setCreature(SlotID(0), creatureByName("core:crusader"), 40);
		startBattle();
		gameHandler->activities->addActivity(std::make_shared<BattleActivity>(gameHandler.get(), battle()));
	}
};

TEST_F(RetailBattleAISummonTest, HeroSpellSummonElemental)
{
	setupHeroForCasting(attackerSideHero, {SpellID::SUMMON_AIR_ELEMENTAL}, 8, 3);
	beginCombat();

	const CStack * attStack = nullptr;
	for(const auto & st : battle()->stacks)
	{
		if(st->alive() && st->unitSide() == BattleSide::ATTACKER)
		{
			attStack = st.get();
			break;
		}
	}
	ASSERT_NE(attStack, nullptr);
	battle()->activeStack = attStack->unitId();

	BattleAction summonAction = askRetailAction(attStack, true, false);
	EXPECT_EQ(summonAction.actionType, BattleActionID::HERO_SPELL);
	EXPECT_EQ(summonAction.spell, SpellID::SUMMON_AIR_ELEMENTAL);
	EXPECT_TRUE(act(summonAction));
}

TEST_F(RetailBattleAITest, HeroSpellResurrectionOnCorpse)
{
	setupHeroForCasting(attackerSideHero, {SpellID::RESURRECTION}, 15, 3);
	auto * survivor = addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(2, 3), 20);
	auto * fallen = addStack(BattleSide::ATTACKER, creatureByName("core:cavalier"), BattleHex(4, 6), 10);
	addStack(BattleSide::DEFENDER, creatureByName("core:behemoth"), BattleHex(14, 5), 8);
	beginCombat();

	// Kill the cavaliers so a corpse lies on hex (4,6)
	injure(fallen, fallen->getAvailableHealth());
	ASSERT_FALSE(fallen->alive());
	battle()->activeStack = survivor->unitId();

	BattleAction resAction = askRetailAction(survivor, true, false);
	EXPECT_EQ(resAction.actionType, BattleActionID::HERO_SPELL);
	EXPECT_EQ(resAction.spell, SpellID::RESURRECTION);
	EXPECT_TRUE(act(resAction));
}

TEST_F(RetailBattleAITest, CreatureSpellArchangelResurrectionAndMasterGenie)
{
	auto * archangel = addStack(BattleSide::ATTACKER, creatureByName("core:archangel"), BattleHex(4, 3), 3);
	auto * fallen = addStack(BattleSide::ATTACKER, creatureByName("core:swordsman"), BattleHex(4, 7), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:blackDragon"), BattleHex(14, 5), 3);
	beginCombat();

	injure(fallen, fallen->getAvailableHealth());
	ASSERT_FALSE(fallen->alive());

	BattleAction resAction = askRetailAction(archangel, false, false);
	EXPECT_EQ(resAction.actionType, BattleActionID::UNIT_SPELL);
	EXPECT_TRUE(act(resAction));

	// Master Genie random spellcast
	auto * genie = addStack(BattleSide::ATTACKER, creatureByName("core:masterGenie"), BattleHex(2, 5), 10);
	BattleAction genieAction = askRetailAction(genie, false, false);
	EXPECT_TRUE(act(genieAction));
}

TEST_F(RetailBattleAITest, BerserkedUnitAttacksNearestNeighbor)
{
	auto * ogre = addStack(BattleSide::ATTACKER, creatureByName("core:ogre"), BattleHex(6, 5), 15);
	auto * ally = addStack(BattleSide::ATTACKER, creatureByName("core:goblin"), BattleHex(7, 5), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:pikeman"), BattleHex(14, 5), 10);
	beginCombat();

	// Apply Berserk to ogre
	setupHeroForCasting(defenderSideHero, {SpellID::BERSERK}, 5, 1);
	ASSERT_TRUE(castOn(defenderSideHero, SpellID::BERSERK, ogre));

	BattleAction action = askRetailAction(ogre, false, false);
	EXPECT_EQ(action.actionType, BattleActionID::MELEE_ATTACK);
	ASSERT_GE(action.target.size(), 2u);
	EXPECT_EQ(action.target[1].hexValue, ally->getPosition());
	EXPECT_TRUE(act(action));
}

TEST_F(RetailBattleAITest, RetreatWhenOverwhelmed)
{
	// Retail aiCheckRetreat only retreats experienced (>=2000 XP) or artifact-bearing heroes
	attackerSideHero->exp = 5000;
	auto * lonePikeman = addStack(BattleSide::ATTACKER, creatureByName("core:pikeman"), BattleHex(2, 5), 1);
	addStack(BattleSide::DEFENDER, creatureByName("core:archangel"), BattleHex(14, 5), 50);
	beginCombat();
	battle()->activeStack = lonePikeman->unitId();

	BattleAction action = askRetailAction(lonePikeman, false, true);
	EXPECT_TRUE(action.actionType == BattleActionID::RETREAT || action.actionType == BattleActionID::SURRENDER)
		<< "Expected RETREAT or SURRENDER, got " << static_cast<int>(action.actionType);
	EXPECT_TRUE(act(action));
}

TEST_F(RetailBattleAITest, ConcurrentMultiBattleIDIndependence)
{
	auto * stack0 = addStack(BattleSide::ATTACKER, creatureByName("core:swordsman"), BattleHex(6, 5), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:marksman"), BattleHex(9, 5), 15);
	beginCombat();

	// Create a second simultaneous BattleInfo with BattleID(1)
	int3 tile(5, 5, 0);
	BattleSideArray<const CArmedInstance *> armies{attackerSideHero, defenderSideHero};
	BattleSideArray<const CGHeroInstance *> heroes{attackerSideHero, defenderSideHero};
	BattleLayout layout = BattleLayout::createDefaultLayout(*gameState(), armies[BattleSide::ATTACKER], armies[BattleSide::DEFENDER]);
	BattleField battlefield(*LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "battlefield", "core:sand_shore"));

	BattleStart bs;
	bs.info = BattleInfo::setupBattle(gameState().get(), tile, ETerrainId::SAND, battlefield, armies, heroes, layout, nullptr);
	bs.battleID = BattleID(1);
	gameHandler->sendAndApply(bs);
	ASSERT_EQ(gameState()->currentBattles.size(), 2u);

	BattleInfo * battle1 = gameState()->currentBattles.back().get();
	battle1->tacticDistance = 0;

	// Single RetailBattleAI instance serving BOTH BattleID(0) and BattleID(1)
	auto cb = std::make_shared<TestBattleCallback>(battle()->sideToPlayer(BattleSide::ATTACKER), nullptr);
	cb->onBattleStarted(battle());
	cb->onBattleStarted(battle1);

	auto ai = std::make_shared<RetailAI::RetailBattleAI>();
	ai->initBattleInterface(gameHandler, cb);
	ai->battleStart(BattleID(0), nullptr, nullptr, int3(4, 4, 0), attackerSideHero, defenderSideHero, BattleSide::ATTACKER, false);
	ai->battleStart(BattleID(1), nullptr, nullptr, int3(5, 5, 0), attackerSideHero, defenderSideHero, BattleSide::ATTACKER, false);

	const CStack * stack1 = nullptr;
	for(const auto & s : battle1->stacks)
	{
		if(s->alive() && s->unitSide() == BattleSide::ATTACKER)
		{
			stack1 = s.get();
			break;
		}
	}
	ASSERT_NE(stack1, nullptr);

	BattleAction act0 = ai->evaluateStackAction(BattleID(0), stack0, false, false);
	BattleAction act1 = ai->evaluateStackAction(BattleID(1), stack1, false, false);

	EXPECT_EQ(act0.actionType, BattleActionID::MELEE_ATTACK);
	EXPECT_NE(act1.actionType, BattleActionID::END_TACTICS_PHASE);

	ai->battleEnd(BattleID(1), nullptr, QuestionID::NONE);
	// BattleID(0) session still works after BattleID(1) ended
	BattleAction act0Again = ai->evaluateStackAction(BattleID(0), stack0, false, false);
	EXPECT_EQ(act0Again.actionType, BattleActionID::MELEE_ATTACK);
}

TEST_F(RetailBattleAITest, FullBattleRetailVsBattleAI)
{
	setupHeroForCasting(attackerSideHero, {SpellID::MAGIC_ARROW, SpellID::HASTE, SpellID::BLESS}, 6, 2);
	setupHeroForCasting(defenderSideHero, {SpellID::LIGHTNING_BOLT, SpellID::SLOW, SpellID::STONE_SKIN}, 6, 2);

	addStack(BattleSide::ATTACKER, creatureByName("core:marksman"), BattleHex(1, 2), 20);
	addStack(BattleSide::ATTACKER, creatureByName("core:cavalier"), BattleHex(2, 5), 5);
	addStack(BattleSide::ATTACKER, creatureByName("core:royalGriffin"), BattleHex(2, 8), 10);
	addStack(BattleSide::ATTACKER, creatureByName("core:swordsman"), BattleHex(3, 4), 15);

	addStack(BattleSide::DEFENDER, creatureByName("core:woodElf"), BattleHex(15, 2), 18);
	addStack(BattleSide::DEFENDER, creatureByName("core:unicorn"), BattleHex(14, 5), 5);
	addStack(BattleSide::DEFENDER, creatureByName("core:pegasus"), BattleHex(14, 8), 10);
	addStack(BattleSide::DEFENDER, creatureByName("core:centaurCaptain"), BattleHex(13, 4), 25);
	beginCombat();

	int actions = runFullBattle("RetailBattleAI", "BattleAI", 400, true);
	EXPECT_GT(actions, 0);
	EXPECT_FALSE(server.battleResults.empty()) << "Battle did not terminate within 400 actions";
}

TEST_F(RetailBattleAITest, FullBattleRetailVsRetailField)
{
	// Field battle: RetailBattleAI vs RetailBattleAI
	setupHeroForCasting(attackerSideHero, {SpellID::FIREBALL, SpellID::SHIELD, SpellID::CURE}, 5, 2);
	setupHeroForCasting(defenderSideHero, {SpellID::ICE_BOLT, SpellID::BLOODLUST, SpellID::WEAKNESS}, 5, 2);

	addStack(BattleSide::ATTACKER, creatureByName("core:masterGremlin"), BattleHex(1, 3), 35);
	addStack(BattleSide::ATTACKER, creatureByName("core:obsidianGargoyle"), BattleHex(2, 6), 20);
	addStack(BattleSide::ATTACKER, creatureByName("core:archMage"), BattleHex(1, 8), 8);

	addStack(BattleSide::DEFENDER, creatureByName("core:evilEye"), BattleHex(15, 3), 18);
	addStack(BattleSide::DEFENDER, creatureByName("core:harpyHag"), BattleHex(14, 6), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:minotaur"), BattleHex(14, 8), 10);
	beginCombat();

	int actions = runFullBattle("RetailBattleAI", "RetailBattleAI", 400, true);
	EXPECT_GT(actions, 0);
	EXPECT_FALSE(server.battleResults.empty()) << "Field Retail vs Retail battle did not terminate";
}

TEST_F(RetailBattleAISiegeTest, FullBattleRetailVsRetailSiege)
{
	addStack(BattleSide::ATTACKER, CreatureID::CATAPULT, BattleHex(1, 7), 1);
	addStack(BattleSide::ATTACKER, creatureByName("core:marksman"), BattleHex(1, 2), 25);
	addStack(BattleSide::ATTACKER, creatureByName("core:angel"), BattleHex(2, 5), 4);
	addStack(BattleSide::ATTACKER, creatureByName("core:crusader"), BattleHex(2, 9), 12);

	addStack(BattleSide::DEFENDER, creatureByName("core:archer"), BattleHex(15, 2), 20);
	addStack(BattleSide::DEFENDER, creatureByName("core:swordsman"), BattleHex(14, 5), 15);
	addStack(BattleSide::DEFENDER, creatureByName("core:griffin"), BattleHex(14, 8), 10);
	beginCombat();

	int siegeActions = runFullBattle("RetailBattleAI", "RetailBattleAI", 400, true);
	EXPECT_GT(siegeActions, 0);
	EXPECT_FALSE(server.battleResults.empty()) << "Siege Retail vs Retail battle did not terminate";
}

} // namespace test
