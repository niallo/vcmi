/*
 * McpOverlay.h, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#pragma once

#include "../../lib/Color.h"
#include "../../lib/battle/BattleHex.h"
#include "../../lib/int3.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class Canvas;
class MapViewModel;
class BattleInterface;

namespace mcp
{

enum class OverlayTtl
{
	TURN,
	DAYS,
	UNTIL_VISITED,
	MANUAL
};

enum class BattleOverlayTtl
{
	STACK_TURN,
	ROUND,
	BATTLE
};

struct MapPin
{
	int3 pos;
	std::string label;
	ColorRGBA color;
	std::string group;
	OverlayTtl ttl = OverlayTtl::TURN;
	int expiresDay = 0;
	bool clearOnVisit = true;
};

struct MapLine
{
	int3 start;
	int3 end;
	ColorRGBA color;
	std::string group;
	OverlayTtl ttl = OverlayTtl::TURN;
	int expiresDay = 0;
	bool clearOnVisit = true;
};

struct BattleHexPin
{
	BattleHex hex;
	std::string label;
	ColorRGBA color;
	std::string group;
	BattleOverlayTtl ttl = BattleOverlayTtl::STACK_TURN;
};

/// Thread-safe overlay state for MCP co-pilot pins, routes, and battle hex highlights.
class McpOverlayState
{
	mutable std::mutex mutex;
	std::vector<MapPin> mapPins;
	std::vector<MapLine> mapLines;
	std::vector<BattleHexPin> battlePins;
	uint64_t mapRevision = 0;

public:
	static McpOverlayState & instance();

	bool hasMapOverlays() const;
	bool hasBattleOverlays() const;
	uint64_t mapVersion() const;

	bool clearMap();
	bool clearMapGroup(const std::string & group);
	bool clearBattle();
	bool clearBattleGroup(const std::string & group);
	bool clearAll();

	void addMapPin(MapPin pin);
	void addMapLine(MapLine line);
	void addBattleHexPin(BattleHexPin pin);

	bool onTurnEnded();
	bool onNewTurnDay(int currentDay);
	bool onTileVisited(const int3 & tile);
	bool onObjectVisited(const std::function<bool(const int3 &)> & matchesTile);
	bool onBattleStackTurn();
	bool onBattleRoundChanged();

	void renderOnMap(Canvas & target, const std::shared_ptr<MapViewModel> & model) const;
	void renderOnBattle(Canvas & target, BattleInterface & owner) const;
};

ColorRGBA parseOverlayColor(const std::string & name);

} // namespace mcp
