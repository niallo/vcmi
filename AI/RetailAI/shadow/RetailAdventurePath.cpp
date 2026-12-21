/*
 * RetailAdventurePath.cpp, part of VCMI engine
 *
 * Direct port of retail Heroes III Complete adventure-map pathfinding
 * (homm3-decomp/src/findpath.cpp & src/search.cpp).
 */
#include "StdInc.h"
#include "RetailAdventureAI.h"
#include "RetailDecompCompat.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace RetailAI::shadow
{

namespace
{

// Exact retail terrain cost table (homm3-decomp/src/findpath.cpp:141-166)
const long g_terrainCost[13][4] = {
	{ 100, 100, 100, 100 }, // dirt
	{ 150, 125, 100, 100 }, // sand
	{ 100, 100, 100, 100 }, // grass
	{ 150, 125, 100, 100 }, // snow
	{ 175, 150, 125, 100 }, // swamp
	{ 125, 100, 100, 100 }, // rough
	{ 100, 100, 100, 100 }, // subterranean
	{ 100, 100, 100, 100 }, // lava
	{ 100, 100, 100, 100 }, // water
	{   0,   0,   0,   0 }, // rock
	{  75,  75,  75,  75 }, // dirt road
	{  65,  65,  65,  65 }, // gravel road
	{  50,  50,  50,  50 }  // cobblestone road
};
const long g_roadCostRow[4] = { 0, 10, 11, 12 };
const float g_diagonalCost = 1.4142135f;
const long g_masteryTerrainCost[kNumMasteries] = { 140, 140, 120, 100 };

bool checkPointInBounds(type_point pt)
{
	return pt.m_x >= 0 && pt.m_x < g_mapWidth
		&& pt.m_y >= 0 && pt.m_y < g_mapHeight
		&& pt.m_z >= 0 && pt.m_z < (g_game ? g_game->getNumMapLevels() : 1);
}

unsigned int getMapExtraFlags(type_point pt)
{
	if(!g_game || !g_game->m_worldMap)
		return 0;
	unsigned int flags = g_game->getMapExtra(pt);
	const NewmapCell * c = g_game->getCell(pt);
	if(c && c->m_isGuardedByMonster)
		flags |= MAP_EXTRA_MONSTER;
	return flags;
}

unsigned char checkSummonBoatHelper(const hero * currentHero)
{
	if(!currentHero->canSummonBoat())
		return 0;
	type_point point = currentHero->getLocation();
	for(int i = 0; i < MAP_DIRECTION_COUNT; ++i)
	{
		type_point newPoint(static_cast<short>(point.m_x + g_normalDirTable[i].m_x),
			static_cast<short>(point.m_y + g_normalDirTable[i].m_y), point.m_z);
		if(checkPointInBounds(newPoint))
		{
			const NewmapCell * nc = g_game->getCell(newPoint);
			if(nc && nc->m_type == BOAT && nc->m_isTrigger)
				return 0;
		}
	}
	return 1;
}

} // namespace

long & getDangerCell(long * map, type_point pt)
{
	static long dummy = 0;
	if(!map || !checkPointInBounds(pt))
		return dummy;
	long levelSize = static_cast<long>(g_mapWidth) * static_cast<long>(g_mapHeight);
	return map[pt.m_z * levelSize + pt.m_y * g_mapWidth + pt.m_x];
}

int calcTerrainCost(const NewmapCell * cell, int dir, int pointsLeft,
	long pathfinding, long endRoad, long flying,
	long waterWalking, long nativeTerrain,
	unsigned char hasNomad)
{
	if(!cell)
		return 100;
	long terrain = std::clamp<long>(cell->m_groundSet, 0, 9);
	long road = std::clamp<long>(cell->m_roadSet, 0, 3);
	long pf = std::clamp<long>(pathfinding, 0, 3);
	if(hasNomad && terrain == eTerrainSand)
		terrain = eTerrainDirt;
	int special = cell->getSpecialTerrain();
	long cost;
	if(road != 0 && endRoad != 0)
		cost = g_terrainCost[g_roadCostRow[road]][pf];
	else if(terrain == nativeTerrain && special != CURSED_GROUND)
		cost = 100;
	else
		cost = g_terrainCost[terrain][pf];

	if(terrain == eTerrainWater && special == FAVORABLE_WINDS)
		cost = cost * 2 / 3;
	if(waterWalking >= 0 && terrain == eTerrainWater)
		cost = g_masteryTerrainCost[std::clamp<long>(waterWalking, 0, 3)];
	if(flying >= 0)
	{
		long flyCost = g_masteryTerrainCost[std::clamp<long>(flying, 0, 3)];
		if(cell->m_passable && terrain != eTerrainWater)
			cost = min(cost, flyCost);
		else
			cost = flyCost;
	}
	if(dir & 1)
	{
		long full = g_terrainCost[terrain][pf];
		if(pointsLeft < full || static_cast<float>(pointsLeft) >= static_cast<float>(full) * g_diagonalCost)
			cost = static_cast<long>(static_cast<float>(cost) * g_diagonalCost);
	}
	return static_cast<int>(cost);
}

bool checkAdjacentMonster(const hero * currentHero, pathCell & entryPoint, type_search_type searchType)
{
	if(!g_game)
		return false;
	type_point monster;
	if(getMapExtraFlags(entryPoint.m_point) & MAP_EXTRA_MONSTER)
	{
		if(g_game->findAdjacentMonster(entryPoint.m_point, monster, entryPoint.m_monster))
		{
			if(searchType == const_AI_enemy_search)
				return true;
			long value = aiValueOfEvent(currentHero, monster);
			if(value <= -500000000)
				return true;
			if(value < 0)
			{
				entryPoint.m_monster = monster;
				entryPoint.m_barrierValue += value;
			}
		}
	}
	return false;
}

void searchArray::initAdventure(int mapWidth, int mapHeight, int mapLevels)
{
	close();
	m_advWidth = std::max(1, mapWidth);
	m_advHeight = std::max(1, mapHeight);
	m_advLevels = std::max(1, mapLevels);
	m_validRectangle.left = 0;
	m_validRectangle.right = m_advWidth;
	m_validRectangle.top = 0;
	m_validRectangle.bottom = m_advHeight;

	long needed = static_cast<long>(m_advLevels) * static_cast<long>(m_advHeight) * static_cast<long>(m_advWidth) * 2L;
	m_cellCapacity = std::max<long>(needed, COMBAT_GRID_CELLS);
	m_cellData = new pathCell[static_cast<size_t>(m_cellCapacity)];
	m_isMoatSlowed = new bool[COMBAT_GRID_CELLS];
	std::memset(m_isMoatSlowed, 0, COMBAT_GRID_CELLS);
}

pathCell * searchArray::getCell(type_point point, bool flying) const
{
	if(!m_cellData || m_advWidth <= 0 || m_advHeight <= 0)
		return nullptr;
	if(point.m_x < 0 || point.m_x >= m_advWidth || point.m_y < 0 || point.m_y >= m_advHeight
		|| point.m_z < 0 || point.m_z >= m_advLevels)
		return nullptr;
	long planeSize = static_cast<long>(m_advWidth) * static_cast<long>(m_advHeight);
	long idx = (static_cast<long>(point.m_z) * 2L + (flying ? 1L : 0L)) * planeSize
		+ static_cast<long>(point.m_y) * static_cast<long>(m_advWidth) + static_cast<long>(point.m_x);
	if(idx < 0 || idx >= m_cellCapacity)
		return nullptr;
	return &m_cellData[idx];
}

long searchArray::getDangerValue(type_point point) const
{
	if(!m_dangerZones || !checkPointInBounds(point))
		return 0;
	return getDangerCell(m_dangerZones, point);
}

void searchArray::clearAdventure(long flyLevel, long startZ, long stopZ)
{
	m_queue.clear();
	m_result.clear();
	m_visitedPoints.clear();

	long width = m_validRectangle.right - m_validRectangle.left;
	if(width <= 0 || !m_cellData)
		return;

	type_point point;
	point.m_x = static_cast<short>(m_validRectangle.left);
	for(point.m_z = static_cast<short>(startZ); point.m_z < stopZ; ++point.m_z)
	{
		for(long fly = 0; fly <= flyLevel; ++fly)
		{
			for(point.m_y = static_cast<short>(m_validRectangle.top); point.m_y < m_validRectangle.bottom; ++point.m_y)
			{
				pathCell * row = getCell(point, fly != 0);
				if(row)
					std::memset(row, 0, static_cast<size_t>(width) * sizeof(pathCell));
			}
		}
	}
}

void searchArray::boardBoat(const hero * /*currentHero*/, pathCell & cell)
{
	if(m_payTransitionCosts && !cell.m_inBoat)
	{
		cell.m_cost = static_cast<unsigned short>(std::min<long>(65535L, cell.m_cost + cell.m_moveLeft));
		cell.m_moveLeft = static_cast<unsigned short>(std::min<int>(65535, m_seaMovement));
		cell.m_flying = 0;
		cell.m_waterWalking = 0;
	}
	cell.m_inBoat = 1;
	if(pathCell * stored = getCell(cell.m_point, !cell.m_canStop))
		stored->m_inBoat = 1;
}

unsigned char searchArray::enterHostileTrigger(const hero * currentHero, pathCell & cell)
{
	if(cell.m_point != cell.m_monster)
	{
		type_point point = cell.m_point;
		long value = aiValueOfEvent(currentHero, point);
		if(value <= -500000000)
			return 0;
		if(value < 0)
		{
			cell.m_barrierValue += value;
			cell.m_monster = cell.m_point;
		}
	}
	return 1;
}

void searchArray::enterLith(const hero * currentHero, const std::vector<type_point> & list,
	long cellType, type_point excludePos, pathCell & entryPoint, long limit, type_search_type searchType)
{
	if(entryPoint.m_cost > 0 && checkAdjacentMonster(currentHero, entryPoint, searchType))
		return;
	int count = static_cast<int>(list.size());
	if(count <= 0)
		return;
	type_point monster;
	long barrierValue = 0;
	if(searchType >= const_AI_search && cellType != LITH_TWOWAY)
	{
		for(int i = 0; i < count; ++i)
		{
			type_point exitPoint = list[static_cast<size_t>(i)];
			if(exitPoint == excludePos)
				continue;
			NewmapCell * cell = g_game->getCell(exitPoint);
			if(cell && cell->m_type == cellType && cell->m_isTrigger)
			{
				if(g_game->findAdjacentMonster(exitPoint, monster, entryPoint.m_monster))
				{
					long value = aiValueOfEvent(currentHero, monster);
					if(value <= -500000000)
						return;
					if(barrierValue > value)
						barrierValue = value;
				}
			}
		}
	}

	pathCell exitCell = entryPoint;
	for(int i = 0; i < count; ++i)
	{
		type_point exitPoint = list[static_cast<size_t>(i)];
		if(exitPoint == excludePos)
			continue;
		NewmapCell * cell = g_game->getCell(exitPoint);
		if(!cell)
			continue;
		if(cell->m_type == HERO)
		{
			const hero * h = g_game->getHero(cell->m_extraInfo);
			if(h && g_game->onSameTeam(h->m_owner, currentHero->m_owner))
				continue;
		}
		else if(cell->m_type != cellType || !cell->m_isTrigger)
		{
			continue;
		}
		monster = entryPoint.m_monster;
		if(searchType >= const_AI_search && cellType != LITH_TWOWAY)
			g_game->findAdjacentMonster(exitPoint, monster, entryPoint.m_monster);

		exitCell.m_point = exitPoint;
		if(cellType == WHIRLPOOL)
		{
			barrierValue -= 500;
			exitCell.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, entryPoint.m_adjustedCost + (count - 1) * 16));
		}
		else
		{
			exitCell.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, entryPoint.m_adjustedCost + (count - 1) * 100));
		}
		pushPoint(entryPoint, exitCell, entryPoint.m_direction, 0, limit,
			entryPoint.m_barrierValue + barrierValue, monster, cell->m_type == HERO);
	}
}

