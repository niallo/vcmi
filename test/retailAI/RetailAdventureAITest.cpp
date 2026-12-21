/*
 * RetailAdventureAITest.cpp, part of VCMI engine
 *
 * Unit and multi-week headless integration tests for RetailAdventureAI
 * (Milestone 2: Shadow-State Adapter adventure AI + RetailBattleAI pairing).
 */
#include "StdInc.h"

#include <gtest/gtest.h>

#include "AI/RetailAI/RetailAdventureAI.h"
#include "AI/RetailAI/RetailAdventureAdapter.h"
#include "AI/RetailAI/RetailBattleAI.h"
#include "AI/RetailAI/shadow/RetailAdventureAI.h"

#include "mock/GameHandlerTestClient.h"
#include "mock/TinyH3MBuilder.h"
#include "mock/TinyMapGameTest.h"

#include "server/CGameHandler.h"
#include "server/IGameServer.h"
#include "server/processors/TurnOrderProcessor.h"

#include "lib/AsyncRunner.h"
#include "lib/CPlayerState.h"
#include "lib/CStack.h"
#include "lib/UnlockGuard.h"
#include "lib/battle/BattleInfo.h"
#include "lib/callback/AIFactory.h"
#include "lib/callback/CCallback.h"
#include "lib/callback/IClient.h"
#include "lib/constants/EntityIdentifiers.h"
#include "lib/gameState/CGameState.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/mapObjects/MiscObjects.h"
#include "lib/mapping/CMap.h"
#include "lib/networkPacks/NetPackVisitor.h"
#include "lib/networkPacks/PacksForClient.h"
#include "lib/networkPacks/PacksForClientBattle.h"
#include "lib/networkPacks/PacksForServer.h"
#include "lib/networkPacks/SaveLocalState.h"
#include "lib/serializer/CMemorySerializer.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

using namespace RetailAI;
using namespace RetailAI::shadow;

namespace
{

const PlayerColor RED(0);
const PlayerColor BLUE(1);

class RecordingAnswerClient : public IClient
{
public:
	std::mutex mx;
	std::vector<QuestionAnswer> answers;
	std::shared_ptr<CGameState> gs;

	explicit RecordingAnswerClient(std::shared_ptr<CGameState> gs = nullptr)
		: gs(std::move(gs))
	{
	}

	std::optional<BattleAction> makeSurrenderRetreatDecision(PlayerColor, const BattleID &, const BattleStateInfoForRetreat &) override
	{
		return std::nullopt;
	}

	int sendRequest(const CPackForServer & request, PlayerColor, bool) override
	{
		std::lock_guard<std::mutex> lk(mx);
		if(const auto * ans = dynamic_cast<const QuestionAnswer *>(&request))
			answers.push_back(*ans);
		if(const auto * local = dynamic_cast<const SaveLocalState *>(&request); local && gs)
			*gs->getPlayerState(local->player)->playerLocalSettings = local->data;
		return static_cast<int>(answers.size()) + 1;
	}
};

// ============================================================================
// Multi-Player In-Process Headless VCMI Game Harness (CGameHandler + RetailAI)
// ============================================================================

class HeadlessRetailGameHarness : public IGameServer, public IClient
{
public:
	struct Stats
	{
		std::atomic<int> startsTurnSeen{0};
		std::atomic<int> turnsCompleted{0};
		std::atomic<int> moveRequests{0};
		std::atomic<int> buildRequests{0};
		std::atomic<int> recruitRequests{0};
		std::atomic<int> artifactSwaps{0};
		std::atomic<int> spellCasts{0};
		std::atomic<int> battlesStarted{0};
		std::atomic<int> battlesFinished{0};
		std::atomic<int> battleActions{0};
		std::atomic<int> dialogAnswers{0};
		std::atomic<int> localStateSaves{0};
	};

	Stats stats;

	HeadlessRetailGameHarness(std::shared_ptr<CGameState> gs, std::vector<PlayerColor> players)
		: gameState(std::move(gs))
		, activePlayers(std::move(players))
		, gameHandler(*this, gameState)
	{
		// Create RetailAdventureAI for each active player + RetailBattleAI for neutrals
		for(PlayerColor p : activePlayers)
		{
			auto cb = std::make_shared<CCallback>(gameState, p, this);
			auto ai = std::make_shared<RetailAdventureAI>();
			ai->initGameInterface(nullptr, cb);
			ais[p] = ai;
			callbacks[p] = cb;
		}
		neutralBattleCb = std::make_shared<CCallback>(gameState, PlayerColor::NEUTRAL, this);
		neutralBattleCb->waitTillRealize = false;
		neutralBattleAI = std::make_shared<RetailBattleAI>();
		neutralBattleAI->initBattleInterface(nullptr, neutralBattleCb);
	}

	~HeadlessRetailGameHarness() override
	{
		stop();
	}

	void start(int targetDay)
	{
		stopDay = targetDay;
		running.store(true);
		serverThread = std::thread([this]() { serverLoop(); });

		// Kick off game start on the server thread
		enqueueServerTask([this]()
		{
			std::unique_lock gsLock(CGameState::mutex);
			for(const auto & [playerColor, _] : gameState->players)
				gameHandler.turnOrder->addPlayer(playerColor);
			gameHandler.start(false);
		});
	}

	bool waitForDayOrTimeout(int targetDay, std::chrono::seconds timeout)
	{
		std::unique_lock<std::mutex> lk(progressMx);
		return progressCv.wait_for(lk, timeout, [&]()
		{
			return currentDay.load() >= targetDay || gameEnded.load();
		});
	}

	void stop()
	{
		if(!running.exchange(false))
			return;

		// Cancel all AIs and wake any blocked waitTillRealize calls BEFORE joining threads
		for(auto & [p, ai] : ais)
		{
			ai->session.cancelFlag.store(true);
			ai->status.notifyAll();
		}

		{
			std::lock_guard<std::mutex> lk(realizeMx);
			realizeCv.notify_all();
		}

		for(auto & [p, ai] : ais)
			ai->finish();

		{
			std::lock_guard<std::mutex> lk(queueMx);
			queueCv.notify_all();
		}

		if(serverThread.joinable())
			serverThread.join();
	}

