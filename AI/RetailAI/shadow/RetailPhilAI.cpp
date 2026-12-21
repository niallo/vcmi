/*
 * RetailPhilAI.cpp, part of VCMI engine
 *
 * Direct port of retail Heroes III Complete Adventure AI turn coordinator,
 * map object valuator, dialog/visit decision handlers, and Grail puzzle solver
 * (homm3-decomp/src/philai.cpp & src/puzzlewindow.cpp).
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

inline bool onMySide(int whichPlayer)
{
	if(whichPlayer < 0 || !g_game)
		return false;
	return g_game->onSameTeam(whichPlayer, ctx().netLocalGamePos);
}

inline bool isPointValid(type_point pt)
{
	return pt.m_x >= 0 && pt.m_x < g_mapWidth
		&& pt.m_y >= 0 && pt.m_y < g_mapHeight
		&& pt.m_z >= 0 && pt.m_z < (g_game ? g_game->getNumMapLevels() : 1);
}

const TArtifact g_legionArtifacts[5] = {
	ARTIFACT_LEGS_OF_LEGION, ARTIFACT_LOINS_OF_LEGION,
	ARTIFACT_TORSO_OF_LEGION, ARTIFACT_ARMS_OF_LEGION,
	ARTIFACT_HEAD_OF_LEGION
};

long getSchoolValue(const hero * ourHero, TSecondarySkill skill)
{
	type_spellvalue value(ourHero);
	long baseValue = value.getBestSpellValue(SPELL_VALUE_CLASS_MASK);

	signed char level = static_cast<signed char>(ourHero->getSecondarySkill(skill));
	int oldLevel = level;
	auto * mutableHero = const_cast<hero *>(ourHero);
	mutableHero->m_skillLevel[skill] = static_cast<signed char>(oldLevel == 0 ? eMasteryExpert : (level + 1));

	long schoolValue = value.getBestSpellValue(SPELL_VALUE_CLASS_MASK) - baseValue;
	mutableHero->m_skillLevel[skill] = static_cast<signed char>(oldLevel);
	return schoolValue;
}

long getArtifactPurchasePrice(TArtifact artifact, long marketCount, EGameResource * bestResource)
{
	long price = getArtifactTraits(artifact).m_cost;
	*bestResource = GOLD;
	marketCount = std::clamp<long>(marketCount, 1, 10);
	price = static_cast<long>(static_cast<float>(price) / g_artifactPurchaseEfficiency[marketCount]);
	long bestPrice = price;
	const playerData * curPlayer = ctx().currentPlayerPtr;
	if(!curPlayer)
		return bestPrice;
	long bestValue = static_cast<long>(static_cast<double>(price) * curPlayer->m_ai.m_resourceValue[GOLD]);

	for(int i = WOOD; i < GOLD; ++i)
	{
		auto res = static_cast<EGameResource>(i);
		long amount = price * 2 / std::max(1L, getMarketValue(res));
		if(amount <= curPlayer->m_resources[i])
		{
			long value = static_cast<long>(static_cast<double>(amount) * curPlayer->m_ai.m_resourceValue[i]);
			if(value <= bestValue)
			{
				bestValue = value;
				bestPrice = amount;
				*bestResource = res;
			}
		}
	}
	return bestPrice;
}

long getArtifactPurchaseValue(TArtifact artifactId, long marketCount, const long * funds)
{
	if(artifactId == ARTIFACT_NONE || !ctx().currentPlayerPtr)
		return 0;
	EGameResource resource = GOLD;
	long price = getArtifactPurchasePrice(artifactId, marketCount, &resource);
	if(price > funds[resource])
		return 0;
	type_artifact artifact(artifactId);
	long value = static_cast<long>(
		static_cast<double>(aiGetValueOfArtifact(artifact, ctx().netLocalGamePos))
		- static_cast<double>(price) * ctx().currentPlayerPtr->m_ai.m_resourceValue[resource]);
	return value < 0 ? 0 : value;
}

void buyArtifactsFromList(hero * currentHero, TArtifact * artifactList, long marketCount)
{
	if(!currentHero || !ctx().currentPlayerPtr)
		return;
	EGameResource resource = GOLD;
	long bestArtifact;
	do
	{
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return;
		bestArtifact = -1;
		long bestValue = 0;
		for(int i = 0; i < 7; ++i)
		{
			if(artifactList[i] != ARTIFACT_NONE)
			{
				long value = getArtifactPurchaseValue(artifactList[i], marketCount, ctx().currentPlayerPtr->m_resources);
				if(value > bestValue)
				{
					bestValue = value;
					bestArtifact = i;
				}
			}
		}
		if(bestArtifact >= 0)
		{
			long price = getArtifactPurchasePrice(artifactList[bestArtifact], marketCount, &resource);
			ctx().currentPlayerPtr->m_resources[resource] -= price;
			currentHero->giveArtifact(type_artifact(artifactList[bestArtifact]), 1, 1);
			artifactList[bestArtifact] = ARTIFACT_NONE;
		}
	} while(bestArtifact >= 0);
	aiEquipArtifacts(currentHero);
}

long valueOfUniversityHelper(const hero * currentHero, const type_university * university, unsigned char mustPay)
{
	if(!currentHero || !university || !ctx().currentPlayerPtr)
		return 0;
	if(currentHero->m_skillCount >= kNumSecSkillsPerHero)
		return 0;
	if(mustPay && ctx().currentPlayerPtr->m_resources[GOLD] < 2000)
		return 0;
	int hClass = std::clamp(currentHero->m_heroClass, 0, 17);
	long total = 0;
	for(int i = 0; i < 4; ++i)
	{
		int skill = university->m_skills[i];
		if(skill < 0 || skill >= kNumSecSkills)
			continue;
		if(g_heroClassSkillChances[hClass][skill] > 0
			&& currentHero->getSecondarySkill(static_cast<TSecondarySkill>(skill)) <= 0
			&& wantsSkillForAI(currentHero, static_cast<TSecondarySkill>(skill), 1))
			total += getSkillValueForAI(currentHero, static_cast<TSecondarySkill>(skill), 1);
	}
	return total;
}

long valueOfWarFactoryEngine(const hero * currentHero, TArtifact engine, long moveCost)
{
	if(!currentHero || !g_game || !ctx().currentPlayerPtr)
		return 0;
	if(currentHero->hasArtifact(engine) || !g_game->m_setup.m_difficulty)
		return 0;
	long artifactValue = aiGetValueOfArtifact(type_artifact(engine), currentHero, 0, 1);
	TCreatureType creature = siegeArtifactToCreature(engine);
	const int * costs = getCreatureTraits(creature).cost;
	const double * resourceValues = ctx().currentPlayerPtr->m_ai.m_resourceValue;
	long resourceCost = 0;
	for(int r = 0; r < NUM_RESOURCES; ++r)
	{
		if(ctx().currentPlayerPtr->m_resources[r] < costs[r])
			return 0;
		resourceCost += static_cast<long>(costs[r] * resourceValues[r]);
	}
	if(moveCost <= 500)
		resourceCost = 0;
	if(resourceCost > artifactValue)
		return 0;
	return artifactValue - resourceCost;
}

long valueOfWarFactoryTotal(const hero * currentHero, long moveCost)
{
	return valueOfWarFactoryEngine(currentHero, ARTIFACT_FIRST_AID_TENT, moveCost)
		+ valueOfWarFactoryEngine(currentHero, ARTIFACT_AMMO_CART, moveCost)
		+ valueOfWarFactoryEngine(currentHero, ARTIFACT_BALLISTA, moveCost);
}

void visitWarFactoryEngine(hero * currentHero, TArtifact engine)
{
	if(valueOfWarFactoryEngine(currentHero, engine, 0) <= 0)
		return;
	if(ctx().actionSink)
	{
		if(ctx().actionSink->buyWarMachineOrSpellbook(currentHero->m_id, engine))
			ctx().actionSink->resyncFromVCMI();
		return;
	}
	TCreatureType creature = siegeArtifactToCreature(engine);
	const int * costs = getCreatureTraits(creature).cost;
	for(int r = 0; r < NUM_RESOURCES; ++r)
		ctx().currentPlayerPtr->m_resources[r] -= costs[r];
	currentHero->giveArtifact(type_artifact(engine), 1, 1);
}

void buySiegeEngine(hero * currentHero, town * currentTown, type_building_id building, TArtifact engine)
{
	if(!currentHero || !currentTown || !ctx().currentPlayerPtr || currentHero->hasArtifact(engine))
		return;
	long value = aiGetValueOfArtifact(type_artifact(engine), currentHero, 0, 1);
	if(value <= 0)
		return;
	TCreatureType creature = siegeArtifactToCreature(engine);
	const int * costs = getCreatureTraits(creature).cost;
	for(int r = 0; r < NUM_RESOURCES; ++r)
		if(ctx().currentPlayerPtr->m_resources[r] < costs[r])
			return;

	if(!currentTown->hasBuilding(building, true))
	{
		if(!currentTown->buyBuilding(building))
			return;
		for(int r = 0; r < NUM_RESOURCES; ++r)
			if(ctx().currentPlayerPtr->m_resources[r] < costs[r])
				return;
	}

	if(ctx().actionSink)
	{
		if(ctx().actionSink->buyWarMachineOrSpellbook(currentHero->m_id, engine))
			ctx().actionSink->resyncFromVCMI();
		return;
	}
	for(int r = 0; r < NUM_RESOURCES; ++r)
		ctx().currentPlayerPtr->m_resources[r] -= costs[r];
	currentHero->giveArtifact(type_artifact(engine), 1, 1);
}

void upgradeCreaturesInTown(hero * currentHero, const town * currentTown)
{
	if(!currentHero || !currentTown || !ctx().currentPlayerPtr)
		return;
	int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	int difference[NUM_RESOURCES];

	for(int d = 0; d < TOWN_DWELLING_COUNT; ++d)
	{
		if(!currentTown->hasBuilding(DWELLING_0_UPG_ID + d, true))
			continue;
		TCreatureType base = g_dwellingType[tType][d];
		TCreatureType upgrade = g_dwellingType[tType][d + TOWN_DWELLING_COUNT];
		for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
		{
			if(currentHero->m_army.m_armies[slot] != base || currentHero->m_army.m_numTroops[slot] <= 0)
				continue;
			const int * baseCost = getCreatureTraits(base).cost;
			const int * upgCost = getCreatureTraits(upgrade).cost;
			long amount = currentHero->m_army.m_numTroops[slot];
			int r = 0;
			for(; r < NUM_RESOURCES; ++r)
			{
				difference[r] = (upgCost[r] - baseCost[r]) * static_cast<int>(amount);
				if(difference[r] > ctx().currentPlayerPtr->m_resources[r])
					break;
			}
			if(r < NUM_RESOURCES)
				continue;

			if(ctx().actionSink)
			{
				if(ctx().actionSink->upgradeCreature(currentHero->m_vcmiObjectId, slot, upgrade))
					ctx().actionSink->resyncFromVCMI();
			}
			else
			{
				for(int dr = 0; dr < NUM_RESOURCES; ++dr)
					ctx().currentPlayerPtr->m_resources[dr] -= difference[dr];
				currentHero->m_army.m_armies[slot] = upgrade;
			}
		}
	}
}

void buySpecialBuilding(const hero * currentHero, town * currentTown)
{
	if(!currentHero || !currentTown || currentHero->m_owner != currentTown->m_owner || g_game->townAlreadyBuiltOn(currentTown->m_id))
		return;
	switch(currentTown->m_type)
	{
	case TOWN_TOWER:
		if(currentTown->canBuild(EXTRA_2_ID)
			&& currentHero->getValueOfKnowledge() > aiResourceCost(currentHero->m_owner, currentTown->getBuildCostArray(EXTRA_2_ID)))
			currentTown->buyBuilding(EXTRA_2_ID);
		break;
	case TOWN_INFERNO:
		if(currentTown->canBuild(EXTRA_2_ID)
			&& currentHero->getValueOfPower() > aiResourceCost(currentHero->m_owner, currentTown->getBuildCostArray(EXTRA_2_ID)))
			currentTown->buyBuilding(EXTRA_2_ID);
		break;
	case TOWN_DUNGEON:
		if(currentTown->canBuild(EXTRA_2_ID)
			&& currentHero->m_turnExperienceToRvRatio * 1000.0 > aiResourceCost(currentHero->m_owner, currentTown->getBuildCostArray(EXTRA_2_ID)))
			currentTown->buyBuilding(EXTRA_2_ID);
		break;
	case TOWN_STRONGHOLD:
		if(currentTown->canBuild(EXTRA_2_ID)
			&& currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio > aiResourceCost(currentHero->m_owner, currentTown->getBuildCostArray(EXTRA_2_ID)))
			currentTown->buyBuilding(EXTRA_2_ID);
		break;
	case TOWN_FORTRESS:
		if(currentTown->canBuild(SPECIAL_BUILDING_ID)
			&& currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio > aiResourceCost(currentHero->m_owner, currentTown->getBuildCostArray(SPECIAL_BUILDING_ID)))
			currentTown->buyBuilding(SPECIAL_BUILDING_ID);
		break;
	case TOWN_CONFLUX:
		if(currentTown->canBuild(EXTRA_0_ID))
		{
			type_university uni;
			uni.initializeMagicSkills();
			if(valueOfUniversityHelper(currentHero, &uni, 0) > 0)
				currentTown->buyBuilding(EXTRA_0_ID);
		}
		break;
	default:
		break;
	}
}

void buyArtifactsInTown(hero * currentHero, town * currentTown)
{
	if(!currentHero || !currentTown || !ctx().currentPlayerPtr)
		return;
	if(currentTown->m_type != TOWN_TOWER && currentTown->m_type != TOWN_DUNGEON)
		return;
	long marketCount = 0;
	for(int ti = 0; ti < ctx().currentPlayerPtr->m_numTowns; ++ti)
	{
		const town * t = g_game->getTown(ctx().currentPlayerPtr->m_townIds[ti]);
		if(t && t->hasBuilding(MARKETPLACE_ID, true))
			++marketCount;
	}
	marketCount = min(marketCount, 10L);
	if(marketCount <= 0)
		return;
	if(!currentTown->hasBuilding(SPECIAL_BUILDING_ID, true))
	{
		if(!currentTown->canBuild(SPECIAL_BUILDING_ID))
			return;
		const int * costs = currentTown->getBuildCostArray(SPECIAL_BUILDING_ID);
		long funds[NUM_RESOURCES];
		for(int r = 0; r < NUM_RESOURCES; ++r)
		{
			funds[r] = ctx().currentPlayerPtr->m_resources[r] - costs[r];
			if(funds[r] < 0)
				return;
		}
		long artVal = 0;
		for(int i = 0; i < 7; ++i)
			artVal += getArtifactPurchaseValue(g_game->m_marketArtifacts[i], marketCount, funds);
		if(artVal < aiResourceCost(ctx().netLocalGamePos, costs))
			return;
		currentTown->buyBuilding(SPECIAL_BUILDING_ID);
	}
	buyArtifactsFromList(currentHero, g_game->m_marketArtifacts, marketCount);
}

const hero * getBestHero(long playerId)
{
	const hero * bestHero = nullptr;
	int bestSkill = 0;
	const playerData & player = g_game->m_players[playerId];
	for(int i = 0; i < player.m_numHeroes; ++i)
	{
		const hero * candidate = g_game->getHero(player.m_heroes[i]);
		if(!candidate) continue;
		int skill = candidate->getPrimarySkillTotal();
		if(skill >= bestSkill)
		{
			bestSkill = skill;
			bestHero = candidate;
		}
	}
	return bestHero;
}

unsigned char shouldGarrisonTown(const hero * currentHero, const town * currentTown)
{
	const auto & vc = g_game->m_mapHeader.m_victoryCondition;
	if(vc.m_type == VICTORY_CAPTURE_TOWN)
	{
		int townId = g_game->getTownId(vc.m_targetPos.m_x, vc.m_targetPos.m_y, vc.m_targetPos.m_z);
		if(townId >= 0 && townId == currentTown->m_id)
		{
			if(currentHero != getBestHero(ctx().netLocalGamePos))
				return 1;
		}
	}
	return 0;
}

void considerGarrisoning(hero * currentHero, town * currentTown)
{
	if(!ctx().currentPlayerPtr || ctx().currentPlayerPtr->m_numHeroes < 2
		|| !g_game->m_setup.m_difficulty || currentTown->m_threateningHeroes > 0)
		return;
	hero * secondHero = (currentTown->m_garrisonHeroId >= 0) ? g_game->getHero(currentTown->m_garrisonHeroId) : nullptr;
	if(secondHero && secondHero->getPrimarySkillTotal() >= currentHero->getPrimarySkillTotal())
		return;
	if(!shouldGarrisonTown(currentHero, currentTown))
		return;
	currentHero->m_movePoints = 0;
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	type_AI_creature_swapper swapper;
	swapper.doSwap(currentHero, &currentTown->getArmy(), secondHero, hasAlliance);
	if(!secondHero)
	{
		currentHero->m_army.mergeArmies(currentTown->getArmy());
		currentTown->getArmy().initialize();
	}
	if(ctx().actionSink)
	{
		int srcObjId = secondHero ? secondHero->m_vcmiObjectId : currentTown->m_vcmiObjectId;
		if(ctx().actionSink->syncArmySwap(currentHero->m_vcmiObjectId, srcObjId, currentHero->m_army, currentTown->getArmy()))
			ctx().actionSink->resyncFromVCMI();
	}
}

void markShipyards(playerData * player, bool enable)
{
	if(!player || !g_game)
		return;
	if(enable && (player->m_resources[WOOD] < 10 || player->m_resources[GOLD] < 1000))
		return;

	int cost[NUM_RESOURCES];
	for(int ti = 0; ti < player->m_numTowns; ++ti)
	{
		town * t = g_game->getTown(player->m_townIds[ti]);
		if(!t || t->m_boatX < 0 || t->m_boatY < 0)
			continue;
		NewmapCell * cell = g_game->getCell(type_point(static_cast<short>(t->m_boatX), static_cast<short>(t->m_boatY), t->m_z));
		if(!cell) continue;
		if(!enable)
		{
			cell->m_canBuildShip = 0;
			continue;
		}
		unsigned char canBuild = 0;
		if(t->hasBuilding(DOCK_ID, true))
		{
			canBuild = 1;
		}
		else if(t->canBuild(DOCK_ID))
		{
			canBuild = 1;
			t->getBuildingCost(DOCK_ID, cost);
			cost[WOOD] += 10;
			cost[GOLD] += 1000;
			for(int r = 0; r < NUM_RESOURCES; ++r)
				if(player->m_resources[r] < cost[r])
					canBuild = 0;
		}
		cell->m_canBuildShip = canBuild;
	}

	for(const auto & sp : player->m_shipyards)
	{
		const NewmapCell * shipyard = g_game->getCell(sp);
		if(!shipyard || shipyard->m_shipyardBoatX < 0 || shipyard->m_shipyardBoatY < 0)
			continue;
		NewmapCell * boatCell = g_game->getCell(type_point(static_cast<short>(shipyard->m_shipyardBoatX), static_cast<short>(shipyard->m_shipyardBoatY), sp.m_z));
		if(boatCell)
			boatCell->m_canBuildShip = enable ? 1 : 0;
	}
}

void checkForTown(hero * currentHero)
{
	if(!currentHero || !g_game)
		return;
	int townId = g_game->getTownId(currentHero->m_x, currentHero->m_y, currentHero->m_z);
	if(townId >= 0)
		aiEnterTown(currentHero, g_game->getTown(townId));
}

// ============================================================================
// Map Object Appraisers (homm3-decomp/src/philai.cpp:1833-4037)
// ============================================================================

int valueOfSpellLocal(const hero * currentHero, SpellID spell)
{
	if(!currentHero->isInSpellbook(spell) && currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
		return static_cast<int>(aiGetSpellValue(currentHero, spell));
	return 0;
}

long valueOfLearning(const hero * currentHero, SpellID spell)
{
	if(spell < 0 || spell >= kNumSpells)
		return 0;
	if(getSpellTraits(spell).m_level > currentHero->getSecondarySkill(eSecSkillWisdom) + 2)
		return 0;
	return valueOfSpellLocal(currentHero, spell);
}

int netValueOfArtifact(const hero * currentHero, int artifactValue, int goldCost, int resourceCost, EGameResource resourceType)
{
	const playerData & player = g_game->m_players[currentHero->m_owner];
	if(player.m_resources[GOLD] < goldCost || player.m_resources[resourceType] < resourceCost)
		return 0;
	return static_cast<int>(
		static_cast<double>(artifactValue)
		- static_cast<double>(goldCost) * player.m_ai.m_resourceValue[GOLD]
		- static_cast<double>(resourceCost) * player.m_ai.m_resourceValue[resourceType]);
}

int computeUpgradeValue(const hero * currentHero, int sourceType, int destType)
{
	int number = currentHero->creatureTypeCount(sourceType);
	if(number == 0)
		return 0;
	int value = (getCreatureTraits(destType).AI_value - getCreatureTraits(sourceType).AI_value) * number;
	if(currentHero->creatureTypeCount(destType) != 0)
		value = static_cast<int>(value * 1.2);
	return value;
}

int valueOfMoveSource(const hero * currentHero, long flag, short increase, long & moveCost)
{
	if(currentHero->m_flags & flag)
		return 0;
	if(moveCost >= increase)
	{
		moveCost -= increase;
		return const_cast<hero *>(currentHero)->moraleIncreaseValue(1);
	}
	moveCost = 0;
	return 10000;
}

long valueOfRecruiting(const hero * currentHero, TCreatureType creature, short amount)
{
	type_AI_creature_purchaser purchaser(currentHero->m_owner, creature, &amount, false);
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	return purchaser.getPurchaseValue(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
		nullptr, ctx().currentPlayerPtr->m_resources, hasAlliance);
}

long valueOfReinforcing(hero * currentHero, town * currentTown, short moveCost)
{
	long playerId = currentHero->m_owner;
	playerData * player = &g_game->m_players[playerId];
	type_AI_creature_purchaser purchaser(playerId, currentTown);
	hero * garrisonHero = (currentTown->m_garrisonHeroId >= 0) ? g_game->getHero(currentTown->m_garrisonHeroId) : nullptr;
	unsigned char hasAlliance = player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;

	long swapValue = purchaser.getSwapValue(currentHero, &currentTown->getArmy(), garrisonHero, hasAlliance);
	long purchaseValue = purchaser.getPurchaseValue(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
		&currentTown->getArmy(), player->m_resources, hasAlliance);
	if(moveCost >= 400 && purchaser.getArmyIncrease() < currentHero->m_army.getAIValue() / 3)
		return 0;
	return purchaseValue + swapValue / 2;
}

long valueOfTownVisitBonuses(const hero * currentHero, town * currentTown)
{
	long value = 0;
	if(currentTown->m_type == TOWN_CONFLUX && currentTown->hasBuilding(EXTRA_0_ID, true))
	{
		type_university uni;
		uni.initializeMagicSkills();
		value = valueOfUniversityHelper(currentHero, &uni, 1);
	}
	if(currentTown->hasBuilding(MAGE_GUILD_ID, true))
	{
		if(!currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
		{
			if(ctx().currentPlayerPtr && ctx().currentPlayerPtr->m_resources[GOLD] >= 500)
				value += 1000;
		}
		else
		{
			int maxLvl = currentHero->getSecondarySkill(eSecSkillWisdom) + 2;
			for(int lvl = 0; lvl < maxLvl && lvl < currentTown->m_mageLevel && lvl < 5; ++lvl)
			{
				for(int slot = 0; slot < currentTown->m_mageGuildSpellCounts[lvl] && slot < 6; ++slot)
				{
					int sp = currentTown->m_mageGuildSpells[lvl][slot];
					if(sp >= 0 && sp < kNumSpells && !currentHero->isInSpellbook(sp))
						value += aiGetSpellValue(currentHero, sp);
				}
			}
		}
	}
	if(currentTown->m_id >= 0 && currentTown->m_id < 64 && currentHero->m_townSpecialGrantedMask.test(static_cast<size_t>(currentTown->m_id)))
		return value;

	switch(currentTown->m_type)
	{
	case TOWN_TOWER:      if(currentTown->hasBuilding(EXTRA_2_ID, true)) value += currentHero->getValueOfKnowledge(); break;
	case TOWN_INFERNO:    if(currentTown->hasBuilding(EXTRA_2_ID, true)) value += currentHero->getValueOfPower(); break;
	case TOWN_DUNGEON:    if(currentTown->hasBuilding(EXTRA_2_ID, true)) value += static_cast<long>(currentHero->m_turnExperienceToRvRatio * 1000.0); break;
	case TOWN_STRONGHOLD: if(currentTown->hasBuilding(EXTRA_2_ID, true)) value += static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio); break;
	case TOWN_FORTRESS:   if(currentTown->hasBuilding(SPECIAL_BUILDING_ID, true)) value += static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio); break;
	default: break;
	}
	return value;
}

long valueOfEnemyTown(const hero * currentHero, const town * enemyTown, short moveCost, NewmapCell * cell)
{
	playerData * player = currentHero->getPlayer();
	if(!player)
		return 0;
	hero * defendingHero = (enemyTown->m_garrisonHeroId >= 0) ? g_game->getHero(enemyTown->m_garrisonHeroId) : nullptr;
	long combatValue = aiValueOfCombat(currentHero, defendingHero, enemyTown->getArmy(), enemyTown, cell);
	if(combatValue <= -500000000)
	{
		if(player->m_numTowns > 0)
			return combatValue;
		combatValue = -2500000;
	}

	long townValue = static_cast<long>(enemyTown->getGoldIncome() * player->m_ai.m_resourceValue[GOLD] * 3.0);
	if(enemyTown->hasBuilding(MARKETPLACE_SILO_ID, false))
	{
		int tType = std::clamp<int>(enemyTown->m_type, 0, TOWN_TYPE_COUNT - 1);
		townValue += 3 * aiResourceCost(player, g_siloIncome[tType]);
	}

	bool includeGrowth = (currentHero->m_maxMovePoints > 0)
		&& ((moveCost - currentHero->m_movePoints) / currentHero->m_maxMovePoints + g_game->m_day >= 7);
	int tType = std::clamp<int>(enemyTown->m_type, 0, TOWN_TYPE_COUNT - 1);
	int creatureCost[NUM_RESOURCES];
	for(int d = 0; d < TOWN_DWELLING_SLOTS; ++d)
	{
		long pop = enemyTown->m_population[d];
		if(includeGrowth)
			pop += enemyTown->getGrowthRate(d);
		if(pop > 0)
		{
			TCreatureType cre = g_dwellingType[tType][d];
			getMonsterCost(cre, creatureCost);
			long profit = getCreatureTraits(cre).AI_value - aiResourceCost(player, creatureCost);
			if(profit > 0)
				townValue += profit * pop;
		}
	}

	townValue = static_cast<long>((type_AI_player::getAttackBonus(enemyTown->m_owner) + 1.0f) * townValue);
	if(player->m_numTowns == 0)
		townValue += 5000000;
	else if(!g_game->m_towns.empty())
		townValue += 5000000 / static_cast<long>(g_game->m_towns.size());

	const auto & loss = g_game->m_mapHeader.m_lossCondition;
	if(loss.m_type == 1 && loss.m_targetPos == enemyTown->getLocation())
		townValue += 5000000;
	return combatValue + townValue;
}

long valueOfTownEvent(const hero * currentHero, int x, int y, int z, short moveCost)
{
	int townId = g_game->getTownId(x, y, z);
	if(townId < 0)
		return 0;
	NewmapCell * cell = g_game->getCell(type_point(static_cast<short>(x), static_cast<short>(y), static_cast<short>(z)));
	town * currentTown = g_game->getTown(townId);
	if(!currentTown)
		return 0;

	if(currentTown->m_owner != currentHero->m_owner)
	{
		if(onMySide(currentTown->m_owner))
			return valueOfTownVisitBonuses(currentHero, currentTown);
		return valueOfEnemyTown(currentHero, currentTown, moveCost, cell);
	}

	long value = valueOfReinforcing(const_cast<hero *>(currentHero), currentTown, moveCost);
	value += valueOfTownVisitBonuses(currentHero, currentTown);

	const auto & vc = g_game->m_mapHeader.m_victoryCondition;
	if(currentHero->hasArtifact(ARTIFACT_HOLY_GRAIL) && currentTown->isLegalBuilding(HOLY_GRAIL_ID) && !currentTown->hasBuilding(HOLY_GRAIL_ID, false))
	{
		if(vc.m_type == VICTORY_BUILD_GRAIL && vc.m_targetPos == currentTown->getLocation())
			value += 5000000;
		else
			value += aiGetValueOfArtifact(type_artifact(ARTIFACT_HOLY_GRAIL), currentHero->m_owner);
	}
	if(vc.m_type == VICTORY_TRANSPORT_ARTIFACT && vc.appliesToPlayer(ctx().netLocalGamePos)
		&& vc.m_targetPos == currentTown->getLocation() && currentHero->hasArtifact(vc.m_artifactNum))
		value += 5000000;

	if(currentTown->m_threateningHeroes > 0)
	{
		if(vc.m_type == VICTORY_CAPTURE_TOWN && vc.m_targetPos == currentTown->getLocation())
			value += 5000000;
		else if(!g_game->m_towns.empty())
			value += 5000000 / static_cast<long>(g_game->m_towns.size());
	}

	hero * garrisonHero = (currentTown->m_garrisonHeroId >= 0) ? g_game->getHero(currentTown->m_garrisonHeroId) : nullptr;
	if(garrisonHero)
	{
		for(TArtifact leg : g_legionArtifacts)
			if(currentHero->hasArtifact(leg))
				value += aiGetEquipValue(type_artifact(leg), garrisonHero, 1);
	}

	if(ctx().currentPlayerPtr && ctx().currentPlayerPtr->m_numHeroes > 1 && g_game->m_setup.m_difficulty > 0
		&& (!garrisonHero || garrisonHero->getPrimarySkillTotal() * 5 / 4 < currentHero->getPrimarySkillTotal())
		&& shouldGarrisonTown(currentHero, currentTown))
	{
		if(vc.m_type == VICTORY_CAPTURE_TOWN && vc.m_targetPos == currentTown->getLocation())
			value += 5000000;
		else if(!g_game->m_towns.empty())
			value += 5000000 / static_cast<long>(g_game->m_towns.size());
	}
	return min(value, 5000000L);
}

// ============================================================================
// Turn Hero Selection & Movement Loop (homm3-decomp/src/philai.cpp:645-815,2237-2335)
// ============================================================================

hero * determineHeroToMove(int playerId, unsigned char * isLastHero)
{
	hero * selectedHero = nullptr;
	short lowestSum = 0;
	playerData * player = &g_game->m_players[playerId];
	*isLastHero = 1;

	for(int hi = 0; hi < player->m_numHeroes; ++hi)
	{
		hero * currentHero = g_game->getHero(player->m_heroes[hi]);
		if(!currentHero || !currentHero->isOnMap() || currentHero->m_isGarrisoned)
			continue;
		if(currentHero->m_movePoints > 0 && !currentHero->m_isSleeping)
		{
			if(selectedHero)
				*isLastHero = 0;
			short skillSum = currentHero->getPrimarySkillTotal();
			if(selectedHero)
			{
				if(currentHero->m_patrolX != hero::kPatrolNone && selectedHero->m_patrolX == hero::kPatrolNone)
					continue;
				if(!(currentHero->m_patrolX == hero::kPatrolNone && selectedHero->m_patrolX != hero::kPatrolNone)
					&& skillSum >= lowestSum)
					continue;
			}
			selectedHero = currentHero;
			lowestSum = skillSum;
		}
	}

	if(selectedHero)
		return selectedHero;

	*isLastHero = 0;
	player->m_currHeroId = -1;
	if(player->m_numHeroes < playerData::HERO_SLOT_COUNT)
	{
		for(int ti = 0; ti < player->m_numTowns; ++ti)
		{
			town * currentTown = g_game->getTown(player->m_townIds[ti]);
			if(!currentTown || currentTown->m_garrisonHeroId < 0 || currentTown->m_visitingHeroId >= 0)
				continue;
			hero * gh = g_game->getHero(currentTown->m_garrisonHeroId);
			if(!gh || gh->m_army.getCreatureTotal() <= 0 || gh->m_movePoints <= 0 || gh->m_isSleeping)
				continue;
			currentTown->removeGarrisonHero();
			return g_game->getHero(currentTown->m_visitingHeroId >= 0 ? currentTown->m_visitingHeroId : gh->m_id);
		}
	}
	return nullptr;
}

void moveHeroInner(hero * currentHero, unsigned char isLastHero, bool & exploreMode)
{
	HeroDestination destination;
	long rawValue = 0;
	int rv = 0;
	long maximumDistance = 32000;

	if(currentHero->m_pathTarget.m_x < 0)
		currentHero->m_targetIsCritical = false;
	destination.m_point = type_point(-1, -1, -1);
	destination.m_isNearby = 0;

	long maxDistance = 1000;
	if(currentHero->m_pathTarget.m_x >= 0)
		maxDistance = max(static_cast<long>(currentHero->m_movePoints + std::max(0, currentHero->m_targetDistance) + 200), 1000L);
	if(isLastHero)
		maxDistance = 32000;

	if(currentHero->m_patrolX != hero::kPatrolNone)
	{
		maximumDistance = 200L * (std::abs(currentHero->m_x - currentHero->m_patrolX)
			+ std::abs(currentHero->m_y - currentHero->m_patrolY) + std::max(0, currentHero->m_patrolRadius));
		maxDistance = min(maxDistance, maximumDistance);
	}

	for(int attempt = 0; attempt < 5; ++attempt)
	{
		rv = aiChooseDestination(currentHero, maxDistance, destination, rawValue, true, exploreMode);
		if(!((destination.m_point.m_x < 0 || (rv < 0 && !destination.m_isCritical))
			&& g_searchArray->limitWasReached() && maxDistance < maximumDistance))
			break;
		maxDistance = min(maxDistance * 2, maximumDistance);
	}

	if(destination.m_point.m_x < 0)
	{
		currentHero->m_pathTarget = type_point(-1, -1, -1);
		currentHero->m_isSleeping = true;
		return;
	}

	type_point originalDestination = destination.m_point;
	bool destinationWasUnvisited = !(g_game->getMapExtra(originalDestination) & ctx().curPlayerBit);
	int townId = g_game->getTownId(currentHero->m_x, currentHero->m_y, currentHero->m_z);
	if(townId != -1 && rv < 75 && g_game->m_day == philAI::AI_HERO_MOVE_SLEEP_DAY)
	{
		currentHero->m_isSleeping = true;
		return;
	}

	ctx().aiHeroMoveActive = true;
	aiAttemptMove(currentHero, destination, rawValue, exploreMode);
	ctx().aiHeroMoveActive = false;

	if(destinationWasUnvisited && exploreMode && (g_game->getMapExtra(originalDestination) & ctx().curPlayerBit))
	{
		if(ctx().aiPlayersPtr)
			ctx().aiPlayersPtr[ctx().netLocalGamePos].resetMagusHutValue();
		exploreMode = false;
		if(ctx().currentPlayerPtr)
		{
			for(int i = 0; i < ctx().currentPlayerPtr->m_numHeroes; ++i)
				if(hero * h = g_game->getHero(ctx().currentPlayerPtr->m_heroes[i]))
					h->m_isSleeping = false;
		}
	}
}

void moveHeroOuter(hero * currentHero, long * dangerZones, unsigned char isLastHero, bool & exploreMode, int & lastHeroId)
{
	if(!currentHero || !g_game)
		return;
	int heroId = currentHero->m_id;
	playerData * player = &g_game->m_players[currentHero->m_owner];

	checkForTown(currentHero);
	currentHero = g_game->getHero(heroId);
	if(!currentHero || currentHero->m_owner != ctx().netLocalGamePos)
		return;

	if(currentHero->m_patrolX != hero::kPatrolNone && currentHero->m_patrolRadius == 0)
	{
		currentHero->m_movePoints = 0;
		return;
	}
	if(ctx().gameOver || (ctx().actionSink && ctx().actionSink->isCancelled()))
		return;

	if(currentHero->m_movePoints > 0)
	{
		if(lastHeroId == heroId)
		{
			isLastHero = 0;
		}
		else
		{
			lastHeroId = heroId;
			long mapSize = static_cast<long>(g_mapWidth) * g_mapHeight * g_game->getNumMapLevels();
			std::memset(dangerZones, 0, static_cast<size_t>(mapSize) * sizeof(long));
			if(g_game->m_setup.m_difficulty > 0 || g_game->isHumanAlly(ctx().netLocalGamePos))
				aiMarkDangerZones(currentHero, dangerZones);
		}

		markShipyards(player, true);
		g_searchArray->setDangerZones(dangerZones);
		moveHeroInner(currentHero, isLastHero, exploreMode);
		g_searchArray->setDangerZones(nullptr);
		markShipyards(player, false);
	}

	currentHero = g_game->getHero(heroId);
	if(currentHero && currentHero->m_owner >= 0 && (currentHero->m_movePoints <= 0 || currentHero->m_isSleeping))
	{
		int townId = g_game->getTownId(currentHero->m_x, currentHero->m_y, currentHero->m_z);
		if(townId >= 0)
		{
			town * currentTown = g_game->getTown(townId);
			if(currentTown && currentTown->m_owner == currentHero->m_owner)
			{
				if(currentTown->m_garrisonHeroId < 0)
				{
					currentTown->swapHeroes();
				}
				else
				{
					hero * gh = g_game->getHero(currentTown->m_garrisonHeroId);
					if(gh && ((gh->m_movePoints > 0 && !gh->m_isSleeping)
						|| (currentTown->getArmy().getCreatureTotal() > 0
							&& currentTown->getArmy().getAIValue() < currentHero->m_army.getAIValue())))
					{
						currentTown->swapHeroes();
					}
				}
			}
		}
	}
}

void moveAllHeroes(long playerId, long * dangerZones)
{
	unsigned char isLastHero = 0;
	bool exploreMode = (g_game->m_setup.m_difficulty > 0 && ctx().currentPlayerPtr && ctx().currentPlayerPtr->m_numTowns > 0);
	int lastHeroId = -1;
	int iterationGuard = 0;
	while(iterationGuard++ < 128)
	{
		if(ctx().gameOver || (ctx().actionSink && ctx().actionSink->isCancelled()))
			break;
		hero * currentHero = determineHeroToMove(static_cast<int>(playerId), &isLastHero);
		if(!currentHero)
			break;
		int prevMove = currentHero->m_movePoints;
		type_point prevPos = currentHero->getLocation();
		int heroId = currentHero->m_id;

		moveHeroOuter(currentHero, dangerZones, isLastHero, exploreMode, lastHeroId);

		// Safety guard against stuck hero (e.g. unconsumable VCMI trigger)
		if(hero * after = g_game->getHero(heroId))
		{
			if(after->m_owner == playerId && !after->m_isSleeping && after->m_movePoints >= prevMove && after->getLocation() == prevPos)
				after->m_isSleeping = true;
		}
	}
}

// ============================================================================
// Grail Puzzle Solver (homm3-decomp/src/puzzlewindow.cpp:275-660)
// ============================================================================

struct type_AI_puzzle_tile
{
	int m_objectType = 0;
	int m_objectX = -1;
	int m_objectY = -1;
	int m_terrain = -1;
	int m_river = 0;
	int m_road = 0;
	bool m_diggable = true;
	bool m_hasGrail = false;
	bool m_visible = false;

	type_AI_puzzle_tile() = default;
	type_AI_puzzle_tile(const NewmapCell * cell, type_point point)
	{
		m_visible = true;
		if(!cell)
			return;
		m_terrain = cell->m_groundSet;
		m_river = cell->m_riverSet;
		m_road = cell->m_roadSet;
		m_diggable = cell->isDiggable();
		m_hasGrail = (point.m_x == g_game->m_ultimateArtifactX
			&& point.m_y == g_game->m_ultimateArtifactY
			&& point.m_z == g_game->m_ultimateArtifactZ);
		if(cell->m_type != NOTHING && cell->m_objectAnchorX >= 0 && cell->m_objectAnchorY >= 0)
		{
			m_objectType = cell->m_type;
			m_objectX = cell->m_objectAnchorX - point.m_x;
			m_objectY = cell->m_objectAnchorY - point.m_y;
		}
	}

	bool operator==(const type_AI_puzzle_tile & arg) const
	{
		return m_objectType == arg.m_objectType
			&& m_objectX == arg.m_objectX
			&& m_objectY == arg.m_objectY
			&& m_terrain == arg.m_terrain
			&& m_river == arg.m_river
			&& m_road == arg.m_road
			&& m_diggable == arg.m_diggable;
	}
};

long checkPuzzleMatch(long player, long firstX, long firstY, type_point origin, type_AI_puzzle_tile (&puzzleMap)[19][17])
{
	unsigned char playerMask = static_cast<unsigned char>(1u << player);
	origin.m_x = static_cast<short>(origin.m_x - firstX);
	origin.m_y = static_cast<short>(origin.m_y - firstY);
	long matches = 0;
	type_point point;
	point.m_z = origin.m_z;
	for(long y = firstY; y < 17; ++y)
	{
		point.m_y = static_cast<short>(origin.m_y + y);
		for(long x = 0; x < 19; ++x)
		{
			point.m_x = static_cast<short>(origin.m_x + x);
			if(!isPointValid(point) || !puzzleMap[x][y].m_visible)
				continue;
			if(!(g_game->getMapExtra(point) & playerMask))
				continue;
			type_AI_puzzle_tile tile(g_game->getCell(point), point);
			if(puzzleMap[x][y] == tile)
				++matches;
			else
				return 0;
		}
	}
	return matches;
}

type_point matchPuzzle(long player, type_AI_puzzle_tile (&puzzleMap)[19][17])
{
	bool found = false;
	type_point result(-1, -1, -1);
	long firstX = 0, firstY = 0;
	tagRECT extents = { 19, 17, 0, 0 };

	for(long x = 0; x < 19; ++x)
	{
		for(long y = 0; y < 17; ++y)
		{
			if(puzzleMap[x][y].m_visible)
			{
				if(!found)
				{
					firstX = x;
					firstY = y;
					found = true;
				}
				extents.left = min(extents.left, x);
				extents.right = max(extents.right, x + 1);
				extents.top = min(extents.top, y);
				extents.bottom = max(extents.bottom, y + 1);
			}
		}
	}
	if(!found)
		return result;

	tagRECT rect;
	rect.left = max(max(firstX - 9, firstX - extents.left), 0L);
	rect.right = min(min(static_cast<long>(g_mapWidth) + firstX - 9, static_cast<long>(g_mapWidth) - extents.right + firstX), static_cast<long>(g_mapWidth));
	rect.top = max(max(firstY - 8, firstY - extents.top), 0L);
	rect.bottom = min(min(static_cast<long>(g_mapHeight) + firstY - 8, static_cast<long>(g_mapHeight) - extents.bottom + firstY), static_cast<long>(g_mapHeight));

	int ties = 0;
	int best = 0;
	type_point point;
	for(point.m_z = 0; point.m_z < g_game->getNumMapLevels(); ++point.m_z)
	{
		for(point.m_y = static_cast<short>(rect.top); point.m_y < rect.bottom; ++point.m_y)
		{
			for(point.m_x = static_cast<short>(rect.left); point.m_x < rect.right; ++point.m_x)
			{
				int count = static_cast<int>(checkPuzzleMatch(player, firstX, firstY, point, puzzleMap));
				if(count != 0 && count >= best && count * 2 >= best)
				{
					++ties;
					if(count > best)
					{
						if(count > best * 2)
							ties = 1;
						best = count;
						result = type_point(static_cast<short>(point.m_x - firstX + 9),
							static_cast<short>(point.m_y - firstY + 8), point.m_z);
					}
				}
			}
		}
	}
	if(ties > 2)
		return type_point(-1, -1, -1);
	return result;
}

} // namespace

// ============================================================================
// Public Economy, Turn & Map Valuation Entry Points
// ============================================================================

int aiResourceCost(const playerData * player, const int * resources)
{
	if(!player || !resources)
		return 0;
	int value = 0;
	for(int r = 0; r < NUM_RESOURCES; ++r)
		value += static_cast<int>(resources[r] * player->m_ai.m_resourceValue[r]);
	return value;
}

int aiResourceCost(long playerId, const int * resources)
{
	if(!g_game || playerId < 0 || playerId >= NUM_PLAYERS)
		return 0;
	return aiResourceCost(&g_game->m_players[playerId], resources);
}

void tradePlayerResources(int playerId, const int * costs, int flag)
{
	if(ctx().aiPlayersPtr && playerId >= 0 && playerId < NUM_PLAYERS)
		ctx().aiPlayersPtr[playerId].tradeResources(costs, flag);
}

void aiSetHeroBonuses(hero * ourHero)
{
	if(!ourHero)
		return;
	type_spellvalue caster(ourHero);
	ourHero->m_turnExperienceToRvRatio = valueOfExperience(ourHero, ourHero->m_army);

	long baseValue = caster.getBestSpellValue(SPELL_VALUE_CLASS_MASK);
	ourHero->setValueOfPower(max(caster.getValueOfIncrease(baseValue, 1, 1, 0), 10L));
	ourHero->setValueOfDuration(caster.getValueOfIncrease(baseValue, 0, 1, 0));
	ourHero->setValueOfKnowledge(max(caster.getValueOfIncrease(baseValue, 0, 0, 30) / 3, 10L));

	long initialMana = caster.getMana();
	caster.setMana(ourHero->m_mana);
	baseValue = caster.getBestSpellValue(SPELL_VALUE_CLASS_MASK);

	if(ourHero->m_mana >= initialMana)
		ourHero->setValueOfWell(0);
	else
		ourHero->setValueOfWell(caster.getValueOfIncrease(baseValue, 0, 0, initialMana - ourHero->m_mana));

	if(ourHero->m_mana >= 2 * initialMana)
		ourHero->setValueOfSpring(0);
	else
		ourHero->setValueOfSpring(caster.getValueOfIncrease(baseValue, 0, 0, 2 * initialMana - ourHero->m_mana));
}

void aiExamineMap()
{
	if(!g_game || !g_game->m_worldMap)
		return;
	long passableCells = 0;
	long waterCells = 0;
	long extraMovement[3] = { 0, 0, 0 };

	type_point pt;
	for(pt.m_z = 0; pt.m_z < g_game->getNumMapLevels(); ++pt.m_z)
	{
		for(pt.m_x = 0; pt.m_x < g_mapWidth; ++pt.m_x)
		{
			for(pt.m_y = 0; pt.m_y < g_mapHeight; ++pt.m_y)
			{
				const NewmapCell * cell = g_game->getCell(pt);
				if(cell && cell->m_passable && cell->m_groundSet != eTerrainRock)
				{
					++passableCells;
					if(cell->m_groundSet == eTerrainWater)
					{
						++waterCells;
					}
					else
					{
						for(int skill = 0; skill < 3; ++skill)
						{
							if(calcTerrainCost(cell, 0, 9999, skill, 0, -1, -1, -1, 0) <= 100)
								break;
							++extraMovement[skill];
						}
					}
				}
			}
		}
	}

	if(passableCells > 0)
	{
		ctx().aiWaterMapFraction = static_cast<double>(waterCells) / passableCells;
		for(int skill = 0; skill < 3; ++skill)
			ctx().aiPathfindingMapFactor[skill] = static_cast<double>(extraMovement[skill]) / passableCells;
	}
}

void philAI::getTurnAIVars(int whichPlayer)
{
	if(!g_game || whichPlayer < 0 || whichPlayer >= NUM_PLAYERS)
		return;
	playerData * curPlayer = &g_game->m_players[whichPlayer];

	for(int hi = 0; hi < curPlayer->m_numHeroes; ++hi)
		aiSetHeroBonuses(g_game->getHero(curPlayer->m_heroes[hi]));

	long artifactCount = 0;
	long totalArtifactValue = 0;
	for(int artId = ARTIFACT_FIRST_AID_TENT + 1; artId < ARTIFACT_COUNT; ++artId)
	{
		if(!akArtifactTraits[artId].m_disabled)
		{
			++artifactCount;
			totalArtifactValue += aiGetValueOfArtifact(type_artifact(static_cast<TArtifact>(artId)), whichPlayer);
		}
	}
	curPlayer->m_ai.m_turnValueOfAvgArtifact = artifactCount > 0
		? static_cast<float>(static_cast<double>(totalArtifactValue) / static_cast<double>(artifactCount))
		: 2000.0f;

	signed char difficulty = g_game->m_setup.m_difficulty;
	if(!difficulty)
	{
		type_AI_player::setAttackBonuses(1.0f, -0.4f);
		return;
	}
	float d = static_cast<float>(difficulty);
	type_AI_player::setAttackBonuses(0.75f - d * 0.25f, (d + 1.0f) * 0.25f);
}

void philAI::doAI(int whichPlayer)
{
	aiEnsureInitialized();
	if(!g_game || !ctx().aiPlayersPtr || whichPlayer < 0 || whichPlayer >= NUM_PLAYERS)
		return;
	if(ctx().gameOver || (ctx().actionSink && ctx().actionSink->isCancelled()))
		return;

	ctx().netLocalGamePos = whichPlayer;
	ctx().curPlayerBit = static_cast<unsigned char>(1u << whichPlayer);
	ctx().currentPlayerPtr = &g_game->m_players[whichPlayer];

	long mapSize = static_cast<long>(g_mapWidth) * g_mapHeight * g_game->getNumMapLevels();
	std::vector<long> dangerZones(static_cast<size_t>(std::max(1L, mapSize)), 0);

	ctx().aiPlayersPtr[whichPlayer].startTurn();
	getTurnAIVars(whichPlayer);
	moveAllHeroes(whichPlayer, dangerZones.data());
	if(!ctx().gameOver && (!ctx().actionSink || !ctx().actionSink->isCancelled()))
	{
		ctx().aiPlayersPtr[whichPlayer].endTurn();
		moveAllHeroes(whichPlayer, dangerZones.data());
	}
}

// ============================================================================
// Complete Retail aiValueOfEvent Dispatcher (homm3-decomp/src/philai.cpp:3794)
// ============================================================================

long aiValueOfEvent(const hero * currentHero, type_point point)
{
	long moveCost = 0;
	return aiValueOfEvent(currentHero, point, moveCost);
}

long aiValueOfEvent(const hero * currentHero, type_point point, long & moveCost)
{
	if(!currentHero || !g_game)
		return 0;
	playerData * player = currentHero->getPlayer();
	NewmapCell * cell = g_game->getCell(point);
	if(!player || !cell || !cell->m_isTrigger)
		return 0;

	switch(cell->m_type)
	{
	case ARENA:
		if(cell->m_visitedByActiveHero)
			return 0;
		return static_cast<long>(2 * currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);

	case ARTIFACT:
	{
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return 0;
		long value = max(aiGetValueOfArtifact(type_artifact(cell->m_artifactId), currentHero->m_owner), 10L);
		if(cell->m_hasGuardians && cell->m_guardians.hasCreatures())
			return aiValueOfCombat(currentHero, nullptr, cell->m_guardians, nullptr, cell) + value;
		switch(cell->m_artifactPriceMode)
		{
		case 0: return value;
		case 4: return currentHero->getSecondarySkill(eSecSkillWisdom) > 0 ? value : 0;
		case 5: return currentHero->getSecondarySkill(eSecSkillLeadership) > 0 ? value : 0;
		case 1: return netValueOfArtifact(currentHero, static_cast<int>(value), 2000, 0, WOOD);
		case 2: return netValueOfArtifact(currentHero, static_cast<int>(value), 2500, 3, static_cast<EGameResource>(cell->m_artifactPriceRes));
		case 3: return netValueOfArtifact(currentHero, static_cast<int>(value), 3000, 5, static_cast<EGameResource>(cell->m_artifactPriceRes));
		default: return value;
		}
	}

	case BLACK_BOX:
	{
		long value = 0;
		const auto & box = cell->m_blackBox;
		if(box.m_hasCustomGuardians && box.m_guardians.hasCreatures())
			value = aiValueOfCombat(currentHero, nullptr, box.m_guardians, nullptr, cell);
		if(box.m_experienceBonus > 0)
			value += static_cast<long>(box.m_experienceBonus * currentHero->m_turnExperienceToRvRatio);
		value += aiResourceCost(currentHero->m_owner, box.m_resQty);
		int priVal = static_cast<int>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);
		for(int s = 0; s < kNumPrimarySkills; ++s)
			if(box.m_primarySkillBonus[s] > 0)
				value += box.m_primarySkillBonus[s] * priVal;
		for(const auto & ss : box.m_secondarySkills)
		{
			int curLvl = currentHero->getSecondarySkill(ss.m_type);
			if(curLvl == 0 && currentHero->m_skillCount < kNumSecSkillsPerHero)
				value += ss.m_level * priVal;
			else if(curLvl > 0 && curLvl < ss.m_level)
				value += (ss.m_level - curLvl) * priVal;
		}
		value += static_cast<long>(box.m_artifacts.size() * player->m_ai.m_turnValueOfAvgArtifact);
		if(currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
			for(SpellID sp : box.m_spells)
				value += valueOfLearning(currentHero, sp);
		for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
		{
			int cre = box.m_creatures.m_armies[slot];
			if(cre != CREATURE_NONE && currentHero->m_army.canJoin(cre))
				value += box.m_creatures.m_numTroops[slot] * getCreatureTraits(cre).AI_value;
		}
		return value;
	}

	case BLACK_MARKET:
	{
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return 0;
		const TBlackMarket * market = g_game->getBlackMarket(cell->m_extraInfo);
		if(!market)
			return 0;
		long value = 0;
		for(int i = 0; i < 7; ++i)
			value += getArtifactPurchaseValue(market->m_artifacts[i], 5, player->m_resources);
		return value;
	}

	case BORDER_TENT:
		if(cell->m_objectIndex >= 0 && cell->m_objectIndex < 8
			&& (g_game->m_borderTentVisitFlags[cell->m_objectIndex] & ctx().curPlayerBit))
			return 0;
		return 5000;

	case BUOY:
		if((currentHero->m_flags & 4) || moveCost > currentHero->m_movePoints)
			return 0;
		return const_cast<hero *>(currentHero)->moraleIncreaseValue(1);

	case CAMPFIRE:
		return static_cast<long>(cell->m_campfireSize * 100 * player->m_ai.m_resourceValue[GOLD]
			+ cell->m_campfireSize * player->m_ai.m_resourceValue[std::clamp(cell->m_campfireResource, 0, 6)]);

	case CLOVER_FIELD:
		if((currentHero->m_flags & 8) || moveCost > currentHero->m_movePoints || moveCost + 200 < currentHero->m_movePoints)
			return 0;
		moveCost = max(moveCost, static_cast<long>(currentHero->m_movePoints));
		return const_cast<hero *>(currentHero)->luckIncreaseValue(2);

	case CREATURE_BANK:
	case DERELICT_SHIP:
	case DRAGON_CITY:
	case SEPULCHER:
	case SHIPWRECK:
	{
		const auto & bank = cell->m_bankData;
		if(bank.m_visited || cell->m_visitedByCurrentPlayer)
			return 0;
		long value = aiValueOfCombat(currentHero, nullptr, bank.m_guards, nullptr, cell);
		if(value <= -500000000)
			return value;
		value += aiResourceCost(currentHero->m_owner, bank.m_resources);
		if(bank.m_rewardCreatures > 0 && bank.m_rewardCreature != CREATURE_NONE)
			value += bank.m_rewardCreatures * getCreatureTraits(bank.m_rewardCreature).AI_value;
		value += static_cast<long>(bank.m_artifacts.size() * player->m_ai.m_turnValueOfAvgArtifact);
		return value;
	}

	case CREATURE_GENERATOR_1:
	case CREATURE_GENERATOR_4:
	{
		generator * gen = g_game->getGenerator(cell->m_extraInfo);
		if(!gen)
			return 0;
		if(gen->m_playerOwner != ctx().netLocalGamePos && g_game->onSameTeam(gen->m_playerOwner, ctx().netLocalGamePos))
			return 0;
		long value = 0;
		if(gen->m_playerOwner != ctx().netLocalGamePos && gen->m_guards.hasCreatures())
		{
			value = aiValueOfCombat(currentHero, nullptr, gen->m_guards, nullptr, cell);
			if(value <= -500000000)
				return value;
		}
		type_AI_creature_purchaser purchaser(currentHero->m_owner, gen);
		unsigned char hasAlliance = player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
		long purchaseValue = purchaser.getPurchaseValue(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
			nullptr, player->m_resources, hasAlliance);
		if(moveCost >= 400 && gen->m_playerOwner == ctx().netLocalGamePos && purchaser.getArmyIncrease() < currentHero->m_army.getAIValue() / 3)
			purchaseValue = 0;
		value += purchaseValue;
		if(g_game->m_mapHeader.m_victoryCondition.appliesToPlayer(ctx().netLocalGamePos)
			&& g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_FLAG_DWELLINGS
			&& !g_game->onSameTeam(gen->m_playerOwner, ctx().netLocalGamePos)
			&& !g_game->m_generators.empty())
			value += 5000000 / static_cast<long>(g_game->m_generators.size());
		return value;
	}

	case DEAD_GUY:
		if(cell->m_visitedByCurrentPlayer || (player->m_deadGuyFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		if(currentHero->getNumberInBackpack(1) < HERO_BACKPACK_CAPACITY)
			return static_cast<long>(player->m_ai.m_turnValueOfAvgArtifact / 5.0f);
		return static_cast<long>(player->m_ai.m_resourceValue[GOLD] * 200.0);

	case DEFENSE_TOWER:
		if(cell->m_visitedByActiveHero || (currentHero->m_defenseTowerFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);

	case FAERIE_RING:
		if((currentHero->m_flags & 0x2000) || moveCost > currentHero->m_movePoints)
			return 0;
		return const_cast<hero *>(currentHero)->luckIncreaseValue(1);

	case FLOTSAM:
		return static_cast<long>(player->m_ai.m_resourceValue[GOLD] * 175.0 + player->m_ai.m_resourceValue[WOOD] * 5.0);

	case FOUNTAIN_OF_FORTUNE:
		if((currentHero->m_flags & (0x20 | 0x8000000 | 0x10000000 | 0x20000000)) || moveCost > currentHero->m_movePoints)
			return 0;
		return static_cast<long>(aiValueOfLuck(currentHero->getLuck(0, 0, 1),
			cell->playerKnowsCell(currentHero->m_owner) ? cell->m_fountainLuck : 1));

	case FOUNTAIN_OF_YOUTH:
		return valueOfMoveSource(currentHero, 0x4000, 200, moveCost);

	case GARDEN_OF_REVELATION:
		if(cell->m_visitedByActiveHero || (currentHero->m_gardenOfRevelationFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return currentHero->getValueOfKnowledge();

	case GARRISON:
	{
		garrison * g = g_game->getGarrison(cell->m_extraInfo);
		if(!g)
			return 0;
		if(g->m_playerOwner == currentHero->m_owner && g->m_removableTroops)
		{
			type_AI_creature_swapper swapper;
			return swapper.getSwapValue(currentHero, &g->m_garrisonArmy, nullptr,
				player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0);
		}
		if(g_game->onSameTeam(g->m_playerOwner, currentHero->m_owner))
			return 0;
		return aiValueOfCombat(currentHero, nullptr, g->m_garrisonArmy, nullptr, cell);
	}

	case IDOL_OF_FORTUNE:
		if((currentHero->m_flags & (0x10 | 0x2000000)) || moveCost > currentHero->m_movePoints)
			return 0;
		if(g_game->m_day == DAY_OF_WEEK_SUNDAY)
			return static_cast<long>(aiValueOfMorale(currentHero->getMorale(0, 0, 1), 1)
				+ aiValueOfLuck(currentHero->getLuck(0, 0, 1), 1));
		if(g_game->m_day & 1)
			return static_cast<long>(aiValueOfLuck(currentHero->getLuck(0, 0, 1), 1));
		return static_cast<long>(aiValueOfMorale(currentHero->getMorale(0, 0, 1), 1));

	case HERO:
	{
		hero * secondHero = g_game->getHero(cell->m_extraInfo);
		if(!secondHero || secondHero == currentHero)
			return 0;
		if(secondHero->m_owner != currentHero->m_owner)
		{
			if(g_game->onSameTeam(secondHero->m_owner, currentHero->m_owner))
				return 0;
			int townId = g_game->getTownId(point.m_x, point.m_y, point.m_z);
			long value = aiValueOfCombat(currentHero, secondHero, secondHero->m_army, nullptr, cell);
			if(moveCost <= currentHero->m_movePoints)
				value = static_cast<long>(static_cast<float>(value)
					+ static_cast<float>(secondHero->m_bounty + 10000) * type_AI_player::getAttackBonus(secondHero->m_owner));
			if(townId < 0)
				return value;
			town * currentTown = g_game->getTown(townId);
			if(value <= -500000000)
			{
				if(player->m_numTowns > 0)
					return value;
				value = -1250000;
			}
			return valueOfEnemyTown(currentHero, currentTown, static_cast<short>(moveCost), cell) + value;
		}
		if(!g_game->m_setup.m_difficulty)
			return 0;
		type_AI_creature_swapper swapper;
		short currentSkill = currentHero->getPrimarySkillTotal();
		short secondSkill = secondHero->getPrimarySkillTotal();
		unsigned char hasAlliance = player->hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
		if(secondSkill < currentSkill)
		{
			long value = swapper.getSwapValue(currentHero, &secondHero->m_army, secondHero, hasAlliance) / 2;
			if(moveCost >= currentHero->m_maxMovePoints && swapper.getArmyIncrease() < currentHero->m_army.getAIValue())
				return 0;
			return value;
		}
		if(secondSkill > currentSkill)
			return swapper.getSwapValue(secondHero, &currentHero->m_army, currentHero, hasAlliance);
		return 0;
	}

	case HILL_FORT:
	{
		long funds[NUM_RESOURCES];
		std::memcpy(funds, player->m_resources, sizeof(funds));
		long cost[NUM_RESOURCES];
		long value = 0;
		for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
		{
			auto cre = static_cast<TCreatureType>(currentHero->m_army.m_armies[slot]);
			if(cre == CREATURE_NONE) continue;
			TCreatureType upg = g_game->upgradedCreatureType(cre);
			if(upg == CREATURE_NONE) continue;
			getUpgradeCost(cre, upg, currentHero->m_army.m_numTroops[slot], cost);
			int lvl = std::clamp(getCreatureTraits(cre).level, 0, 6);
			cost[GOLD] = static_cast<long>(static_cast<float>(cost[GOLD]) * g_afUpgradeCostFactor[lvl]);
			int r = 0;
			for(; r <= GOLD; ++r)
				if(cost[r] > funds[r])
					break;
			if(r <= GOLD) continue;
			value += currentHero->m_army.m_numTroops[slot] * (getCreatureTraits(upg).AI_value - getCreatureTraits(cre).AI_value);
			for(r = 0; r <= GOLD; ++r)
				funds[r] -= cost[r];
		}
		if(moveCost > 500 && 3 * value < currentHero->m_army.getAIValue())
			return 0;
		return value;
	}

	case HUT_OF_MAGI:
		return ctx().aiPlayersPtr ? ctx().aiPlayersPtr[currentHero->m_owner].getMagusHutValue() : 0;

	case LEAN_TO:
		if(cell->m_visitedByCurrentPlayer || (player->m_leanToFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return 3 * player->m_ai.m_averageResourceValue;

	case LIBRARY:
		if(cell->m_visitedByActiveHero || (currentHero->m_libraryFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		if(currentHero->m_level + 2 * currentHero->getSecondarySkill(eSecSkillDiplomacy) < 10)
			return 0;
		return 2 * currentHero->getValueOfPower() + 2 * currentHero->getValueOfKnowledge() + currentHero->m_army.getAIValue() * 4 / 40;

	case LIGHTHOUSE:
	{
		const mine * m = g_game->getMine(cell->m_extraInfo);
		int owner = m ? m->m_playerOwner : cell->m_owner;
		return g_game->onSameTeam(owner, ctx().netLocalGamePos) ? 0 : 1000;
	}

	case MAGIC_SCHOOL:
		if(cell->m_visitedByActiveHero || (currentHero->m_magicSchoolFlags & (1UL << (cell->m_itemId & 31))) || player->m_resources[GOLD] < 1000)
			return 0;
		return static_cast<long>(max(currentHero->getValueOfPower(), currentHero->getValueOfKnowledge())
			- player->m_ai.m_resourceValue[GOLD] * 1000.0);

	case MAGIC_SPRING:
	{
		if(!cell->m_magicSpringIsFull)
			return 0;
		type_point target = currentHero->getTarget();
		if(isPointValid(target) && moveCost > 300)
		{
			const NewmapCell * dest = g_game->getCell(target);
			if(dest && dest->m_type != MAGIC_WELL && dest->m_type != MAGIC_SPRING)
				return 0;
		}
		return currentHero->getValueOfSpring();
	}

	case MAGIC_WELL:
	{
		if(currentHero->m_flags & 1)
			return 0;
		type_point target = currentHero->getTarget();
		if(isPointValid(target) && moveCost > 300)
		{
			const NewmapCell * dest = g_game->getCell(target);
			if(dest && dest->m_type != MAGIC_WELL && dest->m_type != MAGIC_SPRING)
				return 0;
		}
		return currentHero->getValueOfWell();
	}

	case MERC_CAMP:
		if(cell->m_visitedByActiveHero || (currentHero->m_mercCampFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);

	case MERMAID:
		if((currentHero->m_flags & 0x8000) || moveCost > currentHero->m_movePoints)
			return 0;
		return const_cast<hero *>(currentHero)->luckIncreaseValue(1);

	case MINE:
	{
		mine * m = g_game->getMine(cell->m_extraInfo);
		if(!m || onMySide(m->m_playerOwner))
			return 0;
		long value = 0;
		if(m->m_guards.hasCreatures())
		{
			value = aiValueOfCombat(currentHero, nullptr, m->m_guards, nullptr, cell);
			if(value <= -500000000)
				return value;
		}
		int rType = std::clamp(m->m_resourceType, 0, 6);
		int daily = m->m_dailyIncome > 0 ? m->m_dailyIncome : g_mineCharacteristics[rType];
		int income = static_cast<int>(static_cast<double>(daily) * player->m_ai.m_resourceValue[rType] * 2.0);
		value += static_cast<long>(static_cast<float>(income) * (type_AI_player::getAttackBonus(m->m_playerOwner) + 1.0f));
		if(g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_FLAG_MINES && !g_game->m_mines.empty())
			value += 5000000 / static_cast<long>(g_game->m_mines.size());
		return value;
	}

	case MONSTER:
	{
		armyGroup monsters(cell->m_monsterType, cell->m_monsterCount);
		long value = aiValueOfCombat(currentHero, nullptr, monsters, nullptr, cell);
		if(value <= -500000000)
			return value;
		if(g_game->m_mapHeader.m_victoryCondition.m_type == VICTORY_DEFEAT_MONSTER
			&& g_game->m_mapHeader.m_victoryCondition.m_targetPos == point)
			value += 5000000;
		return value;
	}

	case MYSTICAL_GARDEN:
		if(!cell->m_gardenIsFull)
			return 0;
		return static_cast<long>((player->m_ai.m_resourceValue[GOLD] * 500.0 + player->m_ai.m_resourceValue[GEMS] * 5.0) / 2.0);

	case OASIS:
		return valueOfMoveSource(currentHero, 0x80, 400, moveCost);

	case OBELISK:
		if(cell->m_visitedByCurrentPlayer || !g_game->m_ultimateArtifactPresent || g_game->m_totalObelisks <= 0)
			return 0;
		if(player->m_puzzleGuess.m_x == g_game->m_ultimateArtifactX
			&& player->m_puzzleGuess.m_y == g_game->m_ultimateArtifactY
			&& player->m_puzzleGuess.m_z == g_game->m_ultimateArtifactZ)
			return 0;
		return aiGetValueOfArtifact(type_artifact(ARTIFACT_HOLY_GRAIL), currentHero->m_owner) / g_game->m_totalObelisks;

	case OBSERVATORY:
	case PILLAR_OF_FIRE:
		return aiValueOfObservatory(point, currentHero->m_owner, 20);

	case POWER_SCHOOL:
		if(cell->m_visitedByActiveHero || (currentHero->m_powerSchoolFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return currentHero->getValueOfPower();

	case PRISON:
	{
		if(player->m_numHeroes >= playerData::HERO_SLOT_COUNT)
			return 0;
		const hero * prisoner = g_game->getHero(cell->m_extraInfo);
		long armyVal = prisoner ? prisoner->m_army.getAIValue() : 0;
		return static_cast<long>(player->m_ai.m_resourceValue[GOLD] * 2500.0 + armyVal);
	}

	case PYRAMID:
	{
		if(cell->playerKnowsCell(currentHero->m_owner) && !cell->m_pyramidGuarded)
			return 0;
		armyGroup guardians;
		guardians.add(CREATURE_GOLD_GOLEM, 40, -1);
		guardians.add(CREATURE_DIAMOND_GOLEM, 20, -1);
		long value = 0;
		if(currentHero->getSecondarySkill(eSecSkillWisdom) >= eMasteryExpert)
		{
			long count = 0;
			for(int sp = 0; sp < kNumSpells; ++sp)
			{
				if(getSpellTraits(sp).m_level == 5)
				{
					if(!currentHero->spellIsAvailable(sp))
						value += valueOfSpellLocal(currentHero, sp);
					++count;
				}
			}
			if(count > 0)
				value /= count;
		}
		return aiValueOfCombat(currentHero, nullptr, guardians, nullptr, cell) + value;
	}

	case RALLY_FLAG:
		if(moveCost > currentHero->m_movePoints || (currentHero->m_flags & 0x10000))
			return 0;
		return static_cast<long>(valueOfMoveSource(currentHero, 0x10000, 200, moveCost)
			+ aiValueOfLuck(currentHero->getLuck(0, 0, 1), 1)
			+ aiValueOfMorale(currentHero->getMorale(0, 0, 1), 1));

	case REFUGEE_CAMP:
		return valueOfRecruiting(currentHero, cell->m_monsterType, static_cast<short>(cell->m_monsterCount));

	case RESOURCE:
	{
		long combatVal = 0;
		if(cell->m_hasGuardians && cell->m_guardians.hasCreatures())
			combatVal = aiValueOfCombat(currentHero, nullptr, cell->m_guardians, nullptr, cell);
		int rType = std::clamp(cell->m_resourceType, 0, 6);
		return static_cast<long>(static_cast<double>(cell->m_resourceAmount) * player->m_ai.m_resourceValue[rType] + combatVal);
	}

	case SCHOLAR:
		return static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);

	case SEA_CHEST:
		if(currentHero->getNumberInBackpack(1) < HERO_BACKPACK_CAPACITY)
			return static_cast<long>(player->m_ai.m_turnValueOfAvgArtifact / 10.0f + player->m_ai.m_resourceValue[GOLD] * 1200.0);
		return static_cast<long>(player->m_ai.m_resourceValue[GOLD] * 1200.0);

	case SEER:
	{
		const TSeerHut * hut = g_game->getSeerHut(cell->m_extraInfo);
		return hut ? hut->getValue(currentHero) : 0;
	}

	case SHIPYARD:
		return g_game->onSameTeam(cell->m_owner, ctx().netLocalGamePos) ? 0 : 1000;

	case SHRINE1:
	case SHRINE2:
	case SHRINE3:
		return valueOfLearning(currentHero, cell->m_shrineSpell);

	case SIREN:
	{
		armyGroup armyCopy = currentHero->m_army;
		long oldVal = armyCopy.getAIValue();
		int exp = aiVisitSirens(currentHero, armyCopy);
		long loss = (oldVal - armyCopy.getAIValue()) * (currentHero->getPrimarySkillTotal() + 40) / 40;
		if(currentHero->m_turnExperienceToRvRatio == 0.0)
			return -loss;
		return static_cast<long>(valueOfExperience(currentHero, armyCopy) * exp - loss);
	}

	case SPELL_SCROLL:
	{
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return 0;
		long value = 10;
		if(cell->m_hasGuardians && cell->m_guardians.hasCreatures())
			value += aiValueOfCombat(currentHero, nullptr, cell->m_guardians, nullptr, cell);
		type_artifact scroll(ARTIFACT_SPELL_SCROLL, cell->m_shrineSpell);
		if(!currentHero->spellIsAvailable(cell->m_shrineSpell))
			value += aiGetValueOfArtifact(scroll, currentHero, 0, 0);
		return value;
	}

	case STABLES:
	{
		int val = 0;
		if(!(currentHero->m_flags & 2))
		{
			short moveVal = static_cast<short>((8 - g_game->m_day) * g_stablesMovementBonus / 2);
			if(moveCost >= moveVal)
			{
				moveCost -= moveVal;
				val = 50;
			}
			else
			{
				moveCost = 0;
				val = 10000;
			}
		}
		return computeUpgradeValue(currentHero, CREATURE_CAVALIER, CREATURE_CHAMPION) + val;
	}

	case TEMPLE:
		if((currentHero->m_flags & (0x100 | 0x4000000)) || moveCost > currentHero->m_movePoints)
			return 0;
		return const_cast<hero *>(currentHero)->moraleIncreaseValue(2);

	case TOWN:
		return valueOfTownEvent(currentHero, point.m_x, point.m_y, point.m_z, static_cast<short>(moveCost));

	case TRAINING_GROUNDS:
		if(cell->m_visitedByActiveHero || (currentHero->m_trainingGroundsFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		return static_cast<long>(currentHero->m_turnExperienceToRvRatio * 1000.0);

	case TREASURE_CHEST:
	{
		int exp1 = static_cast<int>(currentHero->m_turnExperienceToRvRatio * 160.0);
		int gld1 = static_cast<int>(player->m_ai.m_resourceValue[GOLD] * 320.0);
		int val = max(exp1, gld1);
		int exp2 = static_cast<int>(currentHero->m_turnExperienceToRvRatio * 320.0);
		int gld2 = static_cast<int>(player->m_ai.m_resourceValue[GOLD] * 480.0);
		val += max(exp2, gld2);
		int exp3 = static_cast<int>(currentHero->m_turnExperienceToRvRatio * 465.0);
		int gld3 = static_cast<int>(player->m_ai.m_resourceValue[GOLD] * 620.0);
		val += max(exp3, gld3);
		return static_cast<long>(player->m_ai.m_turnValueOfAvgArtifact / 20.0f + val);
	}

	case TREE_OF_KNOWLEDGE:
	{
		if(cell->m_visitedByActiveHero || (currentHero->m_treeOfKnowledgeFlags & (1UL << (cell->m_itemId & 31))))
			return 0;
		int levelValue = static_cast<int>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);
		if(cell->playerKnowsCell(currentHero->m_owner))
		{
			if(cell->m_treePrice == 1)
				return player->m_resources[GOLD] < 2000 ? 0 : static_cast<long>(levelValue - player->m_ai.m_resourceValue[GOLD] * 2000.0);
			if(cell->m_treePrice == 2)
				return player->m_resources[GEMS] < 10 ? 0 : static_cast<long>(levelValue - player->m_ai.m_resourceValue[GEMS] * 10.0);
			return levelValue;
		}
		int expectedPrice = static_cast<int>((player->m_ai.m_resourceValue[GOLD] * 2000.0 + player->m_ai.m_resourceValue[GEMS] * 10.0) / 3.0);
		return levelValue - min(expectedPrice, levelValue * 2 / 3);
	}

	case UNIVERSITY:
		return valueOfUniversityHelper(currentHero, g_game->getUniversity(cell->m_extraInfo), 1);

	case WAGON:
		if(cell->m_visitedByCurrentPlayer || cell->playerKnowsCell(currentHero->m_owner))
			return 0;
		return static_cast<long>(player->m_ai.m_turnValueOfAvgArtifact * 2.0f / 5.0f + player->m_ai.m_averageResourceValue * 7 / 4);

	case WAR_MACHINE_FACTORY:
		return valueOfWarFactoryTotal(currentHero, moveCost);

	case WAR_SCHOOL:
		if(cell->m_visitedByActiveHero || (currentHero->m_warSchoolFlags & (1UL << (cell->m_itemId & 31))) || player->m_resources[GOLD] < 1000)
			return 0;
		return static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio
			- player->m_ai.m_resourceValue[GOLD] * 1000.0);

	case WARRIOR_TOMB:
		if(cell->m_visitedByCurrentPlayer || cell->playerKnowsCell(ctx().netLocalGamePos))
			return 0;
		[[fallthrough]];
	case SHIPWRECK_SURVIVOR:
		if(currentHero->getNumberInBackpack(1) >= HERO_BACKPACK_CAPACITY)
			return 0;
		return static_cast<long>(player->m_ai.m_turnValueOfAvgArtifact);

	case WATER_WHEEL:
		if(cell->m_visitedByCurrentPlayer || (cell->playerKnowsCell(ctx().netLocalGamePos) && cell->m_wheelGold <= 0))
			return 0;
		return static_cast<long>((cell->playerKnowsCell(ctx().netLocalGamePos) ? cell->m_wheelGold : 1000) * player->m_ai.m_resourceValue[GOLD]);

	case WATERING_HOLE:
		return valueOfMoveSource(currentHero, 0x40, 200, moveCost);

	case WINDMILL:
		if(cell->m_visitedByCurrentPlayer || (cell->playerKnowsCell(ctx().netLocalGamePos) && cell->m_windmillAmount <= 0))
			return 0;
		return player->m_ai.m_averageResourceValue * 9 / 2;

	case WITCH_HUT:
		if(cell->playerKnowsCell(currentHero->m_owner))
		{
			if(currentHero->m_skillCount >= kNumSecSkillsPerHero)
				return 0;
			TSecondarySkill sk = cell->m_witchHutSkill;
			if(sk == eSecSkillInvalid || currentHero->getSecondarySkill(sk) > 0 || !wantsSkillForAI(currentHero, sk, 1))
				return 0;
			return getSkillValueForAI(currentHero, sk, 1);
		}
		return static_cast<long>(currentHero->getExperienceIncrement() * currentHero->m_turnExperienceToRvRatio);

	default:
		return 0;
	}
}

// ============================================================================
// Secondary Skill & Dialog / Visit Decision Handlers (philai.cpp)
// ============================================================================

long getSkillValueForAI(const hero * ourHero, TSecondarySkill skill, unsigned char complexChoice)
{
	if(!ourHero || skill < 0 || skill >= kNumSecSkills)
		return 0;
	int level = ourHero->getSecondarySkill(skill);
	if(level >= eMasteryExpert)
		return 0;
	if(level == eMasteryNone && ourHero->m_skillCount >= kNumSecSkillsPerHero)
		return 0;

	long armyValue = 1000;
	long rangedValue = 500;
	if(complexChoice)
	{
		for(int g = 0; g < armyGroup::ARMY_GROUP_SLOT_COUNT; ++g)
		{
			int cre = ourHero->m_army.m_armies[g];
			if(cre != CREATURE_NONE && ourHero->m_army.m_numTroops[g] > 0)
			{
				const auto & traits = getCreatureTraits(cre);
				long val = traits.AI_value * ourHero->m_army.m_numTroops[g];
				armyValue += val;
				if(traits.attributes & creatureShootingArmy)
					rangedValue += val;
			}
		}
	}

	switch(skill)
	{
	case eSecSkillPathfinding:
		return static_cast<long>(armyValue * ctx().aiPathfindingMapFactor[std::clamp(level, 0, 2)] / 4.0);
	case eSecSkillArchery:
	{
		static const int kArcheryVal[3] = { 16, 7, 11 };
		return kArcheryVal[std::clamp(level, 0, 2)] * rangedValue / 100;
	}
	case eSecSkillLogistics:       return armyValue / 10;
	case eSecSkillScouting:        return armyValue / 20;
	case eSecSkillDiplomacy:       return armyValue / 100;
	case eSecSkillNavigation:      return static_cast<long>(ctx().aiWaterMapFraction * armyValue / 2.0);
	case eSecSkillLeadership:      return armyValue / 50;
	case eSecSkillWisdom:
		return complexChoice ? (ourHero->getValueOfPower() * ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) / 2)
			: (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 25);
	case eSecSkillMysticism:
		return complexChoice ? (ourHero->getValueOfKnowledge() / 10) : 1;
	case eSecSkillLuck:            return armyValue / 50;
	case eSecSkillSiegeBallistics: return armyValue / 8;
	case eSecSkillEagleEye:
		if(!ourHero->getSecondarySkill(eSecSkillWisdom))
			return 0;
		return complexChoice ? (ourHero->getValueOfPower() / 5) : 2;
	case eSecSkillNecromancy:      return armyValue / 20;
	case eSecSkillEstates:
	{
		static const int kEstateVal[3] = { 725, 725, 1550 };
		if(complexChoice && ctx().aiPlayersPtr && ourHero->m_owner >= 0 && ourHero->m_owner < NUM_PLAYERS)
			return static_cast<long>(kEstateVal[std::clamp(level, 0, 2)] * ctx().aiPlayersPtr[ourHero->m_owner].getResourceValue(GOLD));
		return kEstateVal[std::clamp(level, 0, 2)];
	}
	case eSecSkillSchoolOfFireMagic:
		if(complexChoice) return getSchoolValue(ourHero, skill);
		return ourHero->getSecondarySkill(eSecSkillWisdom) ? (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 10) : 0;
	case eSecSkillSchoolOfAirMagic:
		if(complexChoice) return getSchoolValue(ourHero, skill);
		return ourHero->getSecondarySkill(eSecSkillWisdom) ? (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 10) : 25;
	case eSecSkillSchoolOfWaterMagic:
		if(complexChoice) return getSchoolValue(ourHero, skill);
		return ourHero->getSecondarySkill(eSecSkillWisdom) ? (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 10) : 3;
	case eSecSkillSchoolOfEarthMagic:
		if(complexChoice) return getSchoolValue(ourHero, skill);
		return ourHero->getSecondarySkill(eSecSkillWisdom) ? (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 10) : 30;
	case eSecSkillMagicScholar:
		if(!ourHero->getSecondarySkill(eSecSkillWisdom)) return 0;
		return complexChoice ? (ourHero->getValueOfPower() * ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) / 10)
			: (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 5);
	case eSecSkillBattleTactics:   return armyValue / 50;
	case eSecSkillBattlefieldBallistics:
		if(complexChoice && !ourHero->isWieldingArtifact(ARTIFACT_BALLISTA))
			return 0;
		return ourHero->getPrimarySkill(PRIMARY_SKILL_ATTACK) * 10;
	case eSecSkillLearning:        return armyValue / 20;
	case eSecSkillOffense:         return armyValue * 7 / 100;
	case eSecSkillDefense:         return armyValue * 7 / 100;
	case eSecSkillIntelligence:
		return complexChoice ? (ourHero->getValueOfKnowledge() * ourHero->getPrimarySkill(PRIMARY_SKILL_KNOWLEDGE) / 4)
			: (ourHero->getPrimarySkill(PRIMARY_SKILL_KNOWLEDGE) * 10);
	case eSecSkillSorcery:
		return complexChoice ? (ourHero->getValueOfPower() * ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) / 20)
			: (ourHero->getPrimarySkill(PRIMARY_SKILL_SPELL_POWER) * 2);
	case eSecSkillMagicResistance: return armyValue / 40;
	case eSecSkillFirstAid:
		if(complexChoice && !ourHero->isWieldingArtifact(ARTIFACT_FIRST_AID_TENT))
			return 0;
		return 250;
	default:
		return 0;
	}
}

unsigned char wantsSkillForAI(const hero * ourHero, TSecondarySkill first, unsigned char complexChoice)
{
	if(!ourHero)
		return 0;
	ensureAdventureTablesInitialized();
	long skillValue[kNumSecSkills];
	TSecondarySkill skillIndex[kNumSecSkills];
	int hClass = std::clamp(ourHero->m_heroClass, 0, 17);

	for(int i = 0; i < kNumSecSkills; ++i)
	{
		if(ourHero->getSecondarySkill(static_cast<TSecondarySkill>(i)) <= 0
			&& (g_heroClassSkillChances[hClass][i] > 0 || first == i))
			skillValue[i] = getSkillValueForAI(ourHero, static_cast<TSecondarySkill>(i), complexChoice);
		else
			skillValue[i] = 0;
		skillIndex[i] = static_cast<TSecondarySkill>(i);
	}
	for(int i = 0; i < kNumSecSkills - 1; ++i)
		for(int j = i + 1; j < kNumSecSkills; ++j)
			if(skillValue[skillIndex[i]] > skillValue[skillIndex[j]])
				std::swap(skillIndex[i], skillIndex[j]);

	int openSlots = kNumSecSkillsPerHero - ourHero->m_skillCount;
	for(int i = kNumSecSkills; i-- > 0;)
	{
		TSecondarySkill sk = skillIndex[i];
		if(ourHero->getSecondarySkill(sk) == eMasteryNone)
		{
			if(sk == first)
				return 1;
			if(--openSlots <= 0)
				return 0;
		}
	}
	return 1;
}

int hero::getSeerSkillRewardValue(int skill, int level)
{
	if(skill < 0 || skill >= kNumSecSkills)
		return 0;
	if(m_skillLevel[skill] >= level)
		return 0;
	if(m_skillLevel[skill] == 0)
	{
		if(m_skillCount >= kNumSecSkillsPerHero)
			return 0;
		if(!wantsSkillForAI(this, static_cast<TSecondarySkill>(skill), 1))
			return 0;
	}
	return static_cast<int>(getSkillValueForAI(this, static_cast<TSecondarySkill>(skill), 1));
}

TSecondarySkill aiChooseSecondarySkill(const hero * ourHero, TSecondarySkill first, TSecondarySkill second, unsigned char complexChoice)
{
	if(!ourHero)
		return first;
	if((ourHero->getSecondarySkill(first) > 0) == (ourHero->getSecondarySkill(second) > 0))
	{
		return getSkillValueForAI(ourHero, first, complexChoice) >= getSkillValueForAI(ourHero, second, complexChoice)
			? first : second;
	}
	if(ourHero->getSecondarySkill(second) == 0)
		std::swap(first, second);
	return wantsSkillForAI(ourHero, first, complexChoice) ? first : second;
}

TPrimarySkill aiChooseMagicSkill(const hero * currentHero)
{
	if(!currentHero)
		return ePriSkillPower;
	return currentHero->getValueOfPower() < currentHero->getValueOfKnowledge()
		? ePriSkillKnowledge : ePriSkillPower;
}

unsigned char aiChooseResourceOrExperience(const hero * currentHero, EGameResource resource, int amount, int experience)
{
	if(!currentHero)
		return 1;
	long expVal = static_cast<long>(static_cast<float>(experience) * currentHero->m_turnExperienceToRvRatio);
	const playerData * player = currentHero->getPlayer();
	double resUnit = (player && resource >= 0 && resource < NUM_RESOURCES) ? player->m_ai.m_resourceValue[resource] : 1.0;
	long resVal = static_cast<long>(static_cast<double>(amount) * resUnit);
	return resVal > expVal ? 1 : 0;
}

unsigned char aiBribeMonsters(const hero * currentHero, NewmapCell * cell, TCreatureType type, short amount, long goldCost)
{
	if(!currentHero)
		return 0;
	armyGroup monsterArmy(type, amount);
	const playerData * player = currentHero->getPlayer();
	double goldUnit = player ? player->m_ai.m_resourceValue[GOLD] : 1.0;
	long bribeWorth = static_cast<long>(monsterArmy.getAIValue() - goldCost * goldUnit);
	long fightWorth = aiValueOfCombat(currentHero, nullptr, monsterArmy, nullptr, cell);
	return bribeWorth > fightWorth ? 1 : 0;
}

void aiJoinDecision(hero * currentHero, TCreatureType creature, short amount)
{
	if(!currentHero || !g_game)
		return;
	type_AI_creature_purchaser purchaser(currentHero->m_owner, creature, &amount, true);
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	purchaser.doPurchase(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 0)),
		nullptr, g_game->m_players[currentHero->m_owner].m_resources, false, hasAlliance);
}

void aiRecruitRefugees(hero * currentHero, TCreatureType type, short * number)
{
	if(!currentHero || !number || !g_game)
		return;
	type_AI_creature_purchaser purchaser(currentHero->m_owner, type, number, false);
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	purchaser.doPurchase(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
		nullptr, g_game->m_players[currentHero->m_owner].m_resources, true, hasAlliance);
}

int aiVisitSirens(const hero * currentHero, armyGroup & army)
{
	long total = 0;
	for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
	{
		int cre = army.m_armies[i];
		if(cre != CREATURE_NONE)
		{
			int troops = army.m_numTroops[i];
			if(troops > 1)
			{
				short remain = static_cast<short>(static_cast<float>(troops) * 0.7f);
				army.m_numTroops[i] = remain;
				total += getCreatureTraits(cre).hitPoints * (troops - remain);
			}
		}
	}
	return static_cast<int>(total * (currentHero ? currentHero->getExperienceBonusFactor() : 1.0f));
}

void aiFriendlyHeroMeeting(hero * currentHero, hero * secondHero)
{
	if(!currentHero || !secondHero || !g_game)
		return;
	type_AI_creature_swapper swapper;
	short currentSkill = currentHero->getPrimarySkillTotal();
	short secondSkill = secondHero->getPrimarySkillTotal();
	armyGroup beforeCur = currentHero->m_army;
	armyGroup beforeSec = secondHero->m_army;

	if(secondSkill < currentSkill)
	{
		unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
		swapper.doSwap(currentHero, &secondHero->m_army, secondHero, hasAlliance);
	}
	else if(secondSkill > currentSkill)
	{
		unsigned char hasAlliance = g_game->m_players[secondHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
		swapper.doSwap(secondHero, &currentHero->m_army, currentHero, hasAlliance);
	}
	if(ctx().actionSink && (std::memcmp(&beforeCur, &currentHero->m_army, sizeof(armyGroup)) != 0
		|| std::memcmp(&beforeSec, &secondHero->m_army, sizeof(armyGroup)) != 0))
	{
		if(ctx().actionSink->syncArmySwap(currentHero->m_vcmiObjectId, secondHero->m_vcmiObjectId, currentHero->m_army, secondHero->m_army))
			ctx().actionSink->resyncFromVCMI();
	}

	aiSwapArtifacts(currentHero, secondHero);
	aiSwapArtifacts(secondHero, currentHero);
}

void aiEnterGarrison(hero * currentHero, garrison * ourGarrison)
{
	if(!currentHero || !ourGarrison || !g_game)
		return;
	if(currentHero->m_owner != ourGarrison->m_playerOwner || !ourGarrison->m_removableTroops)
		return;
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	armyGroup before = currentHero->m_army;
	type_AI_creature_swapper swapper;
	swapper.doSwap(currentHero, &ourGarrison->m_garrisonArmy, nullptr, hasAlliance);
	if(ctx().actionSink && std::memcmp(&before, &currentHero->m_army, sizeof(armyGroup)) != 0)
	{
		if(ctx().actionSink->syncArmySwap(currentHero->m_vcmiObjectId, ourGarrison->m_vcmiObjectId, currentHero->m_army, ourGarrison->m_garrisonArmy))
			ctx().actionSink->resyncFromVCMI();
	}
}

void aiPurchaseCreatures(hero * currentHero, generator * currentGenerator)
{
	if(!currentHero || !currentGenerator || !g_game)
		return;
	type_AI_creature_purchaser purchaser(currentHero->m_owner, currentGenerator);
	unsigned char hasAlliance = g_game->m_players[currentHero->m_owner].hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0;
	purchaser.doPurchase(&currentHero->m_army, static_cast<short>(currentHero->getMorale(0, 0, 1)),
		nullptr, g_game->m_players[currentHero->m_owner].m_resources, true, hasAlliance);
	if(ctx().actionSink && !purchaser.getPurchasedRecords().empty())
	{
		for(const auto & rec : purchaser.getPurchasedRecords())
			ctx().actionSink->recruitCreatures(currentGenerator->m_vcmiObjectId, currentHero->m_vcmiObjectId, rec.m_type, rec.m_count, -1);
		ctx().actionSink->resyncFromVCMI();
	}
}

void aiVisitBlackMarket(hero * currentHero, TBlackMarket * blackMarket)
{
	if(currentHero && blackMarket)
		buyArtifactsFromList(currentHero, blackMarket->m_artifacts, 5);
}

void aiVisitHillFort(hero * currentHero)
{
	if(!currentHero || !g_game || !ctx().currentPlayerPtr)
		return;
	long cost[NUM_RESOURCES];
	for(int i = 0; i < armyGroup::ARMY_GROUP_SLOT_COUNT; ++i)
	{
		auto cre = static_cast<TCreatureType>(currentHero->m_army.m_armies[i]);
		if(cre == CREATURE_NONE) continue;
		TCreatureType upg = g_game->upgradedCreatureType(cre);
		if(upg == CREATURE_NONE) continue;
		getUpgradeCost(cre, upg, currentHero->m_army.m_numTroops[i], cost);
		int lvl = std::clamp(getCreatureTraits(cre).level, 0, 6);
		cost[GOLD] = static_cast<long>(static_cast<float>(cost[GOLD]) * g_afUpgradeCostFactor[lvl]);
		int r = 0;
		for(; r <= GOLD; ++r)
			if(cost[r] > ctx().currentPlayerPtr->m_resources[r])
				break;
		if(r > GOLD)
		{
			if(ctx().actionSink)
			{
				if(ctx().actionSink->upgradeCreature(currentHero->m_vcmiObjectId, i, upg))
					ctx().actionSink->resyncFromVCMI();
			}
			else
			{
				for(int dr = 0; dr <= GOLD; ++dr)
					ctx().currentPlayerPtr->m_resources[dr] -= cost[dr];
				currentHero->m_army.m_armies[i] = upg;
			}
		}
	}
}

void aiVisitUniversity(hero * currentHero, type_university * university)
{
	if(!currentHero || !university || !ctx().currentPlayerPtr)
		return;
	if(currentHero->m_skillCount >= kNumSecSkillsPerHero || ctx().currentPlayerPtr->m_resources[GOLD] < 2000)
		return;
	int hClass = std::clamp(currentHero->m_heroClass, 0, 17);
	do
	{
		int bestSkill = -1;
		long bestValue = 0;
		for(int i = 0; i < 4; ++i)
		{
			int sk = university->m_skills[i];
			if(sk >= 0 && sk < kNumSecSkills && g_heroClassSkillChances[hClass][sk] > 0
				&& currentHero->getSecondarySkill(static_cast<TSecondarySkill>(sk)) <= 0
				&& wantsSkillForAI(currentHero, static_cast<TSecondarySkill>(sk), 1))
			{
				long val = getSkillValueForAI(currentHero, static_cast<TSecondarySkill>(sk), 1);
				if(val >= bestValue)
				{
					bestValue = val;
					bestSkill = sk;
				}
			}
		}
		if(bestSkill < 0)
			return;
		currentHero->giveSS(bestSkill, 1);
		ctx().currentPlayerPtr->m_resources[GOLD] -= 2000;
	} while(ctx().currentPlayerPtr->m_resources[GOLD] >= 2000 && currentHero->m_skillCount < kNumSecSkillsPerHero);
}

void aiVisitWarFactory(hero * currentHero)
{
	visitWarFactoryEngine(currentHero, ARTIFACT_BALLISTA);
	visitWarFactoryEngine(currentHero, ARTIFACT_FIRST_AID_TENT);
	visitWarFactoryEngine(currentHero, ARTIFACT_AMMO_CART);
}

void aiEnterTown(hero * currentHero, town * currentTown)
{
	if(!currentHero || !currentTown || !g_game)
		return;

	if(currentHero->hasArtifact(ARTIFACT_HOLY_GRAIL)
		&& !currentTown->hasBuilding(HOLY_GRAIL_ID, false)
		&& currentTown->isLegalBuilding(HOLY_GRAIL_ID))
	{
		currentTown->buyBuilding(HOLY_GRAIL_ID);
	}

	hero * garrisonHero = (currentTown->m_garrisonHeroId >= 0) ? g_game->getHero(currentTown->m_garrisonHeroId) : nullptr;
	if(currentHero->m_owner == currentTown->m_owner)
	{
		considerGarrisoning(currentHero, currentTown);
		if(currentHero->m_movePoints > 0 && ctx().aiPlayersPtr)
		{
			ctx().aiPlayersPtr[currentHero->m_owner].buyCreatures(currentHero, currentTown);
			ctx().aiPlayersPtr[currentHero->m_owner].buyMageGuild(currentHero, currentTown);
		}
	}

	playerData * player = &g_game->m_players[currentHero->m_owner];
	if(player->m_resources[GOLD] >= 500
		&& currentTown->hasBuilding(MAGE_GUILD_ID, true)
		&& !currentHero->isWieldingArtifact(ARTIFACT_SPELLBOOK))
	{
		if(ctx().actionSink)
		{
			if(ctx().actionSink->buyWarMachineOrSpellbook(currentHero->m_id, ARTIFACT_SPELLBOOK))
				ctx().actionSink->resyncFromVCMI();
		}
		else
		{
			currentHero->giveArtifact(type_artifact(ARTIFACT_SPELLBOOK), 1, 1);
			player->m_resources[GOLD] -= 500;
		}
	}
	currentTown->giveSpells(currentHero);

	if(currentHero->m_movePoints > 0 && currentHero->m_owner == currentTown->m_owner)
	{
		upgradeCreaturesInTown(currentHero, currentTown);
		buySpecialBuilding(currentHero, currentTown);
		buyArtifactsInTown(currentHero, currentTown);

		if(g_game->m_setup.m_difficulty)
		{
			if(garrisonHero)
			{
				aiSwapArtifacts(currentHero, garrisonHero);
				aiSwapArtifacts(garrisonHero, currentHero);
			}
			int tType = std::clamp<int>(currentTown->m_type, 0, TOWN_TYPE_COUNT - 1);
			buySiegeEngine(currentHero, currentTown, BLACKSMITH_ID, g_blacksmithArtifacts[tType]);
			if(currentTown->m_type == TOWN_STRONGHOLD)
				buySiegeEngine(currentHero, currentTown, EXTRA_1_ID, ARTIFACT_BALLISTA);
		}
	}

	if(currentTown->m_type == TOWN_CONFLUX && currentTown->hasBuilding(EXTRA_0_ID, true))
	{
		type_university uni;
		uni.initializeMagicSkills();
		aiVisitUniversity(currentHero, &uni);
	}
}

type_point aiAttemptPuzzleGuess(long player)
{
	if(!g_game || !g_game->m_worldMap || !g_game->m_ultimateArtifactPresent || g_game->m_ultimateArtifactX < 0)
		return type_point(-1, -1, -1);
	int found = g_game->setupPuzzlePieces(static_cast<int>(player), 1);
	if(found <= 0)
		return type_point(-1, -1, -1);
	double uncovered = found / 48.0;
	int diff = std::clamp<int>(g_game->m_setup.m_difficulty, 0, 4);
	if(g_puzzleGuessThreshold[diff] > uncovered)
		return type_point(-1, -1, -1);

	type_point origin = g_game->getPuzzleOrigin();
	if(!isPointValid(origin))
		return type_point(-1, -1, -1);

	// Mark uncovered tiles proportionally across the 19x17 puzzle grid using deterministic outer-to-inner spiral matching retail piece reveal order
	unsigned char visible[17 * 19];
	std::memset(visible, 0, sizeof(visible));
	int tilesToReveal = std::clamp(static_cast<int>(uncovered * (17 * 19)), 1, 17 * 19);
	int revealed = 0;
	for(int ring = 9; ring >= 0 && revealed < tilesToReveal; --ring)
	{
		for(int row = 0; row < 17 && revealed < tilesToReveal; ++row)
		{
			for(int col = 0; col < 19 && revealed < tilesToReveal; ++col)
			{
				if(std::max(std::abs(col - 9), std::abs(row - 8)) == ring)
				{
					visible[row * 19 + col] = 1;
					++revealed;
				}
			}
		}
	}

	type_AI_puzzle_tile puzzleMap[19][17];
	type_point pt;
	pt.m_z = static_cast<short>(g_game->m_ultimateArtifactZ);
	for(int row = 0; row < 17; ++row)
	{
		pt.m_y = static_cast<short>(origin.m_y + row);
		for(int col = 0; col < 19; ++col)
		{
			pt.m_x = static_cast<short>(origin.m_x + col);
			if(isPointValid(pt) && visible[row * 19 + col])
				puzzleMap[col][row] = type_AI_puzzle_tile(g_game->getCell(pt), pt);
		}
	}

	type_point guess = matchPuzzle(player, puzzleMap);
	if(guess.m_x < 0)
		return guess;

	type_point result(-1, -1, -1);
	int best = 0x7fff;
	type_point current;
	current.m_z = guess.m_z;
	for(current.m_x = static_cast<short>(guess.m_x - 2); current.m_x <= guess.m_x + 2; ++current.m_x)
	{
		for(current.m_y = static_cast<short>(guess.m_y - 2); current.m_y <= guess.m_y + 2; ++current.m_y)
		{
			if(!isPointValid(current))
				continue;
			const NewmapCell * c = g_game->getCell(current);
			if(!c || !c->isDiggable())
				continue;
			int ix = current.m_x - guess.m_x + 9;
			int iy = current.m_y - guess.m_y + 8;
			if(ix >= 0 && ix < 19 && iy >= 0 && iy < 17 && puzzleMap[ix][iy].m_terrain >= 0)
			{
				if(puzzleMap[ix][iy].m_hasGrail)
					return current;
			}
			else
			{
				int dist = std::abs(guess.m_y - current.m_y) + std::abs(guess.m_x - current.m_x);
				if(result.m_x < 0 || dist < best)
				{
					result = current;
					best = dist;
				}
			}
		}
	}
	return result;
}

} // namespace RetailAI::shadow