void searchArray::enterGate(const pathCell & cell, long limit)
{
	type_point exitPoint = g_game->getUndergroundGateExit(cell.m_point);
	if(!exitPoint.isValid())
		return;
	NewmapCell * exitMapCell = g_game->getCell(exitPoint);
	if(!exitMapCell)
		return;
	pathCell exitCell = cell;
	exitCell.m_point = exitPoint;
	pushPoint(cell, exitCell, cell.m_direction, 0, limit, cell.m_barrierValue, cell.m_monster,
		exitMapCell->m_type == HERO);
}

void searchArray::enterTown(const hero * currentHero, long startTown, const pathCell & currentPathCell,
	long limit, type_search_type searchType)
{
	const town * ourTown = g_game->getTown(startTown);
	if(!ourTown || !g_game->onSameTeam(ourTown->m_owner, currentHero->m_owner))
		return;
	if(ourTown->m_type != TOWN_INFERNO)
		return;
	long barrierValue = 0;
	int gates = 0;
	const int * cost = ourTown->getBuildCostArray(EXTRA_1_ID);
	playerData * player = currentHero->getPlayer();
	if(!player)
		return;
	if(searchType == const_AI_search)
	{
		gates = 2;
		for(int i = 0; i < NUM_RESOURCES; ++i)
		{
			if(cost[i] > 0)
			{
				gates = min(gates, static_cast<int>(player->m_resources[i] / cost[i]));
				if(!gates)
					break;
			}
		}
	}
	if(!ourTown->hasBuilding(EXTRA_1_ID, true))
	{
		if(!ourTown->canBuild(EXTRA_1_ID) || !gates)
			return;
		barrierValue = -aiResourceCost(player, cost);
		--gates;
	}
	for(int i = 0; i < player->m_numTowns; ++i)
	{
		int townId = player->m_townIds[i];
		if(townId == startTown)
			continue;
		const town * otherTown = g_game->getTown(townId);
		if(!otherTown || otherTown->m_type != TOWN_INFERNO || otherTown->m_visitingHeroId >= 0)
			continue;
		pathCell newCell = currentPathCell;
		if(!otherTown->hasBuilding(EXTRA_1_ID, true))
		{
			if(!otherTown->canBuild(EXTRA_1_ID) || !gates)
				continue;
			newCell.m_barrierValue -= aiResourceCost(player, cost);
		}
		newCell.m_point = otherTown->getLocation();
		newCell.m_castleGate = 1;
		pushPoint(currentPathCell, newCell, 0, 0, limit,
			newCell.m_barrierValue + barrierValue, newCell.m_monster, 0);
	}
}

