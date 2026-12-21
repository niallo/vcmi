/*
 * RetailAdventureAdapter.cpp, part of VCMI engine
 *
 * Shadow-State Adapter bridging VCMI's CCallback / CGameState / IGameActionCallback
 * to the ported retail HoMM3 adventure AI.
 */
#include "StdInc.h"
#include "RetailAdventureAdapter.h"

#include "lib/entities/artifact/ArtifactUtils.h"
#include "lib/CPlayerState.h"
#include "lib/GameLibrary.h"
#include "lib/IGameSettings.h"
#include "lib/StartInfo.h"
#include "lib/TerrainHandler.h"
#include "lib/bonuses/Bonus.h"
#include "lib/callback/CCallback.h"
#include "lib/constants/EntityIdentifiers.h"
#include "lib/entities/artifact/CArtifact.h"
#include "lib/entities/artifact/CArtifactInstance.h"
#include "lib/entities/building/CBuilding.h"
#include "lib/entities/faction/CTown.h"
#include "lib/entities/hero/CHeroClass.h"
#include "lib/entities/hero/CHeroHandler.h"
#include "lib/gameState/CGameState.h"
#include "lib/gameState/TavernHeroesPool.h"
#include "lib/gameState/UpgradeInfo.h"
#include "lib/json/JsonNode.h"
#include "lib/mapObjects/CGCreature.h"
#include "lib/mapObjects/CGDwelling.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGMarket.h"
#include "lib/mapObjects/CGPandoraBox.h"
#include "lib/mapObjects/CGResource.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/mapObjects/CRewardableObject.h"
#include "lib/mapObjects/MiscObjects.h"
#include "lib/mapObjects/Quest.h"
#include "lib/mapping/CMap.h"
#include "lib/mapping/TerrainTile.h"
#include "lib/networkPacks/ArtifactLocation.h"
#include "lib/pathfinder/CGPathNode.h"
#include "lib/pathfinder/CPathfinder.h"
#include "lib/pathfinder/PathfinderCache.h"
#include "lib/pathfinder/PathfinderOptions.h"
#include "lib/spells/CSpellHandler.h"

#include <algorithm>
#include <cmath>

namespace RetailAI
{

using namespace shadow;

namespace
{

int mapVcmiArtifactSlotToRetail(ArtifactPosition pos)
{
	switch(pos.num)
	{
	case ArtifactPosition::HEAD:        return eArtifactSlotHead;
	case ArtifactPosition::SHOULDERS:   return eArtifactSlotShoulders;
	case ArtifactPosition::NECK:        return eArtifactSlotNeck;
	case ArtifactPosition::RIGHT_HAND:  return eArtifactSlotRightHand;
	case ArtifactPosition::LEFT_HAND:   return eArtifactSlotLeftHand;
	case ArtifactPosition::TORSO:       return eArtifactSlotTorso;
	case ArtifactPosition::RIGHT_RING:  return eArtifactSlotRightRing;
	case ArtifactPosition::LEFT_RING:   return eArtifactSlotLeftRing;
	case ArtifactPosition::FEET:        return eArtifactSlotFeet;
	case ArtifactPosition::MISC1:       return eArtifactSlotMisc1;
	case ArtifactPosition::MISC2:       return eArtifactSlotMisc2;
	case ArtifactPosition::MISC3:       return eArtifactSlotMisc3;
	case ArtifactPosition::MISC4:       return eArtifactSlotMisc4;
	case ArtifactPosition::MACH1:       return eArtifactSlotWarMachine1;
	case ArtifactPosition::MACH2:       return eArtifactSlotWarMachine2;
	case ArtifactPosition::MACH3:       return eArtifactSlotWarMachine3;
	case ArtifactPosition::MACH4:       return eArtifactSlotWarMachine4;
	case ArtifactPosition::SPELLBOOK:   return eArtifactSlotSpellbook;
	case ArtifactPosition::MISC5:       return eArtifactSlotMisc5;
	default:                            return -1;
	}
}

ArtifactPosition mapRetailArtifactSlotToVcmi(int slot)
{
	switch(slot)
	{
	case eArtifactSlotHead:        return ArtifactPosition::HEAD;
	case eArtifactSlotShoulders:   return ArtifactPosition::SHOULDERS;
	case eArtifactSlotNeck:        return ArtifactPosition::NECK;
	case eArtifactSlotRightHand:   return ArtifactPosition::RIGHT_HAND;
	case eArtifactSlotLeftHand:    return ArtifactPosition::LEFT_HAND;
	case eArtifactSlotTorso:       return ArtifactPosition::TORSO;
	case eArtifactSlotRightRing:   return ArtifactPosition::RIGHT_RING;
	case eArtifactSlotLeftRing:    return ArtifactPosition::LEFT_RING;
	case eArtifactSlotFeet:        return ArtifactPosition::FEET;
	case eArtifactSlotMisc1:       return ArtifactPosition::MISC1;
	case eArtifactSlotMisc2:       return ArtifactPosition::MISC2;
	case eArtifactSlotMisc3:       return ArtifactPosition::MISC3;
	case eArtifactSlotMisc4:       return ArtifactPosition::MISC4;
	case eArtifactSlotWarMachine1: return ArtifactPosition::MACH1;
	case eArtifactSlotWarMachine2: return ArtifactPosition::MACH2;
	case eArtifactSlotWarMachine3: return ArtifactPosition::MACH3;
	case eArtifactSlotWarMachine4: return ArtifactPosition::MACH4;
	case eArtifactSlotSpellbook:   return ArtifactPosition::SPELLBOOK;
	case eArtifactSlotMisc5:       return ArtifactPosition::MISC5;
	default:                       return ArtifactPosition::PRE_FIRST;
	}
}

TCreatureType clampCreatureId(CreatureID id)
{
	int raw = id.getNum();
	if(raw < 0)
		return CREATURE_NONE;
	if(raw >= kNumCreatureTypes)
		return static_cast<TCreatureType>(CREATURE_PIKEMAN); // safe fallback for modded creature
	return static_cast<TCreatureType>(raw);
}

TArtifact clampArtifactId(ArtifactID id)
{
	int raw = id.getNum();
	if(raw < 0 || raw >= ARTIFACT_COUNT)
		return ARTIFACT_NONE;
	return static_cast<TArtifact>(raw);
}

SpellID clampSpellId(const ::SpellID & id)
{
	int raw = id.getNum();
	if(raw < 0 || raw >= kNumSpells)
		return SPELL_NONE;
	return static_cast<SpellID>(raw);
}

int clampTownFaction(FactionID id)
{
	int raw = id.getNum();
	if(raw < 0 || raw >= TOWN_TYPE_COUNT)
		return TOWN_CASTLE;
	return raw;
}

type_artifact makeShadowArtifact(const CArtifactInstance * artInst)
{
	type_artifact out;
	if(!artInst)
		return out;
	int raw = artInst->getTypeId().getNum();
	if(raw == ArtifactID::SPELL_SCROLL)
	{
		out.m_artifactId = ARTIFACT_SPELL_SCROLL;
		auto sp = artInst->getScrollSpellID();
		out.m_extra = sp.hasValue() ? clampSpellId(sp) : -1;
	}
	else if(raw >= 0 && raw < ARTIFACT_COUNT)
	{
		out.m_artifactId = static_cast<TArtifact>(raw);
		out.m_extra = -1;
	}
	return out;
}

void populateSeerRewardFromVisitInfo(const Rewardable::VisitInfo & info, TSeerReward & out)
{
	const auto & r = info.reward;
	if(r.heroExperience > 0)
	{
		out.m_rewardType = TSeerReward::eRewardExperience;
		out.m_param1 = r.heroExperience;
	}
	else if(r.manaDiff > 0)
	{
		out.m_rewardType = TSeerReward::eRewardMana;
		out.m_param1 = r.manaDiff;
	}
	else if(!r.grantedArtifacts.empty())
	{
		out.m_rewardType = TSeerReward::eRewardArtifact;
		out.m_param1 = clampArtifactId(r.grantedArtifacts.front());
	}
	else if(!r.spells.empty())
	{
		out.m_rewardType = TSeerReward::eRewardSpell;
		out.m_param1 = clampSpellId(r.spells.front());
	}
	else if(!r.creatures.empty())
	{
		out.m_rewardType = TSeerReward::eRewardCreature;
		out.m_param1 = clampCreatureId(r.creatures.front().getId());
		out.m_param2 = static_cast<int>(r.creatures.front().getCount());
	}
	else if(!r.secondary.empty())
	{
		out.m_rewardType = TSeerReward::eRewardSecondarySkill;
		auto it = r.secondary.begin();
		out.m_param1 = it->first.getNum();
		out.m_param2 = it->second;
	}
	else
	{
		for(int i = 0; i < static_cast<int>(r.primary.size()) && i < kNumPrimarySkills; ++i)
		{
			if(r.primary[i] > 0)
			{
				out.m_rewardType = TSeerReward::eRewardPrimarySkill;
				out.m_param1 = i;
				out.m_param2 = r.primary[i];
				return;
			}
		}
		for(int res = 0; res < NUM_RESOURCES; ++res)
		{
			if(r.resources[GameResID(res)] > 0)
			{
				out.m_rewardType = TSeerReward::eRewardResource;
				out.m_param1 = r.resources[GameResID(res)];
				out.m_param2 = res;
				return;
			}
		}
		for(const auto & b : r.heroBonuses)
		{
			if(b->type == BonusType::MORALE && b->val > 0)
			{
				out.m_rewardType = TSeerReward::eRewardMorale;
				out.m_param1 = b->val;
				return;
			}
			if(b->type == BonusType::LUCK && b->val > 0)
			{
				out.m_rewardType = TSeerReward::eRewardLuck;
				out.m_param1 = b->val;
				return;
			}
		}
	}
}

void populateBlackBoxFromReward(const Rewardable::Reward & r, BlackBoxData & box)
{
	box.m_experienceBonus += r.heroExperience;
	for(int res = 0; res < NUM_RESOURCES; ++res)
		box.m_resQty[res] += r.resources[GameResID(res)];
	for(int p = 0; p < static_cast<int>(r.primary.size()) && p < kNumPrimarySkills; ++p)
		box.m_primarySkillBonus[p] += r.primary[p];
	for(const auto & [sk, lvl] : r.secondary)
	{
		if(sk.getNum() >= 0 && sk.getNum() < kNumSecSkills)
			box.m_secondarySkills.push_back({static_cast<TSecondarySkill>(sk.getNum()), lvl});
	}
	for(const auto & art : r.grantedArtifacts)
	{
		TArtifact a = clampArtifactId(art);
		if(a != ARTIFACT_NONE)
			box.m_artifacts.push_back(a);
	}
	for(const auto & sp : r.spells)
	{
		SpellID s = clampSpellId(sp);
		if(s != SPELL_NONE)
			box.m_spells.push_back(s);
	}
	for(const auto & cr : r.creatures)
	{
		TCreatureType ct = clampCreatureId(cr.getId());
		if(ct != CREATURE_NONE && cr.getCount() > 0)
			box.m_creatures.add(ct, static_cast<int>(cr.getCount()), -1);
	}
	for(const auto & g : r.guards)
	{
		TCreatureType ct = clampCreatureId(g.getId());
		if(ct != CREATURE_NONE && g.getCount() > 0)
		{
			box.m_hasCustomGuardians = true;
			box.m_guardians.add(ct, static_cast<int>(g.getCount()), -1);
		}
	}
}

} // namespace

// ============================================================================
// RetailAdventureSession
// ============================================================================

RetailAdventureSession::RetailAdventureSession()
{
	worldMap = std::make_unique<NewfullMap>();
	aiEnsureInitialized();
	bindContext(nullptr);
}

void RetailAdventureSession::bindContext(IRetailAdventureActionSink * sink)
{
	ctx.gamePtr = &gameState;
	ctx.searchArrayPtr = &search;
	ctx.combatManagerPtr = nullptr;
	ctx.aiPlayersPtr = aiPlayers;
	ctx.philAIPtr = &phil;
	ctx.actionSink = sink;
	ctx.cancelFlag = &cancelFlag;
	gameState.m_worldMap = std::shared_ptr<NewfullMap>(worldMap.get(), [](NewfullMap *) {});
}

void RetailAdventureSession::capturePersistentState()
{
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		if(gameState.m_players[p].m_color == p)
		{
			persistedPersonality[p] = gameState.m_players[p].m_personality;
			if(gameState.m_players[p].m_puzzleGuess.isValid())
				persistedPuzzleGuess[p] = gameState.m_players[p].m_puzzleGuess;
		}
	}

