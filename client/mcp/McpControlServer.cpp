/*
 * McpControlServer.cpp, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#include "StdInc.h"
#include "McpControlServer.h"
#include "McpOverlay.h"

#include "../CPlayerInterface.h"
#include "../CServerHandler.h"
#include "../Client.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../adventureMap/AdventureMapInterface.h"
#include "../gui/WindowHandler.h"

#include "../../lib/GameConstants.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/callback/CCallback.h"
#include "../../lib/mapObjects/CGObjectInstance.h"
#include "../../lib/modding/CModHandler.h"
#include "../../lib/networkPacks/Component.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SockLen = int;
static void closeSock(intptr_t s) { if(s != -1) ::closesocket(static_cast<SOCKET>(s)); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
using SockLen = socklen_t;
static void closeSock(intptr_t s) { if(s != -1) ::close(static_cast<int>(s)); }
#endif

#include <boost/filesystem.hpp>
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <random>
#include <sstream>

namespace mcp
{

namespace
{
constexpr size_t kMaxLineBytes = 4u << 20;

uint64_t currentPid()
{
#ifdef _WIN32
	return static_cast<uint64_t>(GetCurrentProcessId());
#else
	return static_cast<uint64_t>(getpid());
#endif
}

std::string generateBearerToken()
{
	std::random_device rd;
	static constexpr char kHex[] = "0123456789abcdef";
	std::string out;
	out.reserve(32);
	for(int i = 0; i < 4; ++i)
	{
		const uint32_t v = rd();
		for(int j = 0; j < 8; ++j)
			out.push_back(kHex[(v >> (j * 4)) & 0xFu]);
	}
	return out;
}

bool sendAllBytes(intptr_t sock, const char * data, size_t len)
{
	while(len > 0)
	{
		const int chunk = static_cast<int>(std::min<size_t>(len, 1u << 20));
#ifdef _WIN32
		const int n = ::send(static_cast<SOCKET>(sock), data, chunk, 0);
#else
		const ssize_t n = ::send(static_cast<int>(sock), data, static_cast<size_t>(chunk), 0);
#endif
		if(n <= 0)
			return false;
		data += n;
		len -= static_cast<size_t>(n);
	}
	return true;
}

} // namespace

struct McpControlServer::ClientConn
{
	intptr_t sock = -1;
	bool authed = false;
	bool closed = false;
	std::string readBuf;
	std::mutex writeMutex;
};

CPlayerInterface * activePlayerInterface()
{
	if(!GAME)
		return nullptr;
	return GAME->interface();
}

JsonNode makeRpcError(const std::string & code, const std::string & message)
{
	JsonNode err;
	err["__rpc_error_code"].String() = code;
	err["__rpc_error_message"].String() = message;
	return err;
}

McpControlServer & McpControlServer::instance()
{
	static McpControlServer srv;
	return srv;
}

McpControlServer::~McpControlServer()
{
	stop();
}

bool McpControlServer::start(uint16_t preferredPort, bool headless)
{
	if(running.load())
		return true;

#ifdef _WIN32
	WSADATA wsa{};
	WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

	const intptr_t s = static_cast<intptr_t>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
	if(s < 0)
	{
		logGlobal->error("MCP: failed to create TCP socket");
		return false;
	}

	int opt = 1;
	::setsockopt(static_cast<int>(s), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&opt), sizeof(opt));

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = htons(preferredPort);

	if(::bind(static_cast<int>(s), reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
	{
		logGlobal->error("MCP: failed to bind 127.0.0.1:%u", static_cast<unsigned>(preferredPort));
		closeSock(s);
		return false;
	}

	SockLen len = sizeof(addr);
	if(::getsockname(static_cast<int>(s), reinterpret_cast<sockaddr *>(&addr), &len) != 0)
	{
		closeSock(s);
		return false;
	}

	if(::listen(static_cast<int>(s), 8) != 0)
	{
		closeSock(s);
		return false;
	}

#ifndef _WIN32
	const int flags = ::fcntl(static_cast<int>(s), F_GETFL, 0);
	if(flags >= 0)
		::fcntl(static_cast<int>(s), F_SETFL, flags | O_NONBLOCK);
#endif

	listenSocket = s;
	listenPort.store(ntohs(addr.sin_port));
	headlessMode = headless;
	authToken = generateBearerToken();
	running.store(true);

	writeDiscoveryFile();
	ioThread = std::thread([this]() { ioLoop(); });

	logGlobal->info("MCP: ControlServer listening on 127.0.0.1:%u (discovery: %s)",
		static_cast<unsigned>(listenPort.load()),
		discoveryPath);
	return true;
}

void McpControlServer::stop()
{
	if(!running.exchange(false))
		return;

	closeSock(listenSocket);
	listenSocket = -1;

	if(ioThread.joinable())
		ioThread.join();

	{
		std::lock_guard<std::mutex> lock(clientsMutex);
		for(auto & c : clients)
		{
			closeSock(c->sock);
			c->sock = -1;
			c->closed = true;
		}
		clients.clear();
	}

	removeDiscoveryFile();
	McpOverlayState::instance().clearAll();
}

void McpControlServer::writeDiscoveryFile()
{
	try
	{
		const auto mcpDir = VCMIDirs::get().userConfigPath() / "mcp";
		boost::filesystem::create_directories(mcpDir);
		const auto finalPath = mcpDir / "control.json";
		const auto tmpPath = mcpDir / ("control.json.tmp." + std::to_string(currentPid()));
		discoveryPath = finalPath.string();

		JsonNode disc;
		disc["pid"].Integer() = static_cast<int64_t>(currentPid());
		disc["port"].Integer() = static_cast<int64_t>(listenPort.load());
		disc["token"].String() = authToken;
		disc["version"].String() = GameConstants::VCMI_VERSION;
		disc["mode"].String() = headlessMode ? "headless" : "interactive";
		JsonVector mods;
		if(LIBRARY && LIBRARY->modh.get())
		{
			for(const auto & modId : LIBRARY->modh->getActiveMods())
				mods.emplace_back(modId);
		}
		disc["mods"].Vector() = std::move(mods);

		{
			std::ofstream ofs(tmpPath.string(), std::ios::binary | std::ios::trunc);
			ofs << disc.toCompactString() << "\n";
		}
#ifndef _WIN32
		::chmod(tmpPath.string().c_str(), 0600);
#endif
		boost::filesystem::rename(tmpPath, finalPath);
	}
	catch(const std::exception & e)
	{
		logGlobal->warn("MCP: failed to write control.json: %s", e.what());
	}
}

void McpControlServer::removeDiscoveryFile()
{
	if(discoveryPath.empty())
		return;
	try
	{
		boost::system::error_code ec;
		boost::filesystem::remove(discoveryPath, ec);
	}
	catch(...)
	{
	}
}

void McpControlServer::ioLoop()
{
	while(running.load())
	{
#ifndef _WIN32
		std::vector<pollfd> pfds;
		std::vector<std::shared_ptr<ClientConn>> snapClients;
		{
			std::lock_guard<std::mutex> lock(clientsMutex);
			snapClients = clients;
		}
		pfds.reserve(1 + snapClients.size());
		pfds.push_back(pollfd{static_cast<int>(listenSocket), POLLIN, 0});
		for(const auto & c : snapClients)
			pfds.push_back(pollfd{static_cast<int>(c->sock), POLLIN, 0});

		const int rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 50);
		if(rc <= 0)
			continue;

		// Accept new connections
		if(pfds[0].revents & POLLIN)
		{
			for(;;)
			{
				sockaddr_in peer{};
				SockLen peerLen = sizeof(peer);
				const int cs = ::accept(static_cast<int>(listenSocket), reinterpret_cast<sockaddr *>(&peer), &peerLen);
				if(cs < 0)
					break;
				int nodelay = 1;
				::setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&nodelay), sizeof(nodelay));
				const int fl = ::fcntl(cs, F_GETFL, 0);
				if(fl >= 0)
					::fcntl(cs, F_SETFL, fl | O_NONBLOCK);
				auto conn = std::make_shared<ClientConn>();
				conn->sock = cs;
				std::lock_guard<std::mutex> lock(clientsMutex);
				clients.push_back(std::move(conn));
			}
		}

		// Drain client sockets
		char buf[16384];
		bool needPrune = false;
		for(size_t i = 0; i < snapClients.size(); ++i)
		{
			if(!(pfds[i + 1].revents & (POLLIN | POLLHUP | POLLERR)))
				continue;
			auto & c = snapClients[i];
			for(;;)
			{
				const ssize_t n = ::recv(static_cast<int>(c->sock), buf, sizeof(buf), 0);
				if(n > 0)
				{
					c->readBuf.append(buf, static_cast<size_t>(n));
					if(c->readBuf.size() > kMaxLineBytes)
					{
						c->closed = true;
						needPrune = true;
						break;
					}
					size_t nl = 0;
					while((nl = c->readBuf.find('\n')) != std::string::npos)
					{
						std::string line = c->readBuf.substr(0, nl);
						c->readBuf.erase(0, nl + 1);
						if(!line.empty() && line.back() == '\r')
							line.pop_back();
						if(!line.empty())
							handleClientLine(c, line);
					}
				}
				else if(n == 0)
				{
					c->closed = true;
					needPrune = true;
					break;
				}
				else
				{
					if(errno == EAGAIN || errno == EWOULDBLOCK)
						break;
					c->closed = true;
					needPrune = true;
					break;
				}
			}
		}

		if(needPrune)
		{
			std::lock_guard<std::mutex> lock(clientsMutex);
			clients.erase(
				std::remove_if(clients.begin(), clients.end(), [](const std::shared_ptr<ClientConn> & c) {
					if(c->closed)
					{
						closeSock(c->sock);
						c->sock = -1;
						return true;
					}
					return false;
				}),
				clients.end());
		}
#else
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
	}
}

std::string jsonEscapeString(const std::string & s)
{
	std::string out;
	out.reserve(s.size() + 2);
	out.push_back('"');
	for(unsigned char c : s)
	{
		switch(c)
		{
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if(c < 0x20)
				{
					char buf[8];
					std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
					out += buf;
				}
				else
				{
					out.push_back(static_cast<char>(c));
				}
				break;
		}
	}
	out.push_back('"');
	return out;
}

void writeCompactJsonNode(const JsonNode & n, std::string & out)
{
	switch(n.getType())
	{
		case JsonNode::JsonType::DATA_NULL:
			out += "null";
			break;
		case JsonNode::JsonType::DATA_BOOL:
			out += n.Bool() ? "true" : "false";
			break;
		case JsonNode::JsonType::DATA_INTEGER:
			out += std::to_string(n.Integer());
			break;
		case JsonNode::JsonType::DATA_FLOAT:
		{
			std::ostringstream oss;
			oss << n.Float();
			const std::string s = oss.str();
			out += (s == "nan" || s == "inf" || s == "-inf") ? "null" : s;
			break;
		}
		case JsonNode::JsonType::DATA_STRING:
			out += jsonEscapeString(n.String());
			break;
		case JsonNode::JsonType::DATA_VECTOR:
		{
			out.push_back('[');
			bool first = true;
			for(const auto & el : n.Vector())
			{
				if(!first) out.push_back(',');
				first = false;
				writeCompactJsonNode(el, out);
			}
			out.push_back(']');
			break;
		}
		case JsonNode::JsonType::DATA_STRUCT:
		{
			out.push_back('{');
			bool first = true;
			for(const auto & [k, v] : n.Struct())
			{
				if(!first) out.push_back(',');
				first = false;
				out += jsonEscapeString(k);
				out.push_back(':');
				writeCompactJsonNode(v, out);
			}
			out.push_back('}');
			break;
		}
	}
}

std::string serializeSingleLineJson(const JsonNode & n)
{
	std::string out;
	out.reserve(256);
	writeCompactJsonNode(n, out);
	return out;
}

void McpControlServer::sendJsonToClient(const std::shared_ptr<ClientConn> & client, const JsonNode & msg)
{
	if(!client || client->closed || client->sock < 0)
		return;
	std::string line = serializeSingleLineJson(msg);
	line.push_back('\n');
	std::lock_guard<std::mutex> lock(client->writeMutex);
	if(!sendAllBytes(client->sock, line.data(), line.size()))
		client->closed = true;
}

void McpControlServer::broadcastEvent(const std::string & eventName, const JsonNode & params)
{
	if(!running.load())
		return;

	JsonNode msg;
	msg["event"].String() = eventName;
	msg["params"] = params;

	std::vector<std::shared_ptr<ClientConn>> snap;
	{
		std::lock_guard<std::mutex> lock(clientsMutex);
		snap = clients;
	}
	for(const auto & c : snap)
	{
		if(c->authed && !c->closed)
			sendJsonToClient(c, msg);
	}
}

void McpControlServer::handleClientLine(const std::shared_ptr<ClientConn> & client, const std::string & line)
{
	JsonParsingSettings parseSettings;
	parseSettings.mode = JsonParsingSettings::JsonFormatMode::JSON;
	parseSettings.strict = false;
	JsonNode req(line.data(), line.size(), parseSettings, "mcp_req");

	if(!req.isStruct())
		return;

	const JsonNode idNode = req["id"];
	const std::string method = req["method"].isString() ? req["method"].String() : "";
	const JsonNode params = req["params"].isStruct() ? req["params"] : JsonNode(JsonMap{});

	auto replyOk = [&](const JsonNode & result) {
		JsonNode resp;
		resp["id"] = idNode;
		resp["result"] = result;
		sendJsonToClient(client, resp);
	};
	auto replyErr = [&](const std::string & code, const std::string & message) {
		JsonNode resp;
		resp["id"] = idNode;
		resp["error"]["code"].String() = code;
		resp["error"]["message"].String() = message;
		sendJsonToClient(client, resp);
	};

	if(method == "auth")
	{
		const std::string tok = params["token"].isString() ? params["token"].String() : "";
		if(tok == authToken)
		{
			client->authed = true;
			JsonNode res;
			res["ok"].Bool() = true;
			res["version"].String() = GameConstants::VCMI_VERSION;
			replyOk(res);
		}
		else
		{
			replyErr("AUTH_FAILED", "invalid bearer token");
		}
		return;
	}

	if(!client->authed)
	{
		replyErr("UNAUTHENTICATED", "authenticate with method='auth' first");
		return;
	}

	if(method == "session.status")
	{
		replyOk(buildFastStatus());
		return;
	}

	// Execute mutating orders in a detached worker so waitForRequestRealized never blocks the TCP I/O loop
	if(method == "game.execute_orders")
	{
		std::thread([this, client, idNode, params]() {
			const JsonNode result = handleActionRpc("game.execute_orders", params);
			JsonNode resp;
			resp["id"] = idNode;
			if(result.isStruct() && result["__rpc_error_code"].isString())
			{
				resp["error"]["code"] = result["__rpc_error_code"];
				resp["error"]["message"] = result["__rpc_error_message"];
			}
			else
			{
				resp["result"] = result;
			}
			sendJsonToClient(client, resp);
		}).detach();
		return;
	}

	// All other RPCs run synchronously on the VCMI main/GUI thread
	const JsonNode result = dispatchOnMainThread(method, params);
	if(result.isStruct() && result["__rpc_error_code"].isString())
	{
		replyErr(result["__rpc_error_code"].String(), result["__rpc_error_message"].String());
	}
	else
	{
		replyOk(result);
	}
}

JsonNode McpControlServer::dispatchOnMainThread(const std::string & method, const JsonNode & params)
{
	if(!ENGINE)
		return makeRpcError("NO_ENGINE", "VCMI GameEngine is not initialized");

	auto prom = std::make_shared<std::promise<JsonNode>>();
	auto fut = prom->get_future();

	ENGINE->dispatchMainThread([this, method, params, prom]() {
		try
		{
			JsonNode out;
			if(method.rfind("setup.", 0) == 0)
				out = handleActionRpc(method, params);
			else
				out = handleReadRpc(method, params);
			prom->set_value(std::move(out));
		}
		catch(const std::exception & e)
		{
			prom->set_value(makeRpcError("INTERNAL_ERROR", e.what()));
		}
		catch(...)
		{
			prom->set_value(makeRpcError("INTERNAL_ERROR", "unknown exception in MCP RPC handler"));
		}
	});

	if(fut.wait_for(std::chrono::seconds(15)) != std::future_status::ready)
		return makeRpcError("TIMEOUT", "timed out waiting for VCMI main thread");

	return fut.get();
}

std::string McpControlServer::computePhaseLocked() const
{
	if(gameOverFlag)
		return "game_over";
	if(!inGameFlag)
	{
		if(GAME && GAME->server().inLobbyRoom())
			return "lobby";
		return "main_menu";
	}
	if(inBattleFlag)
	{
		if(inTacticsFlag)
			return "battle_tactics";
		return "battle";
	}
	if(activeDialog.has_value())
		return "dialog";
	if(myTurnActive)
		return "adventure";
	return "waiting_ai";
}

std::string McpControlServer::computeStateVersionLocked() const
{
	const int p = activePlayer.isValidPlayer() ? activePlayer.getNum() : 0;
	std::ostringstream oss;
	oss << "p" << p << ".d" << currentDay;
	if(inBattleFlag && activeBattleId != BattleID::NONE)
		oss << ".b" << activeBattleId.getNum() << ".r" << activeBattleRound;
	oss << ".v" << stateSeq;
	return oss.str();
}

std::string McpControlServer::currentPhase() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return computePhaseLocked();
}

std::string McpControlServer::currentStateVersion() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return computeStateVersionLocked();
}

std::optional<ActiveDialogInfo> McpControlServer::getActiveDialog() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return activeDialog;
}

BattleID McpControlServer::getActiveBattleId() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return activeBattleId;
}

uint32_t McpControlServer::getActiveBattleStackId() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return activeBattleStackId;
}

bool McpControlServer::isInTacticsPhase() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	return inTacticsFlag;
}

JsonNode McpControlServer::buildFastStatus() const
{
	std::lock_guard<std::mutex> lock(stateMutex);
	JsonNode st;
	st["running"].Bool() = true;
	st["phase"].String() = computePhaseLocked();
	st["day"].Integer() = currentDay;
	st["state_version"].String() = computeStateVersionLocked();
	st["in_game"].Bool() = inGameFlag;
	st["my_turn"].Bool() = myTurnActive;
	st["in_battle"].Bool() = inBattleFlag;
	if(activePlayer.isValidPlayer())
		st["player_color"].Integer() = activePlayer.getNum();
	st["mode"].String() = headlessMode ? "headless" : "interactive";
	st["version"].String() = GameConstants::VCMI_VERSION;
	return st;
}

// --- Lifecycle & Event Hooks ---

void McpControlServer::onYourTurn(PlayerColor player, QuestionID /*questionID*/)
{
	JsonNode ev;
	int dayNow = 0;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inGameFlag = true;
		gameOverFlag = false;
		myTurnActive = true;
		activePlayer = player;
		if(auto * pi = activePlayerInterface(); pi && pi->cb)
			currentDay = pi->cb->getCalendar().getCurrentDay();
		dayNow = currentDay;
		++stateSeq;
		ev["day"].Integer() = currentDay;
		ev["player"].Integer() = player.getNum();
		ev["phase"].String() = computePhaseLocked();
		ev["state_version"].String() = computeStateVersionLocked();
	}
	if(McpOverlayState::instance().onNewTurnDay(dayNow) && adventureInt)
		adventureInt->redraw();
	onPhaseChanged();
	broadcastEvent("turn_started", ev);
}