	std::shared_ptr<RetailAdventureAI> getAI(PlayerColor p) const
	{
		auto it = ais.find(p);
		return it != ais.end() ? it->second : nullptr;
	}

	// ---- IGameServer ----
	void setState(EServerState value) override { serverState = value; }
	EServerState getState() const override { return serverState; }
	bool isPlayerHost(const PlayerColor & color) const override { return !activePlayers.empty() && color == activePlayers.front(); }
	bool hasPlayerAt(PlayerColor player, GameConnectionID connectionID) const override
	{
		return connectionID == GameConnectionID::FIRST_CONNECTION
			&& (player == PlayerColor::NEUTRAL || vstd::contains(activePlayers, player));
	}
	bool hasBothPlayersAtSameConnection(PlayerColor, PlayerColor) const override { return true; }
	bool canSaveGame() const override { return false; }
	void sendPack(CPackForClient & pack, GameConnectionID) override
	{
		dispatchPackToAIs(pack);
	}

	void applyPack(CPackForClient & pack) override
	{
		gameState->apply(pack);
		dispatchPackToAIs(pack);
	}

	// ---- IClient ----
	std::optional<BattleAction> makeSurrenderRetreatDecision(PlayerColor player, const BattleID & battleID, const BattleStateInfoForRetreat & state) override
	{
		if(auto it = ais.find(player); it != ais.end())
			return it->second->makeSurrenderRetreatDecision(battleID, state);
		return std::nullopt;
	}

	int sendRequest(const CPackForServer & request, PlayerColor player, bool waitTillRealize) override
	{
		int reqId = ++nextReqId;
		request.player = player;
		request.requestID = reqId;

		// Record telemetry
		if(dynamic_cast<const MoveHero *>(&request))
			stats.moveRequests++;
		else if(dynamic_cast<const BuildStructure *>(&request))
			stats.buildRequests++;
		else if(dynamic_cast<const RecruitCreatures *>(&request))
			stats.recruitRequests++;
		else if(dynamic_cast<const ExchangeArtifacts *>(&request) || dynamic_cast<const AssembleArtifacts *>(&request))
			stats.artifactSwaps++;
		else if(dynamic_cast<const CastAdvSpell *>(&request))
			stats.spellCasts++;
		else if(dynamic_cast<const MakeAction *>(&request))
			stats.battleActions++;
		else if(dynamic_cast<const QuestionAnswer *>(&request))
			stats.dialogAnswers++;
		else if(dynamic_cast<const SaveLocalState *>(&request))
			stats.localStateSaves++;

		if(auto it = ais.find(player); it != ais.end())
			it->second->requestSent(&request, reqId);

		std::shared_ptr<CPackForServer> copy = CMemorySerializer::deepCopy(request);
		enqueueServerTask([this, reqId, pack = std::move(copy)]()
		{
			std::unique_lock gsLock(CGameState::mutex);
			if(const auto * ma = dynamic_cast<const MakeAction *>(pack.get()))
				pendingBattleAction.erase(ma->battleID);
			gameHandler.handleReceivedPack(GameConnectionID::FIRST_CONNECTION, *pack);
			{
				std::lock_guard<std::mutex> rlk(realizeMx);
				realizedRequests.insert(reqId);
			}
			realizeCv.notify_all();
		});

		if(waitTillRealize)
		{
			auto unlock = vstd::makeUnlockSharedGuard(CGameState::mutex);
			std::unique_lock<std::mutex> rlk(realizeMx);
			realizeCv.wait(rlk, [&]() { return realizedRequests.count(reqId) > 0 || !running.load(); });
		}
		return reqId;
	}

private:
	struct PackDispatcher : public ICPackVisitor
	{
		HeadlessRetailGameHarness & h;
		explicit PackDispatcher(HeadlessRetailGameHarness & harness) : h(harness) {}

		void visitPlayerStartsTurn(PlayerStartsTurn & pack) override
		{
			int day = h.gameState->getCalendar().getCurrentDay();
			h.currentDay.store(day);
			h.stats.startsTurnSeen++;
			{
				std::lock_guard<std::mutex> lk(h.progressMx);
				h.progressCv.notify_all();
			}
			if(day >= h.stopDay)
				return;
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->yourTurn(pack.questionID);
		}

		void visitPlayerEndsTurn(PlayerEndsTurn & pack) override
		{
			h.stats.turnsCompleted++;
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->playerEndsTurn(pack.player);
		}

		void visitPackageApplied(PackageApplied & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->requestRealized(&pack);
		}

		void visitPlayerBlocked(PlayerBlocked & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->playerBlocked(pack.reason, pack.startOrEnd == PlayerBlocked::BLOCKADE_STARTED);
		}

		void visitHeroVisit(HeroVisit & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
			{
				const auto * hero = h.gameState->getHero(pack.heroId);
				const auto * obj = h.gameState->getObjInstance(pack.objId);
				it->second->heroVisit(hero, obj, pack.starting);
			}
		}

		void visitHeroLevelUp(HeroLevelUp & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
			{
				const auto * hero = h.gameState->getHero(pack.heroId);
				it->second->heroGotLevel(hero, pack.primskill, pack.skills, pack.moreLevelsFollow, pack.questionID);
			}
		}

		void visitBlockingDialog(BlockingDialog & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
			{
				it->second->showBlockingDialog(
					"", pack.components, pack.questionID, pack.soundID,
					pack.selection(), pack.cancel(), pack.safeToAutoaccept());
			}
		}

		void visitGarrisonDialog(GarrisonDialog & pack) override
		{
			const auto * up = dynamic_cast<const CArmedInstance *>(h.gameState->getObjInstance(pack.objid));
			const auto * down = h.gameState->getHero(pack.hid);
			if(down)
			{
				if(auto it = h.ais.find(down->tempOwner); it != h.ais.end())
					it->second->showGarrisonDialog(up, down, pack.questionID, MetaString());
			}
		}