	for(int hid = 0; hid < static_cast<int>(shadowHeroToVcmi.size()) && hid < HERO_COUNT; ++hid)
	{
		int vcmiId = shadowHeroToVcmi[hid].getNum();
		if(vcmiId < 0)
			continue;
		const hero & h = gameState.m_heroes[hid];
		if(h.m_pathTarget.isValid())
			persistedHeroTarget[vcmiId] = h.m_pathTarget;
		else
			persistedHeroTarget.erase(vcmiId);
		persistedHeroTargetDistance[vcmiId] = h.m_targetDistance;
		persistedHeroSleeping[vcmiId] = h.m_isSleeping;
	}

	for(int tid = 0; tid < static_cast<int>(shadowTownToVcmi.size()) && tid < static_cast<int>(gameState.m_towns.size()); ++tid)
	{
		int vcmiId = shadowTownToVcmi[tid].getNum();
		if(vcmiId < 0)
			continue;
		persistedTownThreat[vcmiId] = gameState.m_towns[tid].m_threateningHeroes;
	}
}

ObjectInstanceID RetailAdventureSession::getVcmiHeroId(int shadowHeroId) const
{
	if(shadowHeroId < 0 || shadowHeroId >= static_cast<int>(shadowHeroToVcmi.size()))
		return ObjectInstanceID::NONE;
	return shadowHeroToVcmi[shadowHeroId];
}

int RetailAdventureSession::getShadowHeroId(ObjectInstanceID vcmiId) const
{
	auto it = vcmiToShadowHero.find(vcmiId.getNum());
	return it != vcmiToShadowHero.end() ? it->second : -1;
}

ObjectInstanceID RetailAdventureSession::getVcmiTownId(int shadowTownId) const
{
	if(shadowTownId < 0 || shadowTownId >= static_cast<int>(shadowTownToVcmi.size()))
		return ObjectInstanceID::NONE;
	return shadowTownToVcmi[shadowTownId];
}

int RetailAdventureSession::getShadowTownId(ObjectInstanceID vcmiId) const
{
	auto it = vcmiToShadowTown.find(vcmiId.getNum());
	return it != vcmiToShadowTown.end() ? it->second : -1;
}

ObjectInstanceID RetailAdventureSession::getVcmiGarrisonId(int shadowGarrisonId) const
{
	if(shadowGarrisonId < 0 || shadowGarrisonId >= static_cast<int>(shadowGarrisonToVcmi.size()))
		return ObjectInstanceID::NONE;
	return shadowGarrisonToVcmi[shadowGarrisonId];
}

ObjectInstanceID RetailAdventureSession::getVcmiGeneratorId(int shadowGeneratorId) const
{
	if(shadowGeneratorId < 0 || shadowGeneratorId >= static_cast<int>(shadowGeneratorToVcmi.size()))
		return ObjectInstanceID::NONE;
	return shadowGeneratorToVcmi[shadowGeneratorId];
}

// ============================================================================
// RetailAdventureAdapter — Mapping & Snapshot Sync
// ============================================================================

int RetailAdventureAdapter::mapVcmiTerrainToRetail(TerrainId terrainId)
{
	switch(terrainId.getNum())
	{
	case ETerrainId::DIRT:         return eTerrainDirt;
	case ETerrainId::SAND:         return eTerrainSand;
	case ETerrainId::GRASS:        return eTerrainGrass;
	case ETerrainId::SNOW:         return eTerrainSnow;
	case ETerrainId::SWAMP:        return eTerrainSwamp;
	case ETerrainId::ROUGH:        return eTerrainRough;
	case ETerrainId::SUBTERRANEAN: return eTerrainSubterranean;
	case ETerrainId::LAVA:         return eTerrainLava;
	case ETerrainId::WATER:        return eTerrainWater;
	case ETerrainId::ROCK:         return eTerrainRock;
	default:
	{
		const auto * t = ::LIBRARY->terrainTypeHandler->getById(terrainId);
		if(t && t->isWater())
			return eTerrainWater;
		if(t && !t->isPassable())
			return eTerrainRock;
		return eTerrainGrass;
	}
	}
}

int RetailAdventureAdapter::mapVcmiObjToRetailType(MapObjectID id, MapObjectSubID subId)
{
	int raw = id.getNum();
	if(raw == Obj::GARRISON2)
		return GARRISON;
	if(raw == Obj::CREATURE_GENERATOR2 || raw == Obj::CREATURE_GENERATOR3)
		return CREATURE_GENERATOR_1;
	if(raw == Obj::MINE && subId.getNum() == 7)
		return MINE;
	if(raw >= 0 && raw < ADVENTURE_OBJECT_TRAIT_COUNT)
		return raw;
	return NOTHING;
}

void RetailAdventureAdapter::populateShadowArmy(const CCreatureSet & src, armyGroup & out)
{
	out = armyGroup{};
	for(int slot = 0; slot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		const CStackInstance * st = src.getStackPtr(SlotID(slot));
		if(st && st->getCount() > 0 && st->getCreatureID().hasValue())
		{
			out.m_armies[slot] = clampCreatureId(st->getCreatureID());
			out.m_numTroops[slot] = static_cast<int>(std::min<int64_t>(st->getCount(), 32000));
		}
	}
}

void RetailAdventureAdapter::populateShadowHero(
	const CCallback & cb,
	const CGHeroInstance * h,
	int shadowHeroId,
	hero & out)
{
	out = hero{};
	out.m_id = shadowHeroId;
	if(!h)
		return;

	out.m_vcmiObjectId = h->id.getNum();
	out.m_owner = h->tempOwner.isValidPlayer() ? static_cast<signed char>(h->tempOwner.getNum()) : -1;
	if(h->getHeroClass())
		out.m_heroClass = std::clamp(h->getHeroClass()->getId().getNum(), 0, 17);

	out.m_mana = static_cast<short>(std::clamp<int>(h->mana, 0, 32000));
	out.m_experience = static_cast<int>(std::clamp<int64_t>(h->exp, 0, INT_MAX / 2));
	out.m_level = static_cast<short>(std::clamp<int>(h->level, 1, 999));

	int3 pos = h->visitablePos();
	if(pos.isValid() && !h->isGarrisoned())
	{
		out.m_x = static_cast<short>(pos.x);
		out.m_y = static_cast<short>(pos.y);
		out.m_z = static_cast<short>(pos.z);
		out.m_onMap = true;
		out.m_isGarrisoned = false;
	}
	else if(h->isGarrisoned() && h->getVisitedTown())
	{
		int3 tpos = h->getVisitedTown()->visitablePos();
		out.m_x = static_cast<short>(tpos.x);
		out.m_y = static_cast<short>(tpos.y);
		out.m_z = static_cast<short>(tpos.z);
		out.m_onMap = false;
		out.m_isGarrisoned = true;
	}
	else
	{
		out.m_onMap = false;
		out.m_isGarrisoned = h->isGarrisoned();
	}

	out.m_inBoat = h->inBoat();
	out.m_movePoints = std::max(0, h->movementPointsRemaining());
	out.m_maxMovePoints = std::max(1000, h->movementPointsLimit());

	// Primary skills
	for(int s = 0; s < kNumPrimarySkills; ++s)
		out.m_stats[s] = static_cast<signed char>(std::clamp(h->getPrimSkillLevel(PrimarySkill(s)), 0, 99));

	// Secondary skills
	out.m_skillCount = 0;
	for(int sk = 0; sk < kNumSecSkills; ++sk)
	{
		int lvl = h->getSecSkillLevel(SecondarySkill(sk));
		out.m_skillLevel[sk] = static_cast<signed char>(std::clamp(lvl, 0, 3));
		if(lvl > 0)
			++out.m_skillCount;
	}

	// Patrol
	if(h->patrol.patrolling)
	{
		out.m_patrolX = h->patrol.initialPos.x;
		out.m_patrolY = h->patrol.initialPos.y;
		out.m_patrolRadius = static_cast<int>(h->patrol.patrolRadius);
	}

	// Temporary bonuses / flags
	out.m_flags = 0;
	if(h->hasBonusOfType(BonusType::MOVEMENT, BonusCustomSubtype::heroMovementLand))
		out.m_flags |= 0x04; // visited stables
	if(h->hasBonusOfType(BonusType::FLYING_MOVEMENT))
		out.m_flightLevel = static_cast<TSkillMastery>(std::clamp(h->valOfBonuses(BonusType::FLYING_MOVEMENT), 1, 3));
	if(h->hasBonusOfType(BonusType::WATER_WALKING))
		out.m_waterWalkLevel = static_cast<TSkillMastery>(std::clamp(h->valOfBonuses(BonusType::WATER_WALKING), 1, 3));

	out.m_moraleBonus = h->moraleVal();
	out.m_luckBonus = h->luckVal();

	// Army
	populateShadowArmy(*h, out.m_army);

	// Artifacts (worn)
	for(const auto & [apos, slotInfo] : h->artifactsWorn)
	{
		int rslot = mapVcmiArtifactSlotToRetail(apos);
		if(rslot >= 0 && rslot < kNumAllArtifactSlots && slotInfo.getArt() && !slotInfo.locked)
			out.m_equipped[rslot] = makeShadowArtifact(slotInfo.getArt());
	}
	if(h->hasSpellbook())
	{
		out.m_equipped[eArtifactSlotSpellbook].m_artifactId = ARTIFACT_SPELLBOOK;
		out.m_equipped[eArtifactSlotSpellbook].m_extra = -1;
	}

	// Artifacts (backpack)
	int bpIdx = 0;
	for(const auto & slotInfo : h->artifactsInBackpack)
	{
		if(bpIdx >= HERO_BACKPACK_CAPACITY)
			break;
		if(slotInfo.getArt())
			out.m_backpack[bpIdx++] = makeShadowArtifact(slotInfo.getArt());
	}

	// Spells
	for(int sp = 0; sp < kNumSpells; ++sp)
	{
		::SpellID vid(sp);
		if(h->spellbookContainsSpell(vid))
		{
			out.m_spellbookSpells[sp] = 1;
			out.m_availableSpells[sp] = 1;
		}
		else if(h->canCastThisSpell(vid.toSpell()))
		{
			out.m_availableSpells[sp] = 1;
		}
	}

	// Dimension Door casts used this turn
	out.m_dWalkSpellsCast = h->hasBonusOfType(BonusType::NONE) ? 0 : 0;
	(void)cb;
}