bool searchArray::enterTrigger(const hero * currentHero, pathCell & cell, long limit, type_search_type searchType)
{
	NewmapCell * mapCell = g_game->getCell(cell.m_point);
	if(!mapCell)
		return false;
	int type = mapCell->m_type;
	if(searchType == const_normal_search && type != GARRISON && type != BORDER_GATE)
		return false;

	switch(type)
	{
	case BORDER_GUARD:
		if(searchType < const_AI_search)
			return false;
		[[fallthrough]];
	case BORDER_GATE:
		if(mapCell->m_objectIndex >= 0 && mapCell->m_objectIndex < 8)
			return (g_game->m_borderTentVisitFlags[mapCell->m_objectIndex] & ctx().curPlayerBit) != 0;
		return false;

	case QUEST_GUARD:
		if(searchType < const_AI_search)
			return false;
		if(mapCell->m_questGuardExpired)
			return false;
		if(!mapCell->playerKnowsCell(currentHero->m_owner))
			return true;
		if(!mapCell->m_questGuardSatisfied)
			return false;
		cell.m_barrierValue -= mapCell->m_questGuardPayment;
		return true;

	case HERO:
	{
		const hero * other = g_game->getHero(mapCell->m_extraInfo);
		if(other && g_game->onSameTeam(other->m_owner, currentHero->m_owner))
			return false;
		return searchType == const_AI_enemy_search || searchType >= const_AI_search;
	}

	case GARRISON:
	{
		garrison * currentGarrison = g_game->getGarrison(mapCell->m_extraInfo);
		if(currentGarrison && g_game->onSameTeam(currentGarrison->m_playerOwner, currentHero->m_owner))
			return true;
		[[fallthrough]];
	}
	case MONSTER:
		return searchType >= const_AI_search;

	case BOAT:
		if(cell.m_inBoat || searchType < const_AI_search)
			return false;
		boardBoat(currentHero, cell);
		return true;

	case UNDERGROUND_GATE:
		if(searchType < const_AI_enemy_search)
			return false;
		if(cell.m_cost > 0 && checkAdjacentMonster(currentHero, cell, searchType))
			return false;
		enterGate(cell, limit);
		return false;

	case LITH_ONEWAY_ENTRANCE:
		if(searchType < const_AI_enemy_search)
			return false;
		enterLith(currentHero, g_game->getTeleportExits(mapCell->m_teleportChannel, true, false, cell.m_point),
			LITH_ONEWAY_EXIT, type_point(-1, -1, -1), cell, limit, searchType);
		return false;

	case LITH_TWOWAY:
		if(searchType < const_AI_enemy_search)
			return false;
		enterLith(currentHero, g_game->getTeleportExits(mapCell->m_teleportChannel, false, false, cell.m_point),
			LITH_TWOWAY, cell.m_point, cell, limit, searchType);
		return false;

	case WHIRLPOOL:
		if(searchType < const_AI_enemy_search)
			return false;
		enterLith(currentHero, g_game->getTeleportExits(-1, false, true, cell.m_point),
			WHIRLPOOL, cell.m_point, cell, limit, searchType);
		return false;

	case TOWN:
		if(searchType < const_AI_enemy_search)
			return false;
		if(checkAdjacentMonster(currentHero, cell, searchType))
			return false;
		enterTown(currentHero, mapCell->m_extraInfo, cell, limit, searchType);
		return true;

	default:
		if(type >= 0 && type < ADVENTURE_OBJECT_TRAIT_COUNT)
			return akAdvObjectTypeTraits[type].m_blocksLanding == 0;
		return true;
	}
}