		void visitExchangeDialog(ExchangeDialog & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->heroExchangeStarted(pack.hero1, pack.hero2, pack.questionID);
		}

		void visitOpenWindow(OpenWindow & pack) override
		{
			const auto * hero = h.gameState->getHero(pack.visitor);
			const auto * obj = h.gameState->getObjInstance(pack.object);
			PlayerColor owner = hero ? hero->tempOwner : (obj ? obj->tempOwner : PlayerColor::NEUTRAL);
			auto it = h.ais.find(owner);
			if(it == h.ais.end())
				return;

			if(pack.window == EOpenWindowMode::RECRUITMENT_FIRST || pack.window == EOpenWindowMode::RECRUITMENT_ALL)
			{
				const auto * dw = dynamic_cast<const CGDwelling *>(obj);
				const auto * dst = dynamic_cast<const CArmedInstance *>(h.gameState->getObjInstance(pack.visitor));
				it->second->showRecruitmentDialog(dw, dst, 0, pack.questionID);
			}
			else if(pack.window == EOpenWindowMode::UNIVERSITY_WINDOW)
			{
				it->second->showUniversityWindow(dynamic_cast<const IMarket *>(obj), hero, pack.questionID);
			}
			else if(pack.window == EOpenWindowMode::MARKET_WINDOW)
			{
				it->second->showMarketWindow(dynamic_cast<const IMarket *>(obj), hero, pack.questionID);
			}
			else if(pack.window == EOpenWindowMode::TAVERN_WINDOW)
			{
				it->second->showTavernWindow(obj, hero, pack.questionID);
			}
			else if(pack.window == EOpenWindowMode::HILL_FORT_WINDOW)
			{
				it->second->showHillFortWindow(obj, hero);
			}
		}

		void visitTeleportDialog(TeleportDialog & pack) override
		{
			const auto * hero = h.gameState->getHero(pack.hero);
			if(hero)
			{
				if(auto it = h.ais.find(hero->tempOwner); it != h.ais.end())
					it->second->showTeleportDialog(hero, pack.channel, pack.exits, pack.impassable, pack.questionID);
			}
		}

		void visitMapObjectSelectDialog(MapObjectSelectDialog & pack) override
		{
			if(auto it = h.ais.find(pack.player); it != h.ais.end())
				it->second->showMapObjectSelectDialog(pack.questionID, pack.icon, pack.title, pack.description, pack.objects);
		}