void RetailAdventureAdapter::syncFromVCMI(
	CCallback & cb,
	PlayerColor myPlayer,
	RetailAdventureSession & session,
	const CGHeroInstance * activeHero)
{
	ensureAdventureTablesInitialized();
	session.capturePersistentState();

	const CGameState & gs = static_cast<const IGameInfoCallback &>(cb).gameState();
	const CMap & map = gs.getMap();
	game & g = session.gameState;

	// Reset shadow game state while retaining worldMap buffer
	g = game{};
	g.m_worldMap = std::shared_ptr<NewfullMap>(session.worldMap.get(), [](NewfullMap *) {});

	// Calendar & difficulty
	const Calendar cal = cb.getCalendar();
	g.m_day = std::clamp(cal.getDayOfWeek(), 1, 7);
	g.m_week = std::clamp(cal.getWeek(), 1, 4);
	g.m_month = std::max(1, cal.getMonth());
	if(const StartInfo * si = cb.getStartInfo())
		g.m_setup.m_difficulty = static_cast<signed char>(std::clamp<int>(si->difficulty, 0, 4));
	g.m_numMapLevels = map.levels();

	// Map dimensions (retail assumes square N x N; use max(width, height) safely)
	const int mapW = map.width;
	const int mapH = map.height;
	const int mapN = std::max(mapW, mapH);
	const int mapL = std::max<int>(1, map.levels());
	session.worldMap->resize(mapN, mapL);

	// Players & teams
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		PlayerColor pc(p);
		const PlayerState * ps = gs.tryGetPlayerState(pc);
		playerData & pd = g.m_players[p];
		pd = playerData{};
		pd.m_color = static_cast<signed char>(p);

		if(!ps || ps->status != EPlayerStatus::INGAME)
		{
			g.m_playerDisabled[p] = true;
			g.m_playerTeams[p] = p;
			continue;
		}

		g.m_playerDisabled[p] = false;
		g.m_playerTeams[p] = ps->team.getNum();
		pd.m_isHuman = ps->isHuman() ? 1 : 0;

		for(int r = 0; r < NUM_RESOURCES; ++r)
			pd.m_resources[r] = ps->resources[GameResID(r)];

		// Personality: preserve persisted value or choose deterministically from player index
		if(session.persistedPersonality[p] >= 0 && session.persistedPersonality[p] <= 2)
			pd.m_personality = session.persistedPersonality[p];
		else
			pd.m_personality = (p % 3); // 0=Warrior, 1=Builder, 2=Explorer

		if(session.persistedPuzzleGuess[p].isValid())
			pd.m_puzzleGuess = session.persistedPuzzleGuess[p];

		// Obelisks visited
		if(const TeamState * ts = gs.getPlayerTeam(pc))
		{
			pd.m_obelisksVisited = static_cast<int>(map.obelisksVisited.count(ts->id) ? map.obelisksVisited.at(ts->id) : 0);
			// Keymaster tent flags
			for(int color = 0; color < 8; ++color)
			{
				if(ps->visitedObjectsGlobal.count({Obj::KEYMASTER, MapObjectSubID(color)}) != 0)
					g.m_borderTentVisitFlags[color] |= static_cast<unsigned char>(1u << p);
			}
		}
	}

	g.m_totalObelisks = static_cast<int>(map.obeliskCount);
	if(map.grailPos.isValid())
	{
		g.m_ultimateArtifactPresent = true;
		g.m_ultimateArtifactX = map.grailPos.x;
		g.m_ultimateArtifactY = map.grailPos.y;
		g.m_ultimateArtifactZ = map.grailPos.z;
	}

	// Reset bidirectional ID tables
	session.shadowHeroToVcmi.clear();
	session.vcmiToShadowHero.clear();
	session.shadowTownToVcmi.clear();
	session.vcmiToShadowTown.clear();
	session.shadowMineToVcmi.clear();
	session.vcmiToShadowMine.clear();
	session.shadowGarrisonToVcmi.clear();
	session.vcmiToShadowGarrison.clear();
	session.shadowGeneratorToVcmi.clear();
	session.vcmiToShadowGenerator.clear();
	session.shadowBlackMarketToVcmi.clear();
	session.shadowUniversityToVcmi.clear();
	session.shadowSeerHutToVcmi.clear();

	// Helper to allocate a shadow hero slot (0..HERO_COUNT-1)
	auto registerHero = [&](const CGHeroInstance * vh) -> int
	{
		if(!vh)
			return -1;
		auto it = session.vcmiToShadowHero.find(vh->id.getNum());
		if(it != session.vcmiToShadowHero.end())
			return it->second;
		int sid = static_cast<int>(session.shadowHeroToVcmi.size());
		if(sid >= HERO_COUNT)
			return -1;
		session.shadowHeroToVcmi.push_back(vh->id);
		session.vcmiToShadowHero[vh->id.getNum()] = sid;
		populateShadowHero(cb, vh, sid, g.m_heroes[sid]);

		// Restore persisted target/sleep state
		int vcmiNum = vh->id.getNum();
		if(auto tit = session.persistedHeroTarget.find(vcmiNum); tit != session.persistedHeroTarget.end())
			g.m_heroes[sid].m_pathTarget = tit->second;
		if(auto dit = session.persistedHeroTargetDistance.find(vcmiNum); dit != session.persistedHeroTargetDistance.end())
			g.m_heroes[sid].m_targetDistance = dit->second;
		if(auto sit = session.persistedHeroSleeping.find(vcmiNum); sit != session.persistedHeroSleeping.end())
			g.m_heroes[sid].m_isSleeping = sit->second;

		return sid;
	};

	// 1. Register all active heroes per player
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		if(g.m_playerDisabled[p])
			continue;
		const PlayerState * ps = gs.tryGetPlayerState(PlayerColor(p));
		if(!ps)
			continue;
		playerData & pd = g.m_players[p];
		pd.m_numHeroes = 0;
		for(const auto * vh : ps->getHeroes())
		{
			int sid = registerHero(vh);
			if(sid >= 0 && pd.m_numHeroes < playerData::HERO_SLOT_COUNT)
				pd.m_heroes[pd.m_numHeroes++] = sid;
		}
		if(pd.m_numHeroes > 0)
			pd.m_currHeroId = pd.m_heroes[0];
	}

	// Register tavern recruits for our player (and all active players)
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		if(g.m_playerDisabled[p])
			continue;
		auto recruits = gs.heroesPool->getHeroesFor(PlayerColor(p));
		for(int i = 0; i < 2 && i < static_cast<int>(recruits.size()); ++i)
		{
			int sid = registerHero(recruits[i]);
			g.m_players[p].m_recruits[i] = sid;
		}
	}

	// 2. Register all towns
	for(const auto * vt : map.getObjects<CGTownInstance>())
	{
		if(!vt)
			continue;
		int tid = static_cast<int>(g.m_towns.size());
		session.shadowTownToVcmi.push_back(vt->id);
		session.vcmiToShadowTown[vt->id.getNum()] = tid;

		town st{};
		st.m_id = tid;
		st.m_vcmiObjectId = vt->id.getNum();
		st.m_owner = vt->tempOwner.isValidPlayer() ? static_cast<signed char>(vt->tempOwner.getNum()) : -1;
		st.m_type = static_cast<char>(clampTownFaction(vt->getFactionID()));
		int3 tpos = vt->visitablePos();
		st.m_x = static_cast<short>(tpos.x);
		st.m_y = static_cast<short>(tpos.y);
		st.m_z = static_cast<short>(tpos.z);
		st.m_builtThisTurn = (vt->built >= cb.getSettings().getInteger(EGameSettings::TOWNS_BUILDINGS_PER_TURN_CAP));

		if(const auto * gh = vt->getGarrisonHero())
			st.m_garrisonHeroId = registerHero(gh);
		if(const auto * vh = vt->getVisitingHero())
			st.m_visitingHeroId = registerHero(vh);

		populateShadowArmy(*vt, st.m_garrisonArmy);

		// Buildings (0..43 exact 1:1 with VCMI BuildingID)
		st.m_fullBuildingMask = 0;
		st.m_populationMask = 0;
		st.m_legalBuildings = 0;
		st.m_buildableNowMask = 0;
		const CTown * townDef = vt->getTown();
		for(int b = 0; b < MAX_BUILDING_TYPE; ++b)
		{
			BuildingID bid(b);
			const bool existsInFaction = townDef && townDef->buildings.count(bid) != 0;
			if(!existsInFaction)
				continue;

			const bool forbidden = vt->forbiddenBuildings.count(bid) != 0;
			if(!forbidden)
				st.m_legalBuildings |= g_bitNumber[b];

			if(vt->hasBuilt(bid))
			{
				st.m_fullBuildingMask |= g_bitNumber[b];
				st.m_populationMask |= g_bitNumber[b];
			}

			// Building cost from VCMI town definition
			const CBuilding * bDef = townDef->buildings.at(bid).get();
			if(bDef)
			{
				for(int r = 0; r < NUM_RESOURCES; ++r)
					st.m_buildingCosts[b][r] = bDef->resources[GameResID(r)];
			}

			// Buildable now check (only meaningful for our own towns via cb.canBuildStructure)
			if(vt->tempOwner == myPlayer)
			{
				EBuildingState bs = cb.canBuildStructure(vt, bid);
				if(bs == EBuildingState::ALLOWED || bs == EBuildingState::NO_RESOURCES)
					st.m_buildableNowMask |= g_bitNumber[b];
			}
		}

		// Mage guild level & spells
		st.m_mageLevel = std::max(0, vt->mageGuildLevel());
		for(int lvl = 0; lvl < 5 && lvl < static_cast<int>(vt->spells.size()); ++lvl)
		{
			int count = 0;
			for(const auto & sp : vt->spells[lvl])
			{
				if(count >= 6)
					break;
				st.m_mageGuildSpells[lvl][count++] = clampSpellId(sp);
			}
			st.m_mageGuildSpellCounts[lvl] = count;
		}

		// Creature pools & populations (7 tiers x base/upgraded)
		for(int tier = 0; tier < TOWN_DWELLING_COUNT && tier < static_cast<int>(vt->creatures.size()); ++tier)
		{
			int avail = static_cast<int>(vt->creatures[tier].first);
			const auto & creList = vt->creatures[tier].second;
			if(!creList.empty())
			{
				st.m_creaturePool[0][tier] = avail;
				st.m_population[tier] = static_cast<short>(std::min(avail, 32000));
				if(creList.size() >= 2)
				{
					st.m_creaturePool[1][tier] = avail;
					st.m_population[tier + 7] = static_cast<short>(std::min(avail, 32000));
				}
			}
		}

		// Shipyard / boat exit
		if(vt->hasBuilt(BuildingID::SHIPYARD) || vt->isCoastVisitable())
		{
			int3 boatPos = vt->bestLocation();
			if(boatPos.isValid())
			{
				st.m_hasCoastForShipyard = true;
				st.m_boatX = boatPos.x;
				st.m_boatY = boatPos.y;
			}
		}

		// Restore persisted threat counter
		if(auto tit = session.persistedTownThreat.find(vt->id.getNum()); tit != session.persistedTownThreat.end())
			st.m_threateningHeroes = tit->second;

		g.m_towns.push_back(st);

		if(st.m_owner >= 0 && st.m_owner < NUM_PLAYERS)
		{
			playerData & pd = g.m_players[st.m_owner];
			if(pd.m_numTowns < 0x48)
				pd.m_townIds[pd.m_numTowns++] = static_cast<signed char>(tid);
			if(st.m_hasCoastForShipyard && st.hasBuilding(static_cast<int>(BuildingID::SHIPYARD)))
				pd.m_shipyards.push_back(st.getLocation());
		}
	}

	// 3. Populate terrain, roads, rivers, FoW, and monster guarding zones across the map
	for(int z = 0; z < mapL; ++z)
	{
		for(int y = 0; y < mapH; ++y)
		{
			for(int x = 0; x < mapW; ++x)
			{
				int3 pos(x, y, z);
				const TerrainTile & tile = map.getTile(pos);
				NewmapCell * cell = session.worldMap->cell(x, y, z);
				if(!cell)
					continue;

				cell->m_groundSet = mapVcmiTerrainToRetail(tile.terrainType);
				cell->m_roadSet = tile.hasRoad() ? std::clamp(tile.roadType.getNum(), 1, 3) : 0;
				cell->m_riverSet = tile.hasRiver() ? std::clamp(tile.riverType.getNum(), 1, 4) : 0;
				cell->m_passable = (!tile.blocked() || tile.visitable()) ? 1 : 0;
				cell->m_isCoast = (tile.extTileFlags & 128) ? 1 : 0;
				cell->m_diggable = (tile.isLand() && !tile.blocked() && !tile.visitable() && !tile.hasRoad()) ? 1 : 0;

				// Fog of war per player
				unsigned char visMask = 0;
				for(int p = 0; p < NUM_PLAYERS; ++p)
				{
					if(!g.m_playerDisabled[p] && gs.isVisibleFor(pos, PlayerColor(p)))
						visMask |= static_cast<unsigned char>(1u << p);
				}
				session.worldMap->m_visibility[session.worldMap->indexOf(x, y, z)] = visMask;

				// Guarding wandering monster zone of control
				int3 guardPos = map.guardingCreaturePositions[pos];
				if(guardPos.isValid())
				{
					cell->m_isGuardedByMonster = 1;
					cell->m_guardMonsterPos = type_point(guardPos.x, guardPos.y, guardPos.z);
				}
			}
		}
	}

	// 4. Populate all map objects onto cells and typed lists
	int nextItemBit = 0;
	for(const auto * obj : map.getObjects())
	{
		if(!obj)
			continue;
		int3 vpos = obj->visitablePos();
		if(!vpos.isValid())
			vpos = obj->anchorPos();
		if(!session.worldMap->inBounds(vpos.x, vpos.y, vpos.z))
			continue;

		NewmapCell * cell = session.worldMap->cell(vpos.x, vpos.y, vpos.z);
		if(!cell)
			continue;

		int retailType = mapVcmiObjToRetailType(obj->ID, obj->subID);
		if(retailType == NOTHING)
			continue;

		// Special terrain overlays (Magic Plains, Cursed Ground, etc.)
		if(retailType == CURSED_GROUND || retailType == MAGIC_PLAINS || retailType == LUCID_POOLS
			|| retailType == HOLY_GROUND || retailType == EVIL_FOG || retailType == CLOVER_FIELD
			|| retailType == FIERY_FIELDS || retailType == ROCKLANDS || retailType == MAGIC_CLOUDS)
		{
			cell->m_specialTerrain = retailType;
			continue;
		}

		// Do not overwrite a standing hero on top of a town/object unless this object IS a hero
		const bool existingIsHero = (cell->m_type == HERO);
		if(existingIsHero && retailType != HERO)
			continue;

		cell->m_type = retailType;
		cell->m_isTrigger = obj->isVisitable() ? 1 : 0;
		cell->m_vcmiObjectId = obj->id.getNum();
		cell->m_objectAnchorX = obj->anchorPos().x;
		cell->m_objectAnchorY = obj->anchorPos().y;
		cell->m_owner = obj->tempOwner.isValidPlayer() ? static_cast<int>(obj->tempOwner.getNum()) : -1;
		cell->m_itemId = (nextItemBit++) & 31;
		cell->m_visitedByCurrentPlayer = obj->wasVisited(myPlayer);
		cell->m_visitedByActiveHero = activeHero ? obj->wasVisited(activeHero) : cell->m_visitedByCurrentPlayer;

		// Type-specific fields
		if(const auto * vh = dynamic_cast<const CGHeroInstance *>(obj))
		{
			if(vh->isGarrisoned())
				continue;
			int sid = registerHero(vh);
			cell->m_type = HERO;
			cell->m_extraInfo = sid;
			cell->m_isTrigger = 1;
		}
		else if(const auto * vt = dynamic_cast<const CGTownInstance *>(obj))
		{
			int tid = session.getShadowTownId(vt->id);
			cell->m_type = TOWN;
			cell->m_extraInfo = tid;
			cell->m_isTrigger = 1;
		}
		else if(const auto * cr = dynamic_cast<const CGCreature *>(obj))
		{
			cell->m_type = MONSTER;
			cell->m_monsterType = clampCreatureId(cr->getCreatureID());
			cell->m_monsterCount = static_cast<int>(cr->getStackCount(SlotID(0)));
			cell->m_extraInfo = cell->m_monsterCount;
			cell->m_objectIndex = cell->m_monsterType;
			cell->m_isTrigger = 1;
			populateShadowArmy(*cr, cell->m_guardians);
			cell->m_hasGuardians = cell->m_guardians.hasCreatures();
		}
		else if(const auto * res = dynamic_cast<const CGResource *>(obj))
		{
			cell->m_type = RESOURCE;
			cell->m_resourceType = std::clamp(res->resourceID().getNum(), 0, NUM_RESOURCES - 1);
			cell->m_resourceAmount = static_cast<int>(res->getAmount());
			cell->m_objectIndex = cell->m_resourceType;
			cell->m_extraInfo = cell->m_resourceAmount;
			if(res->stacksCount() > 0)
			{
				populateShadowArmy(*res, cell->m_guardians);
				cell->m_hasGuardians = true;
			}
		}
		else if(const auto * art = dynamic_cast<const CGArtifact *>(obj))
		{
			cell->m_type = (obj->ID == Obj::SPELL_SCROLL) ? SPELL_SCROLL : ARTIFACT;
			cell->m_artifactId = clampArtifactId(art->getArtifactType());
			cell->m_extraInfo = cell->m_artifactId;
			if(art->stacksCount() > 0)
			{
				populateShadowArmy(*art, cell->m_guardians);
				cell->m_hasGuardians = true;
			}
		}
		else if(const auto * m = dynamic_cast<const CGMine *>(obj))
		{
			int mid = static_cast<int>(g.m_mines.size());
			session.shadowMineToVcmi.push_back(m->id);
			session.vcmiToShadowMine[m->id.getNum()] = mid;
			mine sm{};
			sm.m_id = mid;
			sm.m_vcmiObjectId = m->id.getNum();
			sm.m_playerOwner = m->tempOwner.isValidPlayer() ? static_cast<signed char>(m->tempOwner.getNum()) : -1;
			sm.m_resourceType = m->producedResource.hasValue() ? std::clamp(m->producedResource.getNum(), 0, NUM_RESOURCES - 1) : -1;
			sm.m_dailyIncome = static_cast<int>(m->getProducedQuantity());
			sm.m_pos = type_point(vpos.x, vpos.y, vpos.z);
			if(m->stacksCount() > 0)
				populateShadowArmy(*m, sm.m_guards);
			g.m_mines.push_back(sm);
			cell->m_type = MINE;
			cell->m_extraInfo = mid;
			cell->m_hasGuardians = sm.m_guards.hasCreatures();
			cell->m_guardians = sm.m_guards;
		}
		else if(const auto * gar = dynamic_cast<const CGGarrison *>(obj))
		{
			int gid = static_cast<int>(g.m_garrisons.size());
			session.shadowGarrisonToVcmi.push_back(gar->id);
			session.vcmiToShadowGarrison[gar->id.getNum()] = gid;
			garrison sg{};
			sg.m_id = gid;
			sg.m_vcmiObjectId = gar->id.getNum();
			sg.m_playerOwner = gar->tempOwner.isValidPlayer() ? static_cast<signed char>(gar->tempOwner.getNum()) : -1;
			sg.m_removableTroops = gar->removableUnits;
			sg.m_antiMagic = (obj->ID == Obj::GARRISON2);
			sg.m_pos = type_point(vpos.x, vpos.y, vpos.z);
			populateShadowArmy(*gar, sg.m_garrisonArmy);
			g.m_garrisons.push_back(sg);
			cell->m_type = GARRISON;
			cell->m_extraInfo = gid;
			cell->m_hasGuardians = sg.m_garrisonArmy.hasCreatures();
			cell->m_guardians = sg.m_garrisonArmy;
		}
		else if(const auto * dw = dynamic_cast<const CGDwelling *>(obj))
		{
			int gid = static_cast<int>(g.m_generators.size());
			session.shadowGeneratorToVcmi.push_back(dw->id);
			session.vcmiToShadowGenerator[dw->id.getNum()] = gid;
			generator sg{};
			sg.m_id = gid;
			sg.m_vcmiObjectId = dw->id.getNum();
			sg.m_playerOwner = dw->tempOwner.isValidPlayer() ? static_cast<signed char>(dw->tempOwner.getNum()) : -1;
			sg.m_pos = type_point(vpos.x, vpos.y, vpos.z);
			for(int k = 0; k < 4 && k < static_cast<int>(dw->creatures.size()); ++k)
			{
				if(!dw->creatures[k].second.empty())
				{
					sg.m_creatureTypes[k] = clampCreatureId(dw->creatures[k].second.back());
					sg.m_creatureCounts[k] = static_cast<short>(std::min<ui32>(dw->creatures[k].first, 32000));
				}
			}
			if(dw->stacksCount() > 0)
				populateShadowArmy(*dw, sg.m_guards);
			g.m_generators.push_back(sg);
			cell->m_extraInfo = gid;
			cell->m_hasGuardians = sg.m_guards.hasCreatures();
			cell->m_guardians = sg.m_guards;
		}
		else if(const auto * bm = dynamic_cast<const CGBlackMarket *>(obj))
		{
			int bid = static_cast<int>(g.m_blackMarkets.size());
			session.shadowBlackMarketToVcmi.push_back(bm->id);
			TBlackMarket sbm{};
			sbm.m_id = bid;
			sbm.m_vcmiObjectId = bm->id.getNum();
			for(int k = 0; k < 7 && k < static_cast<int>(bm->artifacts.size()); ++k)
				sbm.m_artifacts[k] = clampArtifactId(bm->artifacts[k]);
			g.m_blackMarkets.push_back(sbm);
			cell->m_type = BLACK_MARKET;
			cell->m_extraInfo = bid;
		}
		else if(const auto * uni = dynamic_cast<const CGUniversity *>(obj))
		{
			int uid = static_cast<int>(g.m_universities.size());
			session.shadowUniversityToVcmi.push_back(uni->id);
			type_university su{};
			su.m_id = uid;
			su.m_vcmiObjectId = uni->id.getNum();
			for(int k = 0; k < 4 && k < static_cast<int>(uni->skills.size()); ++k)
			{
				SecondarySkill sk = uni->skills[k].as<SecondarySkill>();
				if(sk.hasValue())
				{
					int rawSk = sk.getNum();
					if(rawSk >= 0 && rawSk < kNumSecSkills)
						su.m_skills[k] = static_cast<TSecondarySkill>(rawSk);
				}
			}
			g.m_universities.push_back(su);
			cell->m_type = UNIVERSITY;
			cell->m_extraInfo = uid;
		}
		else if(const auto * sh = dynamic_cast<const SeerHut *>(obj))
		{
			const Quest * q = sh->getActiveQuest();
			if(obj->ID == Obj::QUEST_GUARD)
			{
				cell->m_type = QUEST_GUARD;
				if(q)
				{
					cell->m_questGuardSatisfied = activeHero ? q->checkQuest(activeHero) : false;
					cell->m_questGuardExpired = (q->lastDay >= 0 && cal.getCurrentDay() > q->lastDay);
					cell->m_questGuardPayment = q->mission.resources[EGameResID::GOLD];
				}
			}
			else
			{
				int sid = static_cast<int>(g.m_seerHuts.size());
				session.shadowSeerHutToVcmi.push_back(sh->id);
				TSeerHut ssh{};
				ssh.m_id = sid;
				ssh.m_vcmiObjectId = sh->id.getNum();
				ssh.m_pos = type_point(vpos.x, vpos.y, vpos.z);
				if(q)
				{
					ssh.m_hasQuest = true;
					ssh.m_completed = q->isCompleted;
					ssh.m_expired = (q->lastDay >= 0 && cal.getCurrentDay() > q->lastDay);
					for(const auto & pl : q->activeForPlayers)
						if(pl.isValidPlayer())
							ssh.m_visitedPlayers |= static_cast<unsigned char>(1u << pl.getNum());
					ssh.m_isSatisfiedByActiveHero = activeHero ? q->checkQuest(activeHero) : false;
					for(int r = 0; r < NUM_RESOURCES; ++r)
						ssh.m_questPaymentResources[r] = q->mission.resources[GameResID(r)];
					for(const auto & a : q->mission.artifacts)
					{
						TArtifact ta = clampArtifactId(a);
						if(ta != ARTIFACT_NONE)
							ssh.m_questArtifacts.push_back(ta);
					}
					for(const auto & c : q->mission.creatures)
						ssh.m_questCreatures.add(clampCreatureId(c.getId()), static_cast<int>(c.getCount()), -1);
					if(q->reward.has_value())
						populateSeerRewardFromVisitInfo(*q->reward, ssh.m_reward);
				}
				g.m_seerHuts.push_back(ssh);
				cell->m_type = SEER;
				cell->m_extraInfo = sid;
			}
		}
		else if(const auto * tp = dynamic_cast<const CGTeleport *>(obj))
		{
			TeleportLink link{};
			link.m_channelId = tp->channel.getNum();
			link.m_vcmiObjectId = tp->id.getNum();
			link.m_pos = type_point(vpos.x, vpos.y, vpos.z);
			link.m_isOneWayEntrance = (obj->ID == Obj::MONOLITH_ONE_WAY_ENTRANCE);
			link.m_isOneWayExit = (obj->ID == Obj::MONOLITH_ONE_WAY_EXIT);
			link.m_isSubterraneanGate = (obj->ID == Obj::SUBTERRANEAN_GATE);
			link.m_isWhirlpool = (obj->ID == Obj::WHIRLPOOL);
			g.m_teleports.push_back(link);
			cell->m_teleportChannel = link.m_channelId;
		}
		else if(const auto * b = dynamic_cast<const CGBoat *>(obj))
		{
			boat sb{};
			sb.m_id = static_cast<int>(g.m_boats.size());
			sb.m_vcmiObjectId = b->id.getNum();
			sb.m_pos = type_point(vpos.x, vpos.y, vpos.z);
			sb.m_occupied = (b->getBoardedHero() != nullptr);
			g.m_boats.push_back(sb);
			cell->m_type = BOAT;
			cell->m_extraInfo = sb.m_id;
		}
		else if(const auto * sy = dynamic_cast<const CGShipyard *>(obj))
		{
			int3 boatPos = sy->bestLocation();
			cell->m_type = SHIPYARD;
			if(boatPos.isValid())
			{
				cell->m_shipyardBoatX = boatPos.x;
				cell->m_shipyardBoatY = boatPos.y;
				cell->m_canBuildShip = (sy->shipyardStatus() == IBoatGenerator::GOOD) ? 1 : 0;
			}
			if(sy->tempOwner.isValidPlayer())
				g.m_players[sy->tempOwner.getNum()].m_shipyards.push_back(type_point(vpos.x, vpos.y, vpos.z));
		}
		else if(const auto * pb = dynamic_cast<const CGPandoraBox *>(obj))
		{
			cell->m_type = (obj->ID == Obj::EVENT) ? EVENT : BLACK_BOX;
			if(!pb->configuration.info.empty())
				populateBlackBoxFromReward(pb->configuration.info.front().reward, cell->m_blackBox);
			if(pb->stacksCount() > 0)
			{
				populateShadowArmy(*pb, cell->m_blackBox.m_guardians);
				cell->m_blackBox.m_hasCustomGuardians = true;
				cell->m_guardians = cell->m_blackBox.m_guardians;
				cell->m_hasGuardians = true;
			}
		}
		else if(const auto * rew = dynamic_cast<const CRewardableObject *>(obj))
		{
			// Handle Shrines, Witch Huts, Creature Banks, Trees, Pyramids, etc.
			if(!rew->configuration.info.empty())
			{
				const auto & r0 = rew->configuration.info.front().reward;
				if(retailType == SHRINE1 || retailType == SHRINE2 || retailType == SHRINE3)
				{
					if(!r0.spells.empty())
						cell->m_shrineSpell = clampSpellId(r0.spells.front());
				}
				else if(retailType == WITCH_HUT)
				{
					if(!r0.secondary.empty())
					{
						int rawSk = r0.secondary.begin()->first.getNum();
						if(rawSk >= 0 && rawSk < kNumSecSkills)
							cell->m_witchHutSkill = static_cast<TSecondarySkill>(rawSk);
					}
				}
				else if(retailType == BORDER_GUARD || retailType == BORDER_GATE || retailType == BORDER_TENT)
				{
					cell->m_objectIndex = std::clamp(obj->subID.getNum(), 0, 7);
					cell->m_extraInfo = cell->m_objectIndex;
				}
				else if(retailType == CREATURE_BANK || retailType == DERELICT_SHIP || retailType == DRAGON_CITY
					|| retailType == SEPULCHER || retailType == SHIPWRECK || retailType == PYRAMID)
				{
					populateShadowArmy(*rew, cell->m_bankData.m_guards);
					cell->m_bankData.m_visited = cell->m_visitedByCurrentPlayer || rew->stacksCount() == 0;
					for(int r = 0; r < NUM_RESOURCES; ++r)
						cell->m_bankData.m_resources[r] = r0.resources[GameResID(r)];
					if(!r0.creatures.empty())
					{
						cell->m_bankData.m_rewardCreature = clampCreatureId(r0.creatures.front().getId());
						cell->m_bankData.m_rewardCreatures = static_cast<int>(r0.creatures.front().getCount());
					}
					for(const auto & a : r0.grantedArtifacts)
					{
						TArtifact ta = clampArtifactId(a);
						if(ta != ARTIFACT_NONE)
							cell->m_bankData.m_artifacts.push_back(ta);
					}
					cell->m_guardians = cell->m_bankData.m_guards;
					cell->m_hasGuardians = cell->m_guardians.hasCreatures();
					cell->m_pyramidGuarded = cell->m_hasGuardians;
				}
			}
		}
		else if(retailType == BORDER_GUARD || retailType == BORDER_GATE || retailType == BORDER_TENT)
		{
			cell->m_objectIndex = std::clamp(obj->subID.getNum(), 0, 7);
			cell->m_extraInfo = cell->m_objectIndex;
		}
	}

	// Bind current player in context
	int myIdx = myPlayer.isValidPlayer() ? myPlayer.getNum() : 0;
	session.ctx.currentPlayerPtr = &g.m_players[myIdx];
	session.ctx.curPlayerBit = static_cast<unsigned char>(1u << myIdx);
	session.ctx.netLocalGamePos = myIdx;
	session.ctx.mapWidth = mapW;
	session.ctx.mapHeight = mapH;
	session.ctx.gameOver = (cb.getPlayerStatus(myPlayer) != EPlayerStatus::INGAME);
}

