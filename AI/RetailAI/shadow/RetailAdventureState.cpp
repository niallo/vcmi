/*
 * RetailAdventureState.cpp, part of VCMI engine
 *
 * Implementations of shadow adventure-map methods on armyGroup, hero, town,
 * playerData, game, and TSeerHut / TSeerReward (ported from homm3-decomp).
 */
#include "StdInc.h"
#include "RetailAdventureTypes.h"
#include "RetailAdventureCombat.h"
#include "RetailAdventureAI.h"
#include "RetailSpellValue.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

#include "lib/GameLibrary.h"
#include "lib/bonuses/Bonus.h"
#include "lib/entities/artifact/CArtHandler.h"
#include "lib/entities/artifact/CArtifact.h"
#include "lib/entities/hero/CHeroClass.h"
#include "lib/entities/hero/CHeroClassHandler.h"

namespace RetailAI::shadow
{

game::game() = default;
game::~game() = default;
game::game(const game &) = default;
game & game::operator=(const game &) = default;
game::game(game &&) noexcept = default;
game & game::operator=(game &&) noexcept = default;

TAdvObjectTraits g_advObjectTraitsStorage[ADVENTURE_OBJECT_TRAIT_COUNT];
const TAdvObjectTraits (&akAdvObjectTypeTraits)[ADVENTURE_OBJECT_TRAIT_COUNT] = g_advObjectTraitsStorage;
int64_t g_hierarchyMask[TOWN_TYPE_COUNT][MAX_BUILDING_TYPE] = {{0}};
int64_t g_townEligibleBuildMask[TOWN_TYPE_COUNT] = {0};
int g_heroClassSkillChances[18][kNumSecSkills] = {{0}};

namespace
{

std::once_flag g_adventureTablesOnce;

// Exact retail requirement tables (homm3-decomp/src/initialize.cpp)
const int g_town0Buildings[] = {
	0, -1, 1, 0, -1, 2, 1, -1, 3, 2, -1, 6, -1, 5, -1, 22, 5, -1, 14, -1,
	15, 14, -1, 16, -1, 17, 6, -1, 7, -1, 8, 7, -1, 9, 8, -1, 11, 5, -1,
	12, 11, 16, 0, 14, -1, 13, 12, 9, -1, 30, 7, -1, 37, 30, -1, 31, 30, -1,
	38, 31, -1, 33, 30, 16, -1, 40, 33, -1, 32, 33, -1, 18, 32, -1,
	39, 32, -1, 19, 39, -1, 21, 33, -1, 35, 21, -1, 42, 35, -1, 34, 33, 0, -1,
	41, 34, -1, 36, 34, -1, 43, 36, -1, 26, -1, -100
};
const int g_town1Buildings[] = {
	7, -1, 8, 7, -1, 9, 8, -1, 5, -1, 16, -1, 14, -1, 15, 14, -1, 0, -1,
	1, 0, -1, 2, 1, -1, 3, 2, -1, 4, 3, -1, 17, -1, 21, 17, -1, 11, 5, -1,
	12, 11, 0, 16, 14, -1, 13, 12, 9, -1, 30, 7, -1, 37, 30, -1, 31, 30, -1,
	18, 31, -1, 22, 18, -1, 38, 31, -1, 19, 38, -1, 32, 30, -1, 39, 32, -1,
	34, 32, -1, 24, 34, -1, 41, 34, -1, 25, 41, -1, 33, 32, -1, 40, 33, -1,
	35, 33, 34, -1, 42, 35, -1, 36, 35, 1, -1, 43, 36, 2, -1, 26, -1, -100
};
const int g_town2Buildings[] = {
	7, -1, 21, 7, -1, 8, 7, -1, 9, 8, -1, 0, -1, 22, 0, -1, 23, 0, -1,
	1, 0, -1, 2, 1, -1, 3, 2, -1, 4, 3, -1, 5, -1, 16, -1, 14, -1, 15, 14, -1,
	17, 14, -1, 11, 5, -1, 12, 11, 14, 16, 0, -1, 13, 12, 9, -1, 30, 7, -1,
	37, 30, -1, 31, 30, -1, 18, 31, -1, 38, 31, -1, 19, 38, -1, 32, 30, -1,
	39, 32, -1, 33, 31, 32, 0, -1, 40, 33, 22, -1, 34, 33, -1, 41, 34, -1,
	35, 33, -1, 42, 35, -1, 36, 34, 35, -1, 43, 36, -1, 26, -1, -100
};
const int g_town3Buildings[] = {
	7, -1, 21, 7, -1, 8, 7, -1, 22, 8, -1, 9, 8, -1, 5, -1, 16, -1, 14, -1,
	15, 14, -1, 0, -1, 23, 0, -1, 1, 0, -1, 2, 1, -1, 3, 2, -1, 4, 3, -1,
	11, 5, -1, 12, 11, 16, 14, 0, -1, 13, 12, 9, -1, 30, 7, -1, 18, 30, -1,
	37, 30, -1, 19, 37, -1, 32, 30, -1, 24, 32, -1, 39, 32, -1, 25, 39, -1,
	31, 30, -1, 38, 31, -1, 33, 31, -1, 40, 33, -1, 35, 33, 0, -1, 42, 35, -1,
	34, 33, -1, 41, 34, 1, -1, 36, 34, 35, -1, 43, 36, -1, 26, -1, -100
};
const int g_town4Buildings[] = {
	7, -1, 17, 7, -1, 8, 7, -1, 9, 8, -1, 5, -1, 16, -1, 14, -1, 15, 14, -1,
	6, -1, 0, -1, 21, 0, -1, 1, 0, -1, 2, 1, -1, 3, 2, -1, 4, 3, -1,
	11, 5, -1, 12, 11, 14, 16, 0, -1, 13, 12, 9, -1, 30, 7, -1, 22, 30, -1,
	18, 22, -1, 37, 30, -1, 19, 37, 22, -1, 32, 30, -1, 39, 32, -1,
	31, 30, -1, 38, 31, -1, 33, 31, -1, 40, 33, 21, -1, 34, 31, 0, -1,
	41, 34, -1, 35, 33, 34, -1, 42, 35, -1, 36, 35, -1, 43, 36, -1, 26, -1, -100
};
const int g_town5Buildings[] = {
	7, -1, 8, 7, -1, 9, 8, -1, 22, -1, 23, -1, 5, -1, 16, -1, 14, -1,
	15, 14, -1, 17, 14, -1, 0, -1, 21, 0, -1, 1, 0, -1, 2, 1, -1, 3, 2, -1,
	4, 3, -1, 11, 5, -1, 12, 11, 16, 14, 0, -1, 13, 12, 9, -1, 30, 7, -1,
	18, 30, -1, 37, 30, -1, 19, 37, -1, 32, 30, -1, 39, 32, -1, 31, 30, -1,
	38, 31, -1, 33, 32, 31, -1, 40, 33, -1, 34, 33, -1, 41, 34, -1,
	35, 33, -1, 42, 35, -1, 36, 34, 35, 1, -1, 43, 36, 2, -1, 26, -1, -100
};
const int g_town6Buildings[] = {
	7, -1, 17, 7, -1, 23, 7, -1, 8, 7, -1, 9, 8, -1, 5, -1, 16, -1,
	22, 16, -1, 14, -1, 15, 14, -1, 21, 14, -1, 0, -1, 1, 0, -1, 2, 1, -1,
	11, 5, -1, 12, 11, 0, 14, 16, -1, 13, 12, 9, -1, 30, 7, -1, 18, 30, -1,
	37, 30, -1, 19, 37, -1, 31, 30, -1, 38, 31, 37, -1, 34, 31, -1,
	41, 34, -1, 36, 34, -1, 43, 36, -1, 32, 30, -1, 39, 32, 16, -1,
	33, 32, -1, 40, 33, 0, -1, 35, 33, -1, 42, 35, -1, 26, -1, -100
};
const int g_town7Buildings[] = {
	7, -1, 21, 7, -1, 22, 21, -1, 8, 7, -1, 9, 8, -1, 5, -1, 16, -1, 14, -1,
	15, 14, -1, 0, -1, 1, 0, -1, 2, 1, -1, 11, 5, -1, 17, 11, 21, -1,
	12, 11, 14, 16, 0, -1, 6, -1, 13, 12, 9, -1, 30, 7, -1, 18, 30, -1,
	37, 30, 5, -1, 19, 37, -1, 31, 30, -1, 38, 31, -1, 35, 31, -1, 42, 35, -1,
	32, 30, -1, 39, 32, -1, 33, 32, -1, 40, 33, -1, 34, 32, 31, -1,
	41, 34, 15, -1, 36, 35, 33, -1, 43, 36, -1, 26, -1, -100
};
const int g_town8Buildings[] = {
	7, -1, 8, 7, -1, 9, 8, -1, 6, -1, 5, -1, 16, -1, 14, -1, 15, 14, -1,
	17, 14, -1, 0, -1, 1, 0, -1, 2, 1, -1, 3, 2, -1, 4, 3, -1, 21, 0, -1,
	11, 5, -1, 12, 11, 14, 16, 0, -1, 13, 12, 9, -1, 30, 7, -1, 18, 30, -1,
	37, 30, -1, 19, 37, -1, 31, 30, 0, -1, 38, 31, -1, 32, 30, 0, -1,
	39, 32, -1, 33, 31, -1, 40, 33, 38, -1, 34, 32, -1, 41, 34, -1,
	35, 33, 34, -1, 42, 35, 1, -1, 36, 35, -1, 43, 36, -1, 26, -1, -100
};

void buildRequirementMask(const int * list, int64_t * reqs, int64_t & legal)
{
	legal = 0;
	std::memset(reqs, 0, sizeof(int64_t) * MAX_BUILDING_TYPE);
	while(*list >= 0)
	{
		int b = *list++;
		if(b >= 0 && b < MAX_BUILDING_TYPE)
		{
			legal |= g_bitNumber[b];
			reqs[b] = 0;
			while(*list >= 0)
			{
				int r = *list++;
				if(r >= 0 && r < MAX_BUILDING_TYPE)
				{
					reqs[b] |= g_bitNumber[r];
					reqs[b] |= reqs[r];
				}
			}
		}
		else
		{
			while(*list >= 0)
				++list;
		}
		if(*list == -1)
			++list;
	}
}

void initAdventureTablesImpl()
{
	ensureTraitsInitialized();

	// Exact retail adventure object trait overrides (homm3-decomp/src/objnames.cpp)
	static const int kDecoIds[] = {
		114,115,116,117,118,119,120,121,122,123,124,125,126,127,128,129,130,131,132,133,
		134,135,136,137,138,139,140,141,142,143,144,145,146,147,148,149,150,151,152,153,
		154,155,156,157,158,159,160,161,165,166,167,168,169,170,171,172,173,174,175,176,
		177,178,179,180,181,182,183,184,185,186,187,188,189,190,191,192,193,194,195,196,
		197,198,199,200,201,202,203,204,205,206,207,208,209,210,211
	};
	static const int kClearedIds[] = {
		5,6,9,12,26,29,34,54,59,62,65,66,67,68,69,70,71,72,73,74,75,162,163,164,76,79,81,82,86,93,101,212,214,215
	};
	static const int kBlocksLandingIds[] = {
		3,5,6,8,9,11,12,22,26,29,34,36,52,54,59,62,65,66,67,68,69,70,71,72,73,74,75,162,163,164,76,79,81,82,85,86,92,93,95,101,214,215
	};
	static const int kEnterNorthIds[] = {
		3,5,6,8,9,11,12,22,26,29,33,34,36,54,59,65,66,67,68,69,70,71,72,73,74,75,162,163,164,76,79,81,82,85,86,93,101,111,212,214,215,219
	};

	std::memset(g_advObjectTraitsStorage, 0, sizeof(g_advObjectTraitsStorage));
	for(int id : kDecoIds)          if(id < ADVENTURE_OBJECT_TRAIT_COUNT) g_advObjectTraitsStorage[id].m_isDecoration = 1;
	for(int id : kClearedIds)       if(id < ADVENTURE_OBJECT_TRAIT_COUNT) g_advObjectTraitsStorage[id].m_clearedOnVisit = 1;
	for(int id : kBlocksLandingIds) if(id < ADVENTURE_OBJECT_TRAIT_COUNT) g_advObjectTraitsStorage[id].m_blocksLanding = 1;
	for(int id : kEnterNorthIds)    if(id < ADVENTURE_OBJECT_TRAIT_COUNT) g_advObjectTraitsStorage[id].m_enterableFromNorth = 1;

	const int * townLists[TOWN_TYPE_COUNT] = {
		g_town0Buildings, g_town1Buildings, g_town2Buildings,
		g_town3Buildings, g_town4Buildings, g_town5Buildings,
		g_town6Buildings, g_town7Buildings, g_town8Buildings
	};
	for(int t = 0; t < TOWN_TYPE_COUNT; ++t)
		buildRequirementMask(townLists[t], g_hierarchyMask[t], g_townEligibleBuildMask[t]);

	// Hero class secondary skill gain chances from VCMI LIBRARY (or fallback 1)
	for(int c = 0; c < 18; ++c)
		for(int s = 0; s < kNumSecSkills; ++s)
			g_heroClassSkillChances[c][s] = 1;

	if(::LIBRARY && ::LIBRARY->heroclassesh.get())
	{
		for(int c = 0; c < 18; ++c)
		{
			const CHeroClass * hc = dynamic_cast<const CHeroClass *>(::LIBRARY->heroclassesh->getById(HeroClassID(c)));
			if(!hc)
				continue;
			for(int s = 0; s < kNumSecSkills; ++s)
			{
				auto it = hc->secSkillProbability.find(SecondarySkill(s));
				g_heroClassSkillChances[c][s] = (it != hc->secSkillProbability.end()) ? it->second : 0;
			}
		}
	}
}

// Retail artifact equip slot map for artifacts 0..143 (homm3-decomp/src/artifact.cpp)
// Matches TArtifactSlot: 0=head, 1=shoulders, 2=neck, 3=rightHand, 4=leftHand,
// 5=torso, 6=rightRing, 7=leftRing, 8=feet, 9..12=misc1..4, 13..16=warMachines,
// 17=spellbook, 18=misc5. -1 = cannot equip directly / special.
int getPrimaryEquipSlotForArtifact(TArtifact artId)
{
	int id = static_cast<int>(artId);
	if(id < 0 || id >= ARTIFACT_COUNT)
		return -1;

	switch(id)
	{
	case ARTIFACT_SPELLBOOK: return eArtifactSlotSpellbook;
	case ARTIFACT_SPELL_SCROLL: return eArtifactSlotMisc1;
	case ARTIFACT_HOLY_GRAIL: return -1;
	case ARTIFACT_CATAPULT: return eArtifactSlotWarMachine4;
	case ARTIFACT_BALLISTA: return eArtifactSlotWarMachine1;
	case ARTIFACT_AMMO_CART: return eArtifactSlotWarMachine2;
	case ARTIFACT_FIRST_AID_TENT: return eArtifactSlotWarMachine3;
	// Weapons (right hand)
	case 7: case 8: case 9: case 10: case 11: case 12:
	case 35: case 38: case 127: case 128: case 129: case 135:
		return eArtifactSlotRightHand;
	// Shields (left hand)
	case 13: case 14: case 15: case 16: case 17: case 18:
	case 34: case 134:
		return eArtifactSlotLeftHand;
	// Helms (head)
	case 19: case 20: case 21: case 22: case 23: case 24:
	case 36: case 44: case 123: case 136:
		return eArtifactSlotHead;
	// Armor (torso)
	case 25: case 26: case 27: case 28: case 29: case 30:
	case 31: case 132:
		return eArtifactSlotTorso;
	// Boots (feet)
	case 32: case 40: case 59: case 90: case 98:
		return eArtifactSlotFeet;
	// Neck
	case 33: case 54: case 71: case 76: case 97:
	case 100: case 101: case 102: case 103: case 104: case 105: case 106: case 107: case 108:
		return eArtifactSlotNeck;
	// Shoulders / Cloaks / Wings
	case 39: case 55: case 58: case 68: case 72: case 78:
	case 83: case 99: case 109: case 130:
		return eArtifactSlotShoulders;
	// Rings
	case 37: case 43: case 45: case 47: case 48: case 56:
	case 67: case 70: case 77: case 94: case 95: case 96:
	case 110: case 111: case 112: case 113: case 131: case 138: case 139: case 140:
		return eArtifactSlotRightRing;
	default:
		return eArtifactSlotMisc1;
	}
}

// Retail morale/luck multiplier helpers (homm3-decomp/src/ai_player.cpp)
double retailMoraleEffect(int morale)
{
	if(morale >= 3) return 0.125;
	if(morale == 2) return 0.0833333;
	if(morale == 1) return 0.0416667;
	if(morale == -1) return -0.0833333;
	if(morale == -2) return -0.1666667;
	if(morale <= -3) return -0.25;
	return 0.0;
}

double retailLuckEffect(int luck)
{
	if(luck >= 3) return 0.125;
	if(luck == 2) return 0.0833333;
	if(luck == 1) return 0.0416667;
	return 0.0;
}

// Retail level experience table (levels 1..20)
const int g_levelExperience[21] = {
	0, 0, 1000, 2000, 3200, 4600, 6200, 8000, 10000, 12200,
	14700, 17500, 20600, 24320, 28784, 34140, 40567, 48279, 57533, 68637, 81961
};

} // namespace

void ensureAdventureTablesInitialized()
{
	std::call_once(g_adventureTablesOnce, initAdventureTablesImpl);
}

const std::bitset<TOWN_TYPE_COUNT> & getAngelicAllianceAlignments()
{
	static const std::bitset<TOWN_TYPE_COUNT> kAllied = []() {
		std::bitset<TOWN_TYPE_COUNT> bs;
		bs.set(TOWN_CASTLE);
		bs.set(TOWN_RAMPART);
		bs.set(TOWN_TOWER);
		bs.set(TOWN_STRONGHOLD);
		bs.set(TOWN_FORTRESS);
		return bs;
	}();
	return kAllied;
}

void getMonsterCost(int creatureType, int outCost[NUM_RESOURCES])
{
	const auto & tr = getCreatureTraits(creatureType);
	for(int r = 0; r < NUM_RESOURCES; ++r)
		outCost[r] = tr.cost[r];
}

void getUpgradeCost(TCreatureType baseType, TCreatureType upgradedType, int count, long outCost[NUM_RESOURCES])
{
	const auto & baseTr = getCreatureTraits(baseType);
	const auto & upgTr = getCreatureTraits(upgradedType);
	for(int r = 0; r < NUM_RESOURCES; ++r)
		outCost[r] = std::max(0, upgTr.cost[r] - baseTr.cost[r]) * count;
}

TCreatureType siegeArtifactToCreature(TArtifact engine)
{
	switch(engine)
	{
	case ARTIFACT_BALLISTA:       return CREATURE_BALLISTA;
	case ARTIFACT_AMMO_CART:      return CREATURE_AMMO_CART;
	case ARTIFACT_FIRST_AID_TENT: return CREATURE_FIRST_AID_TENT;
	case ARTIFACT_CATAPULT:       return CREATURE_CATAPULT;
	default:                      return CREATURE_BALLISTA;
	}
}

double aiValueOfMorale(int currentMorale, int increase)
{
	int cur = std::clamp(currentMorale, -3, 3);
	int next = std::clamp(currentMorale + increase, -3, 3);
	return retailMoraleEffect(next) - retailMoraleEffect(cur);
}

double aiValueOfLuck(int currentLuck, int increase)
{
	int cur = std::clamp(currentLuck, 0, 3);
	int next = std::clamp(currentLuck + increase, 0, 3);
	return retailLuckEffect(next) - retailLuckEffect(cur);
}

// ============================================================================
// armyGroup adventure methods
// ============================================================================

long armyGroup::getCreatureTotal() const
{
	long total = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
		if(m_armies[i] != CREATURE_NONE && m_numTroops[i] > 0)
			total += m_numTroops[i];
	return total;
}

bool armyGroup::hasAllUndead() const
{
	bool any = false;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] != CREATURE_NONE && m_numTroops[i] > 0)
		{
			any = true;
			if(!(getCreatureTraits(m_armies[i]).attributes & creatureUndead))
				return false;
		}
	}
	return any;
}