void McpControlServer::onPlayerStartsTurn(PlayerColor player)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		if(auto * pi = activePlayerInterface(); pi && pi->playerID != player)
			myTurnActive = false;
	}
	onPhaseChanged();
}

void McpControlServer::onPlayerEndsTurn(PlayerColor player)
{
	bool endedMyTurn = false;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		auto * pi = activePlayerInterface();
		if(activePlayer == player || (pi && pi->playerID == player))
		{
			myTurnActive = false;
			endedMyTurn = true;
		}
		++stateSeq;
	}
	if(endedMyTurn && McpOverlayState::instance().onTurnEnded() && adventureInt)
		adventureInt->redraw();
	onPhaseChanged();
}

void McpControlServer::onHeroMoved(PlayerColor heroOwner, const int3 & visitablePos)
{
	if(auto * pi = activePlayerInterface(); !pi || pi->playerID != heroOwner)
		return;
	if(McpOverlayState::instance().onTileVisited(visitablePos) && adventureInt)
		adventureInt->redraw();
}

void McpControlServer::onHeroVisitedObject(PlayerColor heroOwner, const CGObjectInstance * obj)
{
	if(!obj)
		return;
	if(auto * pi = activePlayerInterface(); !pi || pi->playerID != heroOwner)
		return;
	const bool changed = McpOverlayState::instance().onObjectVisited([obj](const int3 & p) {
		return p == obj->visitablePos() || obj->visitableAt(p) || obj->coveringAt(p);
	});
	if(changed && adventureInt)
		adventureInt->redraw();
}