// ============================================================================
// Persistence (PlayerState::playerLocalSettings["retailAI"])
// ============================================================================

void RetailAdventureAdapter::loadLocalState(CCallback & cb, PlayerColor myPlayer, RetailAdventureSession & session)
{
	const PlayerState * ps = cb.tryGetPlayerState(myPlayer);
	if(!ps || !ps->playerLocalSettings)
		return;

	const JsonNode & root = (*ps->playerLocalSettings)["retailAI"];
	if(root.isNull() || !root.isStruct())
		return;

	if(root["personality"].isVector())
	{
		const auto & vec = root["personality"].Vector();
		for(size_t i = 0; i < vec.size() && i < NUM_PLAYERS; ++i)
			session.persistedPersonality[i] = static_cast<int>(vec[i].Integer());
	}

	if(root["puzzleGuess"].isVector())
	{
		const auto & vec = root["puzzleGuess"].Vector();
		for(size_t i = 0; i < vec.size() && i < NUM_PLAYERS; ++i)
		{
			if(vec[i].isStruct())
			{
				session.persistedPuzzleGuess[i] = type_point(
					static_cast<int>(vec[i]["x"].Integer()),
					static_cast<int>(vec[i]["y"].Integer()),
					static_cast<int>(vec[i]["z"].Integer()));
			}
		}
	}

	if(root["heroes"].isStruct())
	{
		for(const auto & [key, val] : root["heroes"].Struct())
		{
			int heroVcmiId = std::atoi(key.c_str());
			if(val["target"].isStruct())
			{
				session.persistedHeroTarget[heroVcmiId] = type_point(
					static_cast<int>(val["target"]["x"].Integer()),
					static_cast<int>(val["target"]["y"].Integer()),
					static_cast<int>(val["target"]["z"].Integer()));
			}
			session.persistedHeroTargetDistance[heroVcmiId] = static_cast<int>(val["dist"].Integer());
			session.persistedHeroSleeping[heroVcmiId] = val["sleeping"].Bool();
		}
	}

	if(root["townThreats"].isStruct())
	{
		for(const auto & [key, val] : root["townThreats"].Struct())
			session.persistedTownThreat[std::atoi(key.c_str())] = static_cast<int>(val.Integer());
	}
}