void searchArray::checkTownPortal(const hero * currentHero, const pathCell & startCell, long maxMobility)
{
	if(!currentHero->spellIsAvailable(SPELL_TOWN_PORTAL))
		return;
	if(currentHero->m_mana < currentHero->getManaCost(SPELL_TOWN_PORTAL) + 20)
		return;
	if(startCell.m_inBoat)
		return;

	std::vector<type_point> destinations;
	playerData * player = currentHero->getPlayer();
	if(!player)
		return;

	if(currentHero->getSpellLevel(SPELL_TOWN_PORTAL) >= eMasteryAdvanced)
	{
		for(int i = 0; i < player->m_numTowns; ++i)
		{
			town * currentTown = g_game->getTown(player->m_townIds[i]);
			if(currentTown && currentTown->m_visitingHeroId < 0)
				destinations.push_back(currentTown->getLocation());
		}
	}
	else
	{
		town * closestTown = nullptr;
		long closest = 0;
		for(int i = 0; i < player->m_numTowns; ++i)
		{
			town * currentTown = g_game->getTown(player->m_townIds[i]);
			if(!currentTown || currentTown->m_z != startCell.m_point.m_z)
				continue;
			int dy = currentTown->m_y - startCell.m_point.m_y;
			int dx = currentTown->m_x - startCell.m_point.m_x;
			int dist = dx * dx + dy * dy;
			if(!closestTown || dist < closest)
			{
				closestTown = currentTown;
				closest = dist;
			}
		}
		if(!closestTown || closestTown->m_visitingHeroId >= 0)
			return;
		destinations.push_back(closestTown->getLocation());
	}

	int cost = currentHero->getSpellLevel(SPELL_TOWN_PORTAL) == eMasteryExpert ? 200 : 300;
	for(const auto & dst : destinations)
	{
		pathCell newCell = startCell;
		newCell.m_point = dst;
		newCell.m_townPortal = 1;
		int distance = std::abs(newCell.m_point.m_z - startCell.m_point.m_z) * (g_mapWidth + g_mapHeight) / 2
			+ std::abs(newCell.m_point.m_x - startCell.m_point.m_x)
			+ std::abs(newCell.m_point.m_y - startCell.m_point.m_y);
		newCell.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, newCell.m_adjustedCost + (distance + 4) * 50));
		pushPoint(startCell, newCell, 0, cost, maxMobility, 0, startCell.m_monster, 0);
	}
}

void searchArray::enterStartTrigger(const hero * currentHero, const pathCell * startCell,
	long maxMobility, type_search_type searchType)
{
	NewmapCell * mapCell = g_game->getCell(startCell->m_point);
	if(mapCell && mapCell->m_isTrigger
		&& (mapCell->m_type == LITH_ONEWAY_ENTRANCE || mapCell->m_type == LITH_TWOWAY || mapCell->m_type == UNDERGROUND_GATE))
	{
		pathCell triggerCell = *startCell;
		triggerCell.m_startAtTrigger = 1;
		triggerCell.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, triggerCell.m_adjustedCost + 50));
		enterTrigger(currentHero, triggerCell, maxMobility, searchType);
	}
}

