/*
 * RetailPath.cpp, part of VCMI engine
 *
 * Direct port of retail HoMM3 combat hex geometry and BFS/Dijkstra combat
 * pathfinding from homm3-decomp/src/path.cpp and src/findpath.cpp.
 */
#include "StdInc.h"
#include "RetailShadowCore.h"

namespace RetailAI::shadow
{

#define g_combatManager (::RetailAI::shadow::ctx().combatManagerPtr)
#define g_searchArray (::RetailAI::shadow::ctx().searchArrayPtr)
#define g_game (::RetailAI::shadow::ctx().gamePtr)
#define g_mapWidth (::RetailAI::shadow::ctx().mapWidth)
#define g_mapHeight (::RetailAI::shadow::ctx().mapHeight)

// ============================================================================
// Ported from homm3-decomp/src/path.cpp
// ============================================================================

int army::findPath(int fpTargetCellIndex, int /*maxMoves*/, unsigned char moveUnlimited, unsigned char /*literalTarget*/)
{
	if(!combatManager::validHex(fpTargetCellIndex))
		return 0;
	int moves;
	if(!g_combatManager->m_creaturePlacement && !moveUnlimited)
		moves = getSpeed();
	else
		moves = 99;
	if(getSpellTime(SPELL_BIND))
		moves = 0;
	int groupSide = getControllingSide();
	return g_searchArray->findCombatPath(this, groupSide, fpTargetCellIndex,
		g_combatManager->m_creaturePlacement, moves, -1) ? 1 : 0;
}

unsigned char army::validPath(int destIndex, unsigned char literalTest)
{
	if(!combatManager::validHex(destIndex))
		return 0;
	if(!findPath(destIndex, getSpeed(), 0, literalTest))
		return 0;
	targetCellIndex = destIndex;
	return 1;
}

unsigned army::getAttackMask(int currIndex, int criteria, int literalTargetIndex) const
{
	int testCellIndex = -1;
	unsigned char twoHex = is(creatureDoubleWide) ? 1 : 0;
	unsigned bit = 1;
	unsigned mask = twoHex ? 0u : 0xc0u;
	int dirs = twoHex ? 8 : 6;
	for(int i = 0; i < dirs; i++)
	{
		if(!validAttack(currIndex, i, criteria, literalTargetIndex, &testCellIndex))
			mask |= bit;
		bit <<= 1;
	}
	return mask;
}

int army::validAttack(int currIndex, int direction, int criteria, int literalIndex, int * testCellIndex) const
{
	if(!combatManager::validHex(currIndex))
		return 0;
	int other = currIndex;
	if(is(creatureDoubleWide))
	{
		if(direction == COMBAT_DIRECTION_WIDE_UPPER)
		{
			*testCellIndex = getAdjacentCellIndex(currIndex, m_facing ? 0 : 5);
		}
		else if(direction == COMBAT_DIRECTION_WIDE_LOWER)
		{
			*testCellIndex = getAdjacentCellIndex(currIndex, m_facing ? 2 : 3);
		}
		else
		{
			switch(m_facing)
			{
			case FACING_ATTACKER:
				if(direction >= 3)
					other = getAdjacentCellIndex(currIndex, 4);
				break;
			case FACING_DEFENDER:
				if(direction <= 2)
					other = getAdjacentCellIndex(currIndex, 1);
				break;
			}
			if(other == -1)
				return 0;
			*testCellIndex = getAdjacentCellIndex(other, direction);
		}
	}
	else
	{
		*testCellIndex = getAdjacentCellIndex(currIndex, direction);
	}
	if(!combatManager::validHex(*testCellIndex))
		return 0;
	if(literalIndex != -1 && *testCellIndex != literalIndex)
		return 0;
	hexcell * hc = &g_combatManager->m_cells[*testCellIndex];
	switch(criteria)
	{
	case ATTACK_CRITERIA_SELF:
		if(hc->m_armySide == groupToAttack && hc->m_armySlot == indexToAttack)
			return 1;
		break;
	case ATTACK_CRITERIA_ENEMY:
		if(hc->hasArmy() && isEnemy(hc->getArmy()))
			return 1;
		break;
	case ATTACK_CRITERIA_OCCUPIED:
		if(hc->hasArmy())
			return 1;
		break;
	}
	return 0;
}

int army::getAdjacentCellIndex(int currIndex, int direction) const
{
	if(!combatManager::validHex(currIndex))
		return -1;
	if(direction == COMBAT_DIRECTION_WIDE_UPPER)
		direction = (m_facing == 1) ? 5 : 0;
	else if(direction == COMBAT_DIRECTION_WIDE_LOWER)
		direction = (m_facing == 1) ? 3 : 2;
	if(direction < 0 || direction >= COMBAT_DIRECTION_COUNT)
		return -1;
	return g_combatManager->m_adjacentCells[currIndex][direction];
}

long army::getAdjacentHex(long hex, long direction) const
{
	if(is(creatureDoubleWide))
	{
		if(m_facing == 0)
		{
			if(direction >= 3)
				hex += offsetToFront(-1);
		}
		else if((direction >= 0 && direction <= 2) || direction >= COMBAT_DIRECTION_COUNT)
		{
			hex += offsetToFront(-1);
		}
	}
	return getAdjacentCellIndex(static_cast<int>(hex), static_cast<int>(direction));
}

int getAdjacentCellIndexNoArmy(int currIndex, int direction)
{
	if(!combatManager::validHex(currIndex))
		return -1;
	if(direction == COMBAT_DIRECTION_WIDE_UPPER)
		direction = 5;
	else if(direction == COMBAT_DIRECTION_WIDE_LOWER)
		direction = 3;
	if(direction < 0 || direction >= COMBAT_DIRECTION_COUNT)
		return -1;
	return g_combatManager->m_adjacentCells[currIndex][direction];
}

int oppositeDirection(int direction)
{
	if(direction < COMBAT_DIRECTION_COUNT)
		return (direction + 3) % 6;
	return direction == COMBAT_DIRECTION_WIDE_UPPER
		? COMBAT_DIRECTION_WIDE_LOWER
		: COMBAT_DIRECTION_WIDE_UPPER;
}

int army::getBestDirection(int currIndex, int destIndex, int currMask)
{
	if(!combatManager::validHex(currIndex) || !combatManager::validHex(destIndex))
		return -1;

	int currX = combatManager::gridX(currIndex);
	int currY = combatManager::gridY(currIndex);
	int destX = combatManager::gridX(destIndex);
	int destY = combatManager::gridY(destIndex);
	int up = 0, down = 0, left = 0, right = 0;
	if(destX > currX) right = 1;
	else if(destX != currX) left = 1;
	if(destY > currY) down = 1;
	else if(destY != currY) up = 1;

	auto pick = [&](std::initializer_list<int> order) -> int
	{
		for(int d : order)
			if(!(currMask & (1 << d)))
				return d;
		return -1;
	};

	if(right == left)
	{
		if(up == 1)
		{
			if(currY & 1)
				return pick({5, 0, 4, 1, 3, 2, 6, 7});
			return pick({0, 5, 1, 4, 2, 3, 6, 7});
		}
		else
		{
			if(currY & 1)
				return pick({3, 2, 4, 1, 5, 0, 7, 6});
			return pick({2, 3, 1, 4, 0, 5, 7, 6});
		}
	}
	if(left == 1)
	{
		if(up == 1)   return pick({5, 4, 0, 3, 1, 2, 6, 7});
		if(down == 1) return pick({3, 4, 2, 5, 1, 0, 7, 6});
		return pick({4, 5, 3, 0, 2, 1, 7, 6});
	}
	if(right == 1)
	{
		if(up == 1)   return pick({0, 1, 5, 2, 4, 3, 6, 7});
		if(down == 1) return pick({2, 1, 3, 0, 5, 4, 7, 6});
		return pick({1, 0, 2, 5, 3, 4, 7, 6});
	}
	return -1;
}

// ============================================================================
// Ported combat pathfinding from homm3-decomp/src/findpath.cpp
// ============================================================================

searchArray::searchArray() = default;

searchArray::~searchArray()
{
	close();
}

void searchArray::init()
{
	close();
	int levels = g_game ? g_game->getNumMapLevels() : 1;
	long needed = static_cast<long>(levels) * g_mapHeight * g_mapWidth * 2;
	if(needed < COMBAT_GRID_CELLS)
		needed = COMBAT_GRID_CELLS;
	m_cellCapacity = needed;
	m_cellData = new pathCell[static_cast<size_t>(m_cellCapacity)];
	m_isMoatSlowed = new bool[COMBAT_GRID_CELLS];
	std::memset(m_isMoatSlowed, 0, COMBAT_GRID_CELLS * sizeof(bool));
	m_validRectangle = {0, 0, g_mapWidth, g_mapHeight};
}

void searchArray::close()
{
	delete[] m_cellData;
	m_cellData = nullptr;
	m_cellCapacity = 0;
	delete[] m_isMoatSlowed;
	m_isMoatSlowed = nullptr;
	m_queue.clear();
	m_result.clear();
}

unsigned char searchArray::validMoveAdjacent(const army * currentArmy, int hex)
{
	for(long i = 0; i < COMBAT_DIRECTION_COUNT; i++)
	{
		int adjacent = g_combatManager->m_adjacentCells[hex][i];
		if(combatManager::validHex(adjacent)
			&& g_combatManager->m_cells[adjacent].m_validMove
			&& !isMoat(static_cast<short>(adjacent)))
			return 1;
		if(currentArmy->is(creatureDoubleWide))
		{
			adjacent -= currentArmy->offsetToFront(-1);
			if(combatManager::validHex(adjacent)
				&& g_combatManager->m_cells[adjacent].m_validMove
				&& !isMoat(static_cast<short>(adjacent)))
				return 1;
		}
	}
	return 0;
}

unsigned char searchArray::validMoveAdjacent(const army * currentArmy, const army & enemy)
{
	if(validMoveAdjacent(currentArmy, enemy.m_gridIndex))
		return 1;
	if(enemy.is(creatureDoubleWide) && validMoveAdjacent(currentArmy, enemy.getSecondGridIndex()))
		return 1;
	return 0;
}

void searchArray::seedCombatPosition(const army * thisArmy, long currentGroup, long limit, bool inPlacementPhase, long baseSpeed)
{
	if(m_cellData == nullptr)
		init();
	if(inPlacementPhase)
	{
		baseSpeed = 1000;
		limit = 1000;
	}
	else
	{
		if(baseSpeed < 0)
			baseSpeed = thisArmy->getSpeed();
		if(thisArmy->getSpellTime(SPELL_BIND))
			limit = 0;
	}
	findCombatPath(thisArmy, currentGroup, -1, inPlacementPhase, limit, baseSpeed);

	for(long i = 0; i < COMBAT_GRID_CELLS; i++)
	{
		const pathCell * cell = getHex(i);
		if(cell->m_visited && static_cast<long>(cell->m_cost) <= baseSpeed
			&& cell->m_flightCost == 0
			&& (!inPlacementPhase || !g_combatManager->isOutsidePlacementBoundry(static_cast<int>(currentGroup), static_cast<int>(i))))
		{
			g_combatManager->m_cells[i].m_validMove = 1;
			if(thisArmy->is(creatureDoubleWide) && !thisArmy->is(creatureSiegeWeapon))
			{
				long second = i + thisArmy->offsetToFront(-1);
				if(combatManager::validHex(static_cast<int>(second)) && !combatManager::inInvisibleColumn(static_cast<int>(second)))
				{
					if(inPlacementPhase && g_combatManager->isOutsidePlacementBoundry(static_cast<int>(currentGroup), static_cast<int>(second)))
						g_combatManager->m_cells[i].m_validMove = 0;
					else
						g_combatManager->m_cells[second].m_frontMove = 1;
				}
			}
		}
	}

	if(thisArmy->canShoot(nullptr) && !inPlacementPhase && thisArmy->m_creatureType != CREATURE_CATAPULT)
	{
		long other = 1 - currentGroup;
		if(other >= 0 && other <= 1)
		{
			const army * enemy = g_combatManager->m_armies[other];
			for(long j = 0; j < g_combatManager->m_numArmies[other]; j++, enemy++)
			{
				if(!enemy->is(creatureImmobilized) && enemy->m_creatureType != CREATURE_ARROW_TOWER)
				{
					if(combatManager::validHex(enemy->m_gridIndex))
						g_combatManager->m_cells[enemy->m_gridIndex].m_validMove = 1;
					if(enemy->is(creatureDoubleWide) && combatManager::validHex(enemy->getSecondGridIndex()))
						g_combatManager->m_cells[enemy->getSecondGridIndex()].m_validMove = 1;
				}
			}
		}
	}
}

void searchArray::markTeleport(const army * currentArmy, long currentGroup)
{
	if(m_cellData == nullptr)
		init();

	for(long hex = 0; hex < COMBAT_GRID_CELLS; ++hex)
	{
		pathCell * cell = getHex(hex);
		cell->m_point.m_x = static_cast<short>(hex);
		if(!combatManager::inInvisibleColumn(static_cast<int>(hex))
			&& currentArmy->canFit(static_cast<int>(hex), 0, nullptr)
			&& g_combatManager->isValidTeleport(currentArmy, hex))
		{
			g_combatManager->m_cells[hex].m_validMove = 1;
			cell->m_flightCost = 0;
			cell->m_cost = 1;
			cell->m_visited = 1;
		}
		else
		{
			g_combatManager->m_cells[hex].m_validMove = 0;
			cell->m_visited = 0;
		}
	}

	long otherGroup = 1 - currentGroup;
	for(long enemyGroup = 0; enemyGroup < 2; ++enemyGroup)
	{
		if(enemyGroup == currentGroup)
			continue;
		const army * enemy = &g_combatManager->m_armies[enemyGroup][0];
		for(long enemyIndex = 0; enemyIndex < g_combatManager->m_numArmies[otherGroup]; ++enemyIndex, ++enemy)
		{
			if(enemy == currentArmy || enemy->is(creatureImmobilized) || enemy->m_creatureType == CREATURE_ARROW_TOWER)
				continue;

			long direction = enemy->is(creatureDoubleWide) ? 8 : 6;
			while(direction-- > 0)
			{
				long adjacent = enemy->getAdjacentHex(direction);
				if(combatManager::validHex(static_cast<int>(adjacent)))
				{
					pathCell * adjacentCell = getHex(adjacent);
					if(adjacentCell->m_visited)
						break;
				}
			}
			if(direction < 0)
				continue;

			markEnemy(enemy, enemy->m_gridIndex, 1);
			if(enemy->is(creatureDoubleWide))
				markEnemy(enemy, enemy->getSecondGridIndex(), 1);
		}
	}
}

void searchArray::setMoat(const army * currentArmy, long /*currentGroup*/)
{
	std::memset(m_isMoatSlowed, 0, COMBAT_GRID_CELLS * sizeof(bool));
	if(currentArmy->is(creatureFlyingArmy))
		return;
	if(currentArmy->m_creatureType == CREATURE_ARCH_DEVIL || currentArmy->m_creatureType == CREATURE_DEVIL)
		return;
	if(g_combatManager->m_moatOn)
	{
		for(int hex = 0; hex < 11; ++hex)
		{
			m_isMoatSlowed[g_moatHexes[hex]] = true;
			if(g_combatManager->m_moatIsWide)
				m_isMoatSlowed[g_innerMoatHexes[hex]] = true;
		}
		if(g_combatManager->m_drawbridgeState != DRAWBRIDGE_UP || currentArmy->getControllingSide() == 1)
		{
			m_isMoatSlowed[g_moatHexes[5]] = false;
			if(g_combatManager->m_moatIsWide)
				m_isMoatSlowed[g_innerMoatHexes[5]] = false;
		}
	}
	for(int cell = 0; cell < COMBAT_GRID_CELLS; ++cell)
	{
		if(g_combatManager->m_cells[cell].m_attributes & hexcell::quicksand)
		{
			int obsIdx = g_combatManager->m_cells[cell].m_obstacleIndex;
			if(obsIdx >= 0 && obsIdx < static_cast<int>(g_combatManager->m_obstacles.size()))
			{
				const auto & obstacle = g_combatManager->getObstacle(obsIdx);
				if(obstacle.isVisible(currentArmy->getOwningSide()))
					m_isMoatSlowed[cell] = true;
			}
		}
	}
	if(combatManager::validHex(currentArmy->m_gridIndex))
		m_isMoatSlowed[currentArmy->m_gridIndex] = false;
	if(currentArmy->is(creatureDoubleWide) && combatManager::validHex(currentArmy->getSecondGridIndex()))
		m_isMoatSlowed[currentArmy->getSecondGridIndex()] = false;
}

bool searchArray::buildCombatPath(const army * currentArmy, int startHex, int endHex, int destination)
{
	if(!combatManager::validHex(destination))
		return false;
	if(currentArmy->groupToAttack != -1)
	{
		if(m_result.empty())
			return false;
	}
	else if(endHex != destination)
	{
		return false;
	}

	int safety = COMBAT_GRID_CELLS + 2;
	while(endHex != startHex && safety-- > 0)
	{
		if(!combatManager::validHex(endHex))
			return false;
		pathCell * stepCell = getHex(endHex);
		m_result.push_back(stepCell);
		endHex = currentArmy->getAdjacentCellIndex(endHex, oppositeDirection(stepCell->m_direction));
	}
	return !m_result.empty();
}

void searchArray::markEnemy(const army * /*enemy*/, long hex, long cost)
{
	if(!combatManager::validHex(static_cast<int>(hex)))
		return;
	hexcell * combatCell = &g_combatManager->m_cells[hex];
	pathCell * cell = getHex(hex);
	if(combatCell->m_validMove && cell->m_cost <= cost)
		return;
	combatCell->m_validMove = 1;
	cell->m_cost = static_cast<unsigned short>(cost);
}

bool searchArray::checkEnemyArmies(long hex, long cost, long currentGroup, long destination)
{
	if(!combatManager::validHex(static_cast<int>(hex)))
		return false;
	const army * enemy = g_combatManager->m_cells[hex].getArmy();
	if(enemy == nullptr)
		return false;
	if(enemy->getOwningSide() == currentGroup)
		return false;

	markEnemy(enemy, enemy->m_gridIndex, cost);
	if(enemy->is(creatureDoubleWide))
		markEnemy(enemy, enemy->getSecondGridIndex(), cost);
	return hex == destination;
}

bool searchArray::findCombatPath(const army * currentArmy, long currentGroup, long destination, bool inPlacementPhase, long limit, long baseSpeed)
{
	if(currentArmy == nullptr)
		return false;

	unsigned char siegePressure = 0;
	if(g_combatManager->m_defendingTown != nullptr && g_combatManager->isComputerAction(currentArmy))
	{
		int townType = limitValue(static_cast<int>(g_combatManager->m_defendingTown->m_type), 0, TOWN_TYPE_COUNT - 1);
		if(currentGroup == 1 || g_combatManager->m_drawbridgeState != DRAWBRIDGE_UP)
			siegePressure = 1;
		if(currentArmy->getTotalHitPoints(false) <= g_moatDamage[townType] * 4)
			siegePressure = 1;
		if(siegePressure && currentArmy->getTotalHitPoints(false) > g_moatDamage[townType] * 40)
			siegePressure = 0;
	}

	for(long clearHex = 0; clearHex < COMBAT_GRID_CELLS; clearHex++)
	{
		g_combatManager->m_cells[clearHex].m_validMove = 0;
		g_combatManager->m_cells[clearHex].m_frontMove = 0;
	}

	if(inPlacementPhase)
	{
		baseSpeed = limit = 1000;
	}
	else
	{
		if(baseSpeed < 0)
			baseSpeed = currentArmy->getSpeed();
		if(baseSpeed == 0 || currentArmy->getSpellTime(SPELL_BIND))
			limit = 0;
	}

	long startHex = currentArmy->m_gridIndex;
	if(m_cellData == nullptr)
		init();
	setMoat(currentArmy, currentGroup);

	int bestDistance = 800;
	int bestHex = -1;
	pathCell pc;
	m_result.clear();
	m_queue.clear();
	for(long i = 0; i < COMBAT_GRID_CELLS; ++i)
		m_cellData[i] = pathCell();

	pushCombatPoint(startHex, currentArmy->m_facing ? 1 : 4, 0, 0, limit);

	while(!m_queue.empty())
	{
		pc = m_queue.back();
		m_queue.pop_back();

		long cost = pc.m_cost;
		if(cost > limit)
			continue;

		if(combatManager::validHex(static_cast<int>(destination)) && pc.m_flightCost == 0)
		{
			long distance = combatManager::getDistance(pc.m_point.m_x, destination);
			if(distance < bestDistance)
			{
				bestHex = pc.m_point.m_x;
				bestDistance = static_cast<int>(distance);
				if(distance == 0)
					break;
			}
		}

		long hex = pc.m_point.m_x;
		for(long direction = 0; direction < COMBAT_DIRECTION_COUNT; direction++)
		{
			long adjacent = currentArmy->getAdjacentCellIndex(static_cast<int>(hex), static_cast<int>(direction));
			if(!combatManager::validHex(static_cast<int>(adjacent)))
				continue;

			int flightCost = 0;
			unsigned char moat = 0;
			if(!currentArmy->is(creatureDoubleWide))
			{
				moat = isMoat(static_cast<short>(adjacent)) ? 1 : 0;
			}
			else
			{
				long front = pc.m_point.m_x + currentArmy->offsetToFront(-1);
				long tail = adjacent + currentArmy->offsetToFront(-1);
				if(isMoat(static_cast<short>(adjacent)) && adjacent != front)
					moat = 1;
				if(isMoat(static_cast<short>(tail)) && tail != hex)
					moat = 1;
			}

			int step = 1;
			if(moat && baseSpeed > 0)
				step = static_cast<int>(baseSpeed - cost % baseSpeed);

			if(!currentArmy->canFit(static_cast<int>(adjacent), 0, nullptr) || (siegePressure && moat))
			{
				long enemyCost = pc.m_cost;
				unsigned char blocked = 0;
				if(isMoat(pc.m_point.m_x))
					enemyCost += baseSpeed;
				if(limit <= baseSpeed)
				{
					if(isMoat(pc.m_point.m_x))
						blocked = 1;
					if(currentArmy->is(creatureDoubleWide)
						&& isMoat(static_cast<short>(pc.m_point.m_x + currentArmy->offsetToFront(-1))))
						blocked = 1;
				}
				if(enemyCost <= limit && !blocked)
				{
					if(checkEnemyArmies(adjacent, enemyCost, currentGroup, destination)
						|| (currentArmy->is(creatureDoubleWide)
							&& checkEnemyArmies(adjacent + currentArmy->offsetToFront(-1), enemyCost, currentGroup, destination)))
					{
						pathCell * reached = getHex(adjacent);
						reached->m_point.m_x = static_cast<short>(adjacent);
						reached->m_direction = static_cast<unsigned int>(direction);
						reached->m_lastPoint = pc.m_point;
						m_result.push_back(reached);
						break;
					}
				}
				if(!(currentArmy->is(creatureFlyingArmy)
					|| currentArmy->m_creatureType == CREATURE_DEVIL
					|| currentArmy->m_creatureType == CREATURE_ARCH_DEVIL))
					continue;
				flightCost = static_cast<int>(pc.m_flightCost) + 1;
				if(flightCost >= currentArmy->getSpeed())
					continue;
			}
			pushCombatPoint(adjacent, direction, pc.m_cost + step, flightCost, limit);
		}

		if(!m_result.empty())
		{
			bestHex = m_result[0]->m_lastPoint.m_x;
			break;
		}
	}

	return buildCombatPath(currentArmy, static_cast<int>(startHex), bestHex, static_cast<int>(destination));
}

void searchArray::pushCombatPoint(long index, long direction, long cost, long flightCost, long limit)
{
	if(!combatManager::validHex(static_cast<int>(index)))
		return;
	if(cost > limit)
		return;

	pathCell * cell = getHex(index);
	if(cell->m_visited && cell->m_cost <= cost)
		return;
	if(m_queue.size() >= 500)
		return;

	int last = static_cast<int>(m_queue.size());
	int first = 0;
	int middle = 0;
	for(;;)
	{
		middle = (first + last) / 2;
		if(last <= first)
			break;
		if(cost < m_queue[static_cast<size_t>(middle)].m_cost)
			first = middle + 1;
		else
			last = middle;
	}

	pathCell currentPathCell;
	currentPathCell.m_point.m_x = static_cast<short>(index);
	currentPathCell.m_visited = 1;
	currentPathCell.m_point.m_y = 0;
	currentPathCell.m_direction = static_cast<unsigned int>(direction);
	currentPathCell.m_cost = static_cast<unsigned short>(cost);
	currentPathCell.m_flightCost = static_cast<unsigned int>(flightCost);

	if(middle < static_cast<int>(m_queue.size()))
		m_queue.insert(m_queue.begin() + middle, currentPathCell);
	else
		m_queue.push_back(currentPathCell);
	*cell = currentPathCell;
}

void searchArray::lowerDoor()
{
	if(m_isMoatSlowed)
	{
		m_isMoatSlowed[COMBAT_HEX_GATE_MOAT] = false;
		m_isMoatSlowed[COMBAT_HEX_OUTER_MOAT] = false;
	}
}

long searchArray::getTravelTime(const army * currentArmy, long hex) const
{
	const pathCell * cell = getHex(hex);
	if(!cell)
		return 1;
	long speed = currentArmy->getSpeed();
	if(speed <= 0)
		return 1;
	long turns = (cell->m_cost + speed - 1) / speed;
	return turns < 1 ? 1 : turns;
}

} // namespace RetailAI::shadow
