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

#include <memory>
#include <mutex>
#include <string>
#include <vector>

class Canvas;
class MapViewModel;
class BattleInterface;
class Canvas;

namespace mcp
{

struct MapPin
{
	int3 pos;
	std::string label;
	ColorRGBA color;
};

struct MapLine
{
	int3 start;
	int3 end;
	ColorRGBA color;
};

struct BattleHexPin
{
	BattleHex hex;
	std::string label;
	ColorRGBA color;
};

/// Thread-safe overlay state for MCP co-pilot pins, routes, and battle hex highlights.
class McpOverlayState
{
	mutable std::mutex mutex;
	std::vector<MapPin> mapPins;
	std::vector<MapLine> mapLines;
	std::vector<BattleHexPin> battlePins;

public:
	static McpOverlayState & instance();

	bool hasMapOverlays() const;
	bool hasBattleOverlays() const;

	void clearMap();
	void clearBattle();
	void clearAll();

	void addMapPin(int3 pos, std::string label, ColorRGBA color);
	void addMapLine(int3 start, int3 end, ColorRGBA color);
	void addBattleHexPin(BattleHex hex, std::string label, ColorRGBA color);

	void renderOnMap(Canvas & target, const std::shared_ptr<MapViewModel> & model) const;
	void renderOnBattle(Canvas & target, BattleInterface & owner) const;
};

ColorRGBA parseOverlayColor(const std::string & name);

} // namespace mcp
