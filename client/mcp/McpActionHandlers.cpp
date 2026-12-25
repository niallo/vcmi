/*
 * McpActionHandlers.cpp, part of VCMI engine
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 */
#include "StdInc.h"
#include "McpControlServer.h"

#include "../CPlayerInterface.h"
#include "../CServerHandler.h"
#include "../GameEngine.h"
#include "../GameInstance.h"
#include "../battle/BattleInterface.h"
#include "../gui/WindowHandler.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/CCreatureHandler.h"
#include "../../lib/GameConstants.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/battle/BattleAction.h"
#include "../../lib/battle/CBattleInfoCallback.h"
#include "../../lib/battle/CPlayerBattleCallback.h"
#include "../../lib/battle/Unit.h"
#include "../../lib/callback/CCallback.h"
#include "../../lib/entities/artifact/ArtifactUtils.h"
#include "../../lib/entities/artifact/CArtHandler.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CFaction.h"
#include "../../lib/entities/faction/CTown.h"
#include "../../lib/entities/faction/CTownHandler.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/mapObjects/CGCreature.h"
#include "../../lib/mapObjects/CGDwelling.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapObjects/CGTownInstance.h"
#include "../../lib/mapping/CMapInfo.h"
#include "../../lib/mapping/ScenarioList.h"
#include "../../lib/modding/CModHandler.h"
#include "../../lib/pathfinder/CGPathNode.h"
#include "../../lib/rmg/CMapGenOptions.h"
#include "../../lib/rmg/CRmgTemplate.h"
#include "../../lib/rmg/CRmgTemplateStorage.h"
#include "../../lib/spells/CSpellHandler.h"

#include <boost/filesystem.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <future>
#include <sstream>
#include <thread>