bool armyGroup::canJoin(int creatureType) const
{
	if(creatureType == CREATURE_NONE)
		return false;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
		if(m_armies[i] == creatureType || m_armies[i] == CREATURE_NONE)
			return true;
	return false;
}

void armyGroup::dismiss(int slot)
{
	if(slot >= 0 && slot < ARMY_GROUP_SLOT_COUNT)
	{
		m_armies[slot] = CREATURE_NONE;
		m_numTroops[slot] = 0;
	}
}

void armyGroup::initialize()
{
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		m_armies[i] = CREATURE_NONE;
		m_numTroops[i] = 0;
	}
}

void armyGroup::mergeArmies(armyGroup & other)
{
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(other.m_armies[i] != CREATURE_NONE && other.m_numTroops[i] > 0)
		{
			if(add(static_cast<TCreatureType>(other.m_armies[i]), other.m_numTroops[i], -1))
				other.dismiss(i);
		}
	}
}

TTerrainType armyGroup::getNativeTerrain() const
{
	TTerrainType native = TERRAIN_NONE;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] == CREATURE_NONE || m_numTroops[i] <= 0)
			continue;
		int tType = getCreatureTraits(m_armies[i]).townType;
		TTerrainType ct = town::getNativeTerrain(tType);
		if(ct == TERRAIN_NONE)
			return TERRAIN_NONE;
		if(native == TERRAIN_NONE)
			native = ct;
		else if(native != ct)
			return TERRAIN_NONE;
	}
	return native;
}