void RetailAdventureAdapter::saveLocalState(CCallback & cb, PlayerColor myPlayer, const RetailAdventureSession & session)
{
	const PlayerState * ps = cb.tryGetPlayerState(myPlayer);
	if(!ps || !ps->playerLocalSettings)
		return;

	const JsonNode & stored = *ps->playerLocalSettings;
	JsonNode next = stored;
	JsonNode & root = next["retailAI"];
	root.clear();

	JsonVector persVec;
	JsonVector puzVec;
	for(int p = 0; p < NUM_PLAYERS; ++p)
	{
		JsonNode pv;
		pv.Integer() = session.persistedPersonality[p];
		persVec.push_back(std::move(pv));

		JsonNode gz;
		gz["x"].Integer() = session.persistedPuzzleGuess[p].m_x;
		gz["y"].Integer() = session.persistedPuzzleGuess[p].m_y;
		gz["z"].Integer() = session.persistedPuzzleGuess[p].m_z;
		puzVec.push_back(std::move(gz));
	}
	root["personality"].Vector() = std::move(persVec);
	root["puzzleGuess"].Vector() = std::move(puzVec);

	for(const auto & [vcmiId, sleeping] : session.persistedHeroSleeping)
	{
		JsonNode & hn = root["heroes"][std::to_string(vcmiId)];
		hn["sleeping"].Bool() = sleeping;
		auto dit = session.persistedHeroTargetDistance.find(vcmiId);
		hn["dist"].Integer() = (dit != session.persistedHeroTargetDistance.end()) ? dit->second : 0;
		auto tit = session.persistedHeroTarget.find(vcmiId);
		if(tit != session.persistedHeroTarget.end() && tit->second.isValid())
		{
			hn["target"]["x"].Integer() = tit->second.m_x;
			hn["target"]["y"].Integer() = tit->second.m_y;
			hn["target"]["z"].Integer() = tit->second.m_z;
		}
	}

	for(const auto & [vcmiId, threat] : session.persistedTownThreat)
		root["townThreats"][std::to_string(vcmiId)].Integer() = threat;

	if(next != stored)
		cb.saveLocalState(next);
}

