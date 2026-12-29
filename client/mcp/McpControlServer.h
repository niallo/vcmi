/*
 * McpControlServer.h, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#pragma once

#include "../../lib/battle/BattleSide.h"
#include "../../lib/constants/EntityIdentifiers.h"
#include "../../lib/json/JsonNode.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct Component;
class CGObjectInstance;
class CPlayerInterface;
class int3;

namespace mcp
{

struct ActiveDialogInfo
{
	QuestionID questionId = QuestionID::NONE;
	std::string kind;
	std::string text;
	bool canCancel = false;
	std::vector<JsonNode> choices;
};

struct CapturedInfoEvent
{
	std::string text;
	std::vector<std::string> components;
};

/// Embedded localhost NDJSON control server inside vcmiclient for vcmi-mcp.
class McpControlServer
{
public:
	static McpControlServer & instance();

	bool start(uint16_t preferredPort = 0, bool headless = false);
	void stop();
	bool isRunning() const { return running.load(std::memory_order_relaxed); }

	uint16_t getPort() const { return listenPort.load(std::memory_order_relaxed); }
	const std::string & getToken() const { return authToken; }
	bool isHeadless() const { return headlessMode; }

	// Lifecycle & event hooks called from CPlayerInterface / CServerHandler / GameInstance
	void onYourTurn(PlayerColor player, QuestionID questionID);
	void onPlayerStartsTurn(PlayerColor player);
	void onPlayerEndsTurn(PlayerColor player);
	void onHeroMoved(PlayerColor heroOwner, const int3 & visitablePos);
	void onHeroVisitedObject(PlayerColor heroOwner, const CGObjectInstance * obj);
	void onStateMutated();
	void onPhaseChanged();
	void onGameStarted();
	void onGameEnded();
	void onGameOver(PlayerColor player, bool victory);

	/// Returns true when an MCP order batch is active and captures the OK-only info dialog
	/// (caller routes it to the non-blocking infobox instead of opening a modal window).
	bool onInfoDialog(const std::string & text, const std::vector<Component> & components);

	void onBlockingDialogOpened(
		QuestionID questionID,
		const std::string & kind,
		const std::string & text,
		const std::vector<JsonNode> & choices,
		bool canCancel);
	void onQuestionResolved(QuestionID questionID);
	void onRequestRealized(uint32_t requestID, bool result);

	void onBattleStarted(BattleID battleID, BattleSide side);
	void onBattleTacticPhase(BattleID battleID, int distance);
	void onBattleActiveStack(BattleID battleID, uint32_t stackID, bool isAutoFight);
	void onBattleRound(BattleID battleID, int round);
	void onBattleEnded(BattleID battleID);

	// Internal helpers used by McpReadHandlers / McpActionHandlers
	std::string currentPhase() const;
	std::string currentStateVersion() const;
	std::optional<ActiveDialogInfo> getActiveDialog() const;
	BattleID getActiveBattleId() const;
	uint32_t getActiveBattleStackId() const;
	bool isInTacticsPhase() const;
	void broadcastEvent(const std::string & eventName, const JsonNode & params);

	// Order batch tracking (synchronizes async CPackForServer requestRealized & interrupts)
	void beginOrderBatch();
	std::vector<CapturedInfoEvent> endOrderBatch();
	void registerPendingRequest(int requestId);
	bool waitForRequestRealized(int requestId, int timeoutMs, bool & outResult);
	std::optional<std::string> checkBatchInterrupt(JsonNode & outDetail) const;

	// RPC dispatchers (implemented in McpReadHandlers.cpp and McpActionHandlers.cpp)
	JsonNode handleReadRpc(const std::string & method, const JsonNode & params);
	JsonNode handleActionRpc(const std::string & method, const JsonNode & params);

private:
	McpControlServer() = default;
	~McpControlServer();

	McpControlServer(const McpControlServer &) = delete;
	McpControlServer & operator=(const McpControlServer &) = delete;

	struct ClientConn;

	void ioLoop();
	void handleClientLine(const std::shared_ptr<ClientConn> & client, const std::string & line);
	void sendJsonToClient(const std::shared_ptr<ClientConn> & client, const JsonNode & msg);
	void writeDiscoveryFile();
	void removeDiscoveryFile();
	std::string computePhaseLocked() const;
	std::string computeStateVersionLocked() const;
	JsonNode buildFastStatus() const;
	JsonNode dispatchOnMainThread(const std::string & method, const JsonNode & params);

	std::atomic<bool> running{false};
	std::atomic<uint16_t> listenPort{0};
	bool headlessMode = false;
	std::string authToken;
	std::string discoveryPath;

	intptr_t listenSocket = -1;
	std::thread ioThread;

	mutable std::mutex clientsMutex;
	std::vector<std::shared_ptr<ClientConn>> clients;

	// Game state / version tracking
	mutable std::mutex stateMutex;
	uint64_t stateSeq = 1;
	int currentDay = 0;
	PlayerColor activePlayer = PlayerColor::CANNOT_DETERMINE;
	bool myTurnActive = false;
	bool inGameFlag = false;
	bool inBattleFlag = false;
	bool inTacticsFlag = false;
	bool gameOverFlag = false;
	BattleID activeBattleId = BattleID::NONE;
	BattleSide myBattleSide = BattleSide::NONE;
	int activeBattleRound = 0;
	uint32_t activeBattleStackId = 0;
	std::optional<ActiveDialogInfo> activeDialog;
	std::string lastBroadcastPhase;

	// Async order batch synchronization
	mutable std::mutex batchMutex;
	std::condition_variable batchCv;
	bool orderBatchActive = false;
	std::vector<CapturedInfoEvent> capturedInfoEvents;
	std::unordered_map<int, std::optional<bool>> pendingRequests;
	std::optional<std::string> batchInterruptReason;
	JsonNode batchInterruptDetail;
};

/// Resolves the active local human CPlayerInterface (or nullptr if not in gameplay).
CPlayerInterface * activePlayerInterface();

/// Helper to build structured RPC error responses.
JsonNode makeRpcError(const std::string & code, const std::string & message);

} // namespace mcp