int armyGroup::getAlignments(unsigned char alignments[10]) const
{
	std::memset(alignments, 0, 10);
	int count = 0;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] == CREATURE_NONE || m_numTroops[i] <= 0)
			continue;
		int align = ctx().gamePtr ? ctx().gamePtr->getAlignment(m_armies[i]) : getCreatureTraits(m_armies[i]).townType;
		if(align < -1 || align >= TOWN_TYPE_COUNT)
			align = -1;
		int idx = align + 1;
		if(alignments[idx] == 0)
			++count;
		++alignments[idx];
	}
	return count;
}

int armyGroup::getMorale(const hero * ownerHero, const town * ownerTown, int terrain, int /*bonus*/, int ignoreTemp, unsigned char hasAngelicAlliance, int /*ignoreSpecial*/) const
{
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] != CREATURE_NONE && m_numTroops[i] > 0)
			return getArmyMorale(i, ownerHero, ownerTown, terrain, hasAngelicAlliance, ignoreTemp);
	}
	return ownerHero ? ownerHero->getMorale(ignoreTemp, terrain, 0) : 0;
}

bool armyGroup::add(TCreatureType type, int amount, int slot)
{
	if(type == CREATURE_NONE || amount <= 0)
		return false;

	if(slot >= 0 && slot < ARMY_GROUP_SLOT_COUNT)
	{
		if(m_armies[slot] == CREATURE_NONE)
		{
			m_armies[slot] = type;
			m_numTroops[slot] = amount;
			return true;
		}
		if(m_armies[slot] == type)
		{
			m_numTroops[slot] += amount;
			return true;
		}
		return false;
	}

	// Merge into existing stack of same type first
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] == type)
		{
			m_numTroops[i] += amount;
			return true;
		}
	}
	// Otherwise first free slot
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] == CREATURE_NONE)
		{
			m_armies[i] = type;
			m_numTroops[i] = amount;
			return true;
		}
	}
	return false;
}