void McpControlServer::onStateMutated()
{
	std::lock_guard<std::mutex> lock(stateMutex);
	++stateSeq;
}

void McpControlServer::onPhaseChanged()
{
	JsonNode ev;
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		const std::string p = computePhaseLocked();
		if(p != lastBroadcastPhase)
		{
			lastBroadcastPhase = p;
			changed = true;
			ev["phase"].String() = p;
			ev["day"].Integer() = currentDay;
			ev["state_version"].String() = computeStateVersionLocked();
		}
	}
	if(changed)
		broadcastEvent("phase_changed", ev);
}

void McpControlServer::onGameStarted()
{
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inGameFlag = true;
		gameOverFlag = false;
		inBattleFlag = false;
		inTacticsFlag = false;
		activeDialog.reset();
		++stateSeq;
	}
	McpOverlayState::instance().clearAll();
	onPhaseChanged();
}

void McpControlServer::onGameEnded()
{
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inGameFlag = false;
		myTurnActive = false;
		inBattleFlag = false;
		inTacticsFlag = false;
		activeDialog.reset();
		++stateSeq;
	}
	McpOverlayState::instance().clearAll();
	onPhaseChanged();
}

void McpControlServer::onGameOver(PlayerColor player, bool victory)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		gameOverFlag = true;
		myTurnActive = false;
		++stateSeq;
		ev["player"].Integer() = player.getNum();
		ev["victory"].Bool() = victory;
		ev["state_version"].String() = computeStateVersionLocked();
	}
	onPhaseChanged();
	broadcastEvent("game_over", ev);
}