// ============================================================================
// VCMIAdventureActionSink
// ============================================================================

VCMIAdventureActionSink::VCMIAdventureActionSink(
	CCallback & cb,
	PlayerColor myPlayer,
	RetailAdventureSession & session,
	std::function<void()> waitTillFreeFn,
	std::function<void(ObjectInstanceID)> armSelectedObjectFn,
	std::function<void(ObjectInstanceID, int3)> armTeleportTargetFn,
	std::function<void(ObjectInstanceID)> setActiveHeroFn)
	: cb(cb)
	, myPlayer(myPlayer)
	, session(session)
	, waitTillFreeFn(std::move(waitTillFreeFn))
	, armSelectedObjectFn(std::move(armSelectedObjectFn))
	, armTeleportTargetFn(std::move(armTeleportTargetFn))
	, setActiveHeroFn(std::move(setActiveHeroFn))
{
}

bool VCMIAdventureActionSink::isCancelled() const
{
	return session.cancelFlag.load(std::memory_order_relaxed)
		|| cb.getPlayerStatus(myPlayer) != EPlayerStatus::INGAME;
}

bool VCMIAdventureActionSink::isContactAllowed(int otherPlayerId) const
{
	if(otherPlayerId < 0 || otherPlayerId >= NUM_PLAYERS)
		return true;
	return cb.isContactAllowed(myPlayer, PlayerColor(otherPlayerId));
}

void VCMIAdventureActionSink::waitTillFree()
{
	if(waitTillFreeFn)
		waitTillFreeFn();
}

void VCMIAdventureActionSink::resyncFromVCMI()
{
	waitTillFree();
	const CGHeroInstance * activeH = session.activeHeroVcmiId.hasValue()
		? cb.getHero(session.activeHeroVcmiId)
		: nullptr;
	RetailAdventureAdapter::syncFromVCMI(cb, myPlayer, session, activeH);
}

bool VCMIAdventureActionSink::moveHero(
	int heroId,
	type_point dest,
	const std::vector<type_point> & retailPath,
	bool /*allowSpells*/)
{
	if(isCancelled())
		return false;

	waitTillFree();
	ObjectInstanceID vcmiHeroId = session.getVcmiHeroId(heroId);
	const CGHeroInstance * heroPtr = cb.getHero(vcmiHeroId);
	if(!heroPtr || heroPtr->tempOwner != myPlayer)
		return false;

	session.activeHeroVcmiId = vcmiHeroId;
	if(setActiveHeroFn)
		setActiveHeroFn(vcmiHeroId);

	// If garrisoned inside a town, swap out before moving
	if(heroPtr->isGarrisoned() && heroPtr->getVisitedTown())
	{
		const CGTownInstance * townPtr = heroPtr->getVisitedTown();
		if(!townPtr->getVisitingHero())
		{
			cb.swapGarrisonHero(townPtr);
			waitTillFree();
			heroPtr = cb.getHero(vcmiHeroId);
			if(!heroPtr || heroPtr->isGarrisoned())
				return false;
		}
		else
		{
			return false;
		}
	}

	const int3 startPos = heroPtr->visitablePos();
	const int startMove = heroPtr->movementPointsRemaining();
	const int3 dstPos(dest.m_x, dest.m_y, dest.m_z);

	if(!cb.isInTheMap(dstPos))
		return false;

	// If already on destination, trigger revisit
	if(startPos == dstPos)
	{
		cb.moveHero(heroPtr, heroPtr->convertFromVisitablePos(dstPos), false);
		waitTillFree();
		return true;
	}

	// Build authoritative VCMI path to destination (clamping if VCMI's pathfinder differs)
	CPathsInfo pathsInfo(cb.getMapSize(), heroPtr);
	PathfinderOptions opts(cb);
	opts.useFlying = heroPtr->hasBonusOfType(BonusType::FLYING_MOVEMENT);
	opts.useWaterWalking = heroPtr->hasBonusOfType(BonusType::WATER_WALKING);
	opts.useTeleportTwoWay = true;
	opts.useTeleportOneWay = true;
	opts.useTeleportWhirlpool = true;
	opts.useCastleGate = true;
	auto config = std::make_shared<SingleHeroPathfinderConfig>(pathsInfo, cb, heroPtr);
	cb.calculatePaths(config);

	CGPath vcmiPath;
	if(!pathsInfo.getPath(vcmiPath, dstPos) || vcmiPath.nodes.size() < 2)
	{
		// Fall back to furthest reachable point along retailPath
		for(auto it = retailPath.rbegin(); it != retailPath.rend(); ++it)
		{
			int3 cand(it->m_x, it->m_y, it->m_z);
			if(cand != startPos && cb.isInTheMap(cand) && pathsInfo.getPath(vcmiPath, cand) && vcmiPath.nodes.size() >= 2)
				break;
		}
	}

	if(vcmiPath.nodes.size() < 2)
		return false;

	bool progressed = false;
	for(int i = static_cast<int>(vcmiPath.nodes.size()) - 1; i > 0; --i)
	{
		if(isCancelled())
			break;

		heroPtr = cb.getHero(vcmiHeroId);
		if(!heroPtr || heroPtr->tempOwner != myPlayer)
			break;

		const auto & curNode = vcmiPath.nodes[i];
		const auto & nextNode = vcmiPath.nodes[i - 1];
		if(curNode.coord != heroPtr->visitablePos())
			break;

		// Stop once movement exceeds this turn
		if(nextNode.turns > 0)
			break;

		// Simultaneous-turns contact check
		if(const TerrainTile * tile = cb.tryGetTile(nextNode.coord))
		{
			bool contactBlocked = false;
			for(const auto & objId : tile->visitableObjects)
			{
				const CGObjectInstance * obj = cb.getObjInstance(objId);
				if(obj && obj->tempOwner.isValidPlayer() && obj->tempOwner != myPlayer && !cb.isContactAllowed(myPlayer, obj->tempOwner))
				{
					contactBlocked = true;
					break;
				}
			}
			if(contactBlocked)
				break;
		}

		// Handle Castle Gate teleport
		const auto * curTile = cb.tryGetTile(curNode.coord);
		const auto * nextTile = cb.tryGetTile(nextNode.coord);
		const CGObjectInstance * curObj = curTile ? cb.tryGetObj(curTile->topVisitableObj(true)) : nullptr;
		const CGObjectInstance * nextObjTop = nextTile ? cb.tryGetObj(nextTile->topVisitableObj(false)) : nullptr;
		const CGObjectInstance * nextObj = nextTile ? cb.tryGetObj(nextTile->topVisitableObj(true)) : nullptr;

		const bool isTpAction = (nextNode.action == EPathNodeAction::TELEPORT_NORMAL
			|| nextNode.action == EPathNodeAction::TELEPORT_BLOCKING_VISIT
			|| nextNode.action == EPathNodeAction::TELEPORT_BATTLE);

		if(isTpAction)
		{
			if(const auto * destTown = dynamic_cast<const CGTownInstance *>(nextObjTop); destTown && dynamic_cast<const CGTownInstance *>(curObj))
			{
				cb.teleportHero(heroPtr, destTown);
				waitTillFree();
				progressed = true;
				continue;
			}
			const CGObjectInstance * exitObj = CGTeleport::isConnected(curObj, nextObjTop) ? nextObjTop
				: (CGTeleport::isConnected(curObj, nextObj) ? nextObj : nullptr);
			if(exitObj)
			{
				if(armTeleportTargetFn)
					armTeleportTargetFn(exitObj->id, nextNode.coord);
				cb.moveHero(heroPtr, heroPtr->pos, false);
				waitTillFree();
				if(armTeleportTargetFn)
					armTeleportTargetFn(ObjectInstanceID::NONE, int3(-1, -1, -1));
				progressed = true;
				continue;
			}
		}

		// Verify enough movement points for this step
		int mp = heroPtr->movementPointsRemaining();
		int stepCost = CPathfinderHelper(cb, heroPtr, opts).getMovementCost(curNode.coord, nextNode.coord, nextNode.layer, mp);
		if(mp <= 0 || mp < stepCost)
			break;

		bool transit = (nextNode.layer == EPathfindingLayer::AIR)
			|| (i >= 2 && CGTeleport::isTeleport(nextObjTop) && !dynamic_cast<const CGWhirlpool *>(nextObjTop));

		int3 beforeStep = heroPtr->visitablePos();
		int beforeMp = mp;
		cb.moveHero(heroPtr, heroPtr->convertFromVisitablePos(nextNode.coord), transit, nextNode.layer);
		waitTillFree();

		heroPtr = cb.getHero(vcmiHeroId);
		if(!heroPtr)
		{
			progressed = true; // Hero fought / died
			break;
		}
		if(heroPtr->visitablePos() != beforeStep || heroPtr->movementPointsRemaining() != beforeMp)
			progressed = true;
		else
			break; // Server rejected step or blocking visit stopped us

		if(i > 1 && heroPtr->visitablePos() != nextNode.coord)
			break;
	}

	heroPtr = cb.getHero(vcmiHeroId);
	if(!progressed && heroPtr && (heroPtr->visitablePos() != startPos || heroPtr->movementPointsRemaining() != startMove))
		progressed = true;

	resyncFromVCMI();
	return progressed;
}

bool VCMIAdventureActionSink::castAdventureSpell(int heroId, SpellID spell, type_point targetPos, int targetTownVcmiId)
{
	if(isCancelled())
		return false;
	waitTillFree();

	ObjectInstanceID vcmiHeroId = session.getVcmiHeroId(heroId);
	const CGHeroInstance * heroPtr = cb.getHero(vcmiHeroId);
	if(!heroPtr || heroPtr->tempOwner != myPlayer)
		return false;

	::SpellID vcmiSpell(static_cast<int>(spell));
	if(!heroPtr->canCastThisSpell(vcmiSpell.toSpell()))
		return false;

	if(spell == SPELL_TOWN_PORTAL && targetTownVcmiId >= 0 && armSelectedObjectFn)
		armSelectedObjectFn(ObjectInstanceID(targetTownVcmiId));

	int3 castPos = targetPos.isValid() ? int3(targetPos.m_x, targetPos.m_y, targetPos.m_z) : heroPtr->visitablePos();
	cb.castSpell(heroPtr, vcmiSpell, castPos);
	waitTillFree();

	if(spell == SPELL_TOWN_PORTAL && armSelectedObjectFn)
		armSelectedObjectFn(ObjectInstanceID::NONE);

	resyncFromVCMI();
	return true;
}

bool VCMIAdventureActionSink::digForGrail(int heroId)
{
	if(isCancelled())
		return false;
	waitTillFree();

	const CGHeroInstance * heroPtr = cb.getHero(session.getVcmiHeroId(heroId));
	if(!heroPtr || heroPtr->tempOwner != myPlayer || heroPtr->diggingStatus() != EDiggingStatus::CAN_DIG)
		return false;

	cb.dig(heroPtr);
	waitTillFree();
	resyncFromVCMI();
	return true;
}