int armyGroup::getArmyMorale(int slot, const hero * ownerHero, const town * /*ownerTown*/, int /*terrain*/, unsigned char hasAngelicAlliance, int /*ignoreTemp*/) const
{
	if(slot < 0 || slot >= ARMY_GROUP_SLOT_COUNT || m_armies[slot] == CREATURE_NONE)
		return 0;
	const auto & tr = getCreatureTraits(m_armies[slot]);
	if(tr.attributes & (creatureUndead | creatureNoMorale))
		return 0;

	int morale = 0;
	if(ownerHero)
		morale += ownerHero->getMorale(1, -1, 0);

	// Alignment mixing penalty/bonus
	bool seen[TOWN_TYPE_COUNT + 1] = {};
	int distinct = 0;
	bool hasUndead = false;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_armies[i] == CREATURE_NONE || m_numTroops[i] <= 0)
			continue;
		const auto & ctr = getCreatureTraits(m_armies[i]);
		if(ctr.attributes & creatureUndead)
			hasUndead = true;
		int align = ctr.townType;
		if(align < 0 || align >= TOWN_TYPE_COUNT)
			align = TOWN_TYPE_COUNT;
		if(hasAngelicAlliance && (align == TOWN_CASTLE || align == TOWN_RAMPART || align == TOWN_TOWER || align == TOWN_STRONGHOLD || align == TOWN_FORTRESS))
			align = TOWN_CASTLE;
		if(!seen[align])
		{
			seen[align] = true;
			distinct++;
		}
	}
	if(distinct == 1 && !hasUndead)
		morale += 1;
	else if(distinct >= 3)
		morale -= (distinct - 2);
	if(hasUndead)
		morale -= 1;

	return std::clamp(morale, -3, 3);
}

int armyGroup::getArmyLuck(int slot, const hero * ownerHero, const town * /*ownerTown*/, int /*terrain*/, int /*ignoreTemp*/) const
{
	if(slot < 0 || slot >= ARMY_GROUP_SLOT_COUNT || m_armies[slot] == CREATURE_NONE)
		return 0;
	int luck = 0;
	if(ownerHero)
		luck += ownerHero->getLuck(1, -1, 0);
	return std::clamp(luck, -3, 3);
}

// ============================================================================
// hero adventure methods
// ============================================================================

playerData * hero::getPlayer() const
{
	if(!ctx().gamePtr || m_owner < 0 || m_owner >= NUM_PLAYERS)
		return nullptr;
	return &ctx().gamePtr->m_players[m_owner];
}

bool hero::belongsToHuman() const
{
	playerData * p = getPlayer();
	return p && p->isHuman();
}

bool hero::isInPatrolRadius(type_point pt) const
{
	if(m_patrolX == kPatrolNone || m_patrolRadius < 0)
		return true;
	int dx = std::abs(pt.m_x - m_patrolX);
	int dy = std::abs(pt.m_y - m_patrolY);
	return std::max(dx, dy) <= m_patrolRadius;
}

bool hero::isFlying(int /*checkTerrain*/) const
{
	return m_flightLevel > eMasteryInvalid || isWieldingArtifact(ARTIFACT_ANGEL_WINGS);
}

bool hero::canWalkOnWater(int /*checkTerrain*/) const
{
	return m_waterWalkLevel > eMasteryInvalid || isWieldingArtifact(ARTIFACT_BOOTS_OF_LEVITATION);
}

bool hero::canSummonBoat() const
{
	if(m_inBoat || (m_flags & 0x40000))
		return false;
	if(!spellIsAvailable(SPELL_SUMMON_BOAT))
		return false;
	return m_mana >= getManaCost(SPELL_SUMMON_BOAT) + 20;
}

int hero::getMobility(int isSea) const
{
	if(isSea)
	{
		int base = 1500;
		int nav = getSecondarySkill(eSecSkillNavigation);
		if(nav > 0)
			base = base * (100 + nav * 50) / 100;
		if(isWieldingArtifact(ARTIFACT_NECKLACE_OF_OCEAN_GUIDANCE)) base += 1000;
		if(isWieldingArtifact(ARTIFACT_SEA_CAPTAINS_HAT) || isWieldingArtifact(ARTIFACT_ADMIRALS_HAT)) base += 500;
		return base;
	}
	if(m_maxMovePoints > 0)
		return m_maxMovePoints;
	int slowest = 20;
	for(int i = 0; i < ARMY_GROUP_SLOT_COUNT; ++i)
	{
		if(m_army.m_armies[i] != CREATURE_NONE && m_army.m_numTroops[i] > 0)
			slowest = std::min(slowest, getCreatureTraits(m_army.m_armies[i]).speed);
	}
	int base = g_moveConstantsLand[std::clamp(slowest, 0, 20)];
	int logi = getSecondarySkill(eSecSkillLogistics);
	if(logi > 0)
		base = base * (100 + logi * 10) / 100;
	if(isWieldingArtifact(ARTIFACT_EQUESTRIANS_GLOVES)) base += 300;
	if(isWieldingArtifact(ARTIFACT_BOOTS_OF_SPEED)) base += 600;
	return base;
}

bool hero::canEquipArtifactInEmptySlot(TArtifact artId, int slot) const
{
	if(!canReplaceArtifactInSlot(artId, slot))
		return false;
	return m_equipped[slot].m_artifactId == ARTIFACT_NONE;
}

void hero::giveArtifact(type_artifact art, int autoEquip, int /*unused*/)
{
	if(art.m_artifactId == ARTIFACT_NONE)
		return;
	if(autoEquip)
	{
		for(int s = 0; s < kNumAllArtifactSlots; ++s)
		{
			if(canEquipArtifactInEmptySlot(art.m_artifactId, s))
			{
				equipArtifact(art, s);
				return;
			}
		}
	}
	addToBackpack(art, -1);
}

void hero::giveSS(int skill, int levels)
{
	if(skill < 0 || skill >= kNumSecSkills || levels <= 0)
		return;
	if(m_skillLevel[skill] == 0)
		++m_skillCount;
	m_skillLevel[skill] = static_cast<signed char>(std::min<int>(eMasteryExpert, m_skillLevel[skill] + levels));
}

int hero::getScoutingRadius() const
{
	int radius = 5 + getSecondarySkill(eSecSkillScouting);
	if(isWieldingArtifact(ARTIFACT_SPYGLASS))
		radius += 1;
	if(isWieldingArtifact(ARTIFACT_SPECULUM))
		radius += 1;
	return radius;
}

double hero::getAggression() const
{
	// Retail personality aggression: Warrior=1.1, Builder=0.9, Explorer=1.0
	const playerData * p = getPlayer();
	int pers = p ? p->m_personality : ePersonalityWarrior;
	if(pers == ePersonalityWarrior)
		return 1.1;
	if(pers == ePersonalityBuilder)
		return 0.9;
	return 1.0;
}

long hero::getValueOfPower() const
{
	if(m_valueOfPower > 0)
		return m_valueOfPower;
	type_spellvalue sv(this);
	long baseVal = sv.getBestSpellValue(SPELL_VALUE_CLASS_MASK);
	long inc = sv.getValueOfIncrease(baseVal, 1, 1, 0);
	return std::max(0L, inc);
}

long hero::getValueOfKnowledge() const
{
	if(m_valueOfKnowledge > 0)
		return m_valueOfKnowledge;
	type_spellvalue sv(this);
	long baseVal = sv.getBestSpellValue(SPELL_VALUE_CLASS_MASK);
	long inc = sv.getValueOfIncrease(baseVal, 0, 0, 10);
	return std::max(0L, inc);
}