		void visitBattleStart(BattleStart & pack) override
		{
			h.stats.battlesStarted++;
			const BattleInfo * bi = h.gameState->getBattle(pack.battleID);
			if(!bi)
				return;
			for(BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
			{
				PlayerColor col = bi->getSide(side).color;
				if(auto it = h.ais.find(col); it != h.ais.end())
				{
					h.callbacks[col]->onBattleStarted(bi);
					it->second->battleStart(
						pack.battleID,
						bi->getSide(BattleSide::ATTACKER).getArmy(),
						bi->getSide(BattleSide::DEFENDER).getArmy(),
						bi->tile,
						bi->getSide(BattleSide::ATTACKER).getHero(),
						bi->getSide(BattleSide::DEFENDER).getHero(),
						side, false);
				}
				else if(col == PlayerColor::NEUTRAL)
				{
					h.neutralBattles.insert(pack.battleID);
					h.neutralBattleCb->onBattleStarted(bi);
					h.neutralBattleAI->battleStart(
						pack.battleID,
						bi->getSide(BattleSide::ATTACKER).getArmy(),
						bi->getSide(BattleSide::DEFENDER).getArmy(),
						bi->tile,
						bi->getSide(BattleSide::ATTACKER).getHero(),
						bi->getSide(BattleSide::DEFENDER).getHero(),
						side, false);
				}
			}

			// Mirror CClient::battleStarted: trigger tactics phase if either side has tactics
			if(bi->tacticDistance > 0 && h.pendingBattleAction.insert(pack.battleID).second)
			{
				PlayerColor tcol = bi->getSide(bi->tacticsSide).color;
				if(auto it = h.ais.find(tcol); it != h.ais.end())
					it->second->yourTacticPhase(pack.battleID, bi->tacticDistance);
				else if(tcol == PlayerColor::NEUTRAL)
					h.neutralBattleAI->yourTacticPhase(pack.battleID, bi->tacticDistance);
			}
		}

		void visitEndAction(EndAction & pack) override
		{
			const BattleInfo * bi = h.gameState->getBattle(pack.battleID);
			if(!bi)
				return;
			if(bi->tacticDistance > 0 && h.pendingBattleAction.insert(pack.battleID).second)
			{
				PlayerColor tcol = bi->getSide(bi->tacticsSide).color;
				if(auto it = h.ais.find(tcol); it != h.ais.end())
					it->second->yourTacticPhase(pack.battleID, bi->tacticDistance);
				else if(tcol == PlayerColor::NEUTRAL)
					h.neutralBattleAI->yourTacticPhase(pack.battleID, bi->tacticDistance);
			}
		}

		void visitBattleNextRound(BattleNextRound & pack) override
		{
			const BattleInfo * bi = h.gameState->getBattle(pack.battleID);
			if(!bi)
				return;
			for(BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
			{
				PlayerColor col = bi->getSide(side).color;
				if(auto it = h.ais.find(col); it != h.ais.end())
					it->second->battleNewRound(pack.battleID);
				else if(col == PlayerColor::NEUTRAL)
					h.neutralBattleAI->battleNewRound(pack.battleID);
			}
		}

		void visitBattleSetActiveStack(BattleSetActiveStack & pack) override
		{
			const BattleInfo * bi = h.gameState->getBattle(pack.battleID);
			if(!bi)
				return;
			const CStack * st = bi->battleGetStackByID(pack.stack, false);
			if(!st)
				return;
			if(!h.pendingBattleAction.insert(pack.battleID).second)
				return;
			PlayerColor col = bi->getSide(st->unitSide()).color;
			if(bi->tacticDistance > 0)
			{
				BattleSide ts = bi->tacticsSide;
				PlayerColor tcol = bi->getSide(ts).color;
				if(auto it = h.ais.find(tcol); it != h.ais.end())
					it->second->yourTacticPhase(pack.battleID, bi->tacticDistance);
				else if(tcol == PlayerColor::NEUTRAL)
					h.neutralBattleAI->yourTacticPhase(pack.battleID, bi->tacticDistance);
				return;
			}
			if(auto it = h.ais.find(col); it != h.ais.end())
				it->second->activeStack(pack.battleID, st);
			else if(col == PlayerColor::NEUTRAL)
				h.neutralBattleAI->activeStack(pack.battleID, st);
		}

		void visitBattleResult(BattleResult & pack) override
		{
			h.stats.battlesFinished++;
			const BattleInfo * bi = h.gameState->getBattle(pack.battleID);
			if(!bi)
				return;
			for(BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
			{
				PlayerColor col = bi->getSide(side).color;
				if(auto it = h.ais.find(col); it != h.ais.end())
					it->second->battleEnd(pack.battleID, &pack, QuestionID::NONE);
				else if(col == PlayerColor::NEUTRAL)
					h.neutralBattleAI->battleEnd(pack.battleID, &pack, QuestionID::NONE);
			}
		}

		void visitBattleResultsApplied(BattleResultsApplied & pack) override
		{
			for(auto & [p, ai] : h.ais)
				if(ai->status.getBattle() == RetailBattleState::ENDING_BATTLE)
					ai->battleResultsApplied();
		}

		void visitBattleEnded(BattleEnded & pack) override
		{
			h.pendingBattleAction.erase(pack.battleID);
			for(auto & [p, ai] : h.ais)
			{
				if(ai->status.getBattle() == RetailBattleState::ENDING_BATTLE)
				{
					ai->battleEnded();
					h.callbacks[p]->onBattleEnded(pack.battleID);
				}
			}
			if(h.neutralBattleCb && h.neutralBattles.erase(pack.battleID) > 0)
				h.neutralBattleCb->onBattleEnded(pack.battleID);
		}
	};

	void dispatchPackToAIs(CPackForClient & pack)
	{
		PackDispatcher dispatcher(*this);
		pack.visit(dispatcher);
	}

	void enqueueServerTask(std::function<void()> fn)
	{
		{
			std::lock_guard<std::mutex> lk(queueMx);
			taskQueue.push_back(std::move(fn));
		}
		queueCv.notify_one();
	}

	void serverLoop()
	{
		while(running.load())
		{
			std::function<void()> task;
			{
				std::unique_lock<std::mutex> lk(queueMx);
				queueCv.wait_for(lk, std::chrono::milliseconds(10), [&]() { return !taskQueue.empty() || !running.load(); });
				if(!running.load())
					break;
				if(taskQueue.empty())
					continue;
				task = std::move(taskQueue.front());
				taskQueue.pop_front();
			}
			task();
		}
	}

	std::shared_ptr<CGameState> gameState;
	std::vector<PlayerColor> activePlayers;
	EServerState serverState = EServerState::GAMEPLAY;
	CGameHandler gameHandler;

	std::map<PlayerColor, std::shared_ptr<RetailAdventureAI>> ais;
	std::map<PlayerColor, std::shared_ptr<CCallback>> callbacks;
	std::shared_ptr<CBattleCallback> neutralBattleCb;
	std::shared_ptr<RetailBattleAI> neutralBattleAI;
	std::set<BattleID> neutralBattles;
	std::set<BattleID> pendingBattleAction;

	std::atomic<bool> running{false};
	std::atomic<int> nextReqId{0};
	std::atomic<int> currentDay{0};
	std::atomic<bool> gameEnded{false};
	int stopDay = 15;

	std::mutex queueMx;
	std::condition_variable queueCv;
	std::deque<std::function<void()>> taskQueue;
	std::thread serverThread;

	std::mutex realizeMx;
	std::condition_variable realizeCv;
	std::set<int> realizedRequests;

	std::mutex progressMx;
	std::condition_variable progressCv;
};

class RetailAdventureAITest : public TinyMapGameTest
{
};

} // namespace

// ============================================================================
// Unit Tests
// ============================================================================

TEST_F(RetailAdventureAITest, FactoryRegistersRetailAdventureAI)
{
	EXPECT_TRUE(AIFactory::isAvailableAdventureAI("RetailAdventureAI"));
	auto ai = AIFactory::createAdventureAI("RetailAdventureAI");
	ASSERT_NE(ai, nullptr);
	auto retail = std::dynamic_pointer_cast<RetailAdventureAI>(ai);
	ASSERT_NE(retail, nullptr);
	EXPECT_EQ(retail->getBattleAIName(), "RetailBattleAI");
}

TEST_F(RetailAdventureAITest, ShadowSyncPopulatesWorldTownsHeroesObjects)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.playerActive(RED)
		.town({6, 6, 0}, FactionID::CASTLE, RED)
		.hero({8, 8, 0}, HeroTypeID(0), RED)
		.heroPrimary(4, 3, 2, 2)
		.heroGarrison({{CreatureID(0), 25}, {CreatureID(2), 10}})
		.heroSecondarySkills({{SecondarySkill::LOGISTICS, 2}, {SecondarySkill::WISDOM, 1}})
		.heroSpells({::SpellID::HASTE, ::SpellID(9)})
		.heroEquipped({{ArtifactPosition::RIGHT_HAND, ArtifactID(7)}})
		.heroBackpack({ArtifactID(10)})
		.monster({12, 8, 0}, CreatureID(0), 15, 3)
		.resource({10, 8, 0}, GameResID(EGameResID::GOLD), 1000)
		.artifact({10, 10, 0}, ArtifactID(12))
		.garrison({14, 8, 0}, RED, {{CreatureID(0), 10}}, true)
		.oneWayPortalEntrance({16, 8, 0}, 0)
		.oneWayPortalExit({20, 8, 0}, 0)
		.seerHut({10, 12, 0}, TinyH3M::TinyH3MBuilder::missionLevel(5), TinyH3M::TinyH3MBuilder::rewardExperience(5000))
		.playerActive(BLUE)
		.town({28, 28, 0}, FactionID::RAMPART, BLUE);

