/*
 * McpReadHandlers.cpp, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#include "StdInc.h"
#include "McpControlServer.h"
#include "McpOverlay.h"

#include "../CPlayerInterface.h"
#include "../CServerHandler.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../adventureMap/AdventureMapInterface.h"
#include "../battle/BattleInterface.h"
#include "../gui/WindowHandler.h"

#include "../../lib/CCreatureHandler.h"
#include "../../lib/CSkillHandler.h"
#include "../../lib/GameConstants.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/ResourceSet.h"
#include "../../lib/RoadHandler.h"
#include "../../lib/TerrainHandler.h"
#include "../../lib/battle/BattleAttackInfo.h"
#include "../../lib/battle/CBattleInfoCallback.h"
#include "../../lib/battle/CObstacleInstance.h"
#include "../../lib/battle/CPlayerBattleCallback.h"
#include "../../lib/CStack.h"
#include "../../lib/battle/Unit.h"
#include "../../lib/callback/CCallback.h"
#include "../../lib/entities/artifact/CArtHandler.h"
#include "../../lib/entities/artifact/CArtifactInstance.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CFaction.h"
#include "../../lib/entities/faction/CTown.h"
#include "../../lib/entities/faction/CTownHandler.h"
#include "../../lib/entities/hero/CHero.h"
#include "../../lib/entities/hero/CHeroClass.h"
#include "../../lib/entities/hero/CHeroHandler.h"
#include "../../lib/gameState/InfoAboutArmy.h"
#include "../../lib/gameState/QuestInfo.h"
#include "../../lib/gameState/SThievesGuildInfo.h"
#include "../../lib/mapObjects/CGCreature.h"
#include "../../lib/mapObjects/CGDwelling.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapObjects/CGResource.h"
#include "../../lib/mapObjects/CGTownInstance.h"
#include "../../lib/mapObjects/CRewardableObject.h"
#include "../../lib/mapObjects/MiscObjects.h"
#include "../../lib/mapObjects/army/CStackInstance.h"
#include "../../lib/mapping/TerrainTile.h"
#include "../../lib/networkPacks/Component.h"
#include "../../lib/pathfinder/CGPathNode.h"
#include "../../lib/spells/CSpellHandler.h"
#include "../../lib/spells/effects/Effect.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <queue>
#include <sstream>
#include <unordered_set>

namespace mcp
{

namespace
{

std::string toLower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

std::string playerColorName(PlayerColor c)
{
	if(!c.isValidPlayer())
		return (c == PlayerColor::NEUTRAL) ? "neutral" : "none";
	static constexpr const char * kNames[] = {"red", "blue", "tan", "green", "orange", "purple", "teal", "pink"};
	const int idx = c.getNum();
	if(idx >= 0 && idx < 8)
		return kNames[idx];
	return "player_" + std::to_string(idx);
}

std::string resourceKey(GameResID id)
{
	switch(id.getNum())
	{
		case 0: return "wood";
		case 1: return "mercury";
		case 2: return "ore";
		case 3: return "sulfur";
		case 4: return "crystal";
		case 5: return "gems";
		case 6: return "gold";
		default: return "res_" + std::to_string(id.getNum());
	}
}

JsonNode resourcesToJson(const ResourceSet & res)
{
	JsonNode obj;
	for(int i = 0; i < 7; ++i)
		obj[resourceKey(GameResID(i))].Integer() = res[GameResID(i)];
	return obj;
}

std::string compactGold(int64_t g)
{
	if(std::llabs(g) >= 10000)
	{
		std::ostringstream oss;
		oss.setf(std::ios::fixed);
		oss.precision(1);
		oss << (static_cast<double>(g) / 1000.0) << "k";
		return oss.str();
	}
	return std::to_string(g);
}

JsonNode makeHudChip(const std::string & label, const std::string & value, const std::string & tone)
{
	JsonNode chip;
	chip["label"].String() = label;
	chip["value"].String() = value;
	chip["tone"].String() = tone;
	return chip;
}

std::string quantityBandName(int qtyId, int & outMin, int & outMax)
{
	switch(qtyId)
	{
		case 1: outMin = 1; outMax = 4; return "few";
		case 2: outMin = 5; outMax = 9; return "several";
		case 3: outMin = 10; outMax = 19; return "pack";
		case 4: outMin = 20; outMax = 49; return "lots";
		case 5: outMin = 50; outMax = 99; return "horde";
		case 6: outMin = 100; outMax = 249; return "throng";
		case 7: outMin = 250; outMax = 499; return "swarm";
		case 8: outMin = 500; outMax = 999; return "zounds";
		case 9: outMin = 1000; outMax = 999999; return "legion";
		default: outMin = 0; outMax = 0; return "unknown";
	}
}

int countToQuantityBandId(int count)
{
	if(count <= 0) return 0;
	if(count <= 4) return 1;
	if(count <= 9) return 2;
	if(count <= 19) return 3;
	if(count <= 49) return 4;
	if(count <= 99) return 5;
	if(count <= 249) return 6;
	if(count <= 499) return 7;
	if(count <= 999) return 8;
	return 9;
}

bool isOmniscientAllowed(const JsonNode & params)
{
	if(!params["omniscient"].isBool() || !params["omniscient"].Bool())
		return false;
	if(GAME && GAME->server().hasRemoteClientInLobby())
		return false;
	return true;
}

JsonNode serializeOwnArmy(const CArmedInstance * armed)
{
	JsonVector arr;
	if(!armed)
	{
		JsonNode n;
		n.Vector() = std::move(arr);
		return n;
	}
	for(const auto & [slot, stack] : armed->Slots())
	{
		if(!stack || !stack->getCreature())
			continue;
		JsonNode s;
		s["slot"].Integer() = slot.getNum();
		s["creature_id"].Integer() = stack->getCreatureID().getNum();
		s["creature_key"].String() = stack->getCreature()->getJsonKey();
		s["creature"].String() = stack->getCreature()->getNamePluralTranslated();
		s["count"].Integer() = stack->getCount();
		s["level"].Integer() = stack->getCreature()->getLevel();
		s["speed"].Integer() = stack->getCreature()->getMovementRange();
		arr.push_back(std::move(s));
	}
	JsonNode out;
	out.Vector() = std::move(arr);
	return out;
}

std::string summarizeOwnArmy(const CArmedInstance * armed)
{
	if(!armed)
		return "";
	std::ostringstream oss;
	bool first = true;
	for(const auto & [slot, stack] : armed->Slots())
	{
		if(!stack || !stack->getCreature())
			continue;
		if(!first)
			oss << ", ";
		first = false;
		oss << stack->getCount() << " " << stack->getCreature()->getNamePluralTranslated();
	}
	return oss.str();
}

JsonNode serializeArmyDescriptor(const ArmyDescriptor & desc)
{
	JsonVector arr;
	for(const auto & [slot, s] : desc)
	{
		if(!s.getType())
			continue;
		JsonNode item;
		item["slot"].Integer() = slot.getNum();
		item["creature"].String() = s.getType()->getNamePluralTranslated();
		item["creature_id"].Integer() = s.getId().getNum();
		if(desc.isDetailed)
		{
			item["count"].Integer() = s.getCount();
			item["exact"].Bool() = true;
		}
		else
		{
			int lo = 0, hi = 0;
			item["band"].String() = quantityBandName(s.getCount(), lo, hi);
			item["min"].Integer() = lo;
			item["max"].Integer() = hi;
			item["exact"].Bool() = false;
		}
		arr.push_back(std::move(item));
	}
	JsonNode out;
	out.Vector() = std::move(arr);
	return out;
}

JsonNode serializeCreatureGuard(const CGCreature * cr, bool omniscient)
{
	JsonNode g;
	g["object_id"].Integer() = cr->id.getNum();
	g["x"].Integer() = cr->visitablePos().x;
	g["y"].Integer() = cr->visitablePos().y;
	g["z"].Integer() = cr->visitablePos().z;
	if(const auto * c = cr->getCreature())
	{
		g["creature_id"].Integer() = c->getId().getNum();
		g["creature"].String() = c->getNamePluralTranslated();
		g["level"].Integer() = c->getLevel();
	}
	const int total = cr->getStackCount(SlotID(0));
	if(omniscient)
	{
		g["count"].Integer() = total;
		g["exact"].Bool() = true;
	}
	else
	{
		int lo = 0, hi = 0;
		const int bandId = countToQuantityBandId(total);
		g["band"].String() = quantityBandName(bandId, lo, hi);
		g["min"].Integer() = lo;
		g["max"].Integer() = hi;
		g["exact"].Bool() = false;
	}
	return g;
}

std::string buildingStateString(EBuildingState st)
{
	switch(st)
	{
		case EBuildingState::ALLOWED: return "allowed";
		case EBuildingState::ALREADY_PRESENT: return "built";
		case EBuildingState::NO_RESOURCES: return "no_resources";
		case EBuildingState::PREREQUIRES: return "missing_prereq";
		case EBuildingState::CANT_BUILD_TODAY: return "built_today";
		case EBuildingState::FORBIDDEN: return "forbidden";
		case EBuildingState::HAVE_CAPITAL: return "have_capitol";
		case EBuildingState::NO_WATER: return "no_water";
		default: return "blocked";
	}
}

std::string hallName(int hallLevel)
{
	switch(hallLevel)
	{
		case 0: return "Village Hall";
		case 1: return "Town Hall";
		case 2: return "City Hall";
		case 3: return "Capitol";
		default: return "None";
	}
}

std::string fortName(CGTownInstance::EFortLevel fl)
{
	switch(fl)
	{
		case CGTownInstance::FORT: return "Fort";
		case CGTownInstance::CITADEL: return "Citadel";
		case CGTownInstance::CASTLE: return "Castle";
		default: return "None";
	}
}

std::string heroName(const CGHeroInstance * h)
{
	return h ? GAME->translator().translate(h->getNameTextID()) : std::string{};
}

std::string townName(const CGTownInstance * t)
{
	return t ? GAME->translator().translate(t->getNameTextID()) : std::string{};
}

JsonNode serializeHeroSummary(const CGHeroInstance * h, bool compactBrief = false)
{
	JsonNode j;
	j["id"].Integer() = h->id.getNum();
	j["name"].String() = heroName(h);
	if(!compactBrief)
	{
		j["class"].String() = h->getHeroClass() ? h->getHeroClass()->getNameTranslated() : "";
		j["exp"].Integer() = static_cast<int64_t>(h->exp);
	}
	j["level"].Integer() = static_cast<int64_t>(h->level);
	const int3 pos = h->visitablePos();
	j["x"].Integer() = pos.x;
	j["y"].Integer() = pos.y;
	j["z"].Integer() = pos.z;
	j["mp"].Integer() = h->movementPointsRemaining();
	j["max_mp"].Integer() = h->movementPointsLimit();
	j["mana"].Integer() = h->mana;
	j["max_mana"].Integer() = h->manaLimit();
	if(h->isGarrisoned())
		j["in_garrison"].Bool() = true;
	if(const auto * vt = h->getVisitedTown())
	{
		j["visited_town_id"].Integer() = vt->id.getNum();
		j["visited_town"].String() = townName(vt);
	}
	if(!compactBrief)
	{
		j["attack"].Integer() = h->getPrimSkillLevel(PrimarySkill::ATTACK);
		j["defense"].Integer() = h->getPrimSkillLevel(PrimarySkill::DEFENSE);
		j["spell_power"].Integer() = h->getPrimSkillLevel(PrimarySkill::SPELL_POWER);
		j["knowledge"].Integer() = h->getPrimSkillLevel(PrimarySkill::KNOWLEDGE);
	}
	j["army_summary"].String() = summarizeOwnArmy(h);
	if(!compactBrief)
		j["army"] = serializeOwnArmy(h);
	return j;
}

JsonNode serializeHeroFull(const CGHeroInstance * h)
{
	JsonNode j = serializeHeroSummary(h);

	// Secondary skills
	JsonVector skills;
	for(const auto & [sid, lvl] : h->secSkills)
	{
		if(!sid.hasValue() || lvl == 0)
			continue;
		JsonNode sk;
		sk["id"].Integer() = sid.getNum();
		if(const auto * skObj = LIBRARY->skillh->getById(sid))
		{
			sk["key"].String() = skObj->getJsonKey();
			sk["name"].String() = skObj->getNameTranslated();
		}
		sk["level"].Integer() = lvl;
		skills.push_back(std::move(sk));
	}
	j["secondary_skills"].Vector() = std::move(skills);

	// Spells
	JsonVector spellsArr;
	for(const auto & spId : h->getSpellsInSpellbook())
	{
		if(const auto * sp = spId.toSpell())
		{
			JsonNode sn;
			sn["id"].Integer() = spId.getNum();
			sn["key"].String() = sp->getJsonKey();
			sn["name"].String() = sp->getNameTranslated();
			sn["level"].Integer() = sp->getLevel();
			sn["cost"].Integer() = h->getSpellCost(sp);
			sn["combat"].Bool() = sp->isCombat();
			sn["adventure"].Bool() = sp->isAdventure();
			spellsArr.push_back(std::move(sn));
		}
	}
	j["spells"].Vector() = std::move(spellsArr);

	// Equipped artifacts
	JsonVector worn;
	for(const auto & [pos, slotInfo] : h->artifactsWorn)
	{
		if(!slotInfo.getArt() || !slotInfo.getArt()->getType())
			continue;
		JsonNode a;
		a["slot"].Integer() = pos.num;
		a["artifact_id"].Integer() = slotInfo.getArt()->getTypeId().getNum();
		a["key"].String() = slotInfo.getArt()->getType()->getJsonKey();
		a["name"].String() = slotInfo.getArt()->getType()->getNameTranslated();
		worn.push_back(std::move(a));
	}
	j["artifacts_worn"].Vector() = std::move(worn);

	JsonVector bag;
	for(size_t i = 0; i < h->artifactsInBackpack.size(); ++i)
	{
		const auto & slotInfo = h->artifactsInBackpack[i];
		if(!slotInfo.getArt() || !slotInfo.getArt()->getType())
			continue;
		JsonNode a;
		a["backpack_index"].Integer() = static_cast<int64_t>(i);
		a["artifact_id"].Integer() = slotInfo.getArt()->getTypeId().getNum();
		a["key"].String() = slotInfo.getArt()->getType()->getJsonKey();
		a["name"].String() = slotInfo.getArt()->getType()->getNameTranslated();
		bag.push_back(std::move(a));
	}
	j["artifacts_backpack"].Vector() = std::move(bag);
	return j;
}

JsonNode serializeTownSummary(const CGTownInstance * t, const CCallback * cb, bool compactBrief = false)
{
	JsonNode j;
	j["id"].Integer() = t->id.getNum();
	j["name"].String() = townName(t);
	j["faction"].String() = t->getFaction() ? t->getFaction()->getNameTranslated() : "";
	const int3 pos = t->visitablePos();
	j["x"].Integer() = pos.x;
	j["y"].Integer() = pos.y;
	j["z"].Integer() = pos.z;
	j["built_today"].Bool() = (t->built > 0);
	j["hall"].String() = hallName(t->hallLevel());
	j["fort"].String() = fortName(t->fortLevel());
	j["mage_guild"].Integer() = std::max(0, t->mageGuildLevel());
	j["daily_gold"].Integer() = t->dailyIncome()[EGameResID::GOLD];
	if(const auto * gh = t->getGarrisonHero())
	{
		j["garrison_hero_id"].Integer() = gh->id.getNum();
		j["garrison_hero"].String() = heroName(gh);
	}
	if(const auto * vh = t->getVisitingHero())
	{
		j["visiting_hero_id"].Integer() = vh->id.getNum();
		j["visiting_hero"].String() = heroName(vh);
	}
	const std::string gsum = summarizeOwnArmy(t->getUpperArmy());
	if(!gsum.empty())
		j["garrison_summary"].String() = gsum;
	if(!compactBrief)
		j["garrison_army"] = serializeOwnArmy(t->getUpperArmy());
	if(cb)
	{
		int recruitableTotal = 0;
		for(const auto & [avail, ids] : t->creatures)
			recruitableTotal += static_cast<int>(avail);
		j["recruitable_total"].Integer() = recruitableTotal;
	}
	return j;
}

JsonNode serializeTownFull(const CGTownInstance * t, const CCallback * cb)
{
	JsonNode j = serializeTownSummary(t, cb);

	// Buildings: built, buildable, blocked
	JsonVector buildings;
	if(t->getTown())
	{
		for(const auto & [bid, bldg] : t->getTown()->buildings)
		{
			if(!bldg)
				continue;
			const EBuildingState st = cb->canBuildStructure(t, bid);
			JsonNode bn;
			bn["id"].Integer() = bid.getNum();
			bn["key"].String() = bldg->getJsonKey();
			bn["name"].String() = bldg->getNameTranslated();
			bn["state"].String() = buildingStateString(st);
			bn["built"].Bool() = t->hasBuilt(bid);
			bn["cost"] = resourcesToJson(t->getBuildingCost(bid));
			buildings.push_back(std::move(bn));
		}
	}
	j["buildings"].Vector() = std::move(buildings);

	// Dwellings / recruitable creatures
	JsonVector dwellings;
	for(size_t lvl = 0; lvl < t->creatures.size(); ++lvl)
	{
		const auto & [avail, ids] = t->creatures[lvl];
		if(ids.empty())
			continue;
		JsonNode dn;
		dn["level"].Integer() = static_cast<int64_t>(lvl);
		dn["available"].Integer() = static_cast<int64_t>(avail);
		dn["weekly_growth"].Integer() = t->creatureGrowth(static_cast<int>(lvl));
		JsonVector opts;
		for(const auto & cid : ids)
		{
			if(const auto * cr = cid.toCreature())
			{
				JsonNode cn;
				cn["creature_id"].Integer() = cid.getNum();
				cn["key"].String() = cr->getJsonKey();
				cn["name"].String() = cr->getNamePluralTranslated();
				cn["cost"] = resourcesToJson(cr->getFullRecruitCost());
				opts.push_back(std::move(cn));
			}
		}
		dn["creatures"].Vector() = std::move(opts);
		dwellings.push_back(std::move(dn));
	}
	j["dwellings"].Vector() = std::move(dwellings);

	// Mage guild spells
	JsonVector guildSpells;
	const int mg = t->mageGuildLevel();
	for(int lvl = 0; lvl < mg && lvl < static_cast<int>(t->spells.size()); ++lvl)
	{
		const int count = t->spellsAtLevel(lvl + 1, true);
		for(int i = 0; i < count && i < static_cast<int>(t->spells[lvl].size()); ++i)
		{
			const auto spId = t->spells[lvl][i];
			if(const auto * sp = spId.toSpell())
			{
				JsonNode sn;
				sn["level"].Integer() = lvl + 1;
				sn["id"].Integer() = spId.getNum();
				sn["name"].String() = sp->getNameTranslated();
				guildSpells.push_back(std::move(sn));
			}
		}
	}
	j["mage_guild_spells"].Vector() = std::move(guildSpells);

	// Tavern heroes
	JsonVector tavern;
	if(t->hasBuilt(BuildingID::TAVERN))
	{
		for(const auto * th : cb->getAvailableHeroes(t))
		{
			if(!th)
				continue;
			JsonNode hn;
			hn["id"].Integer() = th->id.getNum();
			hn["name"].String() = heroName(th);
			hn["class"].String() = th->getHeroClass() ? th->getHeroClass()->getNameTranslated() : "";
			hn["level"].Integer() = static_cast<int64_t>(th->level);
			hn["cost_gold"].Integer() = GameConstants::HERO_GOLD_COST;
			hn["army_summary"].String() = summarizeOwnArmy(th);
			tavern.push_back(std::move(hn));
		}
	}
	j["tavern_heroes"].Vector() = std::move(tavern);
	return j;
}

ResourceSet computeDailyIncome(const CCallback * cb)
{
	ResourceSet inc;
	for(const auto * t : cb->getTownsInfo())
	{
		if(t)
			inc += t->dailyIncome();
	}
	for(const auto * obj : cb->getMyObjects())
	{
		if(const auto * mine = dynamic_cast<const CGMine *>(obj))
		{
			inc[mine->producedResource] += static_cast<int32_t>(mine->producedQuantity);
		}
	}
	return inc;
}

JsonNode serializeBattleUnit(const battle::Unit * u)
{
	JsonNode s;
	s["id"].Integer() = static_cast<int64_t>(u->unitId());
	s["side"].String() = (u->unitSide() == BattleSide::ATTACKER) ? "attacker" : "defender";
	s["creature_id"].Integer() = u->creatureId().getNum();
	if(const auto * cr = u->creatureId().toCreature())
	{
		s["key"].String() = cr->getJsonKey();
		s["creature"].String() = cr->getNamePluralTranslated();
	}
	s["count"].Integer() = u->getCount();
	s["hp_left"].Integer() = u->getFirstHPleft();
	s["max_hp"].Integer() = u->getMaxHealth();
	s["total_hp"].Integer() = u->getAvailableHealth();
	s["hex"].Integer() = u->getPosition().toInt();
	s["x"].Integer() = u->getPosition().getX();
	s["y"].Integer() = u->getPosition().getY();
	s["double_wide"].Bool() = u->doubleWide();
	s["speed"].Integer() = static_cast<int64_t>(u->getMovementRange());
	s["attack"].Integer() = u->getAttack(false);
	s["defense"].Integer() = u->getDefense(false);
	s["min_dmg"].Integer() = u->getMinDamage(false);
	s["max_dmg"].Integer() = u->getMaxDamage(false);
	s["shooter"].Bool() = u->isShooter();
	s["can_shoot"].Bool() = u->canShoot();
	s["can_retaliate"].Bool() = u->ableToRetaliate();
	s["waited"].Bool() = u->waited();
	s["defended"].Bool() = u->defended();
	s["moved"].Bool() = u->moved();
	if(const auto * cs = dynamic_cast<const CStack *>(u))
		s["shots"].Integer() = cs->shots.available();
	return s;
}

std::string renderBattleAscii(const CPlayerBattleCallback * bcb)
{
	// 11 rows x 15 playable columns (hex x in [1..15], y in [0..10])
	std::ostringstream oss;
	for(int y = 0; y < GameConstants::BFIELD_HEIGHT; ++y)
	{
		if(y % 2 == 1)
			oss << "  ";
		for(int x = 1; x < GameConstants::BFIELD_WIDTH - 1; ++x)
		{
			const BattleHex hex(x, y);
			const auto * u = bcb->battleGetUnitByPos(hex, true);
			if(u)
			{
				const char sideCh = (u->unitSide() == BattleSide::ATTACKER) ? 'A' : 'D';
				std::string tag = sideCh + std::to_string(u->unitId());
				while(tag.size() < 3)
					tag.push_back(' ');
				oss << tag.substr(0, 3) << ' ';
			}
			else if(!bcb->battleGetAllObstaclesOnPos(hex, true).empty())
			{
				oss << "### ";
			}
			else
			{
				oss << " .  ";
			}
		}
		oss << "\n";
	}
	return oss.str();
}

JsonNode buildBattleStateJson(const McpControlServer & srv, const CPlayerBattleCallback * bcb, bool includeAscii)
{
	JsonNode b;
	b["battle_id"].Integer() = srv.getActiveBattleId().getNum();
	b["round"].Integer() = bcb->battleGetRound();
	const BattleSide mySide = bcb->battleGetMySide();
	b["my_side"].String() = (mySide == BattleSide::ATTACKER) ? "attacker" : "defender";
	b["tactics_phase"].Bool() = (bcb->battleTacticDist() > 0);
	b["tactic_distance"].Integer() = bcb->battleTacticDist();
	b["is_siege"].Bool() = (bcb->battleGetDefendedTown() != nullptr);
	b["has_fortifications"].Bool() = bcb->hasFortifications();
	b["has_moat"].Bool() = bcb->hasMoat();
	b["can_flee"].Bool() = bcb->battleCanFlee();
	b["surrender_cost"].Integer() = bcb->battleGetSurrenderCost();

	if(const auto * myHero = bcb->battleGetMyHero())
	{
		JsonNode mh;
		mh["id"].Integer() = myHero->id.getNum();
		mh["name"].String() = heroName(myHero);
		mh["mana"].Integer() = myHero->mana;
		mh["max_mana"].Integer() = myHero->manaLimit();
		mh["spells_cast_this_round"].Integer() = bcb->battleCastSpells(mySide);
		mh["can_cast"].Bool() = (bcb->battleCanCastSpell(myHero, spells::Mode::HERO) == ESpellCastProblem::OK);
		b["my_hero"] = std::move(mh);
	}

	const InfoAboutHero enemyHero = bcb->battleGetEnemyHero();
	if(!enemyHero.name.empty())
	{
		JsonNode eh;
		eh["name"].String() = enemyHero.name.toString(&GAME->translator());
		if(enemyHero.details)
		{
			eh["mana"].Integer() = enemyHero.details->mana;
			eh["max_mana"].Integer() = enemyHero.details->manaLimit;
		}
		b["enemy_hero"] = std::move(eh);
	}

	if(const auto * active = bcb->battleActiveUnit())
		b["active_stack"] = serializeBattleUnit(active);

	JsonVector stacks;
	for(const auto * u : bcb->battleAliveUnits())
		stacks.push_back(serializeBattleUnit(u));
	b["stacks"].Vector() = std::move(stacks);

	// Turn order (next 12 entries)
	std::vector<battle::Units> orderGroups;
	bcb->battleGetTurnOrder(orderGroups, 12, 2);
	JsonVector orderArr;
	for(const auto & grp : orderGroups)
	{
		for(const auto * u : grp)
		{
			JsonNode entry;
			entry["id"].Integer() = static_cast<int64_t>(u->unitId());
			entry["side"].String() = (u->unitSide() == BattleSide::ATTACKER) ? "attacker" : "defender";
			if(const auto * cr = u->creatureId().toCreature())
				entry["creature"].String() = cr->getNamePluralTranslated();
			entry["count"].Integer() = u->getCount();
			orderArr.push_back(std::move(entry));
		}
	}
	b["turn_order"].Vector() = std::move(orderArr);

	if(includeAscii)
		b["ascii"].String() = renderBattleAscii(bcb);
	return b;
}

std::string classifyObjectKind(const CGObjectInstance * obj)
{
	if(!obj)
		return "unknown";
	if(dynamic_cast<const CGTownInstance *>(obj)) return "town";
	if(dynamic_cast<const CGHeroInstance *>(obj)) return "hero";
	if(dynamic_cast<const CGMine *>(obj)) return "mine";
	if(dynamic_cast<const CGDwelling *>(obj)) return "dwelling";
	if(dynamic_cast<const CGCreature *>(obj)) return "monster";
	if(dynamic_cast<const CGResource *>(obj)) return "resource";
	switch(obj->ID.getNum())
	{
		case Obj::ARTIFACT: return "artifact";
		case Obj::TREASURE_CHEST:
		case Obj::SEA_CHEST:
		case Obj::FLOTSAM:
		case Obj::CAMPFIRE: return "chest";
		case Obj::CREATURE_BANK:
		case Obj::DRAGON_UTOPIA:
		case Obj::CRYPT:
		case Obj::DERELICT_SHIP:
		case Obj::SHIPWRECK:
		case Obj::PYRAMID: return "bank";
		case Obj::SHRINE_OF_MAGIC_INCANTATION:
		case Obj::SHRINE_OF_MAGIC_GESTURE:
		case Obj::SHRINE_OF_MAGIC_THOUGHT: return "shrine";
		case Obj::SUBTERRANEAN_GATE:
		case Obj::MONOLITH_ONE_WAY_ENTRANCE:
		case Obj::MONOLITH_ONE_WAY_EXIT:
		case Obj::MONOLITH_TWO_WAY:
		case Obj::WHIRLPOOL: return "portal";
		case Obj::BORDERGUARD:
		case Obj::BORDER_GATE:
		case Obj::QUEST_GUARD:
		case Obj::GARRISON:
		case Obj::GARRISON2: return "guard_gate";
		case Obj::SHIPYARD:
		case Obj::BOAT: return "shipyard";
		default: return "object";
	}
}

std::string normalizeTerrainKey(const TerrainType * ter)
{
	if(!ter)
		return "unknown";
	if(ter->isRock())
		return "rock";
	if(ter->isWater())
		return "water";
	const std::string sid = toLower(ter->shortIdentifier);
	if(sid == "gr") return "grass";
	if(sid == "dt") return "dirt";
	if(sid == "lv") return "lava";
	if(sid == "sn") return "snow";
	if(sid == "sw") return "swamp";
	if(sid == "rg") return "rough";
	if(sid == "sa") return "sand";
	if(sid == "sb") return "subterranean";
	const std::string jk = toLower(ter->getJsonKey());
	const auto colon = jk.find(':');
	return (colon != std::string::npos) ? jk.substr(colon + 1) : jk;
}

std::string normalizeRoadKey(const TerrainTile * tile, int & outRoadCost)
{
	outRoadCost = 0;
	if(!tile || !tile->hasRoad())
		return "none";
	const auto * rt = tile->getRoad();
	if(!rt)
		return "dirt";
	outRoadCost = static_cast<int>(rt->movementCost);
	const std::string sid = toLower(rt->shortIdentifier);
	if(sid == "pc") return "cobblestone";
	if(sid == "pg") return "gravel";
	if(sid == "pd") return "dirt";
	const std::string jk = toLower(rt->getJsonKey());
	if(jk.find("cobble") != std::string::npos) return "cobblestone";
	if(jk.find("gravel") != std::string::npos) return "gravel";
	return "dirt";
}

bool isWeeklyResettableObject(const CGObjectInstance * obj)
{
	const auto * rew = dynamic_cast<const CRewardableObject *>(obj);
	if(!rew)
		return false;
	const auto & rp = rew->configuration.resetParameters;
	return rp.days > 0 || rp.weeks > 0 || rp.months > 0;
}

std::string guardShortText(const CGCreature * cr, bool omni)
{
	if(!cr)
		return "";
	const std::string cname = cr->getCreature() ? cr->getCreature()->getNamePluralTranslated() : "Monsters";
	const int total = cr->getStackCount(SlotID(0));
	if(omni)
		return std::to_string(total) + " " + cname;
	int lo = 0, hi = 0;
	return quantityBandName(countToQuantityBandId(total), lo, hi) + " " + cname;
}

struct TileEval
{
	bool visible = false;
	int3 pos;
	std::string terrain = "shroud";
	int moveCost = 0;
	std::string road = "none";
	int roadMoveCost = 0;
	int effectiveMoveCost = 0;
	bool isWater = false;
	bool isRock = false;
	bool isCoastEmbark = false;
	bool passable = false;
	bool interactable = false;
	bool isFootprint = false;
	bool blockedVisitable = false;
	bool visited = false;
	bool weeklyAvailable = false;
	bool guarded = false;
	PlayerColor owner = PlayerColor::UNFLAGGABLE;
	const CGObjectInstance * topObj = nullptr;
	const CGObjectInstance * footprintObj = nullptr;
	const CGCreature * guardObj = nullptr;
	std::string objKind;
	std::string objName;
	std::string guardShort;
	char glyph = '?';
};

char terrainGlyph(const std::string & ter)
{
	if(ter == "grass") return 'g';
	if(ter == "dirt") return 'd';
	if(ter == "subterranean") return 'u';
	if(ter == "lava") return 'l';
	if(ter == "rough") return 'r';
	if(ter == "sand") return 's';
	if(ter == "snow") return 'n';
	if(ter == "swamp") return 'w';
	if(ter == "water") return '~';
	if(ter == "rock") return '^';
	return 'k';
}

char roadGlyph(const std::string & road)
{
	if(road == "cobblestone") return '+';
	if(road == "gravel") return '=';
	return ':';
}

std::string legendDescForGlyph(char g)
{
	switch(g)
	{
		case '?': return "shroud";
		case 'g': return "grass(100)";
		case 'd': return "dirt(100)";
		case 'u': return "subterranean(100)";
		case 'l': return "lava(100)";
		case 'r': return "rough(125)";
		case 's': return "sand(150)";
		case 'n': return "snow(150)";
		case 'w': return "swamp(175)";
		case 'k': return "special_terrain";
		case '~': return "water";
		case 'c': return "coast_embark";
		case '^': return "rock(impassable)";
		case '#': return "object_footprint(blocked)";
		case ':': return "dirt_road(75)";
		case '=': return "gravel_road(65)";
		case '+': return "cobble_road(50)";
		case 'H': return "my/ally_hero";
		case 'E': return "enemy_hero";
		case 'T': return "my/ally_town";
		case 'X': return "neutral/enemy_town";
		case 'M': return "my/ally_mine";
		case 'U': return "free/enemy_mine";
		case 'D': return "my/ally_dwelling";
		case 'F': return "free/enemy_dwelling";
		case '!': return "monster";
		case '$': return "resource/chest";
		case 'A': return "artifact";
		case 'B': return "creature_bank";
		case 'S': return "shrine(unvisited)";
		case 'P': return "gate/monolith";
		case 'G': return "border/quest_guard";
		case 'Y': return "shipyard/boat";
		case 'O': return "unvisited_object";
		case 'v': return "visited_object";
		default: return "other";
	}
}

TileEval evaluateTile(const CCallback * cb, PlayerColor me, const CGHeroInstance * heroCtx, const int3 & p, bool omni)
{
	TileEval ev;
	ev.pos = p;
	const TerrainTile * tile = omni ? cb->getTileUnchecked(p) : cb->tryGetTile(p);
	if(!tile)
	{
		ev.visible = false;
		ev.glyph = '?';
		return ev;
	}
	ev.visible = true;

	const TerrainType * ter = tile->getTerrain();
	ev.terrain = normalizeTerrainKey(ter);
	ev.moveCost = ter ? ter->moveCost : 100;
	ev.isWater = tile->isWater();
	ev.isRock = ter ? ter->isRock() : false;
	ev.road = normalizeRoadKey(tile, ev.roadMoveCost);
	ev.effectiveMoveCost = (ev.roadMoveCost > 0) ? ev.roadMoveCost : ev.moveCost;
	ev.isCoastEmbark = tile->isLand() && !ev.isRock && !tile->blocked() && ((tile->extTileFlags & 64) != 0);

	const auto * topObj = cb->getTopObj(p);
	if(topObj && (omni || cb->isVisible(topObj)))
		ev.topObj = topObj;

	// Guard check (only on visible guarding creatures)
	const int3 gpos = cb->guardingCreaturePosition(p);
	if(gpos.isValid())
	{
		if(const auto * gcr = dynamic_cast<const CGCreature *>(cb->getTopObj(gpos)))
		{
			if(omni || cb->isVisible(gcr))
			{
				ev.guarded = true;
				ev.guardObj = gcr;
				ev.guardShort = guardShortText(gcr, omni);
			}
		}
	}

	if(ev.topObj)
	{
		ev.interactable = true;
		ev.isFootprint = false;
		ev.blockedVisitable = ev.topObj->isBlockedVisitable();
		ev.owner = ev.topObj->getOwner();
		ev.objKind = classifyObjectKind(ev.topObj);
		ev.objName = ev.topObj->getObjectName().toString(&GAME->translator());
		ev.passable = !ev.isRock && (ev.topObj->passableFor(me) || !ev.blockedVisitable);
		ev.visited = heroCtx ? ev.topObj->wasVisited(heroCtx) : ev.topObj->wasVisited(me);
		ev.weeklyAvailable = isWeeklyResettableObject(ev.topObj) && !ev.visited;

		if(const auto * cr = dynamic_cast<const CGCreature *>(ev.topObj))
		{
			ev.guarded = true;
			ev.guardObj = cr;
			ev.guardShort = guardShortText(cr, omni);
		}

		const bool isFriendly = ev.owner.isValidPlayer()
			&& (ev.owner == me || cb->getPlayerRelations(me, ev.owner) == PlayerRelations::ALLIES);

		if(ev.objKind == "hero") ev.glyph = isFriendly ? 'H' : 'E';
		else if(ev.objKind == "town") ev.glyph = isFriendly ? 'T' : 'X';
		else if(ev.objKind == "mine") ev.glyph = isFriendly ? 'M' : 'U';
		else if(ev.objKind == "dwelling") ev.glyph = isFriendly ? 'D' : 'F';
		else if(ev.objKind == "monster") ev.glyph = '!';
		else if(ev.objKind == "resource" || ev.objKind == "chest") ev.glyph = '$';
		else if(ev.objKind == "artifact") ev.glyph = 'A';
		else if(ev.objKind == "bank") ev.glyph = 'B';
		else if(ev.objKind == "shrine") ev.glyph = ev.visited ? 'v' : 'S';
		else if(ev.objKind == "portal") ev.glyph = 'P';
		else if(ev.objKind == "guard_gate") ev.glyph = 'G';
		else if(ev.objKind == "shipyard") ev.glyph = 'Y';
		else ev.glyph = ev.visited ? 'v' : 'O';
	}
	else if(ev.isRock || (ter && !ter->isPassable()))
	{
		ev.passable = false;
		ev.isFootprint = false;
		ev.glyph = '^';
	}
	else if(tile->blocked())
	{
		ev.passable = false;
		ev.isFootprint = true;
		ev.glyph = '#';
		const auto blockers = cb->getBlockingObjs(p);
		for(const auto * b : blockers)
		{
			if(b && (omni || cb->isVisible(b)))
			{
				ev.footprintObj = b;
				break;
			}
		}
	}
	else
	{
		ev.passable = true;
		if(ev.road != "none")
			ev.glyph = roadGlyph(ev.road);
		else if(ev.isCoastEmbark)
			ev.glyph = 'c';
		else
			ev.glyph = terrainGlyph(ev.terrain);
	}

	return ev;
}

JsonNode serializeTileDetailed(const McpControlServer & srv, const CCallback * cb, PlayerColor me, const CGHeroInstance * heroCtx, const int3 & p, bool omni)
{
	const TileEval ev = evaluateTile(cb, me, heroCtx, p, omni);
	JsonNode out;
	out["visible"].Bool() = ev.visible;
	out["x"].Integer() = p.x;
	out["y"].Integer() = p.y;
	out["z"].Integer() = p.z;
	out["state_version"].String() = srv.currentStateVersion();
	if(!ev.visible)
		return out;

	out["glyph"].String() = std::string(1, ev.glyph);
	out["terrain"].String() = ev.terrain;
	out["move_cost"].Integer() = ev.moveCost;
	out["road"].String() = ev.road;
	if(ev.roadMoveCost > 0)
		out["road_move_cost"].Integer() = ev.roadMoveCost;
	out["effective_move_cost"].Integer() = ev.effectiveMoveCost;
	out["is_water"].Bool() = ev.isWater;
	out["is_rock"].Bool() = ev.isRock;
	out["is_coast_embark"].Bool() = ev.isCoastEmbark;
	out["passable"].Bool() = ev.passable;
	out["interactable"].Bool() = ev.interactable;
	out["is_footprint"].Bool() = ev.isFootprint;
	out["blocked_visitable"].Bool() = ev.blockedVisitable;
	out["owner"].String() = playerColorName(ev.owner);
	out["visited"].Bool() = ev.visited;
	out["weekly_available"].Bool() = ev.weeklyAvailable;
	out["guarded"].Bool() = ev.guarded;

	if(ev.topObj)
	{
		out["object_id"].Integer() = ev.topObj->id.getNum();
		out["object_kind"].String() = ev.objKind;
		out["object_name"].String() = ev.objName;
		if(const auto * m = dynamic_cast<const CGMine *>(ev.topObj))
			out["mine_resource"].String() = resourceKey(m->producedResource);
		const MetaString hover = heroCtx ? ev.topObj->getHoverText(heroCtx) : ev.topObj->getHoverText(me);
		out["hover_text"].String() = hover.toString(&GAME->translator());
	}
	else if(ev.footprintObj)
	{
		out["footprint_of"]["id"].Integer() = ev.footprintObj->id.getNum();
		out["footprint_of"]["name"].String() = ev.footprintObj->getObjectName().toString(&GAME->translator());
		if(ev.footprintObj->isVisitable())
		{
			const int3 vp = ev.footprintObj->visitablePos();
			out["footprint_of"]["entrance_x"].Integer() = vp.x;
			out["footprint_of"]["entrance_y"].Integer() = vp.y;
			out["footprint_of"]["entrance_z"].Integer() = vp.z;
		}
		out["hover_text"].String() = ev.footprintObj->getHoverText(me).toString(&GAME->translator());
	}
	if(ev.guardObj)
		out["guard"] = serializeCreatureGuard(ev.guardObj, omni);
	return out;
}

JsonNode buildMapRegion(const McpControlServer & srv, const CCallback * cb, PlayerColor me, int cx, int cy, int cz, int radius, bool omni)
{
	const int3 mapSize = cb->getMapSize();
	radius = std::clamp(radius, 1, 16);
	cz = std::clamp(cz, 0, std::max(0, mapSize.z - 1));
	if(cx < 0 || cy < 0)
	{
		const auto heroes = cb->getHeroesInfo();
		if(!heroes.empty())
		{
			cx = heroes[0]->visitablePos().x;
			cy = heroes[0]->visitablePos().y;
			cz = heroes[0]->visitablePos().z;
		}
		else
		{
			cx = mapSize.x / 2;
			cy = mapSize.y / 2;
		}
	}

	const int rx0 = std::max(0, cx - radius);
	const int rx1 = std::min(mapSize.x - 1, cx + radius);
	const int ry0 = std::max(0, cy - radius);
	const int ry1 = std::min(mapSize.y - 1, cy + radius);
	const int winW = rx1 - rx0 + 1;
	const int winH = ry1 - ry0 + 1;

	std::vector<TileEval> cells(static_cast<size_t>(winW * winH));
	int xMin = rx1 + 1, xMax = rx0 - 1, yMin = ry1 + 1, yMax = ry0 - 1;
	int revealedCount = 0;

	for(int y = ry0; y <= ry1; ++y)
	{
		for(int x = rx0; x <= rx1; ++x)
		{
			TileEval ev = evaluateTile(cb, me, nullptr, int3(x, y, cz), omni);
			if(ev.visible)
			{
				++revealedCount;
				xMin = std::min(xMin, x);
				xMax = std::max(xMax, x);
				yMin = std::min(yMin, y);
				yMax = std::max(yMax, y);
			}
			cells[static_cast<size_t>((y - ry0) * winW + (x - rx0))] = std::move(ev);
		}
	}

	JsonNode out;
	out["mode"].String() = "region";
	out["state_version"].String() = srv.currentStateVersion();
	out["z"].Integer() = cz;
	out["radius"].Integer() = radius;
	out["center"]["x"].Integer() = cx;
	out["center"]["y"].Integer() = cy;
	out["center"]["z"].Integer() = cz;
	out["map_size"]["x"].Integer() = mapSize.x;
	out["map_size"]["y"].Integer() = mapSize.y;
	out["map_size"]["z"].Integer() = mapSize.z;
	out["revealed_tiles"].Integer() = revealedCount;
	out["total_window_tiles"].Integer() = winW * winH;

	if(revealedCount == 0)
	{
		out["bounds"]["x_min"].Integer() = rx0;
		out["bounds"]["x_max"].Integer() = rx1;
		out["bounds"]["y_min"].Integer() = ry0;
		out["bounds"]["y_max"].Integer() = ry1;
		out["grid"].Vector() = JsonVector{};
		out["notables"].Vector() = JsonVector{};
		out["_tiles"].Vector() = JsonVector{};
		return out;
	}

	out["bounds"]["x_min"].Integer() = xMin;
	out["bounds"]["x_max"].Integer() = xMax;
	out["bounds"]["y_min"].Integer() = yMin;
	out["bounds"]["y_max"].Integer() = yMax;

	JsonVector xCoords;
	for(int x = xMin; x <= xMax; ++x)
		xCoords.emplace_back(static_cast<int64_t>(x));
	out["x_coords"].Vector() = std::move(xCoords);

	const int cw = xMax - xMin + 1;
	const int ch = yMax - yMin + 1;
	auto cellAt = [&](int x, int y) -> const TileEval & {
		return cells[static_cast<size_t>((y - ry0) * winW + (x - rx0))];
	};

	std::string glyphOrder;
	std::unordered_set<char> usedGlyphs;
	auto markGlyph = [&](char g) {
		if(usedGlyphs.insert(g).second)
			glyphOrder.push_back(g);
	};

	JsonVector gridRows;
	JsonVector packedTiles;
	JsonVector notables;
	std::unordered_set<int> seenNotableObjIds;
	std::map<std::string, int> terrainCounts;
	int roadCount = 0, obstacleCount = 0, visitedCount = 0, ownMineCount = 0;

	for(int y = yMin; y <= yMax; ++y)
	{
		std::string rowChars;
		rowChars.reserve(static_cast<size_t>(cw));
		for(int x = xMin; x <= xMax; ++x)
		{
			const TileEval & ev = cellAt(x, y);
			rowChars.push_back(ev.glyph);
			markGlyph(ev.glyph);
			if(!ev.visible)
				continue;

			if(ev.isFootprint || ev.isRock)
				++obstacleCount;
			else
				++terrainCounts[ev.terrain];
			if(ev.road != "none")
				++roadCount;
			if(ev.visited && ev.interactable)
				++visitedCount;

			// Pack all revealed tiles compactly for QuickJS reg.at(x,y)/reg.tiles()
			// [x, y, terrain, moveCost, road, effCost, flags, owner, objId, objKind, objName, guardShort]
			int flags = 0;
			if(ev.passable) flags |= 1;
			if(ev.interactable) flags |= 2;
			if(ev.isFootprint) flags |= 4;
			if(ev.isWater) flags |= 8;
			if(ev.isRock) flags |= 16;
			if(ev.isCoastEmbark) flags |= 32;
			if(ev.visited) flags |= 64;
			if(ev.weeklyAvailable) flags |= 128;
			if(ev.guarded) flags |= 256;
			if(ev.blockedVisitable) flags |= 512;

			JsonVector pt;
			pt.emplace_back(static_cast<int64_t>(x));
			pt.emplace_back(static_cast<int64_t>(y));
			pt.emplace_back(ev.terrain);
			pt.emplace_back(static_cast<int64_t>(ev.moveCost));
			pt.emplace_back(ev.road);
			pt.emplace_back(static_cast<int64_t>(ev.effectiveMoveCost));
			pt.emplace_back(static_cast<int64_t>(flags));
			pt.emplace_back(playerColorName(ev.owner));
			pt.emplace_back(static_cast<int64_t>(ev.topObj ? ev.topObj->id.getNum() : -1));
			pt.emplace_back(ev.objKind);
			pt.emplace_back(ev.objName);
			pt.emplace_back(ev.guardShort);
			JsonNode ptNode;
			ptNode.Vector() = std::move(pt);
			packedTiles.push_back(std::move(ptNode));

			// High-signal Notables filter: actionable entrances & guarded points ONLY
			if(ev.topObj)
			{
				const bool isFriendly = ev.owner.isValidPlayer()
					&& (ev.owner == me || cb->getPlayerRelations(me, ev.owner) == PlayerRelations::ALLIES);
				bool includeNotable = false;
				if(ev.objKind == "town" || ev.objKind == "hero" || ev.objKind == "monster"
					|| ev.objKind == "artifact" || ev.objKind == "resource" || ev.objKind == "chest"
					|| ev.objKind == "bank" || ev.objKind == "portal" || ev.objKind == "guard_gate"
					|| ev.objKind == "shipyard")
				{
					includeNotable = true;
				}
				else if(ev.objKind == "mine")
				{
					if(!isFriendly || ev.guarded)
						includeNotable = true;
					else
						++ownMineCount;
				}
				else if(ev.objKind == "dwelling")
				{
					bool hasCreatures = false;
					if(const auto * dw = dynamic_cast<const CGDwelling *>(ev.topObj))
					{
						for(const auto & [cnt, _] : dw->creatures)
							if(cnt > 0) hasCreatures = true;
					}
					if(!isFriendly || hasCreatures || ev.guarded)
						includeNotable = true;
				}
				else if(!ev.visited || ev.weeklyAvailable || ev.guarded)
				{
					includeNotable = true;
				}

				if(includeNotable && seenNotableObjIds.insert(ev.topObj->id.getNum()).second)
				{
					JsonNode n;
					n["x"].Integer() = x;
					n["y"].Integer() = y;
					n["z"].Integer() = cz;
					n["glyph"].String() = std::string(1, ev.glyph);
					n["id"].Integer() = ev.topObj->id.getNum();
					n["kind"].String() = ev.objKind;
					n["name"].String() = ev.objName;
					if(ev.owner != PlayerColor::UNFLAGGABLE)
						n["owner"].String() = playerColorName(ev.owner);
					if(const auto * t = dynamic_cast<const CGTownInstance *>(ev.topObj); t && isFriendly)
						n["built_today"].Bool() = (t->built > 0);
					if(const auto * h = dynamic_cast<const CGHeroInstance *>(ev.topObj); h && isFriendly)
					{
						n["mp"].Integer() = h->movementPointsRemaining();
						n["max_mp"].Integer() = h->movementPointsLimit();
						n["level"].Integer() = static_cast<int64_t>(h->level);
					}
					if(const auto * m = dynamic_cast<const CGMine *>(ev.topObj))
						n["resource"].String() = resourceKey(m->producedResource);
					if(ev.weeklyAvailable)
						n["weekly_available"].Bool() = true;
					else if(ev.visited)
						n["visited"].Bool() = true;
					if(ev.guarded && !ev.guardShort.empty())
						n["guard"].String() = ev.guardShort;
					notables.push_back(std::move(n));
				}
			}
		}
		gridRows.emplace_back(std::to_string(y) + ": " + rowChars);
	}

	// Dynamic legend (only glyphs actually present in cropped grid)
	std::ostringstream leg;
	for(size_t i = 0; i < glyphOrder.size(); ++i)
	{
		if(i > 0) leg << ' ';
		leg << glyphOrder[i] << '=' << legendDescForGlyph(glyphOrder[i]);
	}
	out["legend"].String() = leg.str();
	out["grid"].Vector() = std::move(gridRows);
	out["_tiles"].Vector() = std::move(packedTiles);
	out["notables"].Vector() = std::move(notables);

	// Compact terrain/cover summary
	JsonNode sum;
	for(const auto & [k, v] : terrainCounts)
		sum[k].Integer() = v;
	if(roadCount > 0) sum["roads"].Integer() = roadCount;
	if(obstacleCount > 0) sum["obstacles"].Integer() = obstacleCount;
	if(visitedCount > 0) sum["visited"].Integer() = visitedCount;
	if(ownMineCount > 0) sum["own_mines"].Integer() = ownMineCount;
	out["summary"] = std::move(sum);

	// Fair-play revealed-only topology: BFS connected land zones, water bodies, and chokepoints
	auto touchesShroud = [&](int x, int y) -> bool {
		static constexpr int dx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
		static constexpr int dy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
		for(int d = 0; d < 8; ++d)
		{
			const int nx = x + dx[d], ny = y + dy[d];
			if(nx < 0 || ny < 0 || nx >= mapSize.x || ny >= mapSize.y)
				continue;
			if(!omni && !cb->isVisible(int3(nx, ny, cz)))
				return true;
		}
		return false;
	};

	std::vector<int> compVis(static_cast<size_t>(cw * ch), 0);
	JsonVector landZones;
	JsonVector waterBodies;
	JsonVector chokepoints;
	int landId = 0, waterId = 0;

	for(int y = yMin; y <= yMax; ++y)
	{
		for(int x = xMin; x <= xMax; ++x)
		{
			const size_t idx = static_cast<size_t>((y - yMin) * cw + (x - xMin));
			if(compVis[idx])
				continue;
			const TileEval & start = cellAt(x, y);
			if(!start.visible || !start.passable)
				continue;

			const bool wantWater = start.isWater;
			std::queue<std::pair<int, int>> q;
			q.push({x, y});
			compVis[idx] = 1;
			int count = 0, coastCount = 0;
			int bx0 = x, bx1 = x, by0 = y, by1 = y;
			bool shroudEdge = false, hasShipyard = false;

			static constexpr int dx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
			static constexpr int dy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

			while(!q.empty())
			{
				auto [cx0, cy0] = q.front();
				q.pop();
				const TileEval & cur = cellAt(cx0, cy0);
				++count;
				bx0 = std::min(bx0, cx0); bx1 = std::max(bx1, cx0);
				by0 = std::min(by0, cy0); by1 = std::max(by1, cy0);
				if(cur.isCoastEmbark) ++coastCount;
				if(cur.objKind == "shipyard") hasShipyard = true;
				if(touchesShroud(cx0, cy0)) shroudEdge = true;

				for(int d = 0; d < 8; ++d)
				{
					const int nx = cx0 + dx[d], ny = cy0 + dy[d];
					if(nx < xMin || nx > xMax || ny < yMin || ny > yMax)
						continue;
					const size_t nidx = static_cast<size_t>((ny - yMin) * cw + (nx - xMin));
					if(compVis[nidx])
						continue;
					const TileEval & nb = cellAt(nx, ny);
					if(!nb.visible || !nb.passable || nb.isWater != wantWater)
						continue;
					compVis[nidx] = 1;
					q.push({nx, ny});
				}
			}

			JsonNode znode;
			znode["id"].Integer() = wantWater ? ++waterId : ++landId;
			znode["tiles"].Integer() = count;
			JsonVector bb;
			bb.emplace_back(static_cast<int64_t>(bx0));
			bb.emplace_back(static_cast<int64_t>(by0));
			bb.emplace_back(static_cast<int64_t>(bx1));
			bb.emplace_back(static_cast<int64_t>(by1));
			znode["bbox"].Vector() = std::move(bb);
			znode["touches_shroud"].Bool() = shroudEdge;
			if(wantWater)
			{
				if(hasShipyard) znode["has_shipyard"].Bool() = true;
				waterBodies.push_back(std::move(znode));
			}
			else
			{
				if(coastCount > 0) znode["coast_tiles"].Integer() = coastCount;
				landZones.push_back(std::move(znode));
			}
		}
	}

	// Deterministic revealed chokepoints: border/quest guards, portals, monsters blocking 1-tile narrows, or 1-tile land necks
	auto isPassableLand = [&](int x, int y) -> bool {
		if(x < xMin || x > xMax || y < yMin || y > yMax)
			return false;
		const TileEval & t = cellAt(x, y);
		return t.visible && t.passable && !t.isWater;
	};
	auto isBlockedWall = [&](int x, int y) -> bool {
		if(x < xMin || x > xMax || y < yMin || y > yMax)
			return false;
		const TileEval & t = cellAt(x, y);
		return t.visible && (!t.passable || t.isWater);
	};

	std::unordered_set<int> seenChokeObjIds;
	for(int y = yMin; y <= yMax && chokepoints.size() < 6; ++y)
	{
		for(int x = xMin; x <= xMax && chokepoints.size() < 6; ++x)
		{
			const TileEval & ev = cellAt(x, y);
			if(!ev.visible)
				continue;
			if(ev.objKind == "guard_gate" || ev.objKind == "portal")
			{
				if(!ev.topObj || seenChokeObjIds.insert(ev.topObj->id.getNum()).second)
				{
					JsonNode cp;
					cp["x"].Integer() = x;
					cp["y"].Integer() = y;
					cp["reason"].String() = ev.objName;
					chokepoints.push_back(std::move(cp));
				}
				continue;
			}
			const bool nsNeck = isPassableLand(x, y - 1) && isPassableLand(x, y + 1) && isBlockedWall(x - 1, y) && isBlockedWall(x + 1, y);
			const bool ewNeck = isPassableLand(x - 1, y) && isPassableLand(x + 1, y) && isBlockedWall(x, y - 1) && isBlockedWall(x, y + 1);
			if((nsNeck || ewNeck) && (ev.passable || ev.objKind == "monster"))
			{
				JsonNode cp;
				cp["x"].Integer() = x;
				cp["y"].Integer() = y;
				cp["reason"].String() = ev.guarded && !ev.guardShort.empty()
					? ("guarded[" + ev.guardShort + "]")
					: "narrow_pass";
				chokepoints.push_back(std::move(cp));
			}
		}
	}

	out["topology"]["land_zones"].Vector() = std::move(landZones);
	out["topology"]["water_bodies"].Vector() = std::move(waterBodies);
	out["topology"]["chokepoints"].Vector() = std::move(chokepoints);
	return out;
}

JsonNode buildTurnBrief(McpControlServer & srv, const JsonNode & params)
{
	auto * pi = activePlayerInterface();
	if(!pi || !pi->cb)
		return makeRpcError("NOT_IN_GAME", "No active game session");

	const auto * cb = pi->cb.get();
	const auto cal = cb->getCalendar();
	const int day = cal.getCurrentDay();
	const std::string dateStr = "M" + std::to_string(cal.getMonth())
		+ " W" + std::to_string(cal.getWeek())
		+ " D" + std::to_string(cal.getDayOfWeek());
	const std::string phase = srv.currentPhase();
	const std::string sv = srv.currentStateVersion();
	const PlayerColor me = pi->playerID;
	const bool omni = isOmniscientAllowed(params);

	JsonNode brief;
	brief["game"].String() = "homm3";
	brief["phase"].String() = phase;
	brief["turn"].Integer() = day;
	brief["year"].String() = dateStr;
	brief["state_version"].String() = sv;
	brief["date"]["month"].Integer() = cal.getMonth();
	brief["date"]["week"].Integer() = cal.getWeek();
	brief["date"]["day"].Integer() = cal.getDayOfWeek();
	brief["date"]["total_day"].Integer() = day;

	const auto towns = cb->getTownsInfo();
	const auto heroes = cb->getHeroesInfo();
	const ResourceSet res = cb->getResourceAmount();
	const ResourceSet inc = computeDailyIncome(cb);

	std::string primaryFaction = towns.empty()
		? (heroes.empty() || !heroes[0]->getHeroClass() ? "Unknown" : heroes[0]->getHeroClass()->getNameTranslated())
		: (towns[0]->getFaction() ? towns[0]->getFaction()->getNameTranslated() : "Unknown");
	std::string leadHero = heroes.empty() ? playerColorName(me) : heroName(heroes[0]);

	brief["player"]["color"].String() = playerColorName(me);
	brief["player"]["faction"].String() = primaryFaction;
	brief["player"]["leader_name"].String() = leadHero;
	brief["player"]["civ_name"].String() = primaryFaction;
	brief["player"]["towns"].Integer() = static_cast<int64_t>(towns.size());
	brief["player"]["heroes"].Integer() = static_cast<int64_t>(heroes.size());

	brief["economy"]["gold"].Integer() = res[EGameResID::GOLD];
	brief["economy"]["gpt"].Integer() = inc[EGameResID::GOLD];
	brief["economy"]["resources"] = resourcesToJson(res);
	brief["economy"]["income"] = resourcesToJson(inc);

	std::unordered_set<std::string> glossarySet;
	glossarySet.insert(primaryFaction);

	JsonVector idleTowns;
	JsonVector townList;
	for(const auto * t : towns)
	{
		if(!t)
			continue;
		glossarySet.insert(townName(t));
		townList.push_back(serializeTownSummary(t, cb, true));
		if(t->built == 0)
		{
			JsonNode it;
			it["id"].Integer() = t->id.getNum();
			it["name"].String() = townName(t);
			idleTowns.push_back(std::move(it));
		}
	}
	brief["towns"].Vector() = std::move(townList);
	brief["idle_cities"].Vector() = idleTowns;

	int heroesWithMp = 0;
	JsonVector heroList;
	for(const auto * h : heroes)
	{
		if(!h)
			continue;
		glossarySet.insert(heroName(h));
		if(h->movementPointsRemaining() > 0 && !h->isGarrisoned())
			++heroesWithMp;
		heroList.push_back(serializeHeroSummary(h, true));
	}
	brief["heroes"].Vector() = std::move(heroList);
	brief["idle_units_total"].Integer() = heroesWithMp;

	// Optional bundled local_map around lead active hero (compacted in vcmi-mcp)
	if(params["include"].isVector())
	{
		for(const auto & incItem : params["include"].Vector())
		{
			if(incItem.isString() && incItem.String() == "local_map")
			{
				const CGHeroInstance * focusHero = nullptr;
				for(const auto * h : heroes)
				{
					if(h && !h->isGarrisoned())
					{
						focusHero = h;
						break;
					}
				}
				if(!focusHero && !heroes.empty())
					focusHero = heroes[0];
				const int3 cpos = focusHero
					? focusHero->visitablePos()
					: (towns.empty() ? int3(-1, -1, 0) : towns[0]->visitablePos());
				brief["local_map"] = buildMapRegion(srv, cb, me, cpos.x, cpos.y, cpos.z, 6, omni);
				break;
			}
		}
	}

	// Active dialog
	if(auto dlg = srv.getActiveDialog())
	{
		JsonNode d;
		d["question_id"].Integer() = dlg->questionId.getNum();
		d["kind"].String() = dlg->kind;
		d["title"].String() = dlg->kind + ": " + dlg->text.substr(0, 80);
		d["text"].String() = dlg->text;
		d["can_cancel"].Bool() = dlg->canCancel;
		d["choices"].Vector() = dlg->choices;
		brief["active_popup"] = std::move(d);
	}

	// Alerts
	JsonVector alerts;
	if(cal.getDayOfWeek() == cal.getDaysInWeek())
	{
		for(const auto * t : towns)
		{
			if(t && t->built == 0)
			{
				JsonNode a;
				a["kind"].String() = "day7_unbuilt_town";
				a["town"].String() = townName(t);
				alerts.push_back(std::move(a));
			}
		}
	}

	// Check visible enemy heroes near our towns
	for(const auto * obj : cb->getAllVisitableObjs())
	{
		const auto * eh = dynamic_cast<const CGHeroInstance *>(obj);
		if(!eh || eh->getOwner() == me)
			continue;
		if(cb->getPlayerRelations(me, eh->getOwner()) != PlayerRelations::ENEMIES)
			continue;
		if(!omni && !cb->isVisible(eh))
			continue;
		glossarySet.insert(heroName(eh));
		for(const auto * t : towns)
		{
			if(!t || t->visitablePos().z != eh->visitablePos().z)
				continue;
			const int dist = eh->visitablePos().dist2d(t->visitablePos());
			if(dist <= 18)
			{
				JsonNode a;
				a["kind"].String() = "enemy_hero_near_town";
				a["hero"].String() = heroName(eh);
				a["owner"].String() = playerColorName(eh->getOwner());
				a["near_town"].String() = townName(t);
				a["days"].Integer() = std::max(1, dist / 12);
				alerts.push_back(std::move(a));
			}
		}
	}

	// Active Battle Mode vs Adventure Mode HUD Chips & Headline
	JsonVector hudChips;
	const auto bid = srv.getActiveBattleId();
	if((phase == "battle" || phase == "battle_tactics") && bid != BattleID::NONE)
	{
		if(auto bcb = pi->cb->getBattle(bid))
		{
			JsonNode bState = buildBattleStateJson(srv, bcb.get(), false);
			brief["battle"] = bState;

			const int rnd = bcb->battleGetRound();
			const std::string sideStr = (bcb->battleGetMySide() == BattleSide::ATTACKER) ? "Attacker" : "Defender";
			brief["year"].String() = dateStr + " · Battle R" + std::to_string(std::max(0, rnd));

			hudChips.push_back(makeHudChip("BATTLE", "R" + std::to_string(std::max(0, rnd)) + " (" + sideStr + ")", "critical"));
			if(const auto * active = bcb->battleActiveUnit())
			{
				std::string cname = active->creatureId().toCreature()
					? active->creatureId().toCreature()->getNamePluralTranslated()
					: "Stack";
				glossarySet.insert(cname);
				hudChips.push_back(makeHudChip("ACTIVE", cname + " x" + std::to_string(active->getCount()), "emerald"));
			}
			if(const auto * mh = bcb->battleGetMyHero())
			{
				hudChips.push_back(makeHudChip("MANA", std::to_string(mh->mana) + "/" + std::to_string(mh->manaLimit()), "blue"));
				const bool canCast = (bcb->battleCanCastSpell(mh, spells::Mode::HERO) == ESpellCastProblem::OK);
				hudChips.push_back(makeHudChip("CAST", canCast ? "Ready" : "Used", canCast ? "brass" : "neutral"));
			}

			JsonNode ba;
			ba["kind"].String() = "battle_started";
			alerts.push_back(std::move(ba));

			std::ostringstream hl;
			hl << "BATTLE R" << std::max(0, rnd) << " (" << sideStr << ") | " << dateStr;
			if(const auto * active = bcb->battleActiveUnit(); active && active->creatureId().toCreature())
				hl << " | Active: " << active->creatureId().toCreature()->getNamePluralTranslated()
				   << " x" << active->getCount() << " @ hex " << active->getPosition().toInt();
			brief["headline"].String() = hl.str();
		}
	}

	if(hudChips.empty())
	{
		hudChips.push_back(makeHudChip("GOLD", compactGold(res[EGameResID::GOLD]) + " (+" + compactGold(inc[EGameResID::GOLD]) + ")", "brass"));
		std::ostringstream rstr;
		rstr << "W" << res[EGameResID::WOOD] << " O" << res[EGameResID::ORE]
		     << " M" << res[EGameResID::MERCURY] << " S" << res[EGameResID::SULFUR]
		     << " C" << res[EGameResID::CRYSTAL] << " G" << res[EGameResID::GEMS];
		hudChips.push_back(makeHudChip("RES", rstr.str(), "neutral"));
		hudChips.push_back(makeHudChip(
			"TOWNS",
			idleTowns.empty()
				? std::to_string(towns.size())
				: std::to_string(towns.size()) + " (" + std::to_string(idleTowns.size()) + " unbuilt)",
			idleTowns.empty() ? "neutral" : "brass"));
		hudChips.push_back(makeHudChip(
			"HEROES",
			std::to_string(heroes.size()) + " (" + std::to_string(heroesWithMp) + " w/ MP)",
			heroesWithMp > 0 ? "emerald" : "neutral"));

		std::ostringstream hl;
		hl << dateStr << " (Day " << day << ") | " << playerColorName(me) << " (" << primaryFaction << ") | "
		   << res[EGameResID::GOLD] << "G (+" << inc[EGameResID::GOLD] << "/d) | " << rstr.str()
		   << " | " << towns.size() << " towns (" << idleTowns.size() << " unbuilt) | "
		   << heroes.size() << " heroes (" << heroesWithMp << " w/ MP)";
		brief["headline"].String() = hl.str();
	}

	brief["hud_chips"].Vector() = std::move(hudChips);
	brief["alerts"].Vector() = std::move(alerts);

	JsonVector glos;
	for(const auto & term : glossarySet)
		glos.emplace_back(term);
	brief["glossary_terms"].Vector() = std::move(glos);
	return brief;
}

} // namespace

JsonNode McpControlServer::handleReadRpc(const std::string & method, const JsonNode & params)
{
	auto * pi = activePlayerInterface();
	const bool omni = isOmniscientAllowed(params);

	if(method == "game.turn_brief")
		return buildTurnBrief(*this, params);

	if(!pi || !pi->cb)
		return makeRpcError("NOT_IN_GAME", "No active game session");
	const auto * cb = pi->cb.get();
	const PlayerColor me = pi->playerID;

	if(method == "game.dialog")
	{
		JsonNode out;
		if(auto dlg = getActiveDialog())
		{
			out["active"].Bool() = true;
			out["question_id"].Integer() = dlg->questionId.getNum();
			out["kind"].String() = dlg->kind;
			out["text"].String() = dlg->text;
			out["can_cancel"].Bool() = dlg->canCancel;
			out["choices"].Vector() = dlg->choices;
		}
		else
		{
			out["active"].Bool() = false;
		}
		out["state_version"].String() = currentStateVersion();
		return out;
	}

	if(method == "game.empire")
	{
		const std::string scope = params["scope"].isString() ? params["scope"].String() : "summary";
		const bool full = params["detail"].isString() && params["detail"].String() == "full";
		JsonNode out;
		out["state_version"].String() = currentStateVersion();

		if(scope == "resources" || scope == "summary")
		{
			out["resources"] = resourcesToJson(cb->getResourceAmount());
			out["income"] = resourcesToJson(computeDailyIncome(cb));
		}
		if(scope == "towns" || scope == "summary")
		{
			JsonVector arr;
			for(const auto * t : cb->getTownsInfo())
			{
				if(!t) continue;
				arr.push_back(full ? serializeTownFull(t, cb) : serializeTownSummary(t, cb));
			}
			out["towns"].Vector() = std::move(arr);
		}
		if(scope == "heroes" || scope == "summary")
		{
			const std::string filter = params["filter"].isString() ? params["filter"].String() : "";
			JsonVector arr;
			for(const auto * h : cb->getHeroesInfo())
			{
				if(!h) continue;
				if((filter == "idle" || filter == "has_mp") && (h->movementPointsRemaining() <= 0 || h->isGarrisoned()))
					continue;
				if(filter == "garrisoned" && !h->isGarrisoned())
					continue;
				arr.push_back(full ? serializeHeroFull(h) : serializeHeroSummary(h));
			}
			out["heroes"].Vector() = std::move(arr);
		}
		if(scope == "mines")
		{
			JsonVector arr;
			for(const auto * obj : cb->getMyObjects())
			{
				if(const auto * m = dynamic_cast<const CGMine *>(obj))
				{
					JsonNode mn;
					mn["id"].Integer() = m->id.getNum();
					mn["resource"].String() = resourceKey(m->producedResource);
					mn["daily"].Integer() = static_cast<int64_t>(m->producedQuantity);
					mn["x"].Integer() = m->visitablePos().x;
					mn["y"].Integer() = m->visitablePos().y;
					mn["z"].Integer() = m->visitablePos().z;
					arr.push_back(std::move(mn));
				}
			}
			out["mines"].Vector() = std::move(arr);
		}
		if(scope == "quests")
		{
			JsonVector arr;
			for(const auto & q : cb->getMyQuests())
			{
				JsonNode qn;
				if(const auto * qobj = q.getObject(pi->cb.get()))
				{
					qn["object_id"].Integer() = qobj->id.getNum();
					qn["name"].String() = qobj->getObjectName().toString(&GAME->translator());
					qn["x"].Integer() = qobj->visitablePos().x;
					qn["y"].Integer() = qobj->visitablePos().y;
					qn["z"].Integer() = qobj->visitablePos().z;
				}
				arr.push_back(std::move(qn));
			}
			out["quests"].Vector() = std::move(arr);
		}
		if(scope == "thieves_guild")
		{
			SThievesGuildInfo thi;
			const auto towns = cb->getTownsInfo();
			if(!towns.empty())
				pi->cb->getThievesGuildInfo(thi, towns[0]);
			out["num_towns_ranks"].Integer() = static_cast<int64_t>(thi.numOfTowns.size());
			out["num_heroes_ranks"].Integer() = static_cast<int64_t>(thi.numOfHeroes.size());
		}
		return out;
	}

	if(method == "game.town")
	{
		const int tid = params["town_id"].isNumber() ? static_cast<int>(params["town_id"].Integer()) : -1;
		const auto * t = cb->getTown(ObjectInstanceID(tid));
		if(!t)
			return makeRpcError("NOT_FOUND", "Town not found");
		if(t->getOwner() != me && !omni)
		{
			if(!cb->isVisible(t))
				return makeRpcError("FOG_OF_WAR", "Town is not visible");
			InfoAboutTown info;
			cb->getTownInfo(t, info);
			JsonNode j;
			j["id"].Integer() = t->id.getNum();
			j["owner"].String() = playerColorName(info.owner);
			j["name"].String() = info.name.toString(&GAME->translator());
			j["fort_level"].Integer() = info.fortLevel;
			j["garrison"] = serializeArmyDescriptor(info.army);
			return j;
		}
		return serializeTownFull(t, cb);
	}

	if(method == "game.hero")
	{
		const int hid = params["hero_id"].isNumber() ? static_cast<int>(params["hero_id"].Integer()) : -1;
		const auto * h = cb->getHero(ObjectInstanceID(hid));
		if(!h)
			return makeRpcError("NOT_FOUND", "Hero not found");
		if(h->getOwner() != me && !omni)
		{
			if(!cb->isVisible(h))
				return makeRpcError("FOG_OF_WAR", "Hero is not visible");
			InfoAboutHero info;
			cb->getHeroInfo(h, info);
			JsonNode j;
			j["id"].Integer() = h->id.getNum();
			j["owner"].String() = playerColorName(info.owner);
			j["name"].String() = info.name.toString(&GAME->translator());
			j["army"] = serializeArmyDescriptor(info.army);
			if(info.details)
			{
				j["mana"].Integer() = info.details->mana;
				j["max_mana"].Integer() = info.details->manaLimit;
			}
			return j;
		}
		return serializeHeroFull(h);
	}

	if(method == "game.tile")
	{
		const int x = params["x"].isNumber() ? static_cast<int>(params["x"].Integer()) : -1;
		const int y = params["y"].isNumber() ? static_cast<int>(params["y"].Integer()) : -1;
		const int z = params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0;
		const int3 mapSize = cb->getMapSize();
		if(x < 0 || y < 0 || z < 0 || x >= mapSize.x || y >= mapSize.y || z >= mapSize.z)
			return makeRpcError("OUT_OF_BOUNDS", "Tile coordinates out of map bounds");
		const CGHeroInstance * heroCtx = nullptr;
		if(params["hero_id"].isNumber())
		{
			const auto * h = cb->getHero(ObjectInstanceID(static_cast<int>(params["hero_id"].Integer())));
			if(h && h->getOwner() == me)
				heroCtx = h;
		}
		return serializeTileDetailed(*this, cb, me, heroCtx, int3(x, y, z), omni);
	}

	if(method == "game.map")
	{
		const std::string mode = params["mode"].isString() ? params["mode"].String() : "region";
		const int3 mapSize = cb->getMapSize();
		JsonNode out;
		out["mode"].String() = mode;
		out["map_size"]["x"].Integer() = mapSize.x;
		out["map_size"]["y"].Integer() = mapSize.y;
		out["map_size"]["z"].Integer() = mapSize.z;

		if(mode == "region")
		{
			const int cx = params["x"].isNumber() ? static_cast<int>(params["x"].Integer()) : -1;
			const int cy = params["y"].isNumber() ? static_cast<int>(params["y"].Integer()) : -1;
			const int cz = params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0;
			const int radius = params["radius"].isNumber() ? static_cast<int>(params["radius"].Integer()) : 6;
			return buildMapRegion(*this, cb, me, cx, cy, cz, radius, omni);
		}

		if(mode == "reachable")
		{
			const int hid = params["hero_id"].isNumber() ? static_cast<int>(params["hero_id"].Integer()) : -1;
			const int maxDays = params["max_days"].isNumber() ? static_cast<int>(params["max_days"].Integer()) : 2;
			const auto * hero = cb->getHero(ObjectInstanceID(hid));
			if(!hero || hero->getOwner() != me)
				return makeRpcError("INVALID_HERO", "Hero not owned or not found");

			const auto paths = pi->getPathsInfo(hero);
			JsonVector items;
			for(const auto * obj : cb->getAllVisitableObjs())
			{
				if(!obj || obj == hero)
					continue;
				if(!omni && !cb->isVisible(obj))
					continue;
				const int3 pos = obj->visitablePos();
				const auto * node = paths->getPathInfo(pos);
				if(!node || !node->reachable() || node->turns > maxDays)
					continue;
				JsonNode it;
				it["id"].Integer() = obj->id.getNum();
				it["kind"].String() = classifyObjectKind(obj);
				it["name"].String() = obj->getObjectName().toString(&GAME->translator());
				it["x"].Integer() = pos.x;
				it["y"].Integer() = pos.y;
				it["z"].Integer() = pos.z;
				it["owner"].String() = playerColorName(obj->getOwner());
				it["days"].Integer() = node->turns;
				it["cost"].Float() = node->cost;
				it["mp_after"].Integer() = node->moveRemains;
				const int3 gpos = cb->guardingCreaturePosition(pos);
				if(gpos.isValid())
				{
					if(const auto * gcr = dynamic_cast<const CGCreature *>(cb->getTopObj(gpos)))
						it["guard"] = serializeCreatureGuard(gcr, omni);
				}
				else if(const auto * cr = dynamic_cast<const CGCreature *>(obj))
				{
					it["guard"] = serializeCreatureGuard(cr, omni);
				}
				items.push_back(std::move(it));
			}
			std::sort(items.begin(), items.end(), [](const JsonNode & a, const JsonNode & b) {
				return a["cost"].Float() < b["cost"].Float();
			});
			if(items.size() > 80)
				items.resize(80);
			out["hero_id"].Integer() = hid;
			out["reachable"].Vector() = std::move(items);
			return out;
		}

		if(mode == "threats")
		{
			JsonVector threats;
			for(const auto * obj : cb->getAllVisitableObjs())
			{
				const auto * eh = dynamic_cast<const CGHeroInstance *>(obj);
				if(!eh || eh->getOwner() == me)
					continue;
				if(cb->getPlayerRelations(me, eh->getOwner()) != PlayerRelations::ENEMIES)
					continue;
				if(!omni && !cb->isVisible(eh))
					continue;
				InfoAboutHero info;
				cb->getHeroInfo(eh, info);
				JsonNode t;
				t["id"].Integer() = eh->id.getNum();
				t["name"].String() = info.name.toString(&GAME->translator());
				t["owner"].String() = playerColorName(eh->getOwner());
				t["x"].Integer() = eh->visitablePos().x;
				t["y"].Integer() = eh->visitablePos().y;
				t["z"].Integer() = eh->visitablePos().z;
				t["army"] = serializeArmyDescriptor(info.army);
				threats.push_back(std::move(t));
			}
			out["threats"].Vector() = std::move(threats);
			return out;
		}

		// mode == "objects" | "mines" | "dwellings"
		const std::string kindFilter = params["kind"].isString() ? params["kind"].String() : (mode == "mines" ? "mine" : (mode == "dwellings" ? "dwelling" : ""));
		const int zFilter = params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : -1;
		JsonVector objs;
		for(const auto * obj : cb->getAllVisitableObjs())
		{
			if(!obj || (!omni && !cb->isVisible(obj)))
				continue;
			if(zFilter >= 0 && obj->visitablePos().z != zFilter)
				continue;
			const std::string kind = classifyObjectKind(obj);
			if(!kindFilter.empty() && kind != kindFilter)
				continue;
			JsonNode on;
			on["id"].Integer() = obj->id.getNum();
			on["kind"].String() = kind;
			on["name"].String() = obj->getObjectName().toString(&GAME->translator());
			on["x"].Integer() = obj->visitablePos().x;
			on["y"].Integer() = obj->visitablePos().y;
			on["z"].Integer() = obj->visitablePos().z;
			on["owner"].String() = playerColorName(obj->getOwner());
			if(const auto * m = dynamic_cast<const CGMine *>(obj))
				on["resource"].String() = resourceKey(m->producedResource);
			if(const auto * cr = dynamic_cast<const CGCreature *>(obj))
				on["guard"] = serializeCreatureGuard(cr, omni);
			objs.push_back(std::move(on));
			if(objs.size() >= 150)
				break;
		}
		out["objects"].Vector() = std::move(objs);
		return out;
	}

	if(method == "game.battle")
	{
		const auto bid = getActiveBattleId();
		if(bid == BattleID::NONE)
			return makeRpcError("NO_BATTLE", "No active battle");
		auto bcb = pi->cb->getBattle(bid);
		if(!bcb)
			return makeRpcError("NO_BATTLE", "Battle callback unavailable");

		const std::string mode = params["mode"].isString() ? params["mode"].String() : "state";
		if(mode == "ascii")
		{
			JsonNode out;
			out["ascii"].String() = renderBattleAscii(bcb.get());
			return out;
		}
		if(mode == "reachable")
		{
			const battle::Unit * u = params["stack_id"].isNumber()
				? bcb->battleGetUnitByID(static_cast<uint32_t>(params["stack_id"].Integer()))
				: bcb->battleActiveUnit();
			if(!u)
				return makeRpcError("NOT_FOUND", "Battle stack not found");
			const auto avail = bcb->battleGetAvailableHexes(u, false);
			JsonVector hexes;
			for(const auto & hx : avail)
				hexes.emplace_back(static_cast<int64_t>(hx.toInt()));
			JsonNode out;
			out["stack_id"].Integer() = static_cast<int64_t>(u->unitId());
			out["hexes"].Vector() = std::move(hexes);
			return out;
		}
		return buildBattleStateJson(*this, bcb.get(), params["include_ascii"].isBool() && params["include_ascii"].Bool());
	}

	if(method == "game.simulate")
	{
		const std::string kind = params["kind"].isString() ? params["kind"].String() : "";

		if(kind == "path")
		{
			const int hid = params["hero_id"].isNumber() ? static_cast<int>(params["hero_id"].Integer()) : -1;
			const int x = params["x"].isNumber() ? static_cast<int>(params["x"].Integer()) : -1;
			const int y = params["y"].isNumber() ? static_cast<int>(params["y"].Integer()) : -1;
			const int z = params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0;
			const auto * hero = cb->getHero(ObjectInstanceID(hid));
			if(!hero || hero->getOwner() != me)
				return makeRpcError("INVALID_HERO", "Hero not found or not owned");

			const auto paths = pi->getPathsInfo(hero);
			CGPath path;
			const bool ok = paths->getPath(path, int3(x, y, z));
			JsonNode out;
			out["reachable"].Bool() = ok;
			if(ok && !path.nodes.empty())
			{
				const auto & dst = path.lastNode();
				out["days_required"].Integer() = dst.turns + 1;
				out["turns_wait"].Integer() = dst.turns;
				out["cost"].Float() = dst.cost;
				out["mp_remaining_at_end"].Integer() = dst.moveRemains;

				int3 stopToday = hero->visitablePos();
				bool triggersCombatToday = false;
				JsonVector waypoints;
				// CGPath::nodes is stored in reverse order (destination at index 0)
				for(auto it = path.nodes.rbegin(); it != path.nodes.rend(); ++it)
				{
					JsonNode wp;
					wp["x"].Integer() = it->coord.x;
					wp["y"].Integer() = it->coord.y;
					wp["z"].Integer() = it->coord.z;
					wp["turns"].Integer() = it->turns;
					wp["mp_left"].Integer() = it->moveRemains;
					waypoints.push_back(std::move(wp));
					if(it->turns == 0)
					{
						stopToday = it->coord;
						if(it->action == EPathNodeAction::BATTLE || it->action == EPathNodeAction::TELEPORT_BATTLE)
							triggersCombatToday = true;
					}
				}
				out["stops_at"]["x"].Integer() = stopToday.x;
				out["stops_at"]["y"].Integer() = stopToday.y;
				out["stops_at"]["z"].Integer() = stopToday.z;
				out["triggers_combat"].Bool() = triggersCombatToday;
				out["waypoints"].Vector() = std::move(waypoints);
			}
			return out;
		}

		if(kind == "battle_damage")
		{
			const auto bid = getActiveBattleId();
			auto bcb = (bid != BattleID::NONE) ? pi->cb->getBattle(bid) : nullptr;
			if(!bcb)
				return makeRpcError("NO_BATTLE", "No active battle");

			const auto * atk = bcb->battleGetUnitByID(static_cast<uint32_t>(params["attacker_id"].Integer()));
			const auto * def = bcb->battleGetUnitByID(static_cast<uint32_t>(params["defender_id"].Integer()));
			if(!atk || !def)
				return makeRpcError("NOT_FOUND", "Attacker or defender stack not found");

			const bool ranged = params["ranged"].isBool() ? params["ranged"].Bool() : bcb->battleCanShoot(atk, def->getPosition());
			BattleAttackInfo bai(atk, def, 0, ranged);
			if(params["from_hex"].isNumber())
				bai.attackerPos = BattleHex(static_cast<int16_t>(params["from_hex"].Integer()));

			DamageEstimation retal{};
			const DamageEstimation est = bcb->battleEstimateDamage(bai, &retal);
			JsonNode out;
			out["ranged"].Bool() = ranged;
			out["damage_min"].Integer() = est.damage.min;
			out["damage_max"].Integer() = est.damage.max;
			out["kills_min"].Integer() = est.kills.min;
			out["kills_max"].Integer() = est.kills.max;
			out["retaliation_damage_min"].Integer() = retal.damage.min;
			out["retaliation_damage_max"].Integer() = retal.damage.max;
			out["retaliation_kills_min"].Integer() = retal.kills.min;
			out["retaliation_kills_max"].Integer() = retal.kills.max;
			if(ranged)
			{
				out["distance_penalty"].Bool() = bcb->battleHasDistancePenalty(atk, bai.attackerPos, def->getPosition());
				out["wall_penalty"].Bool() = bcb->battleHasWallPenalty(atk, bai.attackerPos, def->getPosition());
			}
			return out;
		}

		if(kind == "battle_spell")
		{
			const auto bid = getActiveBattleId();
			auto bcb = (bid != BattleID::NONE) ? pi->cb->getBattle(bid) : nullptr;
			if(!bcb)
				return makeRpcError("NO_BATTLE", "No active battle");
			const auto * myHero = bcb->battleGetMyHero();
			if(!myHero)
				return makeRpcError("NO_HERO", "No hero on your side");

			const CSpell * spell = nullptr;
			if(params["spell"].isNumber())
				spell = SpellID(static_cast<int>(params["spell"].Integer())).toSpell();
			else if(params["spell"].isString())
			{
				const std::string q = toLower(params["spell"].String());
				for(size_t i = 0; i < LIBRARY->spellh->size(); ++i)
				{
					const auto * obj = LIBRARY->spellh->getByIndex(static_cast<int32_t>(i));
					if(obj && (toLower(obj->getJsonKey()) == q || toLower(obj->getNameTranslated()) == q))
					{
						spell = obj->getId().toSpell();
						break;
					}
				}
			}
			if(!spell)
				return makeRpcError("NOT_FOUND", "Spell not found");

			battle::Target target;
			if(params["target_hex"].isNumber())
			{
				const BattleHex hx(static_cast<int16_t>(params["target_hex"].Integer()));
				if(const auto * u = bcb->battleGetUnitByPos(hx, true))
					target.emplace_back(u);
				else
					target.emplace_back(hx);
			}
			else if(params["target_stack_id"].isNumber())
			{
				if(const auto * u = bcb->battleGetUnitByID(static_cast<uint32_t>(params["target_stack_id"].Integer())))
					target.emplace_back(u);
			}

			JsonNode out;
			out["spell"].String() = spell->getNameTranslated();
			out["mana_cost"].Integer() = bcb->battleGetSpellCost(spell, myHero);
			out["can_cast"].Bool() = (bcb->battleCanCastSpell(myHero, spells::Mode::HERO) == ESpellCastProblem::OK);
			if(auto val = bcb->getSpellEffectValue(spell, myHero, spells::Mode::HERO, target))
			{
				out["hp_delta"].Integer() = val->hpDelta;
				out["units_delta"].Integer() = val->unitsDelta;
			}
			return out;
		}

		if(kind == "pedia")
		{
			const std::string q = toLower(params["query"].isString() ? params["query"].String() : "");
			const std::string cat = toLower(params["category"].isString() ? params["category"].String() : "");
			JsonVector results;

			auto matches = [&](const std::string & name, const std::string & key) {
				if(q.empty()) return true;
				return toLower(name).find(q) != std::string::npos || toLower(key).find(q) != std::string::npos;
			};

			if(cat.empty() || cat == "creatures")
			{
				for(size_t i = 0; i < LIBRARY->creh->size() && results.size() < 30; ++i)
				{
					const auto * cr = LIBRARY->creh->getByIndex(static_cast<int32_t>(i));
					if(!cr || !matches(cr->getNameSingularTranslated(), cr->getJsonKey()))
						continue;
					JsonNode c;
					c["category"].String() = "creature";
					c["id"].Integer() = cr->getId().getNum();
					c["key"].String() = cr->getJsonKey();
					c["name"].String() = cr->getNameSingularTranslated();
					c["level"].Integer() = cr->getLevel();
					c["ai_value"].Integer() = cr->getAIValue();
					c["fight_value"].Integer() = cr->getFightValue();
					c["cost"] = resourcesToJson(cr->getFullRecruitCost());
					results.push_back(std::move(c));
				}
			}
			if((cat.empty() || cat == "spells") && results.size() < 30)
			{
				for(size_t i = 0; i < LIBRARY->spellh->size() && results.size() < 30; ++i)
				{
					const auto * sp = LIBRARY->spellh->getByIndex(static_cast<int32_t>(i));
					if(!sp || !matches(sp->getNameTranslated(), sp->getJsonKey()))
						continue;
					JsonNode s;
					s["category"].String() = "spell";
					s["id"].Integer() = sp->getId().getNum();
					s["key"].String() = sp->getJsonKey();
					s["name"].String() = sp->getNameTranslated();
					s["level"].Integer() = sp->getLevel();
					s["combat"].Bool() = sp->isCombat();
					s["adventure"].Bool() = sp->isAdventure();
					results.push_back(std::move(s));
				}
			}
			if((cat.empty() || cat == "artifacts") && results.size() < 30)
			{
				for(size_t i = 0; i < LIBRARY->arth->size() && results.size() < 30; ++i)
				{
					const auto * art = LIBRARY->arth->getByIndex(static_cast<int32_t>(i));
					if(!art || !matches(art->getNameTranslated(), art->getJsonKey()))
						continue;
					JsonNode a;
					a["category"].String() = "artifact";
					a["id"].Integer() = art->getId().getNum();
					a["key"].String() = art->getJsonKey();
					a["name"].String() = art->getNameTranslated();
					a["price"].Integer() = art->getPrice();
					results.push_back(std::move(a));
				}
			}
			if((cat.empty() || cat == "skills") && results.size() < 30)
			{
				for(size_t i = 0; i < LIBRARY->skillh->size() && results.size() < 30; ++i)
				{
					const auto * sk = LIBRARY->skillh->getByIndex(static_cast<int32_t>(i));
					if(!sk || !matches(sk->getNameTranslated(), sk->getJsonKey()))
						continue;
					JsonNode k;
					k["category"].String() = "skill";
					k["id"].Integer() = sk->getId().getNum();
					k["key"].String() = sk->getJsonKey();
					k["name"].String() = sk->getNameTranslated();
					results.push_back(std::move(k));
				}
			}
			JsonNode out;
			out["results"].Vector() = std::move(results);
			return out;
		}

		return makeRpcError("UNKNOWN_SIMULATION", "Unsupported game.simulate kind: " + kind);
	}

	if(method == "game.annotate")
	{
		auto & ov = McpOverlayState::instance();
		const std::string action = params["action"].isString() ? params["action"].String() : "add_pin";
		const std::string group = params["group"].isString() ? params["group"].String() : "";
		bool mapChanged = false;
		bool battleChanged = false;

		if(params["clear_previous"].isBool() && params["clear_previous"].Bool())
		{
			mapChanged = ov.clearMap() || mapChanged;
			battleChanged = ov.clearBattle() || battleChanged;
		}
		if(params["replace_group"].isBool() && params["replace_group"].Bool() && !group.empty())
		{
			mapChanged = ov.clearMapGroup(group) || mapChanged;
			battleChanged = ov.clearBattleGroup(group) || battleChanged;
		}

		const ColorRGBA color = parseOverlayColor(params["color"].isString() ? params["color"].String() : "gold");
		const std::string label = params["label"].isString() ? params["label"].String() : "";
		const int currentDay = cb ? cb->getCalendar().getCurrentDay() : 0;

		auto parseMapTtl = [&](OverlayTtl & outTtl, int & outExpiresDay) {
			outTtl = OverlayTtl::TURN;
			outExpiresDay = 0;
			const bool hasDays = params["days"].isNumber();
			const int days = hasDays ? static_cast<int>(params["days"].Integer()) : 0;
			std::string ttlStr = params["ttl"].isString() ? params["ttl"].String() : "";
			std::transform(ttlStr.begin(), ttlStr.end(), ttlStr.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

			if(ttlStr.empty())
			{
				if(hasDays && days > 0)
				{
					outTtl = OverlayTtl::DAYS;
					outExpiresDay = currentDay + days;
				}
				return;
			}
			if(ttlStr == "turn")
			{
				outTtl = OverlayTtl::TURN;
			}
			else if(ttlStr == "week")
			{
				outTtl = OverlayTtl::DAYS;
				const int dayInWeek = (currentDay > 0) ? ((currentDay - 1) % 7) : 0;
				outExpiresDay = currentDay + (7 - dayInWeek);
			}
			else if(ttlStr == "days")
			{
				outTtl = OverlayTtl::DAYS;
				outExpiresDay = currentDay + std::max(1, days > 0 ? days : 1);
			}
			else if(ttlStr == "until_visited")
			{
				outTtl = OverlayTtl::UNTIL_VISITED;
				if(hasDays)
					outExpiresDay = (days > 0) ? (currentDay + days) : 0;
				else
					outExpiresDay = currentDay + 7; // bounded default so forgotten hints do not accumulate
			}
			else if(ttlStr == "manual" || ttlStr == "sticky")
			{
				outTtl = OverlayTtl::MANUAL;
			}
		};

		auto parseBattleTtl = [&]() {
			std::string ttlStr = params["ttl"].isString() ? params["ttl"].String() : "";
			std::transform(ttlStr.begin(), ttlStr.end(), ttlStr.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if(ttlStr == "round")
				return BattleOverlayTtl::ROUND;
			if(ttlStr == "battle" || ttlStr == "manual" || ttlStr == "sticky")
				return BattleOverlayTtl::BATTLE;
			return BattleOverlayTtl::STACK_TURN;
		};

		const bool clearOnVisit = params["clear_on_visit"].isBool() ? params["clear_on_visit"].Bool() : true;

		if(action == "clear")
		{
			const std::string scope = params["scope"].isString() ? params["scope"].String() : "all";
			if(!group.empty())
			{
				if(scope != "battle")
					mapChanged = ov.clearMapGroup(group) || mapChanged;
				if(scope != "map")
					battleChanged = ov.clearBattleGroup(group) || battleChanged;
			}
			else if(scope == "map")
			{
				mapChanged = ov.clearMap() || mapChanged;
			}
			else if(scope == "battle")
			{
				battleChanged = ov.clearBattle() || battleChanged;
			}
			else
			{
				mapChanged = ov.clearMap() || mapChanged;
				battleChanged = ov.clearBattle() || battleChanged;
			}
		}
		else if(action == "highlight_hex")
		{
			if(params["hex"].isNumber())
			{
				BattleHexPin pin;
				pin.hex = BattleHex(static_cast<int16_t>(params["hex"].Integer()));
				pin.label = label;
				pin.color = color;
				pin.group = group;
				pin.ttl = parseBattleTtl();
				ov.addBattleHexPin(std::move(pin));
				battleChanged = true;
			}
		}
		else if(action == "add_line")
		{
			const int3 from(
				static_cast<int>(params["x"].Integer()),
				static_cast<int>(params["y"].Integer()),
				params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0);
			const int3 to(
				static_cast<int>(params["to_x"].Integer()),
				static_cast<int>(params["to_y"].Integer()),
				params["to_z"].isNumber() ? static_cast<int>(params["to_z"].Integer()) : from.z);
			MapLine line;
			line.start = from;
			line.end = to;
			line.color = color;
			line.group = group;
			parseMapTtl(line.ttl, line.expiresDay);
			line.clearOnVisit = clearOnVisit;
			ov.addMapLine(std::move(line));
			mapChanged = true;
		}
		else
		{
			const int3 pos(
				static_cast<int>(params["x"].Integer()),
				static_cast<int>(params["y"].Integer()),
				params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0);
			MapPin pin;
			pin.pos = pos;
			pin.label = label;
			pin.color = color;
			pin.group = group;
			parseMapTtl(pin.ttl, pin.expiresDay);
			pin.clearOnVisit = clearOnVisit;
			ov.addMapPin(std::move(pin));
			mapChanged = true;
			if(params["focus"].isBool() && params["focus"].Bool() && adventureInt)
				adventureInt->centerOnTile(pos);
		}

		if(mapChanged && adventureInt)
			adventureInt->redraw();
		if(battleChanged)
			ENGINE->windows().totalRedraw();

		if(params["toast"].isString() && !params["toast"].String().empty() && adventureInt)
			adventureInt->showInfoBoxMessage({}, params["toast"].String(), 3000);

		JsonNode out;
		out["ok"].Bool() = true;
		return out;
	}

	if(method == "game.focus")
	{
		if(adventureInt)
		{
			if(params["entity_kind"].isString() && params["entity_id"].isNumber())
			{
				const std::string ek = params["entity_kind"].String();
				const ObjectInstanceID oid(static_cast<int>(params["entity_id"].Integer()));
				if(const auto * obj = cb->tryGetObj(oid))
					adventureInt->centerOnObject(obj);
			}
			else if(params["x"].isNumber() && params["y"].isNumber())
			{
				const int3 pos(
					static_cast<int>(params["x"].Integer()),
					static_cast<int>(params["y"].Integer()),
					params["z"].isNumber() ? static_cast<int>(params["z"].Integer()) : 0);
				adventureInt->centerOnTile(pos);
			}
		}
		JsonNode out;
		out["ok"].Bool() = true;
		return out;
	}

	return makeRpcError("UNKNOWN_METHOD", "Unknown MCP read RPC method: " + method);
}

} // namespace mcp