int hero::getExperienceIncrement() const
{
	int lvl = std::clamp<int>(m_level, 1, 19);
	return std::max(1000, g_levelExperience[lvl + 1] - g_levelExperience[lvl]);
}

float hero::getNecromancyFactor(int includeArtifacts) const
{
	int skill = getSecondarySkill(eSecSkillNecromancy);
	if(skill <= 0)
		return 0.0f;
	float factor = skill * 0.1f;
	if(m_id >= 0 && m_id < HERO_COUNT)
	{
		const auto & ability = g_heroSpecificAbilities[m_id];
		if(ability.m_type == eHeroAbilitySecondarySkill && ability.m_subject == eSecSkillNecromancy)
			factor *= (1.0f + 0.05f * m_level);
	}
	if(includeArtifacts)
	{
		if(isWieldingArtifact(ARTIFACT_AMULET_OF_THE_UNDERTAKER)) factor += 0.05f;
		if(isWieldingArtifact(ARTIFACT_VAMPIRES_COWL)) factor += 0.10f;
		if(isWieldingArtifact(ARTIFACT_DEAD_MANS_BOOTS)) factor += 0.15f;
		if(isWieldingArtifact(ARTIFACT_CLOAK_OF_THE_UNDEAD_KING)) factor += 0.30f;
	}
	return std::min(factor, 1.0f);
}

TCreatureType hero::getNecromancyCreature() const
{
	if(isWieldingArtifact(ARTIFACT_CLOAK_OF_THE_UNDEAD_KING))
	{
		int skill = getSecondarySkill(eSecSkillNecromancy);
		if(skill >= eMasteryExpert) return CREATURE_LICH;
		if(skill == eMasteryAdvanced) return CREATURE_WIGHT;
		return CREATURE_WALKING_DEAD;
	}
	return CREATURE_SKELETON;
}

int hero::getMorale(int ignoreTemp, int /*terrain*/, int /*includeArmy*/) const
{
	int m = getSecondarySkill(eSecSkillLeadership);
	if(isWieldingArtifact(ARTIFACT_BADGE_OF_COURAGE)) m += 1;
	if(isWieldingArtifact(ARTIFACT_CREST_OF_VALOR)) m += 1;
	if(isWieldingArtifact(ARTIFACT_GLYPH_OF_GALLANTRY)) m += 1;
	if(isWieldingArtifact(ARTIFACT_STILL_EYE_OF_THE_DRAGON)) m += 1;
	if(!ignoreTemp)
		m += m_moraleBonus;
	return std::clamp(m, -3, 3);
}

int hero::getLuck(int ignoreTemp, int /*terrain*/, int /*includeArmy*/) const
{
	int l = getSecondarySkill(eSecSkillLuck);
	if(isWieldingArtifact(ARTIFACT_CLOVER_OF_FORTUNE)) l += 1;
	if(isWieldingArtifact(ARTIFACT_CARDS_OF_PROPHECY)) l += 1;
	if(isWieldingArtifact(ARTIFACT_LADYBIRD_OF_LUCK)) l += 1;
	if(isWieldingArtifact(ARTIFACT_STILL_EYE_OF_THE_DRAGON)) l += 1;
	if(!ignoreTemp)
		l += m_luckBonus;
	return std::clamp(l, -3, 3);
}

int hero::moraleIncreaseValue(int value)
{
	if(m_army.hasAllUndead())
		return 0;
	double valueAdded = aiValueOfMorale(getMorale(0, 0, 1), value);
	valueAdded *= (getPrimarySkillTotal() + 40) * m_army.getAIValue() / 40.0;
	return static_cast<int>(valueAdded);
}

int hero::luckIncreaseValue(int value)
{
	int luck = getLuck(0, 0, 1);
	if(luck + value > 3)
	{
		value = 3 - luck;
		if(value <= 0)
			return 0;
	}
	double valueAdded = aiValueOfLuck(luck, value);
	valueAdded *= (getPrimarySkillTotal() + 40) * m_army.getAIValue() / 40.0;
	return static_cast<int>(valueAdded);
}

int hero::valueOfSpell(int spell) const
{
	if(!isWieldingArtifact(ARTIFACT_SPELLBOOK) || spellIsAvailable(spell))
		return 0;
	const auto & tr = getSpellTraits(spell);
	if(tr.m_level > getSecondarySkill(eSecSkillWisdom) + 2)
		return 0;
	return static_cast<int>(aiGetSpellValue(this, spell));
}

int hero::getNumberInBackpack(int countScrolls) const
{
	int count = 0;
	for(int i = 0; i < HERO_BACKPACK_CAPACITY; ++i)
	{
		if(m_backpack[i].m_artifactId != ARTIFACT_NONE)
		{
			if(countScrolls || m_backpack[i].m_artifactId != ARTIFACT_SPELL_SCROLL)
				count++;
		}
	}
	return count;
}

int hero::getLastBackpackIndex() const
{
	int last = -1;
	for(int i = 0; i < HERO_BACKPACK_CAPACITY; ++i)
		if(m_backpack[i].m_artifactId != ARTIFACT_NONE)
			last = i;
	return last;
}

bool hero::canReplaceArtifactInSlot(TArtifact artId, int slot) const
{
	if(artId == ARTIFACT_NONE || slot < 0 || slot >= 17)
		return false;
	int primary = getPrimaryEquipSlotForArtifact(artId);
	if(primary < 0)
		return false;
	if(primary == eArtifactSlotRightRing)
		return slot == eArtifactSlotRightRing || slot == eArtifactSlotLeftRing;
	if(primary == eArtifactSlotMisc1)
		return (slot >= eArtifactSlotMisc1 && slot <= eArtifactSlotMisc4);
	return slot == primary;
}

static void applyArtifactPrimarySkillDelta(hero & h, TArtifact artId, int sign)
{
	int idNum = static_cast<int>(artId);
	if(idNum < 0 || idNum >= static_cast<int>(ARTIFACT_COUNT))
		return;
	if(::LIBRARY && ::LIBRARY->arth.get())
	{
		if(const auto * a = dynamic_cast<const CArtifact *>(::LIBRARY->arth->getById(ArtifactID(idNum))))
		{
			for(const auto & b : a->getExportedBonusList())
			{
				if(b->type == BonusType::PRIMARY_SKILL)
				{
					int sk = b->subtype.as<PrimarySkill>().getNum();
					if(sk >= 0 && sk < kNumPrimarySkills)
						h.m_stats[sk] = static_cast<signed char>(std::clamp<int>(h.m_stats[sk] + sign * b->val, -99, 99));
				}
			}
		}
	}
}

void hero::equipArtifact(type_artifact art, int slot)
{
	if(slot < 0)
	{
		int primary = getPrimaryEquipSlotForArtifact(art.m_artifactId);
		if(primary >= 0 && primary < kNumAllArtifactSlots)
			slot = primary;
		else
			return;
	}
	if(slot >= 0 && slot < kNumAllArtifactSlots)
	{
		if(m_equipped[slot].m_artifactId != ARTIFACT_NONE)
			applyArtifactPrimarySkillDelta(*this, m_equipped[slot].m_artifactId, -1);
		m_equipped[slot] = art;
		if(art.m_artifactId != ARTIFACT_NONE)
			applyArtifactPrimarySkillDelta(*this, art.m_artifactId, +1);
	}
}

void hero::removeArtifact(int slot)
{
	if(slot >= 0 && slot < kNumAllArtifactSlots)
	{
		if(m_equipped[slot].m_artifactId != ARTIFACT_NONE)
			applyArtifactPrimarySkillDelta(*this, m_equipped[slot].m_artifactId, -1);
		m_equipped[slot] = type_artifact(ARTIFACT_NONE);
	}
}