	startWithMap(std::move(builder));
	auto cb = makeCallback(RED);

	RetailAdventureSession session;
	session.bindContext(nullptr);
	ScopedRetailContext scope(session.ctx);

	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session);

	EXPECT_EQ(session.worldMap->m_size, 36);
	EXPECT_EQ(session.worldMap->m_levels, 1);
	EXPECT_EQ(session.gameState.m_towns.size(), 2u);
	EXPECT_EQ(session.gameState.m_players[0].m_numTowns, 1);
	EXPECT_EQ(session.gameState.m_players[0].m_numHeroes, 1);
	EXPECT_EQ(session.gameState.m_garrisons.size(), 1u);
	EXPECT_EQ(session.gameState.m_seerHuts.size(), 1u);
	EXPECT_EQ(session.gameState.m_teleports.size(), 2u);

	const shadow::hero * h = session.gameState.getHero(session.gameState.m_players[0].m_heroes[0]);
	ASSERT_NE(h, nullptr);
	// Base Attack 4 + Centaur's Axe (+2) = 6
	EXPECT_EQ(h->getPrimarySkill(ePriSkillAttack), 6);
	EXPECT_EQ(h->getPrimarySkill(ePriSkillDefense), 3);
	EXPECT_EQ(h->getSecondarySkill(eSecSkillLogistics), eMasteryAdvanced);
	EXPECT_TRUE(h->isInSpellbook(SPELL_HASTE));
	EXPECT_TRUE(h->isInSpellbook(SPELL_TOWN_PORTAL));
	EXPECT_EQ(h->m_army.getCreatureTotal(CREATURE_PIKEMAN), 25);
	EXPECT_EQ(h->m_army.getCreatureTotal(CREATURE_ARCHER), 10);

	// Monster guarding zone populated on adjacent cell
	const NewmapCell * monsterCell = session.worldMap->cell(12, 8, 0);
	ASSERT_NE(monsterCell, nullptr);
	EXPECT_EQ(monsterCell->m_type, MONSTER);
	EXPECT_EQ(monsterCell->m_monsterCount, 15);
	const NewmapCell * adjCell = session.worldMap->cell(12, 9, 0);
	ASSERT_NE(adjCell, nullptr);
	EXPECT_EQ(adjCell->m_isGuardedByMonster, 1);
}

TEST_F(RetailAdventureAITest, AdventureCombatValuationWinVsLoss)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.playerActive(RED)
		.hero({5, 5, 0}, HeroTypeID(0), RED)
		.heroPrimary(6, 5, 4, 4)
		.heroGarrison({{CreatureID(13), 5}, {CreatureID(2), 30}});

	startWithMap(std::move(builder));
	auto cb = makeCallback(RED);

	RetailAdventureSession session;
	session.bindContext(nullptr);
	ScopedRetailContext scope(session.ctx);
	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session);

	const shadow::hero * h = session.gameState.getHero(session.gameState.m_players[0].m_heroes[0]);
	ASSERT_NE(h, nullptr);

	// Winning matchup: 5 Archangels + 30 Archers vs 10 Pikemen
	armyGroup weakEnemy;
	weakEnemy.add(CREATURE_PIKEMAN, 10, 0);
	long winVal = aiValueOfCombat(h, nullptr, weakEnemy, nullptr, nullptr);
	EXPECT_GT(winVal, 0);

	// Losing matchup: 5 Archangels vs 200 Black Dragons
	armyGroup overwhelmingEnemy;
	overwhelmingEnemy.add(CREATURE_BLACK_DRAGON, 200, 0);
	long lossVal = aiValueOfCombat(h, nullptr, overwhelmingEnemy, nullptr, nullptr);
	EXPECT_LT(lossVal, 0);

	// Strength estimation increases monotonically with army size
	long strBase = aiApproximateStrength(h);
	long strWeak = aiApproximateStrength(nullptr, weakEnemy);
	EXPECT_GT(strBase, strWeak);
}

TEST_F(RetailAdventureAITest, EconomicValuationBuildingAndTrade)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.playerActive(RED)
		.town({6, 6, 0}, FactionID::CASTLE, RED)
		.hero({8, 8, 0}, HeroTypeID(0), RED);

	startWithMap(std::move(builder));
	GameHandlerTestClient client(gameState(), RED);
	auto cb = makeCallback(RED, &client);

	// Give Red plenty of resources so retail economy can choose and build a structure
	SetResources giveRes;
	giveRes.player = RED;
	giveRes.res[EGameResID::WOOD] = 50;
	giveRes.res[EGameResID::MERCURY] = 20;
	giveRes.res[EGameResID::ORE] = 50;
	giveRes.res[EGameResID::SULFUR] = 20;
	giveRes.res[EGameResID::CRYSTAL] = 20;
	giveRes.res[EGameResID::GEMS] = 20;
	giveRes.res[EGameResID::GOLD] = 25000;
	gameState()->apply(giveRes);

	RetailAdventureSession session;
	VCMIAdventureActionSink sink(*cb, RED, session, nullptr);
	session.bindContext(&sink);
	ScopedRetailContext scope(session.ctx);

	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session);
	session.gameState.m_setup.m_difficulty = 1; // Normal difficulty
	aiInitializeContextPlayers();

	const auto * vcmiTown = findFirst<CGTownInstance>();
	ASSERT_NE(vcmiTown, nullptr);
	int builtBefore = vcmiTown->built;

	session.aiPlayers[0].startTurn();
	session.aiPlayers[0].endTurn();

	// Demand/resource values should be positive and town should construct a building
	EXPECT_GT(session.aiPlayers[0].getResourceValue(GOLD_RES), 0.0);
	EXPECT_GT(session.aiPlayers[0].getResourceValue(WOOD), 0.0);
	EXPECT_GT(vcmiTown->built, builtBefore);
}

