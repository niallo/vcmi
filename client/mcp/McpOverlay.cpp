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

void McpOverlayState::clearMap()
{
	std::lock_guard<std::mutex> lock(mutex);
	mapPins.clear();
	mapLines.clear();
}

void McpOverlayState::clearBattle()
{
	std::lock_guard<std::mutex> lock(mutex);
	battlePins.clear();
}

void McpOverlayState::clearAll()
{
	std::lock_guard<std::mutex> lock(mutex);
	mapPins.clear();
	mapLines.clear();
	battlePins.clear();
}

void McpOverlayState::addMapPin(int3 pos, std::string label, ColorRGBA color)
{
	std::lock_guard<std::mutex> lock(mutex);
	mapPins.push_back(MapPin{pos, std::move(label), color});
}

void McpOverlayState::addMapLine(int3 start, int3 end, ColorRGBA color)
{
	std::lock_guard<std::mutex> lock(mutex);
	mapLines.push_back(MapLine{start, end, color});
}

void McpOverlayState::addBattleHexPin(BattleHex hex, std::string label, ColorRGBA color)
{
	std::lock_guard<std::mutex> lock(mutex);
	battlePins.push_back(BattleHexPin{hex, std::move(label), color});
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
	const Rect viewPort(viewPortRaw.topLeft() / scaling, viewPortRaw.dimensions() / scaling);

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
			const int w = static_cast<int>(font->getStringWidth(pin.label));
			const int h = static_cast<int>(font->getLineHeight());
			const Point labelPos(tileArea.x, std::max(0, tileArea.y - h - 3));
			target.drawColor(Rect(labelPos, Point(w + 6, h + 2)), ColorRGBA(16, 20, 28, 220));
			target.drawBorder(Rect(labelPos, Point(w + 6, h + 2)), pin.color, 1);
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
