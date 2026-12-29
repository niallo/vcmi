/*
 * McpOverlay.cpp, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#include "StdInc.h"
#include "McpOverlay.h"

#include "../GameEngine.h"
#include "../battle/BattleFieldController.h"
#include "../battle/BattleInterface.h"
#include "../gui/TextAlignment.h"
#include "../mapView/MapViewModel.h"
#include "render/Canvas.h"
#include "../render/Colors.h"
#include "../render/EFont.h"
#include "../render/IFont.h"
#include "../render/IRenderHandler.h"
#include "render/IScreenHandler.h"

#include <algorithm>
#include <cctype>

namespace mcp
{

McpOverlayState & McpOverlayState::instance()
{
	static McpOverlayState state;
	return state;
}

bool McpOverlayState::hasMapOverlays() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return !mapPins.empty() || !mapLines.empty();
}

bool McpOverlayState::hasBattleOverlays() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return !battlePins.empty();
}

uint64_t McpOverlayState::mapVersion() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return mapRevision;
}

bool McpOverlayState::clearMap()
{
	std::lock_guard<std::mutex> lock(mutex);
	if(mapPins.empty() && mapLines.empty())
		return false;
	mapPins.clear();
	mapLines.clear();
	++mapRevision;
	return true;
}

bool McpOverlayState::clearMapGroup(const std::string & group)
{
	if(group.empty())
		return false;
	std::lock_guard<std::mutex> lock(mutex);
	const size_t pinsBefore = mapPins.size();
	const size_t linesBefore = mapLines.size();
	std::erase_if(mapPins, [&](const MapPin & p) { return p.group == group; });
	std::erase_if(mapLines, [&](const MapLine & l) { return l.group == group; });
	if(mapPins.size() == pinsBefore && mapLines.size() == linesBefore)
		return false;
	++mapRevision;
	return true;
}

bool McpOverlayState::clearBattle()
{
	std::lock_guard<std::mutex> lock(mutex);
	if(battlePins.empty())
		return false;
	battlePins.clear();
	return true;
}

bool McpOverlayState::clearBattleGroup(const std::string & group)
{
	if(group.empty())
		return false;
	std::lock_guard<std::mutex> lock(mutex);
	const size_t before = battlePins.size();
	std::erase_if(battlePins, [&](const BattleHexPin & p) { return p.group == group; });
	return battlePins.size() != before;
}

bool McpOverlayState::clearAll()
{
	std::lock_guard<std::mutex> lock(mutex);
	const bool hadMap = !mapPins.empty() || !mapLines.empty();
	const bool hadBattle = !battlePins.empty();
	if(!hadMap && !hadBattle)
		return false;
	mapPins.clear();
	mapLines.clear();
	battlePins.clear();
	if(hadMap)
		++mapRevision;
	return true;
}

void McpOverlayState::addMapPin(MapPin pin)
{
	std::lock_guard<std::mutex> lock(mutex);
	mapPins.push_back(std::move(pin));
	++mapRevision;
}

void McpOverlayState::addMapLine(MapLine line)
{
	std::lock_guard<std::mutex> lock(mutex);
	mapLines.push_back(std::move(line));
	++mapRevision;
}

void McpOverlayState::addBattleHexPin(BattleHexPin pin)
{
	std::lock_guard<std::mutex> lock(mutex);
	battlePins.push_back(std::move(pin));
}

bool McpOverlayState::onTurnEnded()
{
	std::lock_guard<std::mutex> lock(mutex);
	const size_t pinsBefore = mapPins.size();
	const size_t linesBefore = mapLines.size();
	std::erase_if(mapPins, [](const MapPin & p) { return p.ttl == OverlayTtl::TURN; });
	std::erase_if(mapLines, [](const MapLine & l) { return l.ttl == OverlayTtl::TURN; });
	if(mapPins.size() == pinsBefore && mapLines.size() == linesBefore)
		return false;
	++mapRevision;
	return true;
}

bool McpOverlayState::onNewTurnDay(int currentDay)
{
	std::lock_guard<std::mutex> lock(mutex);
	const size_t pinsBefore = mapPins.size();
	const size_t linesBefore = mapLines.size();
	auto expired = [currentDay](OverlayTtl ttl, int expiresDay) {
		if(ttl == OverlayTtl::TURN)
			return true;
		if(ttl == OverlayTtl::MANUAL)
			return false;
		return expiresDay > 0 && currentDay >= expiresDay;
	};
	std::erase_if(mapPins, [&](const MapPin & p) { return expired(p.ttl, p.expiresDay); });
	std::erase_if(mapLines, [&](const MapLine & l) { return expired(l.ttl, l.expiresDay); });
	if(mapPins.size() == pinsBefore && mapLines.size() == linesBefore)
		return false;
	++mapRevision;
	return true;
}

bool McpOverlayState::onTileVisited(const int3 & tile)
{
	return onObjectVisited([&tile](const int3 & p) { return p == tile; });
}

bool McpOverlayState::onObjectVisited(const std::function<bool(const int3 &)> & matchesTile)
{
	std::lock_guard<std::mutex> lock(mutex);
	const size_t pinsBefore = mapPins.size();
	const size_t linesBefore = mapLines.size();
	std::erase_if(mapPins, [&](const MapPin & p) { return p.clearOnVisit && matchesTile(p.pos); });
	std::erase_if(mapLines, [&](const MapLine & l) { return l.clearOnVisit && matchesTile(l.end); });
	if(mapPins.size() == pinsBefore && mapLines.size() == linesBefore)
		return false;
	++mapRevision;
	return true;
}

bool McpOverlayState::onBattleStackTurn()
{
	std::lock_guard<std::mutex> lock(mutex);
	const size_t before = battlePins.size();
	std::erase_if(battlePins, [](const BattleHexPin & p) { return p.ttl == BattleOverlayTtl::STACK_TURN; });
	return battlePins.size() != before;
}

bool McpOverlayState::onBattleRoundChanged()
{
	std::lock_guard<std::mutex> lock(mutex);
	const size_t before = battlePins.size();
	std::erase_if(battlePins, [](const BattleHexPin & p) {
		return p.ttl == BattleOverlayTtl::STACK_TURN || p.ttl == BattleOverlayTtl::ROUND;
	});
	return battlePins.size() != before;
}

ColorRGBA parseOverlayColor(const std::string & name)
{
	std::string lower = name;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	if(lower == "red" || lower == "crimson" || lower == "danger")
		return ColorRGBA(235, 75, 85, 255);
	if(lower == "green" || lower == "emerald")
		return ColorRGBA(52, 211, 153, 255);
	if(lower == "blue" || lower == "cyan")
		return ColorRGBA(80, 165, 255, 255);
	if(lower == "purple" || lower == "magenta")
		return ColorRGBA(190, 120, 255, 255);
	if(lower == "white")
		return Colors::WHITE;
	return ColorRGBA(242, 196, 82, 255); // default warm brass/gold
}

void McpOverlayState::renderOnMap(Canvas & target, const std::shared_ptr<MapViewModel> & model) const
{
	std::vector<MapPin> pinsCopy;
	std::vector<MapLine> linesCopy;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if(mapPins.empty() && mapLines.empty())
			return;
		pinsCopy = mapPins;
		linesCopy = mapLines;
	}

	const int level = model->getLevel();
	const int scaling = std::max(1, ENGINE->screenHandler().getScalingFactor());
	const Rect viewPortRaw = target.getRenderArea();
	const Rect viewPort(Point(0, 0), viewPortRaw.dimensions() / scaling);

	for(const auto & line : linesCopy)
	{
		if(line.start.z != level || line.end.z != level)
			continue;
		const Point pStart = model->getTargetTileArea(line.start).center();
		const Point pEnd = model->getTargetTileArea(line.end).center();
		if(viewPort.isInside(pStart) || viewPort.isInside(pEnd))
			target.drawLine(pStart, pEnd, line.color, line.color);
	}

	const auto & font = ENGINE->renderHandler().loadFont(EFonts::FONT_TINY);
	for(const auto & pin : pinsCopy)
	{
		if(pin.pos.z != level)
			continue;
		const Rect tileArea = model->getTargetTileArea(pin.pos);
		if(!viewPort.isInside(tileArea.center()))
			continue;

		target.drawBorder(tileArea, pin.color, 2);

		if(!pin.label.empty())
		{
			const int boxW = static_cast<int>(font->getStringWidth(pin.label)) + 6;
			const int boxH = static_cast<int>(font->getLineHeight()) + 2;
			const int labelX = std::clamp(tileArea.x, 0, std::max(0, viewPort.w - boxW));
			const int labelY = std::clamp(tileArea.y - boxH - 1, 0, std::max(0, viewPort.h - boxH));
			const Point labelPos(labelX, labelY);
			target.drawColor(Rect(labelPos, Point(boxW, boxH)), ColorRGBA(16, 20, 28, 220));
			target.drawBorder(Rect(labelPos, Point(boxW, boxH)), pin.color, 1);
			target.drawText(labelPos + Point(3, 1), EFonts::FONT_TINY, pin.color, ETextAlignment::TOPLEFT, pin.label);
		}
	}
}

void McpOverlayState::renderOnBattle(Canvas & target, BattleInterface & owner) const
{
	std::vector<BattleHexPin> pinsCopy;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if(battlePins.empty())
			return;
		pinsCopy = battlePins;
	}

	if(!owner.fieldController)
		return;

	const auto & font = ENGINE->renderHandler().loadFont(EFonts::FONT_TINY);
	for(const auto & pin : pinsCopy)
	{
		if(!pin.hex.isValid())
			continue;
		const Rect hexRect = owner.fieldController->hexPositionLocal(pin.hex);
		target.drawBorder(hexRect, pin.color, 2);

		if(!pin.label.empty())
		{
			const int w = static_cast<int>(font->getStringWidth(pin.label));
			const int h = static_cast<int>(font->getLineHeight());
			const Point center = hexRect.center();
			const Point bgPos(center.x - (w + 6) / 2, center.y - h / 2);
			target.drawColor(Rect(bgPos, Point(w + 6, h + 2)), ColorRGBA(16, 20, 28, 225));
			target.drawBorder(Rect(bgPos, Point(w + 6, h + 2)), pin.color, 1);
			target.drawText(bgPos + Point(3, 1), EFonts::FONT_TINY, pin.color, ETextAlignment::TOPLEFT, pin.label);
		}
	}
}

} // namespace mcp