TEST_F(RetailAdventureAITest, ArtifactValuationEquippingAndSwapping)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.playerActive(RED)
		.hero({5, 5, 0}, HeroTypeID(0), RED)
		.heroGarrison({{CreatureID(13), 10}})
		.heroBackpack({ArtifactID(12), ArtifactID(98)}) // Titan's Gladius (+12/-3) + Boots of Speed
		.hero({8, 5, 0}, HeroTypeID(1), RED)
		.heroGarrison({{CreatureID(0), 5}})
		.heroEquipped({{ArtifactPosition::LEFT_HAND, ArtifactID(18)}}); // Sentinel's Shield (+12 Def / -3 Atk) on weaker hero

	startWithMap(std::move(builder));
	auto cb = makeCallback(RED);

	RetailAdventureSession session;
	session.bindContext(nullptr);
	ScopedRetailContext scope(session.ctx);
	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session);
	aiInitializeContextPlayers();

	shadow::hero * strongHero = session.gameState.getHero(session.gameState.m_players[0].m_heroes[0]);
	shadow::hero * weakHero = session.gameState.getHero(session.gameState.m_players[0].m_heroes[1]);
	ASSERT_NE(strongHero, nullptr);
	ASSERT_NE(weakHero, nullptr);

	// Valuation across diverse retail artifact classes (exact=0 for unequipped evaluation)
	const TArtifact titansGladius = static_cast<TArtifact>(12);
	const TArtifact sentinelsShield = static_cast<TArtifact>(18);
	long valSword = aiGetValueOfArtifact(type_artifact(titansGladius), strongHero, 0, 0);
	long valBoots = aiGetValueOfArtifact(type_artifact(ARTIFACT_BOOTS_OF_SPEED), strongHero, 0, 0);
	long valSack = aiGetValueOfArtifact(type_artifact(ARTIFACT_ENDLESS_SACK_OF_GOLD), strongHero, 0, 0);
	long valAngelic = aiGetValueOfArtifact(type_artifact(ARTIFACT_ANGELIC_ALLIANCE), strongHero, 0, 0);
	EXPECT_GT(valSword, 0);
	EXPECT_GT(valBoots, 0);
	EXPECT_GT(valSack, 0);
	EXPECT_GT(valAngelic, valSword);

	// Equipping from backpack moves artifacts into worn slots
	aiEquipArtifacts(strongHero);
	EXPECT_TRUE(strongHero->isWieldingArtifact(titansGladius));
	EXPECT_TRUE(strongHero->isWieldingArtifact(ARTIFACT_BOOTS_OF_SPEED));

	// Swapping transfers valuable Sentinel's Shield from weaker hero to stronger hero
	aiSwapArtifacts(weakHero, strongHero);
	EXPECT_TRUE(strongHero->isWieldingArtifact(sentinelsShield));
}

TEST_F(RetailAdventureAITest, ArmyArrangementAndPreCombatSplit)
{
	armyGroup grp;
	grp.add(CREATURE_PIKEMAN, 10, 0);
	grp.add(CREATURE_PIKEMAN, 15, 2);
	grp.add(CREATURE_ARCHER, 20, 4);

	aiConsolidateArmy(grp);
	EXPECT_EQ(grp.getCreatureTotal(CREATURE_PIKEMAN), 25);
	EXPECT_EQ(grp.getCreatureTotal(CREATURE_ARCHER), 20);
	EXPECT_EQ(grp.getNumArmies(), 2);

	aiArrangeArmy(grp);
	EXPECT_EQ(grp.getCreatureTotal(CREATURE_PIKEMAN), 25);
	EXPECT_EQ(grp.getCreatureTotal(CREATURE_ARCHER), 20);

	// Pre-combat arrangement splits stacks into empty slots for tactical fodder/retaliation
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder.size(36, false).playerActive(RED).hero({5, 5, 0}, HeroTypeID(0), RED)
		.heroGarrison({{CreatureID(0), 40}, {CreatureID(2), 20}});
	startWithMap(std::move(builder));
	auto cb = makeCallback(RED);

	RetailAdventureSession session;
	session.bindContext(nullptr);
	ScopedRetailContext scope(session.ctx);
	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session);

	shadow::hero * h = session.gameState.getHero(session.gameState.m_players[0].m_heroes[0]);
	ASSERT_NE(h, nullptr);
	armyGroup enemy;
	enemy.add(CREATURE_SWORDSMAN, 10, 0);
	aiArrangeArmyForCombat(h, nullptr, enemy);
	EXPECT_EQ(h->m_army.getCreatureTotal(CREATURE_PIKEMAN), 40);
	EXPECT_EQ(h->m_army.getCreatureTotal(CREATURE_ARCHER), 20);
	EXPECT_GE(h->m_army.getNumArmies(), 2);
}