void hero::addToBackpack(type_artifact art, int slot)
{
	if(art.m_artifactId == ARTIFACT_NONE)
		return;
	if(slot >= 0 && slot < HERO_BACKPACK_CAPACITY && m_backpack[slot].m_artifactId == ARTIFACT_NONE)
	{
		m_backpack[slot] = art;
		return;
	}
	for(int i = 0; i < HERO_BACKPACK_CAPACITY; ++i)
	{
		if(m_backpack[i].m_artifactId == ARTIFACT_NONE)
		{
			m_backpack[i] = art;
			return;
		}
	}
}

void hero::removeBackpackArtifact(int slot)
{
	if(slot >= 0 && slot < HERO_BACKPACK_CAPACITY)
		m_backpack[slot] = type_artifact(ARTIFACT_NONE);
}

bool hero::hasArtifact(int artifactId) const
{
	if(isWieldingArtifact(artifactId))
		return true;
	for(int i = 0; i < HERO_BACKPACK_CAPACITY; ++i)
		if(m_backpack[i].m_artifactId == artifactId)
			return true;
	return false;
}

// ============================================================================
// town adventure methods
// ============================================================================

void town::getBuildingCost(int buildingId, int cost[NUM_RESOURCES]) const
{
	std::memset(cost, 0, sizeof(int) * NUM_RESOURCES);
	if(buildingId >= 0 && buildingId < MAX_BUILDING_TYPE)
	{
		for(int r = 0; r < NUM_RESOURCES; ++r)
			cost[r] = m_buildingCosts[buildingId][r];
	}
}

const int * town::getBuildCostArray(int buildingId) const
{
	static const int kZeroCost[NUM_RESOURCES] = {0};
	if(buildingId < 0 || buildingId >= MAX_BUILDING_TYPE)
		return kZeroCost;
	return m_buildingCosts[buildingId];
}

armyGroup & town::getArmy()
{
	if(m_garrisonHeroId >= 0 && ctx().gamePtr)
	{
		if(hero * h = ctx().gamePtr->getHero(m_garrisonHeroId))
			return h->m_army;
	}
	return m_garrisonArmy;
}

const armyGroup & town::getArmy() const
{
	if(m_garrisonHeroId >= 0 && ctx().gamePtr)
	{
		if(const hero * h = ctx().gamePtr->getHero(m_garrisonHeroId))
			return h->m_army;
	}
	return m_garrisonArmy;
}

int town::getCastleGrowthBonus(TCreatureType creature) const
{
	int baseGrowth = getCreatureTraits(creature).growthRate;
	if(hasBuilding(CASTLE_CASTLE_ID, true))
		return baseGrowth;
	if(hasBuilding(CASTLE_CITADEL_ID, true))
		return baseGrowth / 2;
	return 0;
}

bool town::buyBuilding(int buildingId)
{
	if(buildingId < 0 || buildingId >= MAX_BUILDING_TYPE)
		return false;
	if(m_builtThisTurn || hasBuilding(buildingId, true))
		return false;
	if(!ctx().gamePtr || m_owner < 0 || m_owner >= NUM_PLAYERS)
		return false;
	playerData & player = ctx().gamePtr->m_players[m_owner];
	const int * cost = getBuildCostArray(buildingId);
	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		if(player.m_resources[r] < cost[r])
			return false;
	}

	if(ctx().actionSink)
	{
		if(!ctx().actionSink->buyBuilding(m_id, buildingId))
			return false;
		ctx().actionSink->resyncFromVCMI();
		return true;
	}

	for(int r = 0; r < NUM_RESOURCES; ++r)
		player.m_resources[r] -= cost[r];
	m_fullBuildingMask |= g_bitNumber[buildingId];
	m_populationMask |= g_bitNumber[buildingId];
	m_buildableNowMask &= ~g_bitNumber[buildingId];
	m_builtThisTurn = true;
	if(buildingId >= MAGE_GUILD_ID && buildingId <= MAGE_GUILD5_ID)
		m_mageLevel = std::max(m_mageLevel, buildingId - MAGE_GUILD_ID + 1);
	return true;
}