void searchArray::pushPoint(const pathCell & oldCell, pathCell & point,
	int direction, int moveCost, int limit, long barrierValue, type_point monster, int isTrigger)
{
	long cost = oldCell.m_cost + moveCost;
	long adjustedCost = static_cast<long>(point.m_adjustedCost) - static_cast<long>(point.m_cost) + cost;

	if(!checkPointInBounds(point.m_point))
		return;
	if(point.m_point.m_x < m_validRectangle.left || point.m_point.m_x >= m_validRectangle.right
		|| point.m_point.m_y < m_validRectangle.top || point.m_point.m_y >= m_validRectangle.bottom)
		return;

	point.m_lastPoint = oldCell.m_point;
	point.m_lastCanStop = oldCell.m_canStop;
	if(point.m_dimensionDoor)
	{
		if(point.m_canStop && isTrigger)
			return;
		if(!oldCell.m_canStop)
		{
			point.m_lastPoint = oldCell.m_lastPoint;
			point.m_lastCanStop = 1;
		}
		long deltaX = point.m_point.m_x - point.m_lastPoint.m_x;
		long deltaY = point.m_point.m_y - point.m_lastPoint.m_y;
		if(std::abs(deltaX) > 9 || std::abs(deltaY) > 8)
			return;
		point.m_deltaX = static_cast<int>(deltaX);
		point.m_deltaY = static_cast<int>(deltaY);
	}
	else
	{
		point.m_deltaX = 0;
		point.m_deltaY = 0;
	}

	long danger = 0;
	if(m_dangerZones != nullptr)
	{
		danger = getDangerCell(m_dangerZones, point.m_point);
		if(cost > m_thisTurnsMovement)
		{
			danger = min(oldCell.m_dangerValue, danger);
			if(danger <= -500000000)
				return;
		}
	}

	pathCell * cell = getCell(point.m_point, !point.m_canStop);
	if(!cell)
		return;

	unsigned char cheaper = 0;
	long key = barrierValue;
	if(cost > m_thisTurnsMovement)
		key = danger + barrierValue;

	if(cell->m_visited)
	{
		long comparisonKey = cell->m_barrierValue;
		if(cell->m_cost > m_thisTurnsMovement)
			comparisonKey += cell->m_dangerValue;
		if(comparisonKey > key)
			return;
		if(comparisonKey < key)
			cheaper = 1;
		else if(adjustedCost >= cell->m_adjustedCost)
			return;
	}

	if(cost > limit && limit > 0 && !cheaper)
	{
		m_limitReached = 1;
		return;
	}

	if(cell->m_visited)
	{
		point.m_magicForbidden = cell->m_magicForbidden;
	}
	else
	{
		point.m_magicForbidden = 0;
		if(m_canCastTeleport || m_canSummonBoat || m_canCastFlight || m_canCastWaterWalk)
		{
			NewmapCell * mapCell = g_game->getCell(point.m_point);
			int special = mapCell ? mapCell->getSpecialTerrain() : -1;
			if(special == CURSED_GROUND || special == GARRISON)
				point.m_magicForbidden = 1;
		}
	}

	if(m_queue.size() >= 500)
		m_queue.pop_back();

	int upper = static_cast<int>(m_queue.size());
	int lower = 0;
	int middle = (upper + lower) >> 1;
	while(upper > lower)
	{
		long comparisonKey = m_queue[static_cast<size_t>(middle)].m_barrierValue;
		if(m_queue[static_cast<size_t>(middle)].m_cost > m_thisTurnsMovement)
			comparisonKey += m_queue[static_cast<size_t>(middle)].m_dangerValue;
		if(comparisonKey < key)
			lower = middle + 1;
		else if(comparisonKey > key)
			upper = middle;
		else if(adjustedCost < m_queue[static_cast<size_t>(middle)].m_adjustedCost)
			lower = middle + 1;
		else
			upper = middle;
		middle = (upper + lower) >> 1;
	}

	point.m_direction = static_cast<unsigned int>(direction & 0xf);
	point.m_cost = static_cast<unsigned short>(std::clamp<long>(cost, 0, 65535));
	point.m_adjustedCost = static_cast<unsigned short>(std::clamp<long>(adjustedCost, 0, 65535));
	point.m_barrierValue = barrierValue;
	point.m_dangerValue = danger;
	point.m_isTrigger = isTrigger ? 1u : 0u;
	point.m_monster = monster;
	point.m_visited = 1;

	if(middle >= static_cast<int>(m_queue.size()))
		m_queue.push_back(point);
	else
		m_queue.insert(m_queue.begin() + middle, point);

	if(!cell->m_visited && point.m_canStop)
		m_visitedPoints.push_back(cell);

	*cell = point;
}