bool McpControlServer::onInfoDialog(const std::string & text, const std::vector<Component> & components)
{
	std::lock_guard<std::mutex> lock(batchMutex);
	if(!orderBatchActive)
		return false;

	CapturedInfoEvent ev;
	ev.text = text;
	for(const auto & c : components)
		ev.components.push_back(std::to_string(static_cast<int>(c.type)) + ":" + std::to_string(c.value.value_or(0)));
	capturedInfoEvents.push_back(std::move(ev));
	return true;
}

void McpControlServer::onBlockingDialogOpened(
	QuestionID questionID,
	const std::string & kind,
	const std::string & text,
	const std::vector<JsonNode> & choices,
	bool canCancel)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		activeDialog = ActiveDialogInfo{questionID, kind, text, canCancel, choices};
		++stateSeq;
		ev["question_id"].Integer() = questionID.getNum();
		ev["kind"].String() = kind;
		ev["text"].String() = text;
		ev["can_cancel"].Bool() = canCancel;
		ev["state_version"].String() = computeStateVersionLocked();
	}
	{
		std::lock_guard<std::mutex> lock(batchMutex);
		if(orderBatchActive && !batchInterruptReason.has_value())
		{
			batchInterruptReason = "dialog_opened";
			batchInterruptDetail = ev;
			batchCv.notify_all();
		}
	}
	onPhaseChanged();
	broadcastEvent("dialog_opened", ev);
}

