/*
 * RetailDecompCompat.h, part of VCMI engine
 *
 * Compatibility shims allowing homm3-decomp AI translation units to compile
 * cleanly in C++20 inside namespace RetailAI::shadow with thread-local context.
 */
#pragma once

#include "../RetailContext.h"
#include "RetailShadowCore.h"
#include "RetailSpellValue.h"
#include "RetailTraits.h"
#include "RetailTypes.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// Strip homm3-decomp retail address/layout annotations
#define VA(...)
#define DC_ADDRESS(...)
#define MAC_ADDRESS(...)
#define DATA(...)
#define DATA_COMPGEN(addr, name, expr) (expr)
#define VA_COMPGEN(...)
#define SIZE(...)
#define H3_ENUM_DECODE(T, x) static_cast<T>(x)

// Redirect retail global singletons to thread-local per-session context
#define g_combatManager (::RetailAI::shadow::ctx().combatManagerPtr)
#define g_searchArray (::RetailAI::shadow::ctx().searchArrayPtr)
#define g_game (::RetailAI::shadow::ctx().gamePtr)
#define g_config (::RetailAI::shadow::ctx().config)
#define g_goSolo (::RetailAI::shadow::ctx().goSolo)
#define g_remoteOn (::RetailAI::shadow::ctx().remoteOn)
#define g_mapWidth (::RetailAI::shadow::ctx().mapWidth)
#define g_mapHeight (::RetailAI::shadow::ctx().mapHeight)

// Wall target aliases matching homm3-decomp
#define WALL_TARGET_0 eWallTargetUpperTower
#define WALL_TARGET_1 eWallTargetUpperWall
#define WALL_TARGET_2 eWallTargetUpperMidWall
#define WALL_TARGET_3 eWallTargetGate
#define WALL_TARGET_4 eWallTargetLowerMidWall
#define WALL_TARGET_5 eWallTargetLowerWall
#define WALL_TARGET_6 eWallTargetLowerTower
#define WALL_TARGET_7 eWallTargetKeep

// Alias retail spell/creature/school/misc identifiers used in ai.cpp / ai_tactical.cpp
#define VICTORY_CONDITION_DEFEAT_HERO VICTORY_DEFEAT_HERO
#define GOLD RESOURCE_GOLD
#define ARMY_CREATURE_BALLISTA CREATURE_BALLISTA
#define ARMY_CREATURE_ARROW_TOWER CREATURE_ARROW_TOWER
#define ARMY_CREATURE_PIT_LORD CREATURE_PIT_LORD
#define ARMY_CREATURE_DEMON CREATURE_DEMON
#define ARMY_CREATURE_BEHEMOTH CREATURE_BEHEMOTH
#define ARMY_CREATURE_ANCIENT_BEHEMOTH CREATURE_ANCIENT_BEHEMOTH
#define ARMY_CREATURE_BLACK_DRAGON CREATURE_BLACK_DRAGON
#define ARMY_CREATURE_CERBERUS CREATURE_CERBERUS
#define ARMY_CREATURE_ENCHANTER CREATURE_ENCHANTER
#define ARMY_CREATURE_PSYCHIC_ELEMENTAL CREATURE_PSYCHIC_ELEMENTAL
#define ARMY_CREATURE_MAGIC_ELEMENTAL CREATURE_MAGIC_ELEMENTAL

namespace RetailAI::shadow
{

template<typename A, typename B>
inline std::common_type_t<A, B> min(A a, B b) { return a < b ? a : b; }

template<typename A, typename B>
inline std::common_type_t<A, B> max(A a, B b) { return a > b ? a : b; }

template<typename T>
inline T limit(T v, T lo, T hi)
{
	if(v < lo) return lo;
	if(v > hi) return hi;
	return v;
}

inline int rand()
{
	return ctx().msvcRand();
}

} // namespace RetailAI::shadow