bool VCMIAdventureActionSink::buyBuilding(int townId, int retailBuildingId)
{
	if(isCancelled() || retailBuildingId < 0 || retailBuildingId >= MAX_BUILDING_TYPE)
		return false;
	waitTillFree();

	const CGTownInstance * townPtr = cb.getTown(session.getVcmiTownId(townId));
	if(!townPtr || townPtr->tempOwner != myPlayer)
		return false;

	BuildingID bid(retailBuildingId);
	if(cb.canBuildStructure(townPtr, bid) != EBuildingState::ALLOWED)
		return false;

	bool ok = cb.buildBuilding(townPtr, bid);
	waitTillFree();
	return ok;
}

bool VCMIAdventureActionSink::hireHero(int townId, int recruitSlot)
{
	if(isCancelled() || recruitSlot < 0)
		return false;
	waitTillFree();

	const CGTownInstance * townPtr = cb.getTown(session.getVcmiTownId(townId));
	if(!townPtr || townPtr->tempOwner != myPlayer || townPtr->getVisitingHero() != nullptr)
		return false;

	auto avail = cb.getAvailableHeroes(townPtr);
	if(recruitSlot >= static_cast<int>(avail.size()) || !avail[recruitSlot])
		return false;

	if(cb.getResourceAmount(EGameResID::GOLD) < GameConstants::HERO_GOLD_COST)
		return false;

	cb.recruitHero(townPtr, avail[recruitSlot]);
	waitTillFree();
	resyncFromVCMI();
	return true;
}

bool VCMIAdventureActionSink::swapGarrisonHero(int townId)
{
	if(isCancelled())
		return false;
	waitTillFree();

	const CGTownInstance * townPtr = cb.getTown(session.getVcmiTownId(townId));
	if(!townPtr || townPtr->tempOwner != myPlayer)
		return false;

	cb.swapGarrisonHero(townPtr);
	waitTillFree();
	return true;
}

bool VCMIAdventureActionSink::recruitCreatures(int sourceVcmiObjId, int dstVcmiObjId, TCreatureType creature, int count, int level)
{
	if(isCancelled() || count <= 0 || creature == CREATURE_NONE)
		return false;
	waitTillFree();

	const auto * dwelling = dynamic_cast<const CGDwelling *>(cb.getObjInstance(ObjectInstanceID(sourceVcmiObjId)));
	const auto * dst = dynamic_cast<const CArmedInstance *>(cb.getObjInstance(ObjectInstanceID(dstVcmiObjId)));
	if(!dwelling || !dst)
		return false;

	CreatureID cid(static_cast<int>(creature));
	const CCreature * creObj = cid.toCreature();
	if(!creObj)
		return false;

	// Locate matching dwelling tier if level wasn't specified
	int resolvedLevel = level;
	int availInTier = 0;
	for(int i = 0; i < static_cast<int>(dwelling->creatures.size()); ++i)
	{
		if(vstd::contains(dwelling->creatures[i].second, cid))
		{
			resolvedLevel = i;
			availInTier = static_cast<int>(dwelling->creatures[i].first);
			break;
		}
	}
	if(resolvedLevel < 0 || availInTier <= 0)
		return false;

	int affordable = cb.getResourceAmount().affordableCount(creObj->getFullRecruitCost());
	int toBuy = std::min({count, availInTier, affordable});
	if(toBuy <= 0)
		return false;

	// Ensure destination has a slot for this creature (merge duplicates if full)
	if(!dst->getSlotFor(cid).validSlot())
	{
		for(const auto & [slotId, stackPtr] : dst->Slots())
		{
			if(!stackPtr || !stackPtr->getCreature())
				continue;
			SlotID dup = dst->getSlotFor(stackPtr->getCreature());
			if(dup.validSlot() && dup != slotId)
			{
				cb.mergeStacks(dst, dst, slotId, dup);
				waitTillFree();
				break;
			}
		}
		if(!dst->getSlotFor(cid).validSlot())
			return false;
	}

	cb.recruitCreatures(dwelling, dst, cid, static_cast<ui32>(toBuy), resolvedLevel);
	waitTillFree();
	return true;
}

bool VCMIAdventureActionSink::upgradeCreature(int armedVcmiObjId, int slot, TCreatureType upgradedType)
{
	if(isCancelled() || slot < 0 || slot >= armyGroup::ARMY_GROUP_SLOT_COUNT)
		return false;
	waitTillFree();

	const auto * armed = dynamic_cast<const CArmedInstance *>(cb.getObjInstance(ObjectInstanceID(armedVcmiObjId)));
	if(!armed || !armed->hasStackAtSlot(SlotID(slot)))
		return false;

	const CStackInstance * st = armed->getStackPtr(SlotID(slot));
	UpgradeInfo info(st->getId());
	cb.fillUpgradeInfo(armed, SlotID(slot), info);
	if(!info.hasUpgrades())
		return false;

	CreatureID targetCid = (upgradedType != CREATURE_NONE && vstd::contains(info.getAvailableUpgrades(), CreatureID(static_cast<int>(upgradedType))))
		? CreatureID(static_cast<int>(upgradedType))
		: info.getUpgrade();

	if(!cb.getResourceAmount().canAfford(info.getUpgradeCostsFor(targetCid) * st->getCount()))
		return false;

	bool ok = cb.upgradeCreature(armed, SlotID(slot), targetCid);
	waitTillFree();
	return ok;
}

bool VCMIAdventureActionSink::buyWarMachineOrSpellbook(int heroId, TArtifact artifactId)
{
	if(isCancelled() || artifactId == ARTIFACT_NONE)
		return false;
	waitTillFree();

	const CGHeroInstance * heroPtr = cb.getHero(session.getVcmiHeroId(heroId));
	if(!heroPtr || heroPtr->tempOwner != myPlayer || !heroPtr->getVisitedTown())
		return false;

	ArtifactID aid(static_cast<int>(artifactId));
	if(aid == ArtifactID::SPELLBOOK && heroPtr->hasSpellbook())
		return false;

	cb.buyArtifact(heroPtr, aid);
	waitTillFree();
	return true;
}

bool VCMIAdventureActionSink::tradeResources(int sellRes, int buyRes, int sellAmount)
{
	if(isCancelled() || sellRes == buyRes || sellAmount <= 0
		|| sellRes < 0 || sellRes >= NUM_RESOURCES || buyRes < 0 || buyRes >= NUM_RESOURCES)
		return false;
	waitTillFree();

	// Find any owned town with a Marketplace
	const IMarket * market = nullptr;
	for(const auto * townPtr : cb.getTownsInfo())
	{
		if(townPtr && townPtr->tempOwner == myPlayer && townPtr->hasBuilt(BuildingID::MARKETPLACE))
		{
			market = townPtr;
			break;
		}
	}
	if(!market)
		return false;

	int avail = cb.getResourceAmount(GameResID(sellRes));
	int toGiveUnit = 0;
	int toGetUnit = 0;
	market->getOffer(sellRes, buyRes, toGiveUnit, toGetUnit, EMarketMode::RESOURCE_RESOURCE);
	if(toGiveUnit <= 0 || toGetUnit <= 0)
		return false;

	int clamped = std::min(sellAmount, avail);
	int rounded = toGiveUnit * (clamped / toGiveUnit);
	if(rounded <= 0)
		return false;

	cb.trade(market->getObjInstanceID(), EMarketMode::RESOURCE_RESOURCE,
		TradeItemSell(GameResID(sellRes)), TradeItemBuy(GameResID(buyRes)), static_cast<ui32>(rounded));
	waitTillFree();
	return true;
}

bool VCMIAdventureActionSink::buildBoat(int shipyardVcmiObjId)
{
	if(isCancelled())
		return false;
	waitTillFree();

	const auto * obj = cb.getObjInstance(ObjectInstanceID(shipyardVcmiObjId));
	const auto * shipyard = dynamic_cast<const IShipyard *>(obj);
	if(!shipyard || shipyard->shipyardStatus() != IBoatGenerator::GOOD)
		return false;

	cb.buildBoat(shipyard);
	waitTillFree();
	return true;
}

bool VCMIAdventureActionSink::reconcileSingleArmy(const CArmedInstance * vcmiArmy, const armyGroup & desired)
{
	if(!vcmiArmy)
		return false;

	// Step 1: Consolidate same-type stacks when desired has fewer stacks of that creature
	std::unordered_map<int, int> desiredSlotsPerType;
	for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
		if(desired.m_armies[s] != CREATURE_NONE && desired.m_numTroops[s] > 0)
			desiredSlotsPerType[desired.m_armies[s]]++;

	for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
	{
		if(!vcmiArmy->hasStackAtSlot(SlotID(s)))
			continue;
		int cid = vcmiArmy->getCreature(SlotID(s))->getId().getNum();
		for(int s2 = s + 1; s2 < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s2)
		{
			if(vcmiArmy->hasStackAtSlot(SlotID(s2)) && vcmiArmy->getCreature(SlotID(s2))->getId().getNum() == cid)
			{
				// Merge duplicates into first slot before splitting/reordering
				cb.mergeStacks(vcmiArmy, vcmiArmy, SlotID(s2), SlotID(s));
				waitTillFree();
			}
		}
	}

	// Step 2: Place each desired slot via split/swap while preserving total counts
	for(int targetSlot = 0; targetSlot < armyGroup::ARMY_GROUP_SLOT_COUNT; ++targetSlot)
	{
		if(desired.m_armies[targetSlot] == CREATURE_NONE || desired.m_numTroops[targetSlot] <= 0)
			continue;

		int wantCid = static_cast<int>(desired.m_armies[targetSlot]);
		int wantCnt = desired.m_numTroops[targetSlot];

		// Already matches?
		if(vcmiArmy->hasStackAtSlot(SlotID(targetSlot))
			&& vcmiArmy->getCreature(SlotID(targetSlot))->getId().getNum() == wantCid
			&& vcmiArmy->getStackCount(SlotID(targetSlot)) == wantCnt)
			continue;

		// Find a source slot (>= targetSlot or any slot with surplus of wantCid)
		int srcSlot = -1;
		for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
		{
			if(s == targetSlot || !vcmiArmy->hasStackAtSlot(SlotID(s)))
				continue;
			if(vcmiArmy->getCreature(SlotID(s))->getId().getNum() == wantCid)
			{
				// Avoid stealing from an earlier already-exact slot unless it has surplus
				bool earlierExact = (s < targetSlot && desired.m_armies[s] == wantCid && vcmiArmy->getStackCount(SlotID(s)) <= desired.m_numTroops[s]);
				if(!earlierExact)
				{
					srcSlot = s;
					break;
				}
			}
		}
		if(srcSlot < 0)
			continue;

		int srcCnt = static_cast<int>(vcmiArmy->getStackCount(SlotID(srcSlot)));
		if(!vcmiArmy->hasStackAtSlot(SlotID(targetSlot)))
		{
			if(srcCnt > wantCnt)
				cb.splitStack(vcmiArmy, vcmiArmy, SlotID(srcSlot), SlotID(targetSlot), wantCnt);
			else
				cb.swapCreatures(vcmiArmy, vcmiArmy, SlotID(srcSlot), SlotID(targetSlot));
			waitTillFree();
		}
		else if(vcmiArmy->getCreature(SlotID(targetSlot))->getId().getNum() != wantCid)
		{
			if(srcCnt == wantCnt)
			{
				cb.swapCreatures(vcmiArmy, vcmiArmy, SlotID(srcSlot), SlotID(targetSlot));
				waitTillFree();
			}
		}
	}

	return true;
}

