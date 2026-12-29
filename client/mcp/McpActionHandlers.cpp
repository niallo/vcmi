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
#include "../mainmenu/CMainMenu.h"

#include "../../lib/CConfigHandler.h"
#include "../../lib/CCreatureHandler.h"
#include "../../lib/CSkillHandler.h"
#include "../../lib/GameConstants.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/battle/BattleAction.h"
#include "../../lib/battle/CBattleInfoCallback.h"
#include "../../lib/battle/CPlayerBattleCallback.h"
#include "../../lib/battle/Unit.h"
#include "../../lib/callback/CCallback.h"
#include "../../lib/campaign/CampaignHandler.h"
#include "../../lib/entities/artifact/ArtifactUtils.h"
#include "../../lib/entities/artifact/CArtHandler.h"
#include "../../lib/entities/building/CBuilding.h"
#include "../../lib/entities/faction/CFaction.h"
#include "../../lib/entities/faction/CTown.h"
#include "../../lib/entities/faction/CTownHandler.h"
#include "../../lib/entities/hero/CHeroHandler.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/filesystem/SavegamePath.h"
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
#include "../../lib/texts/CGeneralTextHandler.h"
#include "../../lib/texts/CompositeTranslator.h"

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

	auto toLowerStr = [](std::string s) {
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	};
	auto difficultyToString = [](uint8_t d) -> std::string {
		switch(d)
		{
			case 0: return "easy";
			case 1: return "normal";
			case 2: return "hard";
			case 3: return "expert";
			case 4: return "impossible";
			default: return "normal";
		}
	};
	auto describeBonus = [](const CampaignBonus & bonus, int idx) -> JsonNode {
		JsonNode bn;
		bn["index"].Integer() = idx;
		switch(bonus.getType())
		{
			case CampaignBonusType::SPELL:
			{
				const auto & v = bonus.getValue<CampaignBonusSpell>();
				bn["type"].String() = "spell";
				const std::string name = (LIBRARY && LIBRARY->spellh.get() && v.spell.hasValue())
					? LIBRARY->spellh->getById(v.spell)->getNameTranslated()
					: std::to_string(v.spell.getNum());
				bn["description"].String() = "Spell: " + name;
				break;
			}
			case CampaignBonusType::MONSTER:
			{
				const auto & v = bonus.getValue<CampaignBonusCreatures>();
				bn["type"].String() = "creature";
				const std::string name = (LIBRARY && LIBRARY->creh.get() && v.creature.hasValue())
					? LIBRARY->creh->getById(v.creature)->getNamePluralTranslated()
					: std::to_string(v.creature.getNum());
				bn["description"].String() = std::to_string(v.amount) + " " + name;
				break;
			}
			case CampaignBonusType::BUILDING:
			{
				const auto & v = bonus.getValue<CampaignBonusBuilding>();
				bn["type"].String() = "building";
				bn["description"].String() = "Building #" + std::to_string(v.buildingDecoded.getNum());
				break;
			}
			case CampaignBonusType::ARTIFACT:
			{
				const auto & v = bonus.getValue<CampaignBonusArtifact>();
				bn["type"].String() = "artifact";
				const std::string name = (LIBRARY && LIBRARY->arth.get() && v.artifact.hasValue())
					? LIBRARY->arth->getById(v.artifact)->getNameTranslated()
					: std::to_string(v.artifact.getNum());
				bn["description"].String() = "Artifact: " + name;
				break;
			}
			case CampaignBonusType::SPELL_SCROLL:
			{
				const auto & v = bonus.getValue<CampaignBonusSpellScroll>();
				bn["type"].String() = "spell_scroll";
				const std::string name = (LIBRARY && LIBRARY->spellh.get() && v.spell.hasValue())
					? LIBRARY->spellh->getById(v.spell)->getNameTranslated()
					: std::to_string(v.spell.getNum());
				bn["description"].String() = "Spell Scroll: " + name;
				break;
			}
			case CampaignBonusType::PRIMARY_SKILL:
			{
				const auto & v = bonus.getValue<CampaignBonusPrimarySkill>();
				bn["type"].String() = "primary_skill";
				static const char * kNames[4] = {"Attack", "Defense", "Spell Power", "Knowledge"};
				std::string desc;
				for(int k = 0; k < 4; ++k)
				{
					if(v.amounts[k] != 0)
					{
						if(!desc.empty()) desc += ", ";
						desc += "+" + std::to_string(v.amounts[k]) + " " + kNames[k];
					}
				}
				bn["description"].String() = desc.empty() ? "Primary Skill" : desc;
				break;
			}
			case CampaignBonusType::SECONDARY_SKILL:
			{
				const auto & v = bonus.getValue<CampaignBonusSecondarySkill>();
				bn["type"].String() = "secondary_skill";
				const std::string name = (LIBRARY && LIBRARY->skillh.get() && v.skill.hasValue())
					? LIBRARY->skillh->getById(v.skill)->getNameTranslated()
					: std::to_string(v.skill.getNum());
				bn["description"].String() = "Skill: " + name + " (level " + std::to_string(v.mastery) + ")";
				break;
			}
			case CampaignBonusType::RESOURCE:
			{
				const auto & v = bonus.getValue<CampaignBonusStartingResources>();
				bn["type"].String() = "resource";
				std::string resName;
				switch(v.resource.getNum())
				{
					case 0: resName = "Wood"; break;
					case 1: resName = "Mercury"; break;
					case 2: resName = "Ore"; break;
					case 3: resName = "Sulfur"; break;
					case 4: resName = "Crystal"; break;
					case 5: resName = "Gems"; break;
					case 6: resName = "Gold"; break;
					case -2: resName = "Wood & Ore"; break;
					case -3: resName = "Mercury, Sulfur, Crystal & Gems"; break;
					default: resName = "resource #" + std::to_string(v.resource.getNum()); break;
				}
				bn["description"].String() = std::to_string(v.amount) + " " + resName;
				break;
			}
			case CampaignBonusType::HEROES_FROM_PREVIOUS_SCENARIO:
			{
				const auto & v = bonus.getValue<CampaignBonusHeroesFromScenario>();
				bn["type"].String() = "crossover_hero";
				bn["description"].String() = "Hero from scenario " + std::to_string(v.scenario.getNum());
				break;
			}
			case CampaignBonusType::HERO:
			{
				const auto & v = bonus.getValue<CampaignBonusStartingHero>();
				bn["type"].String() = "hero";
				const std::string name = (LIBRARY && LIBRARY->heroh.get() && v.hero.hasValue())
					? LIBRARY->heroh->getById(v.hero)->getNameTranslated()
					: "Random Hero";
				bn["description"].String() = "Hero: " + name;
				break;
			}
		}
		return bn;
	};

	if(cat == "overview" || cat == "campaigns")
	{
		const bool detailed = (cat == "campaigns");
		const std::string filterQuery = params["campaign"].isString() ? toLowerStr(params["campaign"].String()) : "";
		JsonVector campaignsOut;
		std::set<std::string> seenResources;

		auto appendCampaign = [&](const std::string & fileURI, const std::string & setKey, const std::string & setName) {
			ResourcePath resPath(fileURI, EResType::CAMPAIGN);
			if(!CResourceHandler::get()->existsResource(resPath))
				return;
			const std::string canonicalKey = toLowerStr(resPath.getName());
			if(!seenResources.insert(canonicalKey).second)
				return;

			try
			{
				std::shared_ptr<Campaign> camp;
				if(detailed)
					camp = CampaignHandler::getCampaign(fileURI);
				else
					camp = CampaignHandler::getHeader(fileURI);

				CompositeTranslator translator;
				translator.install(camp->getTexts());
				const std::string campName = camp->getNameTranslated(&translator);

				if(!filterQuery.empty())
				{
					const std::string lowerName = toLowerStr(campName);
					const std::string lowerFile = toLowerStr(fileURI);
					const std::string lowerSet = toLowerStr(setKey);
					const std::string lowerSetName = toLowerStr(setName);
					if(lowerName.find(filterQuery) == std::string::npos
						&& lowerFile.find(filterQuery) == std::string::npos
						&& lowerSet.find(filterQuery) == std::string::npos
						&& lowerSetName.find(filterQuery) == std::string::npos)
						return;
				}

				JsonNode cn;
				cn["file"].String() = fileURI;
				cn["name"].String() = campName;
				if(!setKey.empty())
					cn["campaign_set"].String() = setKey;
				if(!setName.empty())
					cn["campaign_set_name"].String() = setName;
				cn["player_selected_difficulty"].Bool() = camp->playerSelectedDifficulty();
				cn["scenarios_count"].Integer() = camp->scenariosCount();

				if(detailed)
				{
					JsonVector scenArr;
					for(auto scenId : camp->allScenarios())
					{
						const auto & scen = camp->scenario(scenId);
						JsonNode sn;
						sn["id"].Integer() = scenId.getNum();
						CompositeTranslator scenTranslator;
						scenTranslator.install(camp->getTexts());
						if(auto mapHdr = camp->getMapHeader(scenId))
							scenTranslator.install(mapHdr->texts);
						std::string scenName = scen.scenarioName.toString(&scenTranslator);
						if(scenName.empty())
							scenName = scen.mapName;
						sn["name"].String() = scenName;
						sn["available_initially"].Bool() = scen.preconditionRegions.empty();
						sn["default_difficulty"].String() = difficultyToString(scen.difficulty);

						JsonVector bonusesArr;
						for(size_t bi = 0; bi < scen.travelOptions.bonusesToChoose.size(); ++bi)
							bonusesArr.push_back(describeBonus(scen.travelOptions.bonusesToChoose[bi], static_cast<int>(bi)));
						sn["bonuses"].Vector() = std::move(bonusesArr);
						scenArr.push_back(std::move(sn));
					}
					cn["scenarios"].Vector() = std::move(scenArr);
				}

				campaignsOut.push_back(std::move(cn));
			}
			catch(const std::exception & e)
			{
				logGlobal->warn("MCP: failed to inspect campaign '%s': %s", fileURI, e.what());
			}
		};

		// First enumerate configured campaign sets (RoE, AB, SoD, Chronicles, modded sets) in index order
		const auto & campaignSets = CMainMenuConfig::get().getCampaigns();
		std::vector<std::pair<int64_t, std::string>> orderedSets;
		if(campaignSets.isStruct())
		{
			for(const auto & [setKey, setNode] : campaignSets.Struct())
				orderedSets.emplace_back(setNode["index"].Integer(), setKey);
			std::sort(orderedSets.begin(), orderedSets.end());
		}
		for(const auto & [_, setKey] : orderedSets)
		{
			const auto & setNode = campaignSets[setKey];
			const std::string textId = setNode["text"].isString() ? setNode["text"].String() : "";
			const std::string setName = (!textId.empty() && LIBRARY && LIBRARY->generaltexth.get())
				? LIBRARY->generaltexth->translate(textId)
				: setKey;
			if(setNode["items"].isVector())
			{
				for(const auto & item : setNode["items"].Vector())
				{
					if(item["file"].isString())
						appendCampaign(item["file"].String(), setKey, setName);
				}
			}
		}

		// Also include any standalone/custom campaigns not listed in campaignSets.json
		auto allCampFiles = CResourceHandler::get()->getFilteredFiles([](const ResourcePath & ident) {
			return ident.getType() == EResType::CAMPAIGN;
		});
		for(const auto & f : allCampFiles)
		{
			appendCampaign(f.getOriginalName(), "", "");
			if(campaignsOut.size() >= 150)
				break;
		}

		out["campaigns"].Vector() = std::move(campaignsOut);
	}

	if(cat == "overview" || cat == "saves")
	{
		struct SaveEntry
		{
			std::string uri;
			std::string name;
			std::string folder;
			std::string fsPath;
			std::time_t mtime = 0;
		};
		std::vector<SaveEntry> entries;
		try
		{
			const auto saveDir = VCMIDirs::get().userSavePath();
			if(boost::filesystem::exists(saveDir))
			{
				for(const auto & entry : boost::filesystem::recursive_directory_iterator(saveDir))
				{
					const auto ext = toLowerStr(entry.path().extension().string());
					if(entry.is_regular_file() && (ext == ".vsgm1" || ext == ".vcgm1" || ext == ".vgm1" || ext == ".vmgm1"))
					{
						boost::system::error_code ec;
						const auto rel = boost::filesystem::relative(entry.path(), saveDir, ec);
						if(ec)
							continue;
						auto relNoExt = rel;
						relNoExt.replace_extension("");
						const std::string relStr = relNoExt.generic_string();
						SaveEntry se;
						se.uri = "Saves/" + relStr;
						se.name = entry.path().stem().string();
						if(rel.has_parent_path())
							se.folder = rel.parent_path().generic_string();
						se.fsPath = entry.path().string();
						se.mtime = boost::filesystem::last_write_time(entry.path(), ec);
						entries.push_back(std::move(se));
					}
				}
			}
		}
		catch(...)
		{
		}
		std::sort(entries.begin(), entries.end(), [](const SaveEntry & a, const SaveEntry & b) {
			return a.mtime > b.mtime;
		});
		JsonVector saves;
		for(const auto & se : entries)
		{
			JsonNode sn;
			sn["uri"].String() = se.uri;
			sn["path"].String() = se.uri;
			sn["name"].String() = se.name;
			if(!se.folder.empty())
				sn["folder"].String() = se.folder;
			sn["fs_path"].String() = se.fsPath;
			if(se.mtime > 0)
				sn["modified_unix"].Integer() = static_cast<int64_t>(se.mtime);
			saves.push_back(std::move(sn));
			if(saves.size() >= 150)
				break;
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
		std::string rawPath = params["path"].isString() && !params["path"].String().empty()
			? params["path"].String()
			: (params["uri"].isString() && !params["uri"].String().empty()
				? params["uri"].String()
				: (params["save"].isString() && !params["save"].String().empty()
					? params["save"].String()
					: (params["name"].isString() && !params["name"].String().empty()
						? params["name"].String()
						: (params["map"].isString() ? params["map"].String() : ""))));
		if(rawPath.empty())
			return makeRpcError("INVALID_ARGS", isSave ? "Missing save 'path' or 'name'" : "Missing scenario 'map'");

		std::string resolvedPath = rawPath;
		if(isSave)
		{
			auto toLowerStr = [](std::string s) {
				std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				return s;
			};
			auto stripSaveExt = [&](std::string s) {
				const std::string lower = toLowerStr(s);
				for(const char * ext : {".vsgm1", ".vcgm1", ".vgm1", ".vmgm1"})
				{
					const size_t elen = std::strlen(ext);
					if(lower.size() > elen && lower.compare(lower.size() - elen, elen, ext) == 0)
					{
						s.resize(s.size() - elen);
						break;
					}
				}
				return s;
			};

			std::string candidate = rawPath;
			std::replace(candidate.begin(), candidate.end(), '\\', '/');
			const auto saveDir = VCMIDirs::get().userSavePath();

			// 1. Absolute filesystem path inside userSavePath -> convert to Saves/<rel_no_ext>
			boost::system::error_code ec;
			const boost::filesystem::path candFs(candidate);
			if(candFs.is_absolute() && boost::filesystem::exists(saveDir, ec))
			{
				const auto rel = boost::filesystem::relative(candFs, saveDir, ec);
				if(!ec && !rel.empty() && rel.native().rfind("..", 0) != 0)
				{
					auto relNoExt = rel;
					relNoExt.replace_extension("");
					candidate = "Saves/" + relNoExt.generic_string();
				}
			}

			candidate = stripSaveExt(candidate);
			const std::string lowerCand = toLowerStr(candidate);

			std::string resolvedUri;
			if(lowerCand.rfind("saves/", 0) == 0)
			{
				const std::string normalized = "Saves/" + candidate.substr(6);
				if(CResourceHandler::get()->existsResource(ResourcePath(normalized, EResType::SAVEGAME)))
					resolvedUri = normalized;
			}
			else if(CResourceHandler::get()->existsResource(ResourcePath("Saves/" + candidate, EResType::SAVEGAME)))
			{
				resolvedUri = "Saves/" + candidate;
			}

			// 2. Fallback: search userSavePath recursively for matching URI, relative path, or stem (newest wins)
			if(resolvedUri.empty() && boost::filesystem::exists(saveDir, ec))
			{
				std::string bestUri;
				std::time_t bestMtime = 0;
				const std::string targetLower = toLowerStr(stripSaveExt(candidate));
				for(const auto & entry : boost::filesystem::recursive_directory_iterator(saveDir, ec))
				{
					if(ec) break;
					const auto ext = toLowerStr(entry.path().extension().string());
					if(!entry.is_regular_file() || (ext != ".vsgm1" && ext != ".vcgm1" && ext != ".vgm1" && ext != ".vmgm1"))
						continue;
					boost::system::error_code rec;
					const auto rel = boost::filesystem::relative(entry.path(), saveDir, rec);
					if(rec) continue;
					auto relNoExt = rel;
					relNoExt.replace_extension("");
					const std::string relStr = relNoExt.generic_string();
					const std::string uri = "Saves/" + relStr;
					const std::string stemLower = toLowerStr(entry.path().stem().string());
					if(toLowerStr(uri) == targetLower || toLowerStr(relStr) == targetLower || stemLower == targetLower)
					{
						const auto mt = boost::filesystem::last_write_time(entry.path(), rec);
						if(bestUri.empty() || mt > bestMtime)
						{
							bestUri = uri;
							bestMtime = mt;
						}
					}
				}
				resolvedUri = bestUri;
			}

			if(resolvedUri.empty())
				return makeRpcError("NOT_FOUND", "Save file not found: " + rawPath + " (use list_saves to see available saves)");

			resolvedPath = resolvedUri;
		}

		if(GAME->server().inGame())
		{
			GAME->server().endGameplay();
			onGameEnded();
		}
		else if(GAME->server().inLobbyRoom())
		{
			GAME->server().sendClientDisconnecting();
		}
		GAME->server().debugStartTest(resolvedPath, isSave);

		JsonNode out;
		out["ok"].Bool() = true;
		out["starting"].String() = resolvedPath;
		if(isSave)
			out["uri"].String() = resolvedPath;
		return out;
	}

	if(method == "setup.start_campaign")
	{
		if(!GAME)
			return makeRpcError("NO_GAME", "GameInstance unavailable");

		auto toLowerStr = [](std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		};
		auto difficultyToString = [](uint8_t d) -> std::string {
			switch(d)
			{
				case 0: return "easy";
				case 1: return "normal";
				case 2: return "hard";
				case 3: return "expert";
				case 4: return "impossible";
				default: return "normal";
			}
		};

		const std::string query = params["campaign"].isString()
			? params["campaign"].String()
			: (params["file"].isString()
				? params["file"].String()
				: (params["path"].isString() ? params["path"].String() : ""));
		if(query.empty())
			return makeRpcError("INVALID_ARGS", "Missing 'campaign' (file URI such as 'DATA/GOOD1' or campaign name such as 'Long Live the Queen')");

		std::string resolvedFile;
		std::string resolvedSet = params["campaign_set"].isString() ? params["campaign_set"].String() : "";
		const std::string queryLower = toLowerStr(query);

		// Helper to infer campaign_set for a known campaign resource
		auto findSetForResource = [&](const std::string & uri) -> std::string {
			const std::string targetCanon = toLowerStr(ResourcePath(uri, EResType::CAMPAIGN).getName());
			const auto & sets = CMainMenuConfig::get().getCampaigns();
			if(sets.isStruct())
			{
				for(const auto & [setKey, setNode] : sets.Struct())
				{
					if(!setNode["items"].isVector()) continue;
					for(const auto & item : setNode["items"].Vector())
					{
						if(!item["file"].isString()) continue;
						if(toLowerStr(ResourcePath(item["file"].String(), EResType::CAMPAIGN).getName()) == targetCanon)
							return setKey;
					}
				}
			}
			return "";
		};

		if(CResourceHandler::get()->existsResource(ResourcePath(query, EResType::CAMPAIGN)))
		{
			resolvedFile = query;
			if(resolvedSet.empty())
				resolvedSet = findSetForResource(resolvedFile);
		}
		else
		{
			// Search configured campaign sets first, then all EResType::CAMPAIGN files
			std::string partialFile;
			std::string partialSet;
			auto tryMatch = [&](const std::string & fileURI, const std::string & setKey) -> bool {
				ResourcePath resPath(fileURI, EResType::CAMPAIGN);
				if(!CResourceHandler::get()->existsResource(resPath))
					return false;
				const std::string lowerFile = toLowerStr(fileURI);
				const std::string lowerCanon = toLowerStr(resPath.getName());
				if(lowerFile == queryLower || lowerCanon == queryLower)
				{
					resolvedFile = fileURI;
					if(resolvedSet.empty()) resolvedSet = setKey;
					return true;
				}
				try
				{
					auto hdr = CampaignHandler::getHeader(fileURI);
					CompositeTranslator tr;
					tr.install(hdr->getTexts());
					const std::string lowerName = toLowerStr(hdr->getNameTranslated(&tr));
					if(lowerName == queryLower)
					{
						resolvedFile = fileURI;
						if(resolvedSet.empty()) resolvedSet = setKey;
						return true;
					}
					if(partialFile.empty()
						&& (lowerName.find(queryLower) != std::string::npos || lowerFile.find(queryLower) != std::string::npos))
					{
						partialFile = fileURI;
						partialSet = setKey;
					}
				}
				catch(...)
				{
				}
				return false;
			};

			const auto & sets = CMainMenuConfig::get().getCampaigns();
			bool found = false;
			if(sets.isStruct())
			{
				for(const auto & [setKey, setNode] : sets.Struct())
				{
					if(!setNode["items"].isVector()) continue;
					for(const auto & item : setNode["items"].Vector())
					{
						if(item["file"].isString() && tryMatch(item["file"].String(), setKey))
						{
							found = true;
							break;
						}
					}
					if(found) break;
				}
			}
			if(!found)
			{
				auto allCampFiles = CResourceHandler::get()->getFilteredFiles([](const ResourcePath & ident) {
					return ident.getType() == EResType::CAMPAIGN;
				});
				for(const auto & f : allCampFiles)
				{
					if(tryMatch(f.getOriginalName(), ""))
					{
						found = true;
						break;
					}
				}
			}
			if(!found && !partialFile.empty())
			{
				resolvedFile = partialFile;
				if(resolvedSet.empty())
					resolvedSet = partialSet;
			}
		}

		if(resolvedFile.empty())
			return makeRpcError("NOT_FOUND", "Campaign not found: " + query + " (use list_options with category='campaigns' to see available campaigns)");

		std::shared_ptr<Campaign> camp;
		try
		{
			camp = CampaignHandler::getCampaign(resolvedFile);
		}
		catch(const std::exception & e)
		{
			return makeRpcError("INVALID_CAMPAIGN", std::string("Failed to load campaign '") + resolvedFile + "': " + e.what());
		}

		CompositeTranslator translator;
		translator.install(camp->getTexts());
		auto getScenarioDisplayName = [&](CampaignScenarioID sid) -> std::string {
			CompositeTranslator st;
			st.install(camp->getTexts());
			if(auto mapHdr = camp->getMapHeader(sid))
				st.install(mapHdr->texts);
			std::string n = camp->scenario(sid).scenarioName.toString(&st);
			return n.empty() ? camp->scenario(sid).mapName : n;
		};

		// Resolve scenario ID (default: lowest initially-available scenario)
		std::optional<CampaignScenarioID> resolvedScenario;
		const JsonNode & scenParam = params["scenario"];
		if(scenParam.isNumber())
		{
			const CampaignScenarioID sid(static_cast<int>(scenParam.Integer()));
			if(!camp->allScenarios().contains(sid))
				return makeRpcError("INVALID_ARGS", "Scenario id " + std::to_string(sid.getNum()) + " does not exist in campaign '" + resolvedFile + "'");
			resolvedScenario = sid;
		}
		else if(scenParam.isString() && !scenParam.String().empty())
		{
			const std::string sq = toLowerStr(scenParam.String());
			for(auto sid : camp->allScenarios())
			{
				const auto & sc = camp->scenario(sid);
				const std::string sn = toLowerStr(getScenarioDisplayName(sid));
				const std::string mn = toLowerStr(sc.mapName);
				if(sn == sq || mn == sq || sn.find(sq) != std::string::npos)
				{
					resolvedScenario = sid;
					break;
				}
			}
			if(!resolvedScenario)
				return makeRpcError("INVALID_ARGS", "Scenario '" + scenParam.String() + "' not found in campaign '" + resolvedFile + "'");
		}
		else
		{
			for(auto sid : camp->allScenarios())
			{
				if(camp->scenario(sid).preconditionRegions.empty())
				{
					resolvedScenario = sid;
					break;
				}
			}
		}

		if(!resolvedScenario)
			return makeRpcError("INVALID_CAMPAIGN", "Campaign '" + resolvedFile + "' has no initially available scenario");

		const auto & targetScen = camp->scenario(*resolvedScenario);
		if(!targetScen.preconditionRegions.empty())
			return makeRpcError("INVALID_ARGS", "Scenario " + std::to_string(resolvedScenario->getNum()) + " is locked by precondition scenarios in a fresh campaign");

		// Parse optional difficulty
		std::optional<int> parsedDiff;
		const JsonNode & diffParam = params["difficulty"];
		if(diffParam.isNumber())
		{
			const int d = static_cast<int>(diffParam.Integer());
			if(d < 0 || d > 4)
				return makeRpcError("INVALID_ARGS", "difficulty must be 0..4 or easy|normal|hard|expert|impossible");
			parsedDiff = d;
		}
		else if(diffParam.isString() && !diffParam.String().empty())
		{
			const std::string ds = toLowerStr(diffParam.String());
			if(ds == "easy" || ds == "pawn" || ds == "80%") parsedDiff = 0;
			else if(ds == "normal" || ds == "knight" || ds == "100%") parsedDiff = 1;
			else if(ds == "hard" || ds == "rook" || ds == "130%") parsedDiff = 2;
			else if(ds == "expert" || ds == "queen" || ds == "160%") parsedDiff = 3;
			else if(ds == "impossible" || ds == "king" || ds == "200%") parsedDiff = 4;
			else return makeRpcError("INVALID_ARGS", "Unknown difficulty: " + diffParam.String());
		}

		// Parse optional bonus index (default 0 if bonuses exist)
		std::optional<int> parsedBonus;
		const auto & bonuses = targetScen.travelOptions.bonusesToChoose;
		const JsonNode & bonusParam = params["bonus"];
		if(bonusParam.isNumber())
		{
			const int b = static_cast<int>(bonusParam.Integer());
			if(b < 0 || b >= static_cast<int>(bonuses.size()))
				return makeRpcError("INVALID_ARGS", "bonus index " + std::to_string(b) + " out of range (0.." + std::to_string(bonuses.empty() ? 0 : bonuses.size() - 1) + ")");
			parsedBonus = b;
		}
		else if(!bonuses.empty())
		{
			parsedBonus = 0;
		}

		if(GAME->server().inGame())
		{
			GAME->server().endGameplay();
			onGameEnded();
		}
		else if(GAME->server().inLobbyRoom())
		{
			GAME->server().sendClientDisconnecting();
		}

		GAME->server().startCampaignDirect(resolvedFile, resolvedSet, resolvedScenario, parsedDiff, parsedBonus);

		JsonNode out;
		out["ok"].Bool() = true;
		out["starting"].String() = resolvedFile;
		out["campaign"].String() = camp->getNameTranslated(&translator);
		if(!resolvedSet.empty())
			out["campaign_set"].String() = resolvedSet;
		out["scenario_id"].Integer() = resolvedScenario->getNum();
		out["scenario"].String() = getScenarioDisplayName(*resolvedScenario);
		out["difficulty"].String() = difficultyToString(static_cast<uint8_t>(parsedDiff.value_or(targetScen.difficulty)));
		out["player_selected_difficulty"].Bool() = camp->playerSelectedDifficulty();
		if(parsedBonus)
			out["bonus_index"].Integer() = *parsedBonus;
		return out;
	}

	if(method == "setup.save_game")
	{
		auto * pi = activePlayerInterface();
		if(!pi || !pi->cb)
			return makeRpcError("NOT_IN_GAME", "No active game to save");

		auto toLowerStr = [](std::string s) {
			std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		};

		std::string rawName = params["path"].isString() && !params["path"].String().empty()
			? params["path"].String()
			: (params["name"].isString() && !params["name"].String().empty()
				? params["name"].String()
				: "mcp_save");
		std::replace(rawName.begin(), rawName.end(), '\\', '/');

		// Strip any save extension if provided
		const std::string lowerRaw = toLowerStr(rawName);
		for(const char * ext : {".vsgm1", ".vcgm1", ".vgm1", ".vmgm1"})
		{
			const size_t elen = std::strlen(ext);
			if(lowerRaw.size() > elen && lowerRaw.compare(lowerRaw.size() - elen, elen, ext) == 0)
			{
				rawName.resize(rawName.size() - elen);
				break;
			}
		}

		std::string saveUri;
		if(toLowerStr(rawName).rfind("saves/", 0) == 0)
		{
			saveUri = "Saves/" + rawName.substr(6);
		}
		else if(rawName.find('/') != std::string::npos)
		{
			saveUri = "Saves/" + rawName;
		}
		else if(pi->cb->getStartInfo() && pi->cb->getMapHeader())
		{
			saveUri = SavegamePath::getPath(*pi->cb->getStartInfo(), *pi->cb->getMapHeader(), rawName);
		}
		else
		{
			saveUri = "Saves/" + rawName;
		}

		pi->cb->save(saveUri, false);

		JsonNode out;
		out["ok"].Bool() = true;
		out["uri"].String() = saveUri;
		out["path"].String() = saveUri;
		const size_t slashPos = saveUri.find_last_of('/');
		out["name"].String() = (slashPos == std::string::npos) ? saveUri : saveUri.substr(slashPos + 1);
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