TEST_F(RetailAdventureAITest, DialogDecisionsAndVCMICallbacks)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.playerActive(RED)
		.hero({5, 5, 0}, HeroTypeID(0), RED)
		.heroPrimary(2, 2, 1, 1)
		.heroGarrison({{CreatureID(0), 20}});
	startWithMap(std::move(builder));

	RecordingAnswerClient client(gameState());
	auto cb = makeCallback(RED, &client);
	auto ai = std::make_shared<RetailAdventureAI>();
	ai->initGameInterface(nullptr, cb);

	const CGHeroInstance * hero = findHeroByOwner(RED);
	ASSERT_NE(hero, nullptr);

	// 1. Level-up secondary skill selection
	ai->heroGotLevel(hero, PrimarySkill::ATTACK, {SecondarySkill::LOGISTICS, SecondarySkill::EAGLE_EYE}, false, QuestionID(101));
	ai->asyncTasks->wait();
	ai->status.removeQuestion(QuestionID(101));

	// 2. Treasure chest selection (Gold vs XP)
	std::vector<Component> chestComps{
		Component(ComponentType::RESOURCE, GameResID(EGameResID::GOLD), 1500),
		Component(ComponentType::EXPERIENCE, 1000)
	};
	ai->showBlockingDialog("Treasure Chest", chestComps, QuestionID(102), 0, true, false, false);
	ai->asyncTasks->wait();
	ai->status.removeQuestion(QuestionID(102));

	// 3. School of Magic selection (Spell Power vs Knowledge)
	std::vector<Component> magicComps{
		Component(ComponentType::PRIM_SKILL, PrimarySkill::SPELL_POWER, 1),
		Component(ComponentType::PRIM_SKILL, PrimarySkill::KNOWLEDGE, 1)
	};
	ai->showBlockingDialog("School of Magic", magicComps, QuestionID(103), 0, true, false, false);
	ai->asyncTasks->wait();
	ai->status.removeQuestion(QuestionID(103));

	// 4. Non-visit Yes/No dialog (e.g. commander resurrection)
	ai->showBlockingDialog("Resurrect?", {}, QuestionID(104), 0, false, true, false);
	ai->asyncTasks->wait();
	ai->status.removeQuestion(QuestionID(104));

	// 5. Teleport exit dialog
	ai->showTeleportDialog(hero, TeleportChannelID(0), {{ObjectInstanceID(1), {10, 10, 0}}}, false, QuestionID(105));
	ai->asyncTasks->wait();
	ai->status.removeQuestion(QuestionID(105));

	ASSERT_EQ(client.answers.size(), 5u);
	// Logistics strictly beats Eagle Eye in retail skill weights
	EXPECT_EQ(client.answers[0].questionID, QuestionID(101));
	EXPECT_EQ(client.answers[0].reply, 0);
	// Chest selects valid option 1 or 2
	EXPECT_GE(client.answers[1].reply, 1);
	EXPECT_LE(client.answers[1].reply, 2);
	// School of Magic selects valid option 1 or 2
	EXPECT_GE(client.answers[2].reply, 1);
	EXPECT_LE(client.answers[2].reply, 2);
	// Yes/No dialog accepts cleanly
	EXPECT_EQ(client.answers[3].reply, 1);
	// Teleport selects valid exit 0
	EXPECT_EQ(client.answers[4].reply, 0);

	ai->finish();
}

TEST_F(RetailAdventureAITest, GrailPuzzleAndSeerHutValuation)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		.terrain({19, 17, 0}, TerrainId(ETerrainId::SAND))
		.terrain({21, 19, 0}, TerrainId(ETerrainId::LAVA))
		.terrain({20, 16, 0}, TerrainId(ETerrainId::SNOW))
		.playerActive(RED)
		.hero({5, 5, 0}, HeroTypeID(0), RED)
		.heroExperience(10000)
		.seerHut({10, 5, 0}, TinyH3M::TinyH3MBuilder::missionLevel(1), TinyH3M::TinyH3MBuilder::rewardExperience(5000));
	startWithMap(std::move(builder));
	revealMap(RED);
	auto cb = makeCallback(RED);

	RetailAdventureSession session;
	session.bindContext(nullptr);
	ScopedRetailContext scope(session.ctx);
	const CGHeroInstance * vh = findHeroByOwner(RED);
	RetailAdventureAdapter::syncFromVCMI(*cb, RED, session, vh);

	const shadow::hero * sh = session.gameState.getHero(session.gameState.m_players[0].m_heroes[0]);
	ASSERT_NE(sh, nullptr);
	ASSERT_EQ(session.gameState.m_seerHuts.size(), 1u);
	EXPECT_GT(session.gameState.m_seerHuts[0].getValue(sh), 0);

	// Grail puzzle: Easy AI never guesses (retail threshold 1.1); Normal AI with 0 obelisks does not guess,
	// and with all obelisks visited resolves exact Grail coordinate.
	session.gameState.m_ultimateArtifactPresent = true;
	session.gameState.m_ultimateArtifactX = 20;
	session.gameState.m_ultimateArtifactY = 18;
	session.gameState.m_ultimateArtifactZ = 0;
	session.gameState.m_totalObelisks = 4;
	session.gameState.m_setup.m_difficulty = 0;
	session.gameState.m_players[0].m_obelisksVisited = 4;
	EXPECT_FALSE(aiAttemptPuzzleGuess(0).isValid());

	session.gameState.m_setup.m_difficulty = 1;
	session.gameState.m_players[0].m_obelisksVisited = 0;
	EXPECT_FALSE(aiAttemptPuzzleGuess(0).isValid());

	session.gameState.m_players[0].m_obelisksVisited = 4;
	type_point guess = aiAttemptPuzzleGuess(0);
	EXPECT_TRUE(guess.isValid());
	EXPECT_EQ(guess.m_x, 20);
	EXPECT_EQ(guess.m_y, 18);
	EXPECT_EQ(guess.m_z, 0);
}

TEST_F(RetailAdventureAITest, LocalStatePersistenceRoundTrip)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder.size(36, false).playerActive(RED).town({6, 6, 0}, FactionID::CASTLE, RED).hero({8, 8, 0}, HeroTypeID(0), RED);
	startWithMap(std::move(builder));

	RecordingAnswerClient client(gameState());
	auto cb = makeCallback(RED, &client);

	RetailAdventureSession saved;
	saved.bindContext(nullptr);
	RetailAdventureAdapter::syncFromVCMI(*cb, RED, saved);

	const CGHeroInstance * vh = findHeroByOwner(RED);
	const CGTownInstance * vt = findFirst<CGTownInstance>();
	ASSERT_NE(vh, nullptr);
	ASSERT_NE(vt, nullptr);

	saved.persistedPersonality[0] = 2;
	saved.persistedPuzzleGuess[0] = type_point(17, 23, 0);
	saved.persistedHeroTarget[vh->id.getNum()] = type_point(14, 15, 0);
	saved.persistedHeroTargetDistance[vh->id.getNum()] = 1850;
	saved.persistedHeroSleeping[vh->id.getNum()] = true;
	saved.persistedTownThreat[vt->id.getNum()] = 3;

	RetailAdventureAdapter::saveLocalState(*cb, RED, saved);

	RetailAdventureSession loaded;
	loaded.bindContext(nullptr);
	RetailAdventureAdapter::loadLocalState(*cb, RED, loaded);

	EXPECT_EQ(loaded.persistedPersonality[0], 2);
	EXPECT_EQ(loaded.persistedPuzzleGuess[0].m_x, 17);
	EXPECT_EQ(loaded.persistedPuzzleGuess[0].m_y, 23);
	EXPECT_EQ(loaded.persistedHeroTarget[vh->id.getNum()].m_x, 14);
	EXPECT_EQ(loaded.persistedHeroTarget[vh->id.getNum()].m_y, 15);
	EXPECT_EQ(loaded.persistedHeroTargetDistance[vh->id.getNum()], 1850);
	EXPECT_TRUE(loaded.persistedHeroSleeping[vh->id.getNum()]);
	EXPECT_EQ(loaded.persistedTownThreat[vt->id.getNum()], 3);
}