void McpControlServer::onQuestionResolved(QuestionID questionID)
{
	JsonNode ev;
	bool wasActive = false;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		if(activeDialog && activeDialog->questionId == questionID)
		{
			activeDialog.reset();
			wasActive = true;
		}
		++stateSeq;
		ev["question_id"].Integer() = questionID.getNum();
		ev["state_version"].String() = computeStateVersionLocked();
	}
	if(wasActive)
	{
		onPhaseChanged();
		broadcastEvent("dialog_resolved", ev);
	}
}

void McpControlServer::onRequestRealized(uint32_t requestID, bool result)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		++stateSeq;
	}
	std::lock_guard<std::mutex> lock(batchMutex);
	auto it = pendingRequests.find(static_cast<int>(requestID));
	if(it != pendingRequests.end())
	{
		it->second = result;
		batchCv.notify_all();
	}
}

void McpControlServer::onBattleStarted(BattleID battleID, BattleSide side)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inBattleFlag = true;
		inTacticsFlag = false;
		activeBattleId = battleID;
		myBattleSide = side;
		activeBattleRound = 0;
		activeBattleStackId = 0;
		++stateSeq;
		ev["battle_id"].Integer() = battleID.getNum();
		ev["side"].String() = (side == BattleSide::ATTACKER) ? "attacker" : "defender";
		ev["state_version"].String() = computeStateVersionLocked();
	}
	{
		std::lock_guard<std::mutex> lock(batchMutex);
		if(orderBatchActive && !batchInterruptReason.has_value())
		{
			batchInterruptReason = "battle_started";
			batchInterruptDetail = ev;
			batchCv.notify_all();
		}
	}
	McpOverlayState::instance().clearBattle();
	onPhaseChanged();
	broadcastEvent("battle_started", ev);
}