void searchArray::testPossibleDirections(const hero * currentHero, pathCell & source,
	long turnMobility, long maxMobility, bool adjacentMonster, type_point monsterLocation,
	TSkillMastery pathfinding, type_search_type searchType, TTerrainType nativeTerrain)
{
	const NewmapCell * const srcCell = g_game->getCell(source.m_point);
	if(!srcCell)
		return;
	int sourceTerrain = srcCell->m_groundSet;
	unsigned char hasNomad = currentHero->m_army.getCreatureTotal(CREATURE_NOMAD) > 0 ? 1 : 0;

	pathCell dest;
	for(long direction = 0; direction < MAP_DIRECTION_COUNT; ++direction)
	{
		dest = source;
		dest.m_point.m_x = static_cast<short>(source.m_point.m_x + g_normalDirTable[direction].m_x);
		dest.m_point.m_y = static_cast<short>(source.m_point.m_y + g_normalDirTable[direction].m_y);
		if(!checkPointInBounds(dest.m_point))
			continue;
		if(adjacentMonster && dest.m_point != monsterLocation)
			continue;

		NewmapCell * destCell = g_game->getCell(dest.m_point);
		if(!destCell)
			continue;
		const int terrain = destCell->m_groundSet;
		unsigned char teleportRequired = 0;
		unsigned char flyingRequired = 0;
		unsigned char waterWalkingRequired = 0;
		dest.m_canStop = 1;
		if(source.m_dimensionDoor && source.m_canStop)
			dest.m_dimensionDoor = 0;

		long cost;
		if(terrain == eTerrainRock)
		{
			cost = 0;
			teleportRequired = 1;
			dest.m_canStop = 0;
			dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 100));
		}
		else if(dest.m_dimensionDoor)
		{
			cost = 0;
			dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 100));
		}
		else if(source.m_inBoat)
		{
			cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
				pathfinding, 0, -1, -1, -1, hasNomad);
		}
		else
		{
			cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
				pathfinding, destCell->m_roadSet,
				dest.m_flying ? m_flightLevel : -1,
				dest.m_waterWalking ? m_waterWalkLevel : -1,
				nativeTerrain, hasNomad);
		}

		if(cost <= source.m_moveLeft)
		{
			dest.m_moveLeft = static_cast<unsigned short>(source.m_moveLeft - cost);
		}
		else
		{
			if(!source.m_canStop)
				continue;
			dest.m_moveLeft = static_cast<unsigned short>(std::min<int>(65535, source.m_inBoat ? m_seaMovement : m_landMovement));
			if(dest.m_flying || dest.m_waterWalking)
				cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
					pathfinding, destCell->m_roadSet, -1, -1, nativeTerrain, hasNomad);
			dest.m_flying = 0;
			dest.m_waterWalking = 0;
		}

		if(!destCell->m_passable)
		{
			flyingRequired = 1;
			dest.m_canStop = 0;
		}

		const playerData * curPlayer = ctx().currentPlayerPtr;
		if(!(getMapExtraFlags(dest.m_point) & ctx().curPlayerBit)
			&& searchType != const_AI_enemy_search
			&& curPlayer
			&& (curPlayer->isHuman()
				|| (!(getMapExtraFlags(source.m_point) & ctx().curPlayerBit) && curPlayer->m_numTowns > 0)))
		{
			flyingRequired = 1;
			dest.m_canStop = 0;
		}

		if(destCell->m_type == SANCTUARY && destCell->m_isTrigger && searchType == const_AI_enemy_search)
		{
			flyingRequired = 1;
			dest.m_canStop = 0;
		}

		if(((1 << direction) & 0x83) && srcCell->m_isTrigger
			&& srcCell->m_type >= 0 && srcCell->m_type < ADVENTURE_OBJECT_TRAIT_COUNT
			&& akAdvObjectTypeTraits[srcCell->m_type].m_enterableFromNorth == 0)
			flyingRequired = 1;
		if(((1 << direction) & 0x38) && destCell->m_isTrigger
			&& destCell->m_type >= 0 && destCell->m_type < ADVENTURE_OBJECT_TRAIT_COUNT
			&& akAdvObjectTypeTraits[destCell->m_type].m_enterableFromNorth == 0)
			continue;

		if(terrain == eTerrainWater)
		{
			if(source.m_inBoat)
			{
				if(destCell->m_type == BOAT && destCell->m_isTrigger)
				{
					teleportRequired = 1;
					dest.m_canStop = 0;
				}
				if(sourceTerrain == eTerrainWater
					&& g_normalDirTable[direction].m_x != 0
					&& g_normalDirTable[direction].m_y != 0)
				{
					type_point corner1 = source.m_point;
					type_point corner2 = source.m_point;
					corner1.m_x = static_cast<short>(corner1.m_x + g_normalDirTable[direction].m_x);
					corner2.m_y = static_cast<short>(corner2.m_y + g_normalDirTable[direction].m_y);
					const NewmapCell * c1 = g_game->getCell(corner1);
					const NewmapCell * c2 = g_game->getCell(corner2);
					if(!c1 || c1->m_groundSet != eTerrainWater || !c2 || c2->m_groundSet != eTerrainWater)
						teleportRequired = 1;
				}
			}
			else
			{
				if(!(destCell->m_isTrigger
					&& (destCell->m_type == HERO || destCell->m_type == BOAT || destCell->m_type == SHIPWRECK)))
				{
					if(destCell->m_isTrigger)
						flyingRequired = 1;
					else
						waterWalkingRequired = 1;
					dest.m_canStop = 0;
				}
				if(source.m_dimensionDoor)
				{
					teleportRequired = 1;
					dest.m_canStop = 0;
				}
			}
		}
		else if(source.m_inBoat)
		{
			if(source.m_dimensionDoor)
			{
				teleportRequired = 1;
				dest.m_canStop = 0;
			}
			if(destCell->m_isCoast || destCell->m_type == ANCHOR_POINT)
			{
				if(dest.m_canStop && searchType >= const_AI_search)
				{
					cost = (source.m_moveLeft < cost) ? (source.m_moveLeft + m_seaMovement) : source.m_moveLeft;
					dest.m_moveLeft = static_cast<unsigned short>(std::min<int>(65535, m_landMovement));
					dest.m_inBoat = 0;
					dest.m_flying = 0;
					dest.m_waterWalking = 0;
				}
			}
			else
			{
				teleportRequired = 1;
				dest.m_canStop = 0;
			}
		}

		if(destCell->m_isTrigger && searchType >= const_AI_search
			&& (destCell->m_type == HERO || destCell->m_type == GARRISON || destCell->m_type == MONSTER)
			&& !enterHostileTrigger(currentHero, dest))
		{
			flyingRequired = 1;
			dest.m_canStop = 0;
		}
		else if(!flyingRequired && !teleportRequired && searchType >= const_AI_search
			&& checkAdjacentMonster(currentHero, dest, searchType))
		{
			flyingRequired = 1;
			dest.m_canStop = 0;
		}

		if(teleportRequired && !dest.m_dimensionDoor)
		{
			if(!m_canCastTeleport || !source.m_canStop || source.m_magicForbidden)
				continue;
			dest.m_dimensionDoor = 1;
			dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 500));
			cost = currentHero->getSpellLevel(SPELL_DIMENSION_DOOR) == eMasteryExpert ? 200 : 300;
		}

		if(flyingRequired && !dest.m_flying && !dest.m_dimensionDoor)
		{
			if(!source.m_canStop || source.m_magicForbidden || (!m_canCastFlight && !m_canCastTeleport))
				continue;
			dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 500));
			if(m_canCastTeleport)
			{
				dest.m_dimensionDoor = 1;
				cost = currentHero->getSpellLevel(SPELL_DIMENSION_DOOR) == eMasteryExpert ? 200 : 300;
			}
			else
			{
				if(source.m_inBoat)
					continue;
				dest.m_flying = 1;
				cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
					pathfinding, destCell->m_roadSet, m_flightLevel,
					dest.m_waterWalking ? m_waterWalkLevel : -1, nativeTerrain, hasNomad);
				dest.m_moveLeft = static_cast<unsigned short>(std::max<long>(0, m_landMovement - cost));
			}
		}

		if(waterWalkingRequired && !dest.m_flying && !dest.m_waterWalking && !dest.m_dimensionDoor)
		{
			if(!source.m_canStop)
				continue;
			if(!destCell->m_isTrigger && ((m_canSummonBoat && !source.m_magicForbidden) || destCell->m_canBuildShip))
			{
				pathCell boatCell = dest;
				boatCell.m_inBoat = 1;
				boatCell.m_canStop = 1;
				long boatCost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
					pathfinding, 0, -1, -1, -1, hasNomad);
				boatCell.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, boatCell.m_adjustedCost + 500));
				if(!(m_canSummonBoat && !source.m_magicForbidden))
					boatCell.m_barrierValue += aiGetShipCost(currentHero, boatCell.m_point);
				if(m_payTransitionCosts)
				{
					boatCost = (source.m_moveLeft < boatCost) ? (source.m_moveLeft + m_landMovement) : source.m_moveLeft;
					boatCell.m_moveLeft = static_cast<unsigned short>(std::min<int>(65535, m_seaMovement));
					boatCell.m_flying = 0;
					boatCell.m_waterWalking = 0;
				}
				pushPoint(source, boatCell, static_cast<int>(direction), static_cast<int>(boatCost),
					maxMobility, boatCell.m_barrierValue, boatCell.m_monster, 0);
			}
			if(source.m_magicForbidden)
				continue;
			if(!m_canCastTeleport && !(m_canCastFlight && !source.m_inBoat) && !(m_canCastWaterWalk && !source.m_inBoat))
				continue;
			if(m_canCastTeleport)
			{
				dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 500));
				dest.m_dimensionDoor = 1;
				cost = currentHero->getSpellLevel(SPELL_DIMENSION_DOOR) == eMasteryExpert ? 200 : 300;
			}
			else if(m_flightLevel <= m_waterWalkLevel)
			{
				if(!currentHero->isWieldingArtifact(ARTIFACT_BOOTS_OF_LEVITATION))
					dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 500));
				dest.m_waterWalking = 1;
				cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
					pathfinding, destCell->m_roadSet, dest.m_flying ? m_flightLevel : -1,
					m_waterWalkLevel, nativeTerrain, hasNomad);
				dest.m_moveLeft = static_cast<unsigned short>(std::max<long>(0, m_landMovement - cost));
			}
			else
			{
				if(!currentHero->isWieldingArtifact(ARTIFACT_ANGEL_WINGS))
					dest.m_adjustedCost = static_cast<unsigned short>(std::min<long>(65535L, dest.m_adjustedCost + 500));
				dest.m_flying = 1;
				cost = calcTerrainCost(srcCell, static_cast<int>(direction), static_cast<int>(turnMobility),
					pathfinding, destCell->m_roadSet, m_flightLevel,
					dest.m_waterWalking ? m_waterWalkLevel : -1, nativeTerrain, hasNomad);
				dest.m_moveLeft = static_cast<unsigned short>(std::max<long>(0, m_landMovement - cost));
			}
		}

		bool destBlocks = (destCell->m_type >= 0 && destCell->m_type < ADVENTURE_OBJECT_TRAIT_COUNT)
			&& akAdvObjectTypeTraits[destCell->m_type].m_blocksLanding != 0;
		if(source.m_canStop || !destCell->m_isTrigger || (!destBlocks && destCell->m_type != TOWN))
			pushPoint(source, dest, static_cast<int>(direction), static_cast<int>(cost), maxMobility,
				dest.m_barrierValue, dest.m_monster, destCell->m_isTrigger);
		if((dest.m_flying || dest.m_dimensionDoor) && destCell->m_isTrigger && dest.m_canStop)
		{
			dest.m_canStop = 0;
			pushPoint(source, dest, static_cast<int>(direction), static_cast<int>(cost), maxMobility,
				dest.m_barrierValue, dest.m_monster, 0);
		}
	}
}