// ============================================================================
// Multi-Week Headless Integration Test (2 RetailAdventureAI + RetailBattleAI)
// ============================================================================

TEST_F(RetailAdventureAITest, HeadlessMultiWeekTwoPlayerGame)
{
	TinyH3M::TinyH3MBuilder builder(EMapFormat::SOD);
	builder
		.size(36, false)
		// Player 0 (Red - Castle)
		.playerActive(RED)
		.town({5, 5, 0}, FactionID::CASTLE, RED)
		.hero({5, 7, 0}, HeroTypeID(0), RED)
		.heroGarrison({{CreatureID(0), 25}, {CreatureID(2), 12}})
		.heroBackpack({ArtifactID(12), ArtifactID(98)})
		.resource({7, 7, 0}, GameResID(EGameResID::GOLD), 2000)
		.resource({9, 7, 0}, GameResID(EGameResID::WOOD), 10)
		.resource({11, 7, 0}, GameResID(EGameResID::ORE), 10)
		.artifact({8, 9, 0}, ArtifactID(11))
		.monster({12, 9, 0}, CreatureID(0), 6, 4) // Savage weak stack -> forces real RetailBattleAI combat
		.dwelling({14, 7, 0}, MapObjectSubID(0), PlayerColor::NEUTRAL)
		// Player 1 (Blue - Rampart)
		.playerActive(BLUE)
		.town({30, 30, 0}, FactionID::RAMPART, BLUE)
		.hero({30, 28, 0}, HeroTypeID(16), BLUE)
		.heroGarrison({{CreatureID(14), 25}, {CreatureID(16), 12}})
		.heroBackpack({ArtifactID(12), ArtifactID(98)})
		.resource({28, 28, 0}, GameResID(EGameResID::GOLD), 2000)
		.resource({26, 28, 0}, GameResID(EGameResID::WOOD), 10)
		.resource({24, 28, 0}, GameResID(EGameResID::ORE), 10)
		.artifact({27, 26, 0}, ArtifactID(13))
		.monster({24, 26, 0}, CreatureID(14), 6, 4);

	startWithMap(std::move(builder));
	const_cast<StartInfo *>(gameState()->getStartInfo())->difficulty = 1; // Normal difficulty
	for(PlayerColor p : {RED, BLUE})
		gameState()->getPlayerState(p)->human = false;
	for(PlayerColor p : {RED, BLUE})
	{
		SetResources res;
		res.player = p;
		res.res[EGameResID::WOOD] = 30;
		res.res[EGameResID::MERCURY] = 10;
		res.res[EGameResID::ORE] = 30;
		res.res[EGameResID::SULFUR] = 10;
		res.res[EGameResID::CRYSTAL] = 10;
		res.res[EGameResID::GEMS] = 10;
		res.res[EGameResID::GOLD] = 15000;
		gameState()->apply(res);
	}

	constexpr int TARGET_DAY = 15; // > 2 full in-game weeks (30 AI turns)
	HeadlessRetailGameHarness harness(gameState(), {RED, BLUE});
	harness.start(TARGET_DAY);

	const bool reached = harness.waitForDayOrTimeout(TARGET_DAY, std::chrono::seconds(30));
	harness.stop();

	EXPECT_TRUE(reached) << "Multi-week game did not reach day " << TARGET_DAY
		<< " (current day=" << gameState()->getCalendar().getCurrentDay()
		<< ", startsTurnSeen=" << harness.stats.startsTurnSeen.load()
		<< ", turns=" << harness.stats.turnsCompleted.load()
		<< ", moves=" << harness.stats.moveRequests.load()
		<< ", builds=" << harness.stats.buildRequests.load()
		<< ", recruits=" << harness.stats.recruitRequests.load()
		<< ", swaps=" << harness.stats.artifactSwaps.load()
		<< ", battles=" << harness.stats.battlesStarted.load() << "/" << harness.stats.battlesFinished.load()
		<< ", battleActions=" << harness.stats.battleActions.load()
		<< ", dialogs=" << harness.stats.dialogAnswers.load()
		<< ", localSaves=" << harness.stats.localStateSaves.load() << ")";

	EXPECT_GE(harness.stats.turnsCompleted.load(), 20);
	EXPECT_GT(harness.stats.moveRequests.load(), 0);
	EXPECT_GT(harness.stats.buildRequests.load(), 0);
	EXPECT_GT(harness.stats.recruitRequests.load(), 0);
	EXPECT_GT(harness.stats.artifactSwaps.load(), 0);
	EXPECT_GT(harness.stats.localStateSaves.load(), 0);
	EXPECT_GE(harness.stats.battlesStarted.load(), 1);
	EXPECT_EQ(harness.stats.battlesStarted.load(), harness.stats.battlesFinished.load());

	// Verify persisted local state was saved for at least one player
	const PlayerState * psRed = gameState()->tryGetPlayerState(RED);
	ASSERT_NE(psRed, nullptr);
	ASSERT_NE(psRed->playerLocalSettings, nullptr);
	EXPECT_FALSE((*psRed->playerLocalSettings)["retailAI"].isNull());
}