void McpControlServer::onBattleTacticPhase(BattleID battleID, int distance)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inBattleFlag = true;
		inTacticsFlag = true;
		activeBattleId = battleID;
		++stateSeq;
		ev["battle_id"].Integer() = battleID.getNum();
		ev["tactic_distance"].Integer() = distance;
		ev["state_version"].String() = computeStateVersionLocked();
	}
	onPhaseChanged();
	broadcastEvent("battle_turn", ev);
}

void McpControlServer::onBattleActiveStack(BattleID battleID, uint32_t stackID, bool isAutoFight)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inBattleFlag = true;
		inTacticsFlag = false;
		activeBattleId = battleID;
		activeBattleStackId = stackID;
		++stateSeq;
		ev["battle_id"].Integer() = battleID.getNum();
		ev["stack_id"].Integer() = static_cast<int64_t>(stackID);
		ev["round"].Integer() = activeBattleRound;
		ev["state_version"].String() = computeStateVersionLocked();
	}
	if(McpOverlayState::instance().onBattleStackTurn())
		ENGINE->windows().totalRedraw();
	// Suppress per-stack notifications while quick/auto-combat is running so Warroom is never flooded
	if(!isAutoFight)
	{
		onPhaseChanged();
		broadcastEvent("battle_turn", ev);
	}
}