void searchArray::seedPosition(hero * currentHero, type_point start, type_point target,
	int maxMobility, unsigned char isBoat, type_search_type searchType,
	int curTempMobility, unsigned char seedContinuation)
{
	if(!currentHero || !g_game || !g_game->m_worldMap)
		return;
	ensureAdventureTablesInitialized();

	TSkillMastery pathfinding = currentHero->getSecondarySkill(eSecSkillPathfinding);
	m_thisTurnsMovement = curTempMobility;
	m_limitReached = 0;
	m_payTransitionCosts = 0;
	m_canSummonBoat = 0;
	m_canCastTeleport = 0;
	m_canCastFlight = 0;
	m_canCastWaterWalk = 0;
	m_landMovement = currentHero->getMobility(0);
	m_seaMovement = currentHero->getMobility(1);
	m_flightLevel = currentHero->m_flightLevel > eMasteryNone ? static_cast<int>(currentHero->m_flightLevel) : -1;
	m_waterWalkLevel = currentHero->m_waterWalkLevel > eMasteryNone ? static_cast<int>(currentHero->m_waterWalkLevel) : -1;

	if(currentHero->isWieldingArtifact(ARTIFACT_ANGEL_WINGS))
		m_flightLevel = eMasteryExpert;
	if(currentHero->isWieldingArtifact(ARTIFACT_BOOTS_OF_LEVITATION))
		m_waterWalkLevel = eMasteryExpert;

	unsigned char flying = (m_flightLevel > eMasteryInvalid && !isBoat) ? 1 : 0;
	unsigned char waterWalking = (m_waterWalkLevel > eMasteryInvalid && !isBoat) ? 1 : 0;

	if(searchType >= const_AI_search)
	{
		m_payTransitionCosts = 1;
		if(searchType == const_AI_search)
		{
			if(currentHero->spellIsAvailable(SPELL_DIMENSION_DOOR)
				&& currentHero->getManaCost(SPELL_DIMENSION_DOOR) + 20 <= currentHero->m_mana)
				m_canCastTeleport = 1;

			m_canSummonBoat = checkSummonBoatHelper(currentHero);

			if(currentHero->isWieldingArtifact(ARTIFACT_ANGEL_WINGS))
			{
				m_canCastFlight = 1;
			}
			else if(currentHero->spellIsAvailable(SPELL_FLY)
				&& currentHero->getManaCost(SPELL_FLY) + 20 <= currentHero->m_mana)
			{
				m_canCastFlight = 1;
				m_flightLevel = static_cast<int>(currentHero->getSpellLevel(SPELL_FLY));
			}

			if(currentHero->isWieldingArtifact(ARTIFACT_BOOTS_OF_LEVITATION))
			{
				m_canCastWaterWalk = 1;
			}
			else if(currentHero->spellIsAvailable(SPELL_WATER_WALK)
				&& currentHero->getManaCost(SPELL_WATER_WALK) + 20 <= currentHero->m_mana)
			{
				m_canCastWaterWalk = 1;
				m_waterWalkLevel = static_cast<int>(currentHero->getSpellLevel(SPELL_WATER_WALK));
			}
		}
	}

	int mapW = g_mapWidth;
	int mapH = g_mapHeight;
	int mapL = g_game->getNumMapLevels();
	if(!m_cellData || m_advWidth != mapW || m_advHeight != mapH || m_advLevels != mapL)
		initAdventure(mapW, mapH, mapL);

	if(!seedContinuation)
	{
		int flyLevel;
		if(searchType == const_normal_search)
			flyLevel = (m_waterWalkLevel > eMasteryInvalid || m_flightLevel > eMasteryInvalid) ? 1 : 0;
		else
			flyLevel = (m_waterWalkLevel > eMasteryInvalid || m_flightLevel > eMasteryInvalid
				|| m_canCastTeleport || m_canCastFlight || m_canCastWaterWalk) ? 1 : 0;
		clearAdventure(flyLevel, 0, mapL);
	}

	type_point monster(0xff, 0xff, -1);
	pathCell cell;

	if(!seedContinuation)
	{
		cell.m_point = start;
		cell.m_inBoat = isBoat ? 1u : 0u;
		cell.m_cost = 0;
		cell.m_dangerValue = 0;
		cell.m_townPortal = 0;
		cell.m_dimensionDoor = 0;
		cell.m_castleGate = 0;
		cell.m_startAtTrigger = 0;
		cell.m_flying = flying;
		cell.m_waterWalking = waterWalking;
		cell.m_moveLeft = static_cast<unsigned short>(std::clamp(curTempMobility, 0, 65535));
		cell.m_canStop = 1;
		cell.m_lastPoint = type_point(-1, -1, -1);
		cell.m_adjustedCost = 0;

		pushPoint(cell, cell, 2, 0, maxMobility, 0, monster, 0);

		if(searchType >= const_AI_enemy_search)
		{
			int startTown = g_game->getTownId(cell.m_point.m_x, cell.m_point.m_y, cell.m_point.m_z);
			if(startTown >= 0)
				enterTown(currentHero, startTown, cell, maxMobility, searchType);
			else
				enterStartTrigger(currentHero, &cell, maxMobility, searchType);
		}
		if(searchType == const_AI_search)
			checkTownPortal(currentHero, cell, maxMobility);
	}

	TTerrainType nativeTerrain = currentHero->m_army.getNativeTerrain();

	while(!m_queue.empty())
	{
		cell = m_queue.back();
		m_queue.pop_back();
		pathCell * stored = getCell(cell.m_point, !cell.m_canStop);
		if(!stored)
			continue;
		cell = *stored;

		if(!m_queue.empty())
		{
			const pathCell & nextCell = m_queue.back();
			if(nextCell.m_point == cell.m_point && nextCell.m_canStop == cell.m_canStop)
				continue;
		}

		cell.m_townPortal = 0;
		cell.m_castleGate = 0;
		cell.m_startAtTrigger = 0;
		long turnMobility = curTempMobility - static_cast<long>(cell.m_cost);

		if(cell.m_isTrigger)
		{
			if(!enterTrigger(currentHero, cell, maxMobility, searchType))
				continue;
		}

		if(cell.m_inBoat)
		{
			const NewmapCell * curMapCell = g_game->getCell(cell.m_point);
			if(!curMapCell || curMapCell->m_groundSet != eTerrainWater)
				continue;
		}

		bool adjacentMonster = false;
		if(!cell.m_flying && !cell.m_dimensionDoor
			&& searchType < const_AI_search
			&& (getMapExtraFlags(cell.m_point) & MAP_EXTRA_MONSTER)
			&& cell.m_point != start
			&& g_game->findAdjacentMonster(cell.m_point, monster, cell.m_monster))
		{
			adjacentMonster = true;
		}

		testPossibleDirections(currentHero, cell, turnMobility, maxMobility, adjacentMonster,
			monster, pathfinding, searchType, nativeTerrain);

		if(target.isValid())
		{
			pathCell * targetCell = getCell(target, false);
			if(targetCell && targetCell->m_visited)
				return;
		}
	}
}

