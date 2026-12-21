/*
 * RetailAdventureAI.h, part of VCMI engine
 *
 * VCMI CAdventureAI implementation backed by the ported retail HoMM3
 * adventure AI (Shadow-State Adapter), paired with RetailBattleAI.
 */
#pragma once

#include "RetailAdventureAdapter.h"

#include "lib/callback/CAdventureAI.h"
#include "lib/networkPacks/PacksForClient.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

class AsyncRunner;
class Quest;

namespace RetailAI
{

enum class RetailBattleState
{
	NO_BATTLE,
	UPCOMING_BATTLE,
	ONGOING_BATTLE,
	ENDING_BATTLE
};

class RetailAIStatus
{
public:
	explicit RetailAIStatus(std::atomic<bool> & cancelFlag);

	void setBattle(RetailBattleState bs);
	RetailBattleState getBattle();
	void setMove(bool ongoing);
	void addQuestion(QuestionID id, std::string description);
	void removeQuestion(QuestionID id);
	void attemptedAnsweringQuestion(QuestionID questionID, int answerRequestID);
	void receivedAnswerConfirmation(int answerRequestID, int result);
	void heroVisit(const CGObjectInstance * obj, bool started);
	ObjectInstanceID getCurrentVisitedObject();
	void startedTurn();
	void madeTurn();
	bool haveTurn();
	void waitTillFree();
	void notifyAll();

private:
	std::atomic<bool> & cancelFlag;
	std::mutex mx;
	std::condition_variable cv;
	RetailBattleState battle = RetailBattleState::NO_BATTLE;
	std::map<QuestionID, std::string> remainingQuestions;
	std::map<int, QuestionID> requestToQuestionID;
	std::vector<ObjectInstanceID> objectsBeingVisited;
	bool ongoingHeroMovement = false;
	bool havingTurn = false;
};

class DLL_EXPORT RetailAdventureAI : public CAdventureAI
{
public:
	RetailAdventureAI();
	~RetailAdventureAI() override;

	std::string getBattleAIName() const override;

	void initGameInterface(std::shared_ptr<Environment> env, std::shared_ptr<CCallback> callback) override;
	void yourTurn(QuestionID questionID) override;
	void finish() override;

	// Blocking dialogs & interactive callbacks
	void heroGotLevel(const CGHeroInstance * hero, PrimarySkill pskill, const std::vector<SecondarySkill> & skills, bool moreLevelsFollow, QuestionID questionID) override;
	void commanderGotLevel(const CCommanderInstance * commander, std::vector<ui32> skills, bool moreLevelsFollow, QuestionID questionID) override;
	void showBlockingDialog(const std::string & text, const std::vector<Component> & components, QuestionID questionID, const int soundID, bool selection, bool cancel, bool safeToAutoaccept) override;
	void showGarrisonDialog(const CArmedInstance * up, const CGHeroInstance * down, QuestionID questionID, const MetaString & customTitle) override;
	void showTeleportDialog(const CGHeroInstance * hero, TeleportChannelID channel, TTeleportExitsList exits, bool impassable, QuestionID questionID) override;
	void showMapObjectSelectDialog(QuestionID questionID, const Component & icon, const MetaString & title, const MetaString & description, const std::vector<ObjectInstanceID> & objects) override;
	void showUniversityWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showMarketWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showTavernWindow(const CGObjectInstance * object, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showRecruitmentDialog(const CGDwelling * dwelling, const CArmedInstance * dst, int level, QuestionID questionID) override;
	void heroExchangeStarted(ObjectInstanceID hero1, ObjectInstanceID hero2, QuestionID question) override;
	void showHillFortWindow(const CGObjectInstance * object, const CGHeroInstance * visitor) override;

	// Lifecycle / state notifications
	void requestSent(const CPackForServer * pack, int requestID) override;
	void requestRealized(PackageApplied * pa) override;
	void playerBlocked(int reason, bool start) override;
	void playerEndsTurn(PlayerColor player) override;
	void heroVisit(const CGHeroInstance * visitor, const CGObjectInstance * visitedObj, bool start) override;
	void heroVisitsTown(const CGHeroInstance * hero, const CGTownInstance * town) override;
	void heroMoved(const TryMoveHero & details, bool verbose = true) override;
	void gameOver(PlayerColor player, const EVictoryLossCheckResult & victoryLossCheckResult) override;
	void battleStart(const BattleID & battleID, const CCreatureSet * army1, const CCreatureSet * army2, int3 tile, const CGHeroInstance * hero1, const CGHeroInstance * hero2, BattleSide side, bool replayAllowed) override;
	void battleEnd(const BattleID & battleID, const BattleResult * br, QuestionID questionID) override;
	void battleResultsApplied() override;
	void battleEnded() override;
	std::optional<BattleAction> makeSurrenderRetreatDecision(const BattleID & battleID, const BattleStateInfoForRetreat & battleState) override;

	// Accessible for tests
	std::shared_ptr<CCallback> cc;
	std::unique_ptr<AsyncRunner> asyncTasks;
	RetailAdventureSession session;
	RetailAIStatus status;

private:
	void makeTurn();
	void endTurn();
	void waitTillFree();
	void answerQuestion(QuestionID questionID, int selection) const;
	void executeActionAsync(const std::string & description, const std::function<void()> & whatToDo);

	std::mutex pendingMutex;
	ObjectInstanceID pendingSelectedObject;
	ObjectInstanceID pendingTeleportExit;
	int3 pendingTeleportPos = int3(-1, -1, -1);
	ObjectInstanceID activeHeroId;
	std::set<const Quest *> questsOfferedThisVisit;

	std::atomic<bool> lastEndTurnRejected{false};
};

} // namespace RetailAI