void McpControlServer::onBattleRound(BattleID /*battleID*/, int round)
{
	bool roundAdvanced = false;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		roundAdvanced = (round > 0 && round != activeBattleRound);
		activeBattleRound = round;
		if(round >= 0)
			inTacticsFlag = false;
		++stateSeq;
	}
	if(roundAdvanced && McpOverlayState::instance().onBattleRoundChanged())
		ENGINE->windows().totalRedraw();
}

void McpControlServer::onBattleEnded(BattleID battleID)
{
	JsonNode ev;
	{
		std::lock_guard<std::mutex> lock(stateMutex);
		inBattleFlag = false;
		inTacticsFlag = false;
		activeBattleId = BattleID::NONE;
		activeBattleStackId = 0;
		++stateSeq;
		ev["battle_id"].Integer() = battleID.getNum();
		ev["state_version"].String() = computeStateVersionLocked();
	}
	McpOverlayState::instance().clearBattle();
	onPhaseChanged();
	broadcastEvent("battle_ended", ev);
}

// --- Order Batch Sync ---

void McpControlServer::beginOrderBatch()
{
	std::lock_guard<std::mutex> lock(batchMutex);
	orderBatchActive = true;
	capturedInfoEvents.clear();
	pendingRequests.clear();
	batchInterruptReason.reset();
	batchInterruptDetail.clear();
}

std::vector<CapturedInfoEvent> McpControlServer::endOrderBatch()
{
	std::lock_guard<std::mutex> lock(batchMutex);
	orderBatchActive = false;
	pendingRequests.clear();
	auto out = std::move(capturedInfoEvents);
	capturedInfoEvents.clear();
	batchInterruptReason.reset();
	batchInterruptDetail.clear();
	return out;
}

void McpControlServer::registerPendingRequest(int requestId)
{
	std::lock_guard<std::mutex> lock(batchMutex);
	pendingRequests[requestId] = std::nullopt;
}

bool McpControlServer::waitForRequestRealized(int requestId, int timeoutMs, bool & outResult)
{
	std::unique_lock<std::mutex> lock(batchMutex);
	const bool done = batchCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&]() {
		if(batchInterruptReason.has_value())
			return true;
		auto it = pendingRequests.find(requestId);
		return it != pendingRequests.end() && it->second.has_value();
	});
	if(!done)
		return false;
	auto it = pendingRequests.find(requestId);
	if(it != pendingRequests.end() && it->second.has_value())
	{
		outResult = *it->second;
		return true;
	}
	outResult = true;
	return true;
}

std::optional<std::string> McpControlServer::checkBatchInterrupt(JsonNode & outDetail) const
{
	std::lock_guard<std::mutex> lock(batchMutex);
	if(batchInterruptReason.has_value())
	{
		outDetail = batchInterruptDetail;
		return batchInterruptReason;
	}
	return std::nullopt;
}

} // namespace mcp