void town::giveSpells(hero * currentHero) const
{
	if(!currentHero || !currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
		return;
	int maxLevel = std::min(m_mageLevel, currentHero->getSecondarySkill(eSecSkillWisdom) + 2);
	for(int lvl = 0; lvl < maxLevel && lvl < 5; ++lvl)
	{
		for(int s = 0; s < m_mageGuildSpellCounts[lvl] && s < 6; ++s)
		{
			int sp = m_mageGuildSpells[lvl][s];
			if(sp >= 0 && sp < kNumSpells)
			{
				currentHero->m_availableSpells[sp] = 1;
				currentHero->m_spellbookSpells[sp] = 1;
			}
		}
	}
}

bool town::hire(hero * candidate, int playerId)
{
	if(!candidate || !ctx().gamePtr || playerId < 0 || playerId >= NUM_PLAYERS)
		return false;
	playerData & player = ctx().gamePtr->m_players[playerId];
	int recruitSlot = -1;
	if(player.m_recruits[0] == candidate->m_id) recruitSlot = 0;
	else if(player.m_recruits[1] == candidate->m_id) recruitSlot = 1;

	if(ctx().actionSink && recruitSlot >= 0)
	{
		if(!ctx().actionSink->hireHero(m_id, recruitSlot))
			return false;
		ctx().actionSink->resyncFromVCMI();
		return true;
	}

	if(player.m_resources[RESOURCE_GOLD] < g_heroGoldCost || player.m_numHeroes >= playerData::HERO_SLOT_COUNT)
		return false;
	player.m_resources[RESOURCE_GOLD] -= g_heroGoldCost;
	candidate->m_owner = static_cast<signed char>(playerId);
	candidate->m_x = m_x;
	candidate->m_y = m_y;
	candidate->m_z = m_z;
	candidate->m_onMap = true;
	m_visitingHeroId = candidate->m_id;
	player.m_heroes[player.m_numHeroes++] = candidate->m_id;
	if(recruitSlot >= 0)
		player.m_recruits[recruitSlot] = -1;
	return true;
}

void town::swapHeroes()
{
	if(ctx().actionSink)
	{
		if(ctx().actionSink->swapGarrisonHero(m_id))
			ctx().actionSink->resyncFromVCMI();
		return;
	}
	std::swap(m_garrisonHeroId, m_visitingHeroId);
}

void town::removeGarrisonHero()
{
	if(m_garrisonHeroId < 0 || m_visitingHeroId >= 0)
		return;
	swapHeroes();
}

short town::getGrowthRate(int dwelling) const
{
	if(dwelling < 0 || dwelling >= 14)
		return 0;
	int townType = std::clamp<int>(static_cast<unsigned char>(m_type), 0, TOWN_TYPE_COUNT - 1);
	int level = dwelling % TOWN_DWELLING_COUNT;
	bool upgraded = dwelling >= TOWN_DWELLING_COUNT;
	int bId = (upgraded ? DWELLING_0_UPG_ID : DWELLING_0_ID) + level;
	if(!hasBuilding(bId, false))
		return 0;
	// If base dwelling, don't double-count if upgraded dwelling is built
	if(!upgraded && hasBuilding(DWELLING_0_UPG_ID + level, false))
		return 0;

	TCreatureType cre = g_dwellingType[townType][dwelling];
	int baseGrowth = getCreatureTraits(cre).growthRate;
	int bonus = 0;
	if(hasBuilding(CASTLE_CASTLE_ID, true))
		bonus += baseGrowth;
	else if(hasBuilding(CASTLE_CITADEL_ID, true))
		bonus += baseGrowth / 2;
	return static_cast<short>(baseGrowth + bonus);
}

int town::getGoldIncome() const
{
	int income = 500;
	if(hasBuilding(HALL_CAPITOL_ID, true)) income = 4000;
	else if(hasBuilding(HALL_CITY_ID, true)) income = 2000;
	else if(hasBuilding(HALL_TOWN_ID, true)) income = 1000;
	if(hasBuilding(HOLY_GRAIL_ID, true)) income += 5000;
	return income;
}

int town::getResourceSiloType() const
{
	switch(m_type)
	{
	case TOWN_CASTLE:
	case TOWN_STRONGHOLD:
	case TOWN_FORTRESS:
		return WOOD; // wood+ore (retail treats primary silo resource)
	case TOWN_RAMPART: return CRYSTAL;
	case TOWN_TOWER:   return GEMS;
	case TOWN_INFERNO: return MERCURY;
	case TOWN_NECROPOLIS: return MERCURY;
	case TOWN_DUNGEON: return SULFUR;
	case TOWN_CONFLUX: return CRYSTAL;
	default: return WOOD;
	}
}

// ============================================================================
// playerData adventure methods
// ============================================================================

bool playerData::hasCapitol() const
{
	if(!ctx().gamePtr)
		return false;
	for(int i = 0; i < m_numTowns; ++i)
	{
		const town * t = ctx().gamePtr->getTown(m_townIds[i]);
		if(t && t->hasBuilding(HALL_CAPITOL_ID, true))
			return true;
	}
	return false;
}

bool playerData::hasGivenArtifact(int whichArtifact) const
{
	return numOfGivenArtifact(whichArtifact) > 0;
}

int playerData::numOfGivenArtifact(int whichArtifact) const
{
	if(!ctx().gamePtr)
		return 0;
	int count = 0;
	for(int i = 0; i < m_numHeroes; ++i)
	{
		const hero * h = ctx().gamePtr->getHero(m_heroes[i]);
		if(h && h->isWieldingArtifact(whichArtifact))
			count++;
	}
	return count;
}

int playerData::buildingsOwned(int townType, int buildingId, int mageLevel) const
{
	if(!ctx().gamePtr)
		return 0;
	int count = 0;
	for(int i = 0; i < m_numTowns; ++i)
	{
		const town * t = ctx().gamePtr->getTown(m_townIds[i]);
		if(!t) continue;
		if(townType >= 0 && t->m_type != townType) continue;
		if(mageLevel > 0)
		{
			if(t->hasBuilding(MAGE_GUILD_ID + mageLevel - 1, true))
				count++;
		}
		else if(t->hasBuilding(buildingId, true))
		{
			count++;
		}
	}
	return count;
}

int playerData::findHero(int id) const
{
	for(int i = 0; i < m_numHeroes; ++i)
		if(m_heroes[i] == id)
			return i;
	return -1;
}

int playerData::findTown(int id) const
{
	for(int i = 0; i < m_numTowns; ++i)
		if(m_townIds[i] == id)
			return i;
	return -1;
}

void playerData::guessGrailLocation(int playerId)
{
	if(m_puzzleGuess.isValid())
		return;
	type_point guess = aiAttemptPuzzleGuess(playerId);
	if(guess.isValid())
		m_puzzleGuess = guess;
}

// ============================================================================
// game adventure methods
// ============================================================================

NewmapCell * game::getCell(type_point pt)
{
	if(!m_worldMap)
		return nullptr;
	return m_worldMap->cell(pt.m_x, pt.m_y, pt.m_z);
}

const NewmapCell * game::getCell(type_point pt) const
{
	if(!m_worldMap)
		return nullptr;
	return m_worldMap->cell(pt.m_x, pt.m_y, pt.m_z);
}

unsigned char game::getMapExtra(type_point pt) const
{
	if(!m_worldMap)
		return 0;
	return m_worldMap->getVisibility(pt);
}

int game::getTownId(int x, int y, int z) const
{
	for(int i = 0; i < static_cast<int>(m_towns.size()); ++i)
	{
		if(m_towns[static_cast<size_t>(i)].m_x == x
			&& m_towns[static_cast<size_t>(i)].m_y == y
			&& m_towns[static_cast<size_t>(i)].m_z == z)
			return i;
	}
	return -1;
}

bool game::findAdjacentMonster(type_point pt, type_point & outMonster, type_point ignoredMonster) const
{
	if(!m_worldMap)
		return false;
	const NewmapCell * c = getCell(pt);
	if(c && c->m_isGuardedByMonster && c->m_guardMonsterPos.isValid() && c->m_guardMonsterPos != ignoredMonster)
	{
		outMonster = c->m_guardMonsterPos;
		return true;
	}
	for(int dir = 0; dir < MAP_DIRECTION_COUNT; ++dir)
	{
		type_point np(static_cast<short>(pt.m_x + g_normalDirTable[dir].m_x),
			static_cast<short>(pt.m_y + g_normalDirTable[dir].m_y), pt.m_z);
		if(np == ignoredMonster)
			continue;
		const NewmapCell * nc = getCell(np);
		if(nc && nc->m_type == MONSTER && nc->m_isTrigger)
		{
			outMonster = np;
			return true;
		}
	}
	return false;
}

type_point game::getUndergroundGateExit(type_point entrance) const
{
	int channel = -1;
	for(const auto & tp : m_teleports)
	{
		if(tp.m_isSubterraneanGate && tp.m_pos == entrance)
		{
			channel = tp.m_channelId;
			break;
		}
	}
	if(channel < 0)
		return type_point(-1, -1, -1);
	for(const auto & tp : m_teleports)
	{
		if(tp.m_isSubterraneanGate && tp.m_channelId == channel && tp.m_pos != entrance)
			return tp.m_pos;
	}
	return type_point(-1, -1, -1);
}

std::vector<type_point> game::getTeleportExits(int channelId, bool oneWayOnly, bool whirlpool, type_point excludePos) const
{
	std::vector<type_point> res;
	for(const auto & tp : m_teleports)
	{
		if(whirlpool)
		{
			if(tp.m_isWhirlpool && tp.m_pos != excludePos)
				res.push_back(tp.m_pos);
		}
		else if(oneWayOnly)
		{
			if(tp.m_isOneWayExit && tp.m_channelId == channelId && tp.m_pos != excludePos)
				res.push_back(tp.m_pos);
		}
		else
		{
			if(!tp.m_isOneWayEntrance && !tp.m_isOneWayExit && !tp.m_isSubterraneanGate && !tp.m_isWhirlpool
				&& tp.m_channelId == channelId && tp.m_pos != excludePos)
				res.push_back(tp.m_pos);
		}
	}
	return res;
}

mine * game::getMine(int id)
{
	if(id < 0 || id >= static_cast<int>(m_mines.size()))
		return nullptr;
	return &m_mines[static_cast<size_t>(id)];
}

garrison * game::getGarrison(int id)
{
	if(id < 0 || id >= static_cast<int>(m_garrisons.size()))
		return nullptr;
	return &m_garrisons[static_cast<size_t>(id)];
}

generator * game::getGenerator(int id)
{
	if(id < 0 || id >= static_cast<int>(m_generators.size()))
		return nullptr;
	return &m_generators[static_cast<size_t>(id)];
}

TSeerHut * game::getSeerHut(int id)
{
	if(id < 0 || id >= static_cast<int>(m_seerHuts.size()))
		return nullptr;
	return &m_seerHuts[static_cast<size_t>(id)];
}

TBlackMarket * game::getBlackMarket(int id)
{
	if(id < 0 || id >= static_cast<int>(m_blackMarkets.size()))
		return nullptr;
	return &m_blackMarkets[static_cast<size_t>(id)];
}

type_university * game::getUniversity(int id)
{
	if(id < 0 || id >= static_cast<int>(m_universities.size()))
		return nullptr;
	return &m_universities[static_cast<size_t>(id)];
}

int game::experienceValueOfStack(const armyGroup * group, const hero * defeatedHero) const
{
	int exp = defeatedHero ? 500 : 0;
	if(!group)
		return exp;
	for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
	{
		int cre = group->m_armies[i];
		if(cre != CREATURE_NONE && group->m_numTroops[i] > 0)
			exp += getCreatureTraits(cre).hitPoints * group->m_numTroops[i];
	}
	return exp;
}

void game::calculateProduction()
{
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		if(m_playerDisabled[p])
			continue;
		auto & player = m_players[p];
		std::memset(player.m_ai.m_turnProductionResource, 0, sizeof(player.m_ai.m_turnProductionResource));

		// Town gold + silo production
		for(int ti = 0; ti < player.m_numTowns; ++ti)
		{
			const town * t = getTown(player.m_townIds[ti]);
			if(!t) continue;
			player.m_ai.m_turnProductionResource[RESOURCE_GOLD] += t->getGoldIncome();
			if(t->hasBuilding(MARKETPLACE_SILO_ID, true))
			{
				int rType = t->getResourceSiloType();
				if(rType == WOOD)
				{
					player.m_ai.m_turnProductionResource[WOOD] += 1;
					player.m_ai.m_turnProductionResource[ORE] += 1;
				}
				else if(rType >= 0 && rType < NUM_RESOURCES)
				{
					player.m_ai.m_turnProductionResource[rType] += 1;
				}
			}
		}

		// Owned mines
		for(const auto & m : m_mines)
		{
			if(m.m_playerOwner == p && m.m_resourceType >= 0 && m.m_resourceType < NUM_RESOURCES)
				player.m_ai.m_turnProductionResource[m.m_resourceType] += m.m_dailyIncome;
		}

		// Hero Estates + resource-generating artifacts
		for(int hi = 0; hi < player.m_numHeroes; ++hi)
		{
			const hero * h = getHero(player.m_heroes[hi]);
			if(!h) continue;
			static const int kEstatesIncome[4] = {0, 125, 250, 500};
			int est = h->getSecondarySkill(eSecSkillEstates);
			player.m_ai.m_turnProductionResource[RESOURCE_GOLD] += kEstatesIncome[std::clamp(est, 0, 3)];
			if(h->isWieldingArtifact(ARTIFACT_ENDLESS_SACK_OF_GOLD)) player.m_ai.m_turnProductionResource[RESOURCE_GOLD] += 1000;
			if(h->isWieldingArtifact(ARTIFACT_ENDLESS_BAG_OF_GOLD))  player.m_ai.m_turnProductionResource[RESOURCE_GOLD] += 750;
			if(h->isWieldingArtifact(ARTIFACT_ENDLESS_PURSE_OF_GOLD)) player.m_ai.m_turnProductionResource[RESOURCE_GOLD] += 500;
			if(h->isWieldingArtifact(ARTIFACT_INEXHAUSTIBLE_CART_OF_LUMBER)) player.m_ai.m_turnProductionResource[WOOD] += 1;
			if(h->isWieldingArtifact(ARTIFACT_INEXHAUSTIBLE_CART_OF_ORE))    player.m_ai.m_turnProductionResource[ORE] += 1;
			if(h->isWieldingArtifact(ARTIFACT_EVERFLOWING_CRYSTAL_CLOAK))    player.m_ai.m_turnProductionResource[CRYSTAL] += 1;
			if(h->isWieldingArtifact(ARTIFACT_RING_OF_INFINITE_GEMS))        player.m_ai.m_turnProductionResource[GEMS] += 1;
			if(h->isWieldingArtifact(ARTIFACT_EVERPOURING_VIAL_OF_MERCURY))  player.m_ai.m_turnProductionResource[MERCURY] += 1;
			if(h->isWieldingArtifact(ARTIFACT_EVERSMOKING_RING_OF_SULFUR))   player.m_ai.m_turnProductionResource[SULFUR] += 1;
			if(h->isWieldingArtifact(ARTIFACT_CORNUCOPIA))
			{
				player.m_ai.m_turnProductionResource[MERCURY] += 4;
				player.m_ai.m_turnProductionResource[SULFUR] += 4;
				player.m_ai.m_turnProductionResource[CRYSTAL] += 4;
				player.m_ai.m_turnProductionResource[GEMS] += 4;
			}
		}
	}
}