int searchArray::buildPath(const hero * currentHero, long limit)
{
	if(!currentHero)
		return 0;
	type_point source(currentHero->m_x, currentHero->m_y, currentHero->m_z);
	type_point dest = currentHero->m_pathTarget;
	bool flying = false;
	int previousCost = 0x30d400;
	m_result.clear();

	while(dest != source)
	{
		if(!checkPointInBounds(dest))
		{
			m_result.clear();
			break;
		}
		pathCell * currentPathCell = getCell(dest, flying);
		if(!currentPathCell || currentPathCell->m_adjustedCost > previousCost
			|| currentPathCell->m_point != dest || !currentPathCell->m_visited)
		{
			m_result.clear();
			break;
		}
		previousCost = currentPathCell->m_adjustedCost;

		if(currentPathCell->m_cost <= limit)
			m_result.push_back(currentPathCell);

		if(currentPathCell->m_lastPoint == dest)
		{
			m_result.clear();
			break;
		}

		dest = currentPathCell->m_lastPoint;
		flying = !currentPathCell->m_lastCanStop;
	}

	return static_cast<int>(m_result.size());
}

std::vector<type_point> searchArray::extractPathPoints(type_point dest) const
{
	std::vector<type_point> points;
	if(!checkPointInBounds(dest))
		return points;
	bool flying = false;
	int guard = 0;
	while(checkPointInBounds(dest) && guard++ < 512)
	{
		pathCell * c = getCell(dest, flying);
		if(!c || !c->m_visited || c->m_point != dest)
			break;
		points.push_back(dest);
		if(!c->m_lastPoint.isValid() || c->m_lastPoint == dest)
			break;
		dest = c->m_lastPoint;
		flying = !c->m_lastCanStop;
	}
	std::reverse(points.begin(), points.end());
	return points;
}

} // namespace RetailAI::shadow
