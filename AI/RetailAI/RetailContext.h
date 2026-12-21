/*
 * RetailContext.h, part of VCMI engine
 *
 * Per-instance thread-local context for re-entrant, thread-safe execution of
 * ported retail Heroes III Complete AI routines without global singletons.
 */
#pragma once

#include <atomic>
#include <cassert>
#include <cstdint>

namespace RetailAI::shadow
{

class combatManager;
class searchArray;
class game;
class playerData;
class type_AI_player;
class philAI;
class advManager;
class IRetailAdventureActionSink;

struct RetailConfig
{
	int m_quickCombat = 0;
	int m_combatAutoCreatures = 0;
	int m_combatAutoSpells = 0;
	int m_combatCatapult = 0;
	int m_combatBallista = 0;
	int m_combatFirstAidTent = 0;
};

struct RetailContext
{
	combatManager * combatManagerPtr = nullptr;
	searchArray * searchArrayPtr = nullptr;
	game * gamePtr = nullptr;
	advManager * advManagerPtr = nullptr;
	philAI * philAIPtr = nullptr;
	type_AI_player * aiPlayersPtr = nullptr;
	playerData * currentPlayerPtr = nullptr;

	RetailConfig config;
	bool goSolo = false;
	int remoteOn = 0;
	int mapWidth = 36;
	int mapHeight = 36;
	int netLocalGamePos = 0;
	unsigned char curPlayerBit = 1;

	// Adventure map statistics populated by aiExamineMap
	double aiPathfindingMapFactor[3] = {1.0, 1.0, 1.0};
	double aiWaterMapFraction = 0.0;
	bool aiHeroMoveActive = false;
	float attackComputerBonus = 0.5f;
	float attackHumanBonus = 0.5f;

	// VCMI action sink & cancellation hook for adventure AI
	IRetailAdventureActionSink * actionSink = nullptr;
	std::atomic<bool> * cancelFlag = nullptr;
	bool gameOver = false;

	// MSVC CRT-compatible 15-bit LCG RNG state
	uint32_t rngState = 0x08156a03u;

	int msvcRand()
	{
		rngState = rngState * 214013u + 2531011u;
		return static_cast<int>((rngState >> 16) & 0x7fffu);
	}

	int random(int minVal, int maxVal)
	{
		if(minVal == maxVal)
			return maxVal;
		if(maxVal < minVal)
			return minVal;
		return minVal + msvcRand() % (maxVal - minVal + 1);
	}

	int sRandom(int lower, int upper)
	{
		return random(lower, upper);
	}
};

inline thread_local RetailContext * g_tlsContext = nullptr;

inline RetailContext & ctx()
{
	assert(g_tlsContext != nullptr);
	return *g_tlsContext;
}

class ScopedRetailContext
{
public:
	explicit ScopedRetailContext(RetailContext & context)
		: previous(g_tlsContext)
	{
		g_tlsContext = &context;
	}

	~ScopedRetailContext()
	{
		g_tlsContext = previous;
	}

	ScopedRetailContext(const ScopedRetailContext &) = delete;
	ScopedRetailContext & operator=(const ScopedRetailContext &) = delete;

private:
	RetailContext * previous;
};

inline int random(int minVal, int maxVal)
{
	return ctx().random(minVal, maxVal);
}

inline int sRandom(int lower, int upper)
{
	return ctx().sRandom(lower, upper);
}

inline void sRand(int seed)
{
	ctx().rngState = static_cast<uint32_t>(seed);
}

} // namespace RetailAI::shadow