namespace mcp
{

namespace
{

std::string toLowerStr(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

BuildingID resolveBuildingId(const CGTownInstance * town, const JsonNode & node)
{
	if(!town || !town->getTown())
		return BuildingID::NONE;
	if(node.isNumber())
		return BuildingID(static_cast<int>(node.Integer()));
	if(node.isString())
	{
		const std::string q = toLowerStr(node.String());
		for(const auto & [bid, bldg] : town->getTown()->buildings)
		{
			if(!bldg) continue;
			if(toLowerStr(bldg->getJsonKey()) == q || toLowerStr(bldg->getNameTranslated()) == q)
				return bid;
		}
	}
	return BuildingID::NONE;
}

CreatureID resolveCreatureId(const JsonNode & node)
{
	if(node.isNumber())
		return CreatureID(static_cast<int>(node.Integer()));
	if(node.isString())
	{
		const std::string q = toLowerStr(node.String());
		for(size_t i = 0; i < LIBRARY->creh->size(); ++i)
		{
			const auto * cr = LIBRARY->creh->getByIndex(static_cast<int32_t>(i));
			if(cr && (toLowerStr(cr->getJsonKey()) == q
				|| toLowerStr(cr->getNameSingularTranslated()) == q
				|| toLowerStr(cr->getNamePluralTranslated()) == q))
				return cr->getId();
		}
	}
	return CreatureID::NONE;
}

SpellID resolveSpellId(const JsonNode & node)
{
	if(node.isNumber())
		return SpellID(static_cast<int>(node.Integer()));
	if(node.isString())
	{
		const std::string q = toLowerStr(node.String());
		for(size_t i = 0; i < LIBRARY->spellh->size(); ++i)
		{
			const auto * sp = LIBRARY->spellh->getByIndex(static_cast<int32_t>(i));
			if(sp && (toLowerStr(sp->getJsonKey()) == q || toLowerStr(sp->getNameTranslated()) == q))
				return sp->getId();
		}
	}
	return SpellID::NONE;
}

ArtifactID resolveArtifactId(const JsonNode & node)
{
	if(node.isNumber())
		return ArtifactID(static_cast<int>(node.Integer()));
	if(node.isString())
	{
		const std::string q = toLowerStr(node.String());
		for(size_t i = 0; i < LIBRARY->arth->size(); ++i)
		{
			const auto * a = LIBRARY->arth->getByIndex(static_cast<int32_t>(i));
			if(a && (toLowerStr(a->getJsonKey()) == q || toLowerStr(a->getNameTranslated()) == q))
				return a->getId();
		}
	}
	return ArtifactID::NONE;
}

template<typename Fn>
JsonNode runOnMain(Fn && fn)
{
	if(!ENGINE)
		return makeRpcError("NO_ENGINE", "GameEngine unavailable");
	auto prom = std::make_shared<std::promise<JsonNode>>();
	auto fut = prom->get_future();
	ENGINE->dispatchMainThread([fn = std::forward<Fn>(fn), prom]() mutable {
		try
		{
			prom->set_value(fn());
		}
		catch(const std::exception & e)
		{
			prom->set_value(makeRpcError("INTERNAL_ERROR", e.what()));
		}
		catch(...)
		{
			prom->set_value(makeRpcError("INTERNAL_ERROR", "unknown exception"));
		}
	});
	if(fut.wait_for(std::chrono::seconds(15)) != std::future_status::ready)
		return makeRpcError("TIMEOUT", "main thread dispatch timed out");
	return fut.get();
}

JsonNode validateSingleOrder(McpControlServer & srv, const JsonNode & ord, int idx, ResourceSet & simResources)
{
	JsonNode r;
	r["index"].Integer() = idx;
	const std::string kind = ord["kind"].isString() ? ord["kind"].String() : "";
	r["kind"].String() = kind;
	r["valid"].Bool() = false;
	r["executed"].Bool() = false;

	auto * pi = activePlayerInterface();
	if(!pi || !pi->cb)
	{
		r["error"].String() = "NOT_IN_GAME";
		return r;
	}
	const auto * cb = pi->cb.get();
	const PlayerColor me = pi->playerID;

	if(kind == "move_hero")
	{
		const int hid = static_cast<int>(ord["hero_id"].Integer());
		const int x = static_cast<int>(ord["x"].Integer());
		const int y = static_cast<int>(ord["y"].Integer());
		const int z = ord["z"].isNumber() ? static_cast<int>(ord["z"].Integer()) : 0;
		const auto * hero = cb->getHero(ObjectInstanceID(hid));
		if(!hero || hero->getOwner() != me)
		{
			r["error"].String() = "Hero not owned or not found";
			return r;
		}
		const auto paths = pi->getPathsInfo(hero);
		CGPath path;
		if(!paths->getPath(path, int3(x, y, z)) || path.nodes.size() < 2)
		{
			r["error"].String() = "Destination is unreachable";
			return r;
		}
		const int daysReq = path.lastNode().turns + 1;
		int3 stopToday = hero->visitablePos();
		bool triggersCombat = false;
		for(auto it = path.nodes.rbegin(); it != path.nodes.rend(); ++it)
		{
			if(it->turns == 0)
			{
				stopToday = it->coord;
				if(it->action == EPathNodeAction::BATTLE || it->action == EPathNodeAction::TELEPORT_BATTLE)
					triggersCombat = true;
			}
		}
		std::ostringstream sum;
		sum << "Move " << GAME->translator().translate(hero->getNameTextID()) << " to (" << x << "," << y << "," << z << ")";
		if(daysReq > 1)
			sum << " (" << daysReq << " days, stops today at " << stopToday.x << "," << stopToday.y << "," << stopToday.z << ")";
		if(triggersCombat)
			sum << " [TRIGGERS COMBAT]";

		r["valid"].Bool() = true;
		r["hero_id"].Integer() = hid;
		r["days_required"].Integer() = daysReq;
		r["stops_at"]["x"].Integer() = stopToday.x;
		r["stops_at"]["y"].Integer() = stopToday.y;
		r["stops_at"]["z"].Integer() = stopToday.z;
		r["triggers_combat"].Bool() = triggersCombat;
		r["risk"].String() = triggersCombat ? "high" : "low";
		r["summary"].String() = sum.str();
		return r;
	}

	if(kind == "build_building")
	{
		const int tid = static_cast<int>(ord["town_id"].Integer());
		const auto * town = cb->getTown(ObjectInstanceID(tid));
		if(!town || town->getOwner() != me)
		{
			r["error"].String() = "Town not owned or not found";
			return r;
		}
		const BuildingID bid = resolveBuildingId(town, ord["building"]);
		if(bid == BuildingID::NONE)
		{
			r["error"].String() = "Unknown building";
			return r;
		}
		const EBuildingState st = cb->canBuildStructure(town, bid);
		if(st != EBuildingState::ALLOWED)
		{
			r["error"].String() = "Building cannot be constructed right now";
			return r;
		}
		const ResourceSet cost = town->getBuildingCost(bid);
		if(!simResources.canAfford(cost))
		{
			r["error"].String() = "Insufficient resources after earlier queued orders";
			return r;
		}
		simResources -= cost;
		const std::string bname = town->getTown()->buildings.at(bid)->getNameTranslated();
		r["valid"].Bool() = true;
		r["risk"].String() = "high";
		r["summary"].String() = "Build " + bname + " in " + GAME->translator().translate(town->getNameTextID());
		return r;
	}

	if(kind == "recruit_creatures")
	{
		const int objId = static_cast<int>(ord["town_id"].isNumber() ? ord["town_id"].Integer() : ord["dwelling_id"].Integer());
		const auto * dwelling = dynamic_cast<const CGDwelling *>(cb->tryGetObj(ObjectInstanceID(objId)));
		const CreatureID cid = resolveCreatureId(ord["creature"]);
		const int amount = ord["amount"].isNumber() ? static_cast<int>(ord["amount"].Integer()) : 1;
		if(!dwelling || cid == CreatureID::NONE || amount <= 0)
		{
			r["error"].String() = "Invalid dwelling, creature, or amount";
			return r;
		}
		const ResourceSet cost = cid.toCreature()->getFullRecruitCost() * amount;
		if(!simResources.canAfford(cost))
		{
			r["error"].String() = "Insufficient resources";
			return r;
		}
		simResources -= cost;
		r["valid"].Bool() = true;
		r["risk"].String() = "low";
		r["summary"].String() = "Recruit " + std::to_string(amount) + " " + cid.toCreature()->getNamePluralTranslated();
		return r;
	}

	if(kind == "recruit_hero")
	{
		const int tid = static_cast<int>(ord["town_id"].Integer());
		const auto * town = cb->getTown(ObjectInstanceID(tid));
		if(!town || town->getOwner() != me || !town->hasBuilt(BuildingID::TAVERN))
		{
			r["error"].String() = "Town has no accessible tavern";
			return r;
		}
		if(simResources[EGameResID::GOLD] < GameConstants::HERO_GOLD_COST)
		{
			r["error"].String() = "Insufficient gold to recruit hero";
			return r;
		}
		simResources[EGameResID::GOLD] -= GameConstants::HERO_GOLD_COST;
		r["valid"].Bool() = true;
		r["risk"].String() = "high";
		r["summary"].String() = "Recruit tavern hero in " + GAME->translator().translate(town->getNameTextID()) + " (2500G)";
		return r;
	}

	if(kind == "upgrade_creature")
	{
		r["valid"].Bool() = true;
		r["risk"].String() = "low";
		r["summary"].String() = "Upgrade creature in slot " + std::to_string(ord["slot"].Integer());
		return r;
	}

	if(kind == "swap_garrison_hero")
	{
		const int tid = static_cast<int>(ord["town_id"].Integer());
		const auto * town = cb->getTown(ObjectInstanceID(tid));
		if(!town || town->getOwner() != me)
		{
			r["error"].String() = "Town not owned";
			return r;
		}
		r["valid"].Bool() = true;
		r["risk"].String() = "low";
		r["summary"].String() = "Swap garrison/visiting hero in " + GAME->translator().translate(town->getNameTextID());
		return r;
	}

	if(kind == "buy_artifact")
	{
		const ArtifactID aid = resolveArtifactId(ord["artifact"]);
		if(aid == ArtifactID::NONE)
		{
			r["error"].String() = "Unknown artifact";
			return r;
		}
		r["valid"].Bool() = true;
		r["risk"].String() = "low";
		r["summary"].String() = "Buy " + aid.toArtifact()->getNameTranslated();
		return r;
	}

	if(kind == "dismiss_hero" || kind == "dismiss_creature" || kind == "dig_grail" || kind == "cast_adventure_spell")
	{
		r["valid"].Bool() = true;
		r["risk"].String() = "high";
		r["summary"].String() = kind;
		return r;
	}

	if(kind == "army_move" || kind == "army_swap" || kind == "army_split" || kind == "army_merge" || kind == "swap_artifacts")
	{
		r["valid"].Bool() = true;
		r["risk"].String() = "low";
		r["summary"].String() = kind;
		return r;
	}

	if(kind == "answer_dialog")
	{
		auto dlg = srv.getActiveDialog();
		if(!dlg)
		{
			r["error"].String() = "No active blocking dialog";
			return r;
		}
		const int sel = static_cast<int>(ord["selection"].Integer());
		r["valid"].Bool() = true;
		r["risk"].String() = "high";
		r["summary"].String() = "Answer dialog (" + dlg->kind + ") with choice #" + std::to_string(sel);
		return r;
	}

	if(kind == "end_turn")
	{
		r["valid"].Bool() = true;
		r["risk"].String() = "high";
		r["summary"].String() = "End Day";
		return r;
	}

	if(kind.rfind("battle_", 0) == 0)
	{
		const auto bid = srv.getActiveBattleId();
		auto bcb = (bid != BattleID::NONE) ? pi->cb->getBattle(bid) : nullptr;
		if(!bcb)
		{
			r["error"].String() = "No active battle";
			return r;
		}
		const bool isHigh = (kind == "battle_retreat" || kind == "battle_surrender" || kind == "battle_autocombat" || kind == "battle_hero_spell");
		r["valid"].Bool() = true;
		r["risk"].String() = isHigh ? "high" : "low";
		std::string sum = kind;
		if(kind == "battle_hero_spell" && ord["spell"].isString())
			sum = "Cast " + ord["spell"].String();
		else if(kind == "battle_move")
			sum = "Battle move to hex " + std::to_string(ord["hex"].Integer());
		else if(kind == "battle_melee")
			sum = "Melee attack hex " + std::to_string(ord["target_hex"].Integer()) + " from hex " + std::to_string(ord["attack_from_hex"].Integer());
		else if(kind == "battle_shoot")
			sum = "Shoot target at hex " + std::to_string(ord["target_hex"].Integer());
		r["summary"].String() = sum;
		return r;
	}

	r["error"].String() = "Unknown order kind: " + kind;
	return r;
}

JsonNode executeSingleOrderOnMain(McpControlServer & srv, const JsonNode & ord, int & outReqId, bool & outWaitHeroMove)
{
	outReqId = -1;
	outWaitHeroMove = false;
	JsonNode res;
	res["kind"] = ord["kind"];
	res["executed"].Bool() = false;

	auto * pi = activePlayerInterface();
	if(!pi || !pi->cb)
	{
		res["error"].String() = "NOT_IN_GAME";
		return res;
	}
	auto * cb = pi->cb.get();
	const PlayerColor me = pi->playerID;
	const std::string kind = ord["kind"].isString() ? ord["kind"].String() : "";

	if(kind == "move_hero")
	{
		const int hid = static_cast<int>(ord["hero_id"].Integer());
		const int x = static_cast<int>(ord["x"].Integer());
		const int y = static_cast<int>(ord["y"].Integer());
		const int z = ord["z"].isNumber() ? static_cast<int>(ord["z"].Integer()) : 0;
		const auto * hero = cb->getHero(ObjectInstanceID(hid));
		if(!hero || hero->getOwner() != me)
		{
			res["error"].String() = "Hero not found or not owned";
			return res;
		}
		const auto paths = pi->getPathsInfo(hero);
		CGPath path;
		if(!paths->getPath(path, int3(x, y, z)) || path.nodes.size() < 2)
		{
			res["error"].String() = "Destination unreachable";
			return res;
		}
		pi->moveHero(hero, path);
		outWaitHeroMove = true;
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "build_building")
	{
		const auto * town = cb->getTown(ObjectInstanceID(static_cast<int>(ord["town_id"].Integer())));
		const BuildingID bid = resolveBuildingId(town, ord["building"]);
		if(!town || bid == BuildingID::NONE)
		{
			res["error"].String() = "Invalid town or building";
			return res;
		}
		res["executed"].Bool() = cb->buildBuilding(town, bid);
		return res;
	}

	if(kind == "recruit_creatures")
	{
		const int objId = static_cast<int>(ord["town_id"].isNumber() ? ord["town_id"].Integer() : ord["dwelling_id"].Integer());
		const auto * dwelling = dynamic_cast<const CGDwelling *>(cb->tryGetObj(ObjectInstanceID(objId)));
		const int dstId = ord["dst_id"].isNumber() ? static_cast<int>(ord["dst_id"].Integer()) : objId;
		const auto * dst = dynamic_cast<const CArmedInstance *>(cb->tryGetObj(ObjectInstanceID(dstId)));
		const CreatureID cid = resolveCreatureId(ord["creature"]);
		const ui32 amount = static_cast<ui32>(std::max<int64_t>(1, ord["amount"].Integer()));
		const si32 level = ord["level"].isNumber() ? static_cast<si32>(ord["level"].Integer()) : -1;
		if(!dwelling || !dst || cid == CreatureID::NONE)
		{
			res["error"].String() = "Invalid dwelling, destination, or creature";
			return res;
		}
		cb->recruitCreatures(dwelling, dst, cid, amount, level);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "upgrade_creature")
	{
		const auto * armed = dynamic_cast<const CArmedInstance *>(cb->tryGetObj(ObjectInstanceID(static_cast<int>(ord["owner_id"].Integer()))));
		const SlotID slot(static_cast<int>(ord["slot"].Integer()));
		const CreatureID newId = ord["new_creature"].isNull() ? CreatureID::NONE : resolveCreatureId(ord["new_creature"]);
		if(!armed)
		{
			res["error"].String() = "Invalid army owner";
			return res;
		}
		res["executed"].Bool() = cb->upgradeCreature(armed, slot, newId);
		return res;
	}

	if(kind == "recruit_hero")
	{
		const auto * town = cb->getTown(ObjectInstanceID(static_cast<int>(ord["town_id"].Integer())));
		const int hid = static_cast<int>(ord["hero_id"].Integer());
		const CGHeroInstance * targetHero = nullptr;
		if(town)
		{
			for(const auto * h : cb->getAvailableHeroes(town))
			{
				if(h && (h->id.getNum() == hid || h->getHeroTypeID().getNum() == hid))
				{
					targetHero = h;
					break;
				}
			}
		}
		if(!town || !targetHero)
		{
			res["error"].String() = "Hero not available in tavern";
			return res;
		}
		cb->recruitHero(town, targetHero);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "swap_garrison_hero")
	{
		const auto * town = cb->getTown(ObjectInstanceID(static_cast<int>(ord["town_id"].Integer())));
		if(!town)
		{
			res["error"].String() = "Town not found";
			return res;
		}
		cb->swapGarrisonHero(town);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "buy_artifact")
	{
		const auto * hero = cb->getHero(ObjectInstanceID(static_cast<int>(ord["hero_id"].Integer())));
		const ArtifactID aid = resolveArtifactId(ord["artifact"]);
		if(!hero || aid == ArtifactID::NONE)
		{
			res["error"].String() = "Invalid hero or artifact";
			return res;
		}
		cb->buyArtifact(hero, aid);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "dismiss_hero")
	{
		const auto * hero = cb->getHero(ObjectInstanceID(static_cast<int>(ord["hero_id"].Integer())));
		res["executed"].Bool() = hero ? cb->dismissHero(hero) : false;
		return res;
	}

	if(kind == "dismiss_creature")
	{
		const auto * armed = dynamic_cast<const CArmedInstance *>(cb->tryGetObj(ObjectInstanceID(static_cast<int>(ord["owner_id"].Integer()))));
		res["executed"].Bool() = armed ? cb->dismissCreature(armed, SlotID(static_cast<int>(ord["slot"].Integer()))) : false;
		return res;
	}

	if(kind == "dig_grail")
	{
		const auto * hero = cb->getHero(ObjectInstanceID(static_cast<int>(ord["hero_id"].Integer())));
		if(!hero) { res["error"].String() = "Hero not found"; return res; }
		cb->dig(hero);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "cast_adventure_spell")
	{
		const auto * hero = cb->getHero(ObjectInstanceID(static_cast<int>(ord["hero_id"].Integer())));
		const SpellID sid = resolveSpellId(ord["spell"]);
		if(!hero || sid == SpellID::NONE) { res["error"].String() = "Invalid hero or spell"; return res; }
		int3 pos(-1, -1, -1);
		if(ord["x"].isNumber() && ord["y"].isNumber())
			pos = int3(static_cast<int>(ord["x"].Integer()), static_cast<int>(ord["y"].Integer()), ord["z"].isNumber() ? static_cast<int>(ord["z"].Integer()) : 0);
		cb->castSpell(hero, sid, pos);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "army_swap" || kind == "army_move" || kind == "army_merge" || kind == "army_split")
	{
		const auto * s1 = dynamic_cast<const CArmedInstance *>(cb->tryGetObj(ObjectInstanceID(static_cast<int>(ord["src_id"].Integer()))));
		const auto * s2 = dynamic_cast<const CArmedInstance *>(cb->tryGetObj(ObjectInstanceID(static_cast<int>(ord["dst_id"].Integer()))));
		const SlotID p1(static_cast<int>(ord["src_slot"].Integer()));
		const SlotID p2(static_cast<int>(ord["dst_slot"].Integer()));
		if(!s1 || !s2) { res["error"].String() = "Invalid army instances"; return res; }
		if(kind == "army_swap") outReqId = cb->swapCreatures(s1, s2, p1, p2);
		else if(kind == "army_merge") outReqId = cb->mergeStacks(s1, s2, p1, p2);
		else if(kind == "army_split") outReqId = cb->splitStack(s1, s2, p1, p2, static_cast<int>(ord["amount"].Integer()));
		else outReqId = cb->mergeOrSwapStacks(s1, s2, p1, p2);
		if(outReqId >= 0) srv.registerPendingRequest(outReqId);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "swap_artifacts")
	{
		ArtifactLocation l1(ObjectInstanceID(static_cast<int>(ord["src_hero_id"].Integer())), ArtifactPosition(static_cast<int>(ord["src_slot"].Integer())));
		ArtifactLocation l2(ObjectInstanceID(static_cast<int>(ord["dst_hero_id"].Integer())), ArtifactPosition(static_cast<int>(ord["dst_slot"].Integer())));
		res["executed"].Bool() = cb->swapArtifacts(l1, l2);
		return res;
	}

	if(kind == "answer_dialog")
	{
		auto dlg = srv.getActiveDialog();
		const QuestionID qid = ord["question_id"].isNumber()
			? QuestionID(static_cast<int>(ord["question_id"].Integer()))
			: (dlg ? dlg->questionId : QuestionID::NONE);
		const int sel = static_cast<int>(ord["selection"].Integer());
		if(qid == QuestionID::NONE) { res["error"].String() = "No active dialog"; return res; }
		outReqId = cb->selectionMade(sel, qid);
		if(outReqId >= 0) srv.registerPendingRequest(outReqId);
		res["executed"].Bool() = true;
		return res;
	}

	if(kind == "end_turn")
	{
		cb->endTurn();
		res["executed"].Bool() = true;
		return res;
	}

	if(kind.rfind("battle_", 0) == 0)
	{
		const auto bid = srv.getActiveBattleId();
		auto bcb = (bid != BattleID::NONE) ? pi->cb->getBattle(bid) : nullptr;
		if(!bcb) { res["error"].String() = "No active battle"; return res; }
		const BattleSide mySide = bcb->battleGetMySide();
		const battle::Unit * stack = ord["stack_id"].isNumber()
			? bcb->battleGetUnitByID(static_cast<uint32_t>(ord["stack_id"].Integer()))
			: bcb->battleActiveUnit();

		if(kind == "battle_autocombat")
		{
			pi->isAutoFightOn = true;
			res["executed"].Bool() = true;
			return res;
		}
		if(kind == "battle_retreat")
		{
			cb->battleMakeUnitAction(bid, BattleAction::makeRetreat(mySide));
			res["executed"].Bool() = true;
			return res;
		}
		if(kind == "battle_surrender")
		{
			cb->battleMakeUnitAction(bid, BattleAction::makeSurrender(mySide));
			res["executed"].Bool() = true;
			return res;
		}
		if(kind == "battle_tactics_end")
		{
			cb->battleMakeTacticAction(bid, BattleAction::makeEndTacticsPhase(mySide));
			res["executed"].Bool() = true;
			return res;
		}
		if(kind == "battle_tactics_move")
		{
			if(!stack) { res["error"].String() = "No stack"; return res; }
			cb->battleMakeTacticAction(bid, BattleAction::makeMove(stack, BattleHex(static_cast<int16_t>(ord["hex"].Integer()))));
			res["executed"].Bool() = true;
			return res;
		}
		if(kind == "battle_hero_spell")
		{
			const SpellID sid = resolveSpellId(ord["spell"]);
			if(sid == SpellID::NONE) { res["error"].String() = "Unknown spell"; return res; }
			battle::Target target;
			if(ord["target_hex"].isNumber())
			{
				const BattleHex hx(static_cast<int16_t>(ord["target_hex"].Integer()));
				if(const auto * u = bcb->battleGetUnitByPos(hx, true))
					target.emplace_back(u);
				else
					target.emplace_back(hx);
			}
			else if(ord["target_stack_id"].isNumber())
			{
				if(const auto * u = bcb->battleGetUnitByID(static_cast<uint32_t>(ord["target_stack_id"].Integer())))
					target.emplace_back(u);
			}
			cb->battleMakeSpellAction(bid, BattleAction::makeHeroSpell(mySide, target, sid));
			res["executed"].Bool() = true;
			return res;
		}

		if(!stack) { res["error"].String() = "No active battle stack"; return res; }
		if(kind == "battle_wait")
			cb->battleMakeUnitAction(bid, BattleAction::makeWait(stack));
		else if(kind == "battle_defend")
			cb->battleMakeUnitAction(bid, BattleAction::makeDefend(stack));
		else if(kind == "battle_move")
			cb->battleMakeUnitAction(bid, BattleAction::makeMove(stack, BattleHex(static_cast<int16_t>(ord["hex"].Integer()))));
		else if(kind == "battle_melee")
			cb->battleMakeUnitAction(bid, BattleAction::makeMeleeAttack(
				stack,
				BattleHex(static_cast<int16_t>(ord["target_hex"].Integer())),
				BattleHex(static_cast<int16_t>(ord["attack_from_hex"].Integer()))));
		else if(kind == "battle_shoot")
			cb->battleMakeUnitAction(bid, BattleAction::makeRangedAttack(stack, BattleHex(static_cast<int16_t>(ord["target_hex"].Integer()))));
		else if(kind == "battle_catapult")
			cb->battleMakeUnitAction(bid, BattleAction::makeCatapultShot(stack));
		else if(kind == "battle_heal")
		{
			if(ord["target_stack_id"].isNumber())
			{
				if(const auto * tgt = bcb->battleGetUnitByID(static_cast<uint32_t>(ord["target_stack_id"].Integer())))
					cb->battleMakeUnitAction(bid, BattleAction::makeHeal(stack, tgt));
			}
			else
			{
				cb->battleMakeUnitAction(bid, BattleAction::makeHeal(stack));
			}
		}
		else
		{
			res["error"].String() = "Unsupported battle order: " + kind;
			return res;
		}
		res["executed"].Bool() = true;
		return res;
	}

	res["error"].String() = "Unsupported order kind: " + kind;
	return res;
}

JsonNode handleSetupCatalog(const JsonNode & params)
{
	const std::string cat = params["category"].isString() ? params["category"].String() : "overview";
	JsonNode out;
	out["category"].String() = cat;

	if(cat == "overview" || cat == "mods")
	{
		JsonVector mods;
		if(LIBRARY && LIBRARY->modh.get())
		{
			for(const auto & m : LIBRARY->modh->getActiveMods())
				mods.emplace_back(m);
		}
		out["mods"].Vector() = std::move(mods);
	}

	if(cat == "overview" || cat == "factions")
	{
		JsonVector factions;
		if(LIBRARY && LIBRARY->townh.get())
		{
			for(size_t i = 0; i < LIBRARY->townh->size(); ++i)
			{
				const auto * f = LIBRARY->townh->getByIndex(static_cast<int32_t>(i));
				if(!f || !f->hasTown()) continue;
				JsonNode fn;
				fn["id"].Integer() = f->getId().getNum();
				fn["key"].String() = f->getJsonKey();
				fn["name"].String() = f->getNameTranslated();
				factions.push_back(std::move(fn));
			}
		}
		out["factions"].Vector() = std::move(factions);
	}

	if(cat == "overview" || cat == "difficulties")
	{
		JsonVector diffs;
		diffs.emplace_back("easy");
		diffs.emplace_back("normal");
		diffs.emplace_back("hard");
		diffs.emplace_back("expert");
		diffs.emplace_back("impossible");
		out["difficulties"].Vector() = std::move(diffs);
	}

	if(cat == "overview" || cat == "rmg_templates")
	{
		JsonVector tpls;
		if(LIBRARY && LIBRARY->tplh.get())
		{
			for(const auto * tpl : LIBRARY->tplh->getTemplates())
			{
				if(!tpl) continue;
				JsonNode tn;
				tn["name"].String() = tpl->getName();
				tpls.push_back(std::move(tn));
			}
		}
		out["rmg_templates"].Vector() = std::move(tpls);
	}

	if(cat == "maps")
	{
		JsonVector maps;
		auto files = CResourceHandler::get()->getFilteredFiles([](const ResourcePath & ident) {
			return ident.getType() == EResType::MAP;
		});
		for(const auto & f : files)
		{
			maps.emplace_back(f.getOriginalName());
			if(maps.size() >= 150) break;
		}
		out["maps"].Vector() = std::move(maps);
	}

	if(cat == "overview" || cat == "saves")
	{
		JsonVector saves;
		try
		{
			const auto saveDir = VCMIDirs::get().userSavePath();
			if(boost::filesystem::exists(saveDir))
			{
				for(const auto & entry : boost::filesystem::recursive_directory_iterator(saveDir))
				{
					const auto ext = entry.path().extension().string();
					if(entry.is_regular_file() && (ext == ".vsgm1" || ext == ".vcgm1" || ext == ".vgm1" || ext == ".vmgm1"))
					{
						JsonNode sn;
						sn["path"].String() = entry.path().string();
						sn["name"].String() = entry.path().stem().string();
						saves.push_back(std::move(sn));
					}
				}
			}
		}
		catch(...)
		{
		}
		out["saves"].Vector() = std::move(saves);
	}
	return out;
}

} // namespace

JsonNode McpControlServer::handleActionRpc(const std::string & method, const JsonNode & params)
{
	if(method == "game.execute_orders")
	{
		const bool dryRun = params["dry_run"].isBool() && params["dry_run"].Bool();
		const std::string expectedSv = params["expected_state_version"].isString() ? params["expected_state_version"].String() : "";
		const std::string actualSv = currentStateVersion();

		if(!expectedSv.empty() && expectedSv != actualSv)
		{
			JsonNode err;
			err["ok"].Bool() = false;
			err["error"].String() = "STATE_VERSION_MISMATCH";
			err["expected_state_version"].String() = expectedSv;
			err["actual_state_version"].String() = actualSv;
			return err;
		}

		const JsonVector orders = params["orders"].isVector() ? params["orders"].Vector() : JsonVector{};
		if(orders.empty())
		{
			JsonNode out;
			out["ok"].Bool() = true;
			out["dry_run"].Bool() = dryRun;
			out["results"].Vector() = JsonVector{};
			out["state_version"].String() = actualSv;
			return out;
		}

		// Step 1: Validate all orders on main thread (pure read, zero packets sent)
		JsonNode validation = runOnMain([&]() {
			auto * pi = activePlayerInterface();
			ResourceSet simRes = (pi && pi->cb) ? pi->cb->getResourceAmount() : ResourceSet{};
			JsonVector results;
			bool allValid = true;
			for(size_t i = 0; i < orders.size(); ++i)
			{
				JsonNode r = validateSingleOrder(*this, orders[i], static_cast<int>(i), simRes);
				if(!r["valid"].Bool())
					allValid = false;
				results.push_back(std::move(r));
			}
			JsonNode out;
			out["ok"].Bool() = allValid;
			out["dry_run"].Bool() = true;
			out["results"].Vector() = std::move(results);
			out["state_version"].String() = currentStateVersion();
			return out;
		});

		if(dryRun || !validation["ok"].Bool())
			return validation;

		// Step 2: Execute sequentially with async pack wait & stop-on-interrupt
		beginOrderBatch();
		JsonVector executed;
		JsonVector skipped;
		std::string stoppedReason;
		JsonNode interruptDetail;

		for(size_t i = 0; i < orders.size(); ++i)
		{
			if(auto intr = checkBatchInterrupt(interruptDetail))
			{
				stoppedReason = *intr;
				for(size_t j = i; j < orders.size(); ++j)
					skipped.push_back(orders[j]);
				break;
			}

			int reqId = -1;
			bool waitHeroMove = false;
			JsonNode execRes = runOnMain([&]() {
				return executeSingleOrderOnMain(*this, orders[i], reqId, waitHeroMove);
			});
			execRes["index"].Integer() = static_cast<int64_t>(i);
			executed.push_back(execRes);

			if(!execRes["executed"].Bool())
			{
				stoppedReason = "order_failed";
				for(size_t j = i + 1; j < orders.size(); ++j)
					skipped.push_back(orders[j]);
				break;
			}

			if(reqId >= 0)
			{
				bool packOk = true;
				waitForRequestRealized(reqId, 5000, packOk);
			}

			if(waitHeroMove)
			{
				// Poll until animated HeroMovementController finishes or combat/dialog interrupts
				const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
				while(std::chrono::steady_clock::now() < deadline)
				{
					if(checkBatchInterrupt(interruptDetail).has_value())
						break;
					JsonNode moving = runOnMain([&]() {
						JsonNode m;
						auto * pi = activePlayerInterface();
						m["moving"].Bool() = (pi && pi->isHeroMoving());
						return m;
					});
					if(!moving["moving"].Bool())
						break;
					std::this_thread::sleep_for(std::chrono::milliseconds(40));
				}
			}
			else
			{
				// Brief settle window so local server PackApplied/events arrive before next order
				std::this_thread::sleep_for(std::chrono::milliseconds(30));
			}

			if(auto intr = checkBatchInterrupt(interruptDetail))
			{
				stoppedReason = *intr;
				for(size_t j = i + 1; j < orders.size(); ++j)
					skipped.push_back(orders[j]);
				break;
			}
		}

		auto capturedEvents = endOrderBatch();
		JsonVector evArr;
		for(const auto & ev : capturedEvents)
		{
			JsonNode en;
			en["type"].String() = "info";
			en["text"].String() = ev.text;
			evArr.push_back(std::move(en));
		}

		JsonNode out;
		out["ok"].Bool() = (stoppedReason != "order_failed");
		out["dry_run"].Bool() = false;
		out["executed"].Vector() = std::move(executed);
		out["events"].Vector() = std::move(evArr);
		if(!stoppedReason.empty())
		{
			out["stopped_reason"].String() = stoppedReason;
			out["interrupt"] = interruptDetail;
			out["skipped_orders"].Vector() = std::move(skipped);
		}
		out["state_version"].String() = currentStateVersion();
		return out;
	}

	if(method == "setup.catalog")
		return handleSetupCatalog(params);

	if(method == "setup.validate")
	{
		JsonNode out;
		out["ok"].Bool() = true;
		return out;
	}

	if(method == "setup.start_game" || method == "setup.load_save")
	{
		if(!GAME)
			return makeRpcError("NO_GAME", "GameInstance unavailable");
		const bool isSave = (method == "setup.load_save");
		const std::string path = params["path"].isString()
			? params["path"].String()
			: (params["map"].isString() ? params["map"].String() : "");
		if(path.empty())
			return makeRpcError("INVALID_ARGS", isSave ? "Missing save 'path'" : "Missing scenario 'map'");

		if(GAME->server().inGame())
			GAME->server().endGameplay();
		GAME->server().debugStartTest(path, isSave);

		JsonNode out;
		out["ok"].Bool() = true;
		out["starting"].String() = path;
		return out;
	}

	if(method == "setup.save_game")
	{
		auto * pi = activePlayerInterface();
		if(!pi || !pi->cb)
			return makeRpcError("NOT_IN_GAME", "No active game to save");
		const std::string fname = params["path"].isString() && !params["path"].String().empty()
			? params["path"].String()
			: "mcp_autosave";
		pi->cb->save(fname, false);
		JsonNode out;
		out["ok"].Bool() = true;
		out["path"].String() = fname;
		return out;
	}

	if(method == "setup.quit")
	{
		if(GAME)
			GAME->onShutdownRequested(false);
		JsonNode out;
		out["ok"].Bool() = true;
		return out;
	}

	return makeRpcError("UNKNOWN_METHOD", "Unknown MCP action RPC method: " + method);
}

} // namespace mcp