bool VCMIAdventureActionSink::reconcileTwoArmies(
	const CArmedInstance * dstArmy,
	const CArmedInstance * srcArmy,
	const shadow::armyGroup & desiredDst,
	const shadow::armyGroup & desiredSrc)
{
	if(!dstArmy || !srcArmy || dstArmy == srcArmy || srcArmy->isLocked())
		return false;

	// Count desired total per creature type in dstArmy
	std::unordered_map<int, int> wantDst;
	for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
		if(desiredDst.m_armies[s] != CREATURE_NONE && desiredDst.m_numTroops[s] > 0)
			wantDst[desiredDst.m_armies[s]] += desiredDst.m_numTroops[s];

	// Move needed creatures from srcArmy -> dstArmy (respecting srcArmy->needsLastStack())
	for(const auto & [cidNum, targetTotal] : wantDst)
	{
		CreatureID cid(cidNum);
		int haveDst = 0;
		for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
			if(dstArmy->hasStackAtSlot(SlotID(s)) && dstArmy->getCreature(SlotID(s))->getId() == cid)
				haveDst += static_cast<int>(dstArmy->getStackCount(SlotID(s)));

		int need = targetTotal - haveDst;
		if(need <= 0)
			continue;

		for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT && need > 0; ++s)
		{
			if(!srcArmy->hasStackAtSlot(SlotID(s)) || srcArmy->getCreature(SlotID(s))->getId() != cid)
				continue;

			int avail = static_cast<int>(srcArmy->getStackCount(SlotID(s)));
			if(srcArmy->needsLastStack() && srcArmy->stacksCount() == 1)
				avail -= 1;
			if(avail <= 0)
				continue;

			int take = std::min(need, avail);
			SlotID dstSlot = dstArmy->getSlotFor(cid);
			if(!dstSlot.validSlot())
				break;

			if(take == static_cast<int>(srcArmy->getStackCount(SlotID(s))))
				cb.mergeOrSwapStacks(srcArmy, dstArmy, SlotID(s), dstSlot);
			else
				cb.splitStack(srcArmy, dstArmy, SlotID(s), dstSlot,
					static_cast<int>(dstArmy->getStackCount(dstSlot)) + take);
			waitTillFree();
			need -= take;
		}
	}

	// Move surplus creatures from dstArmy -> srcArmy if desiredSrc wants them
	std::unordered_map<int, int> wantSrc;
	for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
		if(desiredSrc.m_armies[s] != CREATURE_NONE && desiredSrc.m_numTroops[s] > 0)
			wantSrc[desiredSrc.m_armies[s]] += desiredSrc.m_numTroops[s];

	for(const auto & [cidNum, targetSrcTotal] : wantSrc)
	{
		CreatureID cid(cidNum);
		int haveSrc = 0;
		for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT; ++s)
			if(srcArmy->hasStackAtSlot(SlotID(s)) && srcArmy->getCreature(SlotID(s))->getId() == cid)
				haveSrc += static_cast<int>(srcArmy->getStackCount(SlotID(s)));

		int need = targetSrcTotal - haveSrc;
		if(need <= 0)
			continue;

		for(int s = 0; s < armyGroup::ARMY_GROUP_SLOT_COUNT && need > 0; ++s)
		{
			if(!dstArmy->hasStackAtSlot(SlotID(s)) || dstArmy->getCreature(SlotID(s))->getId() != cid)
				continue;

			int avail = static_cast<int>(dstArmy->getStackCount(SlotID(s)));
			if(dstArmy->needsLastStack() && dstArmy->stacksCount() == 1)
				avail -= 1;
			if(avail <= 0)
				continue;

			int take = std::min(need, avail);
			SlotID srcSlot = srcArmy->getSlotFor(cid);
			if(!srcSlot.validSlot())
				break;

			if(take == static_cast<int>(dstArmy->getStackCount(SlotID(s))))
				cb.mergeOrSwapStacks(dstArmy, srcArmy, SlotID(s), srcSlot);
			else
				cb.splitStack(dstArmy, srcArmy, SlotID(s), srcSlot,
					static_cast<int>(srcArmy->getStackCount(srcSlot)) + take);
			waitTillFree();
			need -= take;
		}
	}

	reconcileSingleArmy(dstArmy, desiredDst);
	return true;
}

bool VCMIAdventureActionSink::syncHeroArmyArrangement(int heroId, const armyGroup & desiredArmy)
{
	if(isCancelled())
		return false;
	waitTillFree();
	const CGHeroInstance * h = cb.getHero(session.getVcmiHeroId(heroId));
	if(!h || h->tempOwner != myPlayer)
		return false;
	return reconcileSingleArmy(h, desiredArmy);
}

bool VCMIAdventureActionSink::syncArmySwap(int dstVcmiObjId, int srcVcmiObjId, const armyGroup & desiredDst, const armyGroup & desiredSrc)
{
	if(isCancelled())
		return false;
	waitTillFree();
	const auto * dst = dynamic_cast<const CArmedInstance *>(cb.getObjInstance(ObjectInstanceID(dstVcmiObjId)));
	const auto * src = dynamic_cast<const CArmedInstance *>(cb.getObjInstance(ObjectInstanceID(srcVcmiObjId)));
	return reconcileTwoArmies(dst, src, desiredDst, desiredSrc);
}

bool VCMIAdventureActionSink::reconcileHeroArtifacts(
	const CGHeroInstance * vcmiHero,
	const shadow::hero & desiredHero,
	const CGHeroInstance * partnerHero)
{
	if(!vcmiHero || vcmiHero->tempOwner != myPlayer)
		return false;

	auto findArtifactLocation = [&](TArtifact wantArt, int wantData, ArtifactPosition skipPos) -> std::optional<ArtifactLocation>
	{
		if(wantArt == ARTIFACT_NONE)
			return std::nullopt;

		auto matches = [&](const CArtifactInstance * inst) -> bool
		{
			if(!inst)
				return false;
			if(wantArt == ARTIFACT_SPELL_SCROLL)
				return inst->getTypeId() == ArtifactID::SPELL_SCROLL
					&& (wantData < 0 || (inst->getScrollSpellID().hasValue() && inst->getScrollSpellID().getNum() == wantData));
			return inst->getTypeId().getNum() == static_cast<int>(wantArt);
		};

		// Search hero's backpack first
		for(size_t i = 0; i < vcmiHero->artifactsInBackpack.size(); ++i)
		{
			const auto * inst = vcmiHero->artifactsInBackpack[i].getArt();
			if(matches(inst))
				return ArtifactLocation(vcmiHero->id, ArtifactPosition(ArtifactPosition::BACKPACK_START + static_cast<int>(i)));
		}

		// Search hero's other worn slots
		for(const auto & [apos, slotInfo] : vcmiHero->artifactsWorn)
		{
			if(apos == skipPos || apos == ArtifactPosition::MACH4 || slotInfo.locked)
				continue;
			if(matches(slotInfo.getArt()))
				return ArtifactLocation(vcmiHero->id, apos);
		}

		// Search partner hero if exchanging
		if(partnerHero && partnerHero != vcmiHero && partnerHero->tempOwner == myPlayer)
		{
			for(size_t i = 0; i < partnerHero->artifactsInBackpack.size(); ++i)
			{
				const auto * inst = partnerHero->artifactsInBackpack[i].getArt();
				if(matches(inst))
					return ArtifactLocation(partnerHero->id, ArtifactPosition(ArtifactPosition::BACKPACK_START + static_cast<int>(i)));
			}
			for(const auto & [apos, slotInfo] : partnerHero->artifactsWorn)
			{
				if(apos == ArtifactPosition::MACH4 || slotInfo.locked)
					continue;
				if(matches(slotInfo.getArt()))
					return ArtifactLocation(partnerHero->id, apos);
			}
		}

		return std::nullopt;
	};

	for(int rslot = 0; rslot < kNumAllArtifactSlots; ++rslot)
	{
		if(rslot == eArtifactSlotWarMachine4 || rslot == eArtifactSlotSpellbook)
			continue;

		const type_artifact & want = desiredHero.m_equipped[rslot];
		if(want.m_artifactId == ARTIFACT_NONE)
			continue;

		ArtifactPosition vpos = mapRetailArtifactSlotToVcmi(rslot);
		if(vpos == ArtifactPosition::PRE_FIRST)
			continue;

		const ArtSlotInfo * curSlot = vcmiHero->getSlot(vpos);
		if(curSlot && curSlot->locked)
			continue;
		if(curSlot && curSlot->getArt() && curSlot->getArt()->getTypeId().getNum() == static_cast<int>(want.m_artifactId))
			continue;

		auto srcLoc = findArtifactLocation(want.m_artifactId, want.m_extra, vpos);
		if(!srcLoc.has_value())
			continue;

		const CGHeroInstance * srcHolder = cb.getHero(srcLoc->artHolder);
		if(!srcHolder)
			continue;
		const ArtSlotInfo * srcSlotInfo = srcHolder->getSlot(srcLoc->slot);
		if(!srcSlotInfo || !srcSlotInfo->getArt())
			continue;

		if(!srcSlotInfo->getArt()->canBePutAt(vcmiHero, vpos, true))
			continue;

		ArtifactLocation dstLoc(vcmiHero->id, vpos);
		if(curSlot && curSlot->getArt() && !curSlot->getArt()->canBePutAt(srcHolder, srcLoc->slot, true))
		{
			ArtifactLocation bpLoc(vcmiHero->id, ArtifactPosition::BACKPACK_START);
			cb.swapArtifacts(dstLoc, bpLoc);
			waitTillFree();
			srcLoc = findArtifactLocation(want.m_artifactId, want.m_extra, vpos);
			if(!srcLoc.has_value())
				continue;
		}

		cb.swapArtifacts(*srcLoc, dstLoc);
		waitTillFree();
	}

	// Attempt to assemble any combinable artifacts the hero now wears completely
	for(const auto & [apos, slotInfo] : vcmiHero->artifactsWorn)
	{
		if(!slotInfo.getArt() || slotInfo.locked)
			continue;
		auto possibilities = ArtifactUtils::assemblyPossibilities(cb.getSettings(), vcmiHero, slotInfo.getArt()->getTypeId());
		if(!possibilities.empty())
		{
			cb.assembleArtifacts(vcmiHero->id, apos, true, possibilities.front()->getId());
			waitTillFree();
			break;
		}
	}

	return true;
}

bool VCMIAdventureActionSink::syncHeroArtifacts(int heroId, const hero & desiredHero)
{
	if(isCancelled())
		return false;
	waitTillFree();
	const CGHeroInstance * h = cb.getHero(session.getVcmiHeroId(heroId));
	return reconcileHeroArtifacts(h, desiredHero, nullptr);
}

bool VCMIAdventureActionSink::syncArtifactSwap(int srcHeroId, int dstHeroId, const hero & desiredSrc, const hero & desiredDst)
{
	if(isCancelled())
		return false;
	waitTillFree();
	const CGHeroInstance * src = cb.getHero(session.getVcmiHeroId(srcHeroId));
	const CGHeroInstance * dst = cb.getHero(session.getVcmiHeroId(dstHeroId));
	if(!src || !dst)
		return false;
	reconcileHeroArtifacts(dst, desiredDst, src);
	reconcileHeroArtifacts(src, desiredSrc, dst);
	return true;
}

} // namespace RetailAI