int game::setupPuzzlePieces(int player, int /*countOnly*/) const
{
	if(player < 0 || player >= NUM_PLAYERS || m_totalObelisks <= 0)
		return 0;
	int visited = m_players[player].m_obelisksVisited;
	int pieces = (visited * 48) / m_totalObelisks;
	return std::clamp(pieces, 0, 48);
}

type_point game::getPuzzleOrigin() const
{
	if(!m_ultimateArtifactPresent || m_ultimateArtifactX < 0)
		return type_point(-1, -1, -1);
	int ox = std::clamp(m_ultimateArtifactX - 9, 0, std::max(0, ctx().mapWidth - 19));
	int oy = std::clamp(m_ultimateArtifactY - 8, 0, std::max(0, ctx().mapHeight - 17));
	return type_point(ox, oy, m_ultimateArtifactZ);
}

// ============================================================================
// TSeerReward & TSeerHut valuation (ported from homm3-decomp/src/seerhut.cpp)
// ============================================================================

int TSeerReward::getValue(const hero * currentHero) const
{
	if(!currentHero)
		return 0;
	switch(m_rewardType)
	{
	case eRewardExperience:
		return static_cast<int>(m_param1 * currentHero->m_turnExperienceToRvRatio);
	case eRewardMana:
		return static_cast<int>(currentHero->getValueOfKnowledge() * m_param1 / 20);
	case eRewardMorale:
		return const_cast<hero *>(currentHero)->moraleIncreaseValue(m_param1);
	case eRewardLuck:
		return const_cast<hero *>(currentHero)->luckIncreaseValue(m_param1);
	case eRewardResource:
	{
		playerData * p = currentHero->getPlayer();
		if(!p || m_param2 < 0 || m_param2 >= NUM_RESOURCES)
			return 0;
		return static_cast<int>(m_param1 * p->m_ai.m_resourceValue[m_param2]);
	}
	case eRewardPrimarySkill:
		switch(m_param1)
		{
		case PRIMARY_SKILL_ATTACK:
		case PRIMARY_SKILL_DEFENSE:
			return static_cast<int>(m_param2 * currentHero->m_turnExperienceToRvRatio * currentHero->getExperienceIncrement());
		case PRIMARY_SKILL_SPELL_POWER:
			return static_cast<int>(m_param2 * currentHero->getValueOfPower());
		case PRIMARY_SKILL_KNOWLEDGE:
			return static_cast<int>(m_param2 * currentHero->getValueOfKnowledge());
		default:
			return 0;
		}
	case eRewardSecondarySkill:
		return const_cast<hero *>(currentHero)->getSeerSkillRewardValue(m_param1, m_param2);
	case eRewardArtifact:
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return 0;
		return static_cast<int>(aiGetValueOfArtifact(type_artifact(static_cast<TArtifact>(m_param1)), currentHero->m_owner));
	case eRewardSpell:
		return currentHero->valueOfSpell(m_param1);
	case eRewardCreature:
		return getCreatureTraits(m_param1).AI_value * m_param2;
	default:
		return 0;
	}
}

int TSeerHut::getPaymentValue(int playerId) const
{
	int total = m_questPaymentGoldEquiv;
	if(ctx().gamePtr && playerId >= 0 && playerId < NUM_PLAYERS)
	{
		const auto & p = ctx().gamePtr->m_players[playerId];
		for(int r = 0; r < NUM_RESOURCES; ++r)
			total += static_cast<int>(m_questPaymentResources[r] * p.m_ai.m_resourceValue[r]);
		for(TArtifact a : m_questArtifacts)
			total += static_cast<int>(aiGetValueOfArtifact(type_artifact(a), playerId));
		total += static_cast<int>(m_questCreatures.getAIValue());
	}
	return total;
}

int TSeerHut::getValue(const hero * currentHero) const
{
	if(!currentHero || !m_hasQuest || m_completed || m_expired)
		return 0;
	int value = m_reward.getValue(currentHero);
	if(!playerHasInfo(currentHero->m_owner))
		return std::max(value, 20);
	if(m_isSatisfiedByActiveHero)
		return value - getPaymentValue(currentHero->m_owner);
	return 0;
}

} // namespace RetailAI::shadow
