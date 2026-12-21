/*
 * RetailAdventureAI.cpp, part of VCMI engine
 *
 * VCMI CAdventureAI implementation backed by the ported retail HoMM3
 * adventure AI (Shadow-State Adapter), paired with RetailBattleAI.
 */
#include "StdInc.h"
#include "RetailAdventureAI.h"
#include "RetailBattleAI.h"

#include "lib/AsyncRunner.h"
#include "lib/CPlayerState.h"
#include "lib/CThreadHelper.h"
#include "lib/UnlockGuard.h"
#include "lib/battle/BattleStateInfoForRetreat.h"
#include "lib/battle/CPlayerBattleCallback.h"
#include "lib/callback/CCallback.h"
#include "lib/constants/EntityIdentifiers.h"
#include "lib/entities/artifact/CArtifact.h"
#include "lib/gameState/CGameState.h"
#include "lib/gameState/EVictoryLossCheckResult.h"
#include "lib/mapObjects/CGCreature.h"
#include "lib/mapObjects/CGDwelling.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGMarket.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/mapObjects/CRewardableObject.h"
#include "lib/mapObjects/MiscObjects.h"
#include "lib/mapObjects/Quest.h"
#include "lib/networkPacks/PacksForServer.h"
#include "lib/serializer/CTypeList.h"

#include <algorithm>

namespace RetailAI
{

using namespace shadow;

// ============================================================================
// RetailAIStatus
// ============================================================================

RetailAIStatus::RetailAIStatus(std::atomic<bool> & cancelFlag)
	: cancelFlag(cancelFlag)
{
}

void RetailAIStatus::setBattle(RetailBattleState bs)
{
	std::unique_lock<std::mutex> lock(mx);
	battle = bs;
	cv.notify_all();
}

RetailBattleState RetailAIStatus::getBattle()
{
	std::unique_lock<std::mutex> lock(mx);
	return battle;
}

void RetailAIStatus::setMove(bool ongoing)
{
	std::unique_lock<std::mutex> lock(mx);
	ongoingHeroMovement = ongoing;
	cv.notify_all();
}

void RetailAIStatus::addQuestion(QuestionID id, std::string description)
{
	if(id == QuestionID::NONE || id.getNum() < 0)
		return;
	std::unique_lock<std::mutex> lock(mx);
	remainingQuestions[id] = std::move(description);
	cv.notify_all();
}

void RetailAIStatus::removeQuestion(QuestionID id)
{
	std::unique_lock<std::mutex> lock(mx);
	remainingQuestions.erase(id);
	cv.notify_all();
}

void RetailAIStatus::attemptedAnsweringQuestion(QuestionID questionID, int answerRequestID)
{
	std::unique_lock<std::mutex> lock(mx);
	if(remainingQuestions.count(questionID))
		requestToQuestionID[answerRequestID] = questionID;
}

void RetailAIStatus::receivedAnswerConfirmation(int answerRequestID, int result)
{
	std::unique_lock<std::mutex> lock(mx);
	auto it = requestToQuestionID.find(answerRequestID);
	if(it == requestToQuestionID.end())
		return;
	QuestionID q = it->second;
	requestToQuestionID.erase(it);
	if(result)
	{
		remainingQuestions.erase(q);
		cv.notify_all();
	}
}

void RetailAIStatus::heroVisit(const CGObjectInstance * obj, bool started)
{
	std::unique_lock<std::mutex> lock(mx);
	if(started)
	{
		objectsBeingVisited.push_back(obj ? obj->id : ObjectInstanceID::NONE);
	}
	else if(!objectsBeingVisited.empty())
	{
		objectsBeingVisited.pop_back();
	}
	cv.notify_all();
}

ObjectInstanceID RetailAIStatus::getCurrentVisitedObject()
{
	std::unique_lock<std::mutex> lock(mx);
	return objectsBeingVisited.empty() ? ObjectInstanceID::NONE : objectsBeingVisited.back();
}

void RetailAIStatus::startedTurn()
{
	std::unique_lock<std::mutex> lock(mx);
	havingTurn = true;
	cv.notify_all();
}

void RetailAIStatus::madeTurn()
{
	std::unique_lock<std::mutex> lock(mx);
	havingTurn = false;
	cv.notify_all();
}

bool RetailAIStatus::haveTurn()
{
	std::unique_lock<std::mutex> lock(mx);
	return havingTurn;
}

void RetailAIStatus::waitTillFree()
{
	std::unique_lock<std::mutex> lock(mx);
	while(!cancelFlag.load(std::memory_order_relaxed)
		&& (battle != RetailBattleState::NO_BATTLE
			|| !remainingQuestions.empty()
			|| !objectsBeingVisited.empty()
			|| ongoingHeroMovement))
	{
		cv.wait_for(lock, std::chrono::milliseconds(10));
	}
}

void RetailAIStatus::notifyAll()
{
	cv.notify_all();
}

// ============================================================================
// RetailAdventureAI
// ============================================================================

RetailAdventureAI::RetailAdventureAI()
	: asyncTasks(std::make_unique<AsyncRunner>())
	, status(session.cancelFlag)
{
}

RetailAdventureAI::~RetailAdventureAI()
{
	finish();
}

std::string RetailAdventureAI::getBattleAIName() const
{
	return "RetailBattleAI";
}

void RetailAdventureAI::initGameInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CCallback> callback)
{
	env = std::move(ENV);
	cbc = callback;
	cc = std::move(callback);
	playerID = cc->getPlayerID().value();
	cc->waitTillRealize = true;

	session.cancelFlag.store(false, std::memory_order_relaxed);
	session.ctx.rngState = 0x13572468u ^ (static_cast<uint32_t>(playerID.getNum()) * 2654435761u);
	session.mapExamined = false;

	RetailAdventureAdapter::loadLocalState(*cc, playerID, session);
}

void RetailAdventureAI::finish()
{
	session.cancelFlag.store(true, std::memory_order_relaxed);
	status.notifyAll();
	if(asyncTasks)
	{
		asyncTasks->wait();
		asyncTasks.reset();
	}
}

void RetailAdventureAI::waitTillFree()
{
	auto unlock = vstd::makeUnlockSharedGuard(CGameState::mutex);
	status.waitTillFree();
}

void RetailAdventureAI::answerQuestion(QuestionID questionID, int selection) const
{
	if(questionID != QuestionID::NONE && questionID.getNum() >= 0 && cc)
		cc->selectionMade(selection, questionID);
}

void RetailAdventureAI::executeActionAsync(const std::string & description, const std::function<void()> & whatToDo)
{
	if(!asyncTasks)
		return;
	asyncTasks->run([description, whatToDo]() noexcept
	{
		ScopedThreadName guard("RetailAI::" + description);
		std::shared_lock gsLock(CGameState::mutex);
		try
		{
			whatToDo();
		}
		catch(const std::exception & e)
		{
			logAi->warn("RetailAdventureAI async task %s caught exception: %s", description, e.what());
		}
	});
}

void RetailAdventureAI::yourTurn(QuestionID questionID)
{
	status.addQuestion(questionID, "YourTurn");
	executeActionAsync("yourTurn", [this, questionID]() { answerQuestion(questionID, 0); });
	status.startedTurn();

	if(!asyncTasks)
		return;

	asyncTasks->run([this]()
	{
		ScopedThreadName guard("RetailAI::makeTurn");
		status.waitTillFree();
		makeTurn();
	});
}

void RetailAdventureAI::makeTurn()
{
	if(session.cancelFlag.load(std::memory_order_relaxed))
		return;

	std::shared_lock gsLock(CGameState::mutex);
	if(!cc || cc->getPlayerStatus(playerID) != EPlayerStatus::INGAME)
		return;

	try
	{
		VCMIAdventureActionSink sink(
			*cc,
			playerID,
			session,
			[this]() { waitTillFree(); },
			[this](ObjectInstanceID objId)
			{
				std::lock_guard<std::mutex> lk(pendingMutex);
				pendingSelectedObject = objId;
			},
			[this](ObjectInstanceID exitId, int3 exitPos)
			{
				std::lock_guard<std::mutex> lk(pendingMutex);
				pendingTeleportExit = exitId;
				pendingTeleportPos = exitPos;
			},
			[this](ObjectInstanceID heroId)
			{
				std::lock_guard<std::mutex> lk(pendingMutex);
				activeHeroId = heroId;
			});

		session.bindContext(&sink);
		ScopedRetailContext scope(session.ctx);

		RetailAdventureAdapter::syncFromVCMI(*cc, playerID, session);

		if(!session.mapExamined)
		{
			aiInitializeContextPlayers();
			aiExamineMap();
			session.mapExamined = true;
		}

		session.phil.doAI(playerID.getNum());

		session.capturePersistentState();
		RetailAdventureAdapter::saveLocalState(*cc, playerID, session);
	}
	catch(const std::exception & e)
	{
		logAi->warn("RetailAdventureAI::makeTurn caught exception: %s", e.what());
	}

	if(!session.cancelFlag.load(std::memory_order_relaxed))
		endTurn();
}

void RetailAdventureAI::endTurn()
{
	waitTillFree();
	if(!cc || session.cancelFlag.load(std::memory_order_relaxed))
		return;
	if(cc->getPlayerStatus(playerID) != EPlayerStatus::INGAME)
		return;

	for(int attempt = 0; attempt < 16 && !session.cancelFlag.load(std::memory_order_relaxed); ++attempt)
	{
		lastEndTurnRejected.store(false, std::memory_order_relaxed);
		cc->endTurn();
		if(!lastEndTurnRejected.load(std::memory_order_relaxed))
			break;
		waitTillFree();
	}
}

// ============================================================================
// Blocking Callbacks (each evaluates on an isolated snapshot to avoid deadlocks)
// ============================================================================

void RetailAdventureAI::heroGotLevel(
	const CGHeroInstance * hero,
	PrimarySkill /*pskill*/,
	const std::vector<SecondarySkill> & skills,
	bool /*moreLevelsFollow*/,
	QuestionID questionID)
{
	status.addQuestion(questionID, "HeroGotLevel");
	ObjectInstanceID heroId = hero ? hero->id : ObjectInstanceID::NONE;

	executeActionAsync("heroGotLevel", [this, heroId, skills, questionID]()
	{
		int sel = 0;
		const CGHeroInstance * h = cc ? cc->getHero(heroId) : nullptr;
		if(h && skills.size() >= 2)
		{
			RetailAdventureSession localSession;
			localSession.bindContext(nullptr);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h);
			int sid = localSession.getShadowHeroId(heroId);
			if(const shadow::hero * sh = localSession.gameState.getHero(sid))
			{
				TSecondarySkill s0 = (skills[0].getNum() >= 0 && skills[0].getNum() < kNumSecSkills)
					? static_cast<TSecondarySkill>(skills[0].getNum()) : eSecSkillInvalid;
				TSecondarySkill s1 = (skills[1].getNum() >= 0 && skills[1].getNum() < kNumSecSkills)
					? static_cast<TSecondarySkill>(skills[1].getNum()) : eSecSkillInvalid;
				if(s0 != eSecSkillInvalid && s1 != eSecSkillInvalid)
				{
					TSecondarySkill picked = aiChooseSecondarySkill(sh, s0, s1, 1);
					for(int i = 0; i < static_cast<int>(skills.size()); ++i)
					{
						if(skills[i].getNum() == static_cast<int>(picked))
						{
							sel = i;
							break;
						}
					}
				}
			}
		}
		answerQuestion(questionID, sel);
	});
}

void RetailAdventureAI::commanderGotLevel(
	const CCommanderInstance * /*commander*/,
	std::vector<ui32> /*skills*/,
	bool /*moreLevelsFollow*/,
	QuestionID questionID)
{
	status.addQuestion(questionID, "CommanderGotLevel");
	executeActionAsync("commanderGotLevel", [this, questionID]() { answerQuestion(questionID, 0); });
}

void RetailAdventureAI::showBlockingDialog(
	const std::string & /*text*/,
	const std::vector<Component> & components,
	QuestionID questionID,
	const int /*soundID*/,
	bool selection,
	bool cancel,
	bool /*safeToAutoaccept*/)
{
	status.addQuestion(questionID, "BlockingDialog");
	ObjectInstanceID visitedId = status.getCurrentVisitedObject();
	ObjectInstanceID curHeroId;
	{
		std::lock_guard<std::mutex> lk(pendingMutex);
		curHeroId = activeHeroId;
	}

	// Prevent repeatable seer-hut infinite loops within a single visit
	bool repeatedSeerOffer = false;
	if(cc)
	{
		if(const auto * visitedObj = cc->tryGetObj(visitedId); visitedObj && visitedObj->asQuestSource())
		{
			const Quest * q = visitedObj->asQuestSource()->getActiveQuest();
			if(q && !questsOfferedThisVisit.insert(q).second)
				repeatedSeerOffer = true;
		}
	}

	executeActionAsync("showBlockingDialog", [this, components, questionID, selection, cancel, visitedId, curHeroId, repeatedSeerOffer]()
	{
		if(repeatedSeerOffer)
		{
			answerQuestion(questionID, 0);
			return;
		}

		const CGHeroInstance * h = (cc && curHeroId.hasValue()) ? cc->getHero(curHeroId) : nullptr;
		if(!h && cc)
		{
			auto heroes = cc->getHeroesInfo();
			if(!heroes.empty())
				h = heroes.front();
		}
		const CGObjectInstance * visitedObj = (cc && visitedId.hasValue()) ? cc->tryGetObj(visitedId) : nullptr;

		// Build isolated retail shadow snapshot for structured decision-making
		RetailAdventureSession localSession;
		localSession.bindContext(nullptr);
		ScopedRetailContext scope(localSession.ctx);
		if(cc)
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h);

		int sid = h ? localSession.getShadowHeroId(h->id) : -1;
		shadow::hero * sh = localSession.gameState.getHero(sid);

		// 1. Multi-option selection dialogs (Treasure Chest, Sea Chest, School of Magic, School of War, etc.)
		if(selection && !components.empty())
		{
			int sel = static_cast<int>(components.size());

			if(sh && components.size() == 2)
			{
				// Treasure Chest / Sea Chest: Resource (gold) vs Experience
				if(components[0].type == ComponentType::RESOURCE && components[1].type == ComponentType::EXPERIENCE)
				{
					int resType = std::clamp<int>(components[0].subType.as<GameResID>().getNum(), 0, NUM_RESOURCES - 1);
					int amount = components[0].value.value_or(0);
					int expAmt = components[1].value.value_or(0);
					unsigned char takeResource = aiChooseResourceOrExperience(
						sh, static_cast<EGameResource>(resType), amount, expAmt);
					sel = takeResource ? 1 : 2;
				}
				// School of Magic: Spell Power vs Knowledge
				else if(components[0].type == ComponentType::PRIM_SKILL && components[1].type == ComponentType::PRIM_SKILL)
				{
					PrimarySkill p0 = components[0].subType.as<PrimarySkill>();
					PrimarySkill p1 = components[1].subType.as<PrimarySkill>();
					if((p0 == PrimarySkill::SPELL_POWER && p1 == PrimarySkill::KNOWLEDGE)
						|| (p0 == PrimarySkill::KNOWLEDGE && p1 == PrimarySkill::SPELL_POWER))
					{
						TPrimarySkill picked = aiChooseMagicSkill(sh);
						sel = (static_cast<int>(picked) == p0.getNum()) ? 1 : 2;
					}
					else if(p0 == PrimarySkill::ATTACK && p1 == PrimarySkill::DEFENSE)
					{
						// School of War: Attack vs Defense (prefer lower / higher leverage)
						sel = (sh->getPrimarySkill(ePriSkillAttack) <= sh->getPrimarySkill(ePriSkillDefense)) ? 1 : 2;
					}
				}
			}

			answerQuestion(questionID, sel);
			return;
		}

		// 2. Yes/No confirmation dialogs (!selection && cancel)
		if(!selection && cancel)
		{
			bool accept = true;

			if(visitedObj && sh)
			{
				// Wandering monsters: join / bribe / pursue fleeing
				if(const auto * cr = dynamic_cast<const CGCreature *>(visitedObj))
				{
					TCreatureType ctype = static_cast<TCreatureType>(std::clamp(cr->getCreatureID().getNum(), 0, kNumCreatureTypes - 1));
					short amount = static_cast<short>(std::min<int64_t>(cr->getJoiningAmount(), 32000));
					int bribeGold = 0;
					for(const auto & comp : components)
					{
						if(comp.type == ComponentType::RESOURCE && comp.subType.as<GameResID>() == EGameResID::GOLD)
							bribeGold = comp.value.value_or(0);
					}
					int3 cpos = cr->visitablePos();
					NewmapCell * cell = localSession.gameState.getCell(type_point(cpos.x, cpos.y, cpos.z));
					if(bribeGold > 0)
					{
						accept = aiBribeMonsters(sh, cell, ctype, amount, bribeGold) != 0;
					}
					else
					{
						// Check if free join is offered or fleeing pursuit
						armyGroup joinGrp;
						joinGrp.add(ctype, amount, -1);
						type_AI_creature_swapper swapper;
						long swapVal = swapper.getSwapValue(sh, &joinGrp, nullptr, sh->isWieldingArtifact(ARTIFACT_ANGELIC_ALLIANCE) ? 1 : 0);
						accept = (swapVal >= 0);
					}
				}
				// Sirens
				else if(visitedObj->ID == Obj::SIRENS)
				{
					accept = aiVisitSirens(sh, sh->m_army) > 0;
				}
				// Tree of Knowledge, School of War/Magic, Artifact, Bank, Seer Hut, etc.
				else
				{
					int3 vpos = visitedObj->visitablePos();
					long moveCost = 0;
					long val = aiValueOfEvent(sh, type_point(vpos.x, vpos.y, vpos.z), moveCost);
					if(visitedObj->ID == Obj::BORDERGUARD || visitedObj->ID == Obj::QUEST_GUARD)
						accept = true;
					else
						accept = (val >= 0);
				}
			}

			answerQuestion(questionID, accept ? 1 : 0);
			return;
		}

		// Plain OK dialog
		answerQuestion(questionID, 0);
	});
}

void RetailAdventureAI::showGarrisonDialog(
	const CArmedInstance * up,
	const CGHeroInstance * down,
	QuestionID questionID,
	const MetaString & /*customTitle*/)
{
	status.addQuestion(questionID, "GarrisonDialog");
	ObjectInstanceID upId = up ? up->id : ObjectInstanceID::NONE;
	ObjectInstanceID downId = down ? down->id : ObjectInstanceID::NONE;

	executeActionAsync("showGarrisonDialog", [this, upId, downId, questionID]()
	{
		const auto * upObj = dynamic_cast<const CArmedInstance *>(cc ? cc->getObjInstance(upId) : nullptr);
		const CGHeroInstance * heroObj = cc ? cc->getHero(downId) : nullptr;

		if(upObj && heroObj && !upObj->isLocked() && heroObj->tempOwner == playerID
			&& (upObj->tempOwner == PlayerColor::UNFLAGGABLE || upObj->tempOwner == playerID))
		{
			RetailAdventureSession localSession;
			VCMIAdventureActionSink sink(*cc, playerID, localSession, nullptr);
			localSession.bindContext(&sink);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, heroObj);

			int sid = localSession.getShadowHeroId(heroObj->id);
			shadow::hero * sh = localSession.gameState.getHero(sid);
			if(sh)
			{
				shadow::garrison tmpGar{};
				tmpGar.m_vcmiObjectId = upObj->id.getNum();
				tmpGar.m_playerOwner = static_cast<signed char>(playerID.getNum());
				tmpGar.m_removableTroops = true;
				RetailAdventureAdapter::populateShadowArmy(*upObj, tmpGar.m_garrisonArmy);

				aiEnterGarrison(sh, &tmpGar);
			}
		}

		answerQuestion(questionID, 0);
	});
}

void RetailAdventureAI::heroExchangeStarted(ObjectInstanceID hero1, ObjectInstanceID hero2, QuestionID question)
{
	status.addQuestion(question, "HeroExchange");

	executeActionAsync("heroExchangeStarted", [this, hero1, hero2, question]()
	{
		const CGHeroInstance * h1 = cc ? cc->getHero(hero1) : nullptr;
		const CGHeroInstance * h2 = cc ? cc->getHero(hero2) : nullptr;

		if(h1 && h2 && h1->tempOwner == playerID && h2->tempOwner == playerID)
		{
			RetailAdventureSession localSession;
			VCMIAdventureActionSink sink(*cc, playerID, localSession, nullptr);
			localSession.bindContext(&sink);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h1);

			shadow::hero * sh1 = localSession.gameState.getHero(localSession.getShadowHeroId(hero1));
			shadow::hero * sh2 = localSession.gameState.getHero(localSession.getShadowHeroId(hero2));
			if(sh1 && sh2)
				aiFriendlyHeroMeeting(sh1, sh2);
		}

		answerQuestion(question, 0);
	});
}

void RetailAdventureAI::showUniversityWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID)
{
	status.addQuestion(questionID, "UniversityWindow");
	ObjectInstanceID marketId = market ? market->getObjInstanceID() : ObjectInstanceID::NONE;
	ObjectInstanceID visitorId = visitor ? visitor->id : ObjectInstanceID::NONE;

	executeActionAsync("showUniversityWindow", [this, marketId, visitorId, questionID]()
	{
		const auto * mObj = dynamic_cast<const IMarket *>(cc ? cc->getObjInstance(marketId) : nullptr);
		const CGHeroInstance * h = cc ? cc->getHero(visitorId) : nullptr;

		if(mObj && h && h->tempOwner == playerID)
		{
			RetailAdventureSession localSession;
			localSession.bindContext(nullptr);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h);

			shadow::hero * sh = localSession.gameState.getHero(localSession.getShadowHeroId(visitorId));
			if(sh)
			{
				auto items = mObj->availableItemsIds(EMarketMode::RESOURCE_SKILL);
				for(const auto & item : items)
				{
					SecondarySkill sk = item.as<SecondarySkill>();
					if(!sk.hasValue())
						continue;
					if(sk.getNum() < 0 || sk.getNum() >= kNumSecSkills)
						continue;
					if(h->getSecSkillLevel(sk) > 0 || !h->canLearnSkill())
						continue;

					int toGive = 2000;
					int toGet = 1;
					mObj->getOffer(EGameResID::GOLD, sk.getNum(), toGive, toGet, EMarketMode::RESOURCE_SKILL);
					if(cc->getResourceAmount(EGameResID::GOLD) < toGive)
						continue;

					if(wantsSkillForAI(sh, static_cast<TSecondarySkill>(sk.getNum()), 1))
					{
						cc->trade(marketId, EMarketMode::RESOURCE_SKILL, TradeItemSell(GameResID(EGameResID::GOLD)), item, 1, h);
						sh->giveSS(sk.getNum(), 1);
					}
				}
			}
		}

		answerQuestion(questionID, 0);
	});
}

void RetailAdventureAI::showMarketWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID)
{
	status.addQuestion(questionID, "MarketWindow");
	ObjectInstanceID marketId = market ? market->getObjInstanceID() : ObjectInstanceID::NONE;
	ObjectInstanceID visitorId = visitor ? visitor->id : ObjectInstanceID::NONE;

	executeActionAsync("showMarketWindow", [this, marketId, visitorId, questionID]()
	{
		const auto * bm = dynamic_cast<const CGBlackMarket *>(cc ? cc->getObjInstance(marketId) : nullptr);
		const CGHeroInstance * h = cc ? cc->getHero(visitorId) : nullptr;

		if(bm && h && h->tempOwner == playerID)
		{
			RetailAdventureSession localSession;
			localSession.bindContext(nullptr);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h);

			shadow::hero * sh = localSession.gameState.getHero(localSession.getShadowHeroId(visitorId));
			if(sh)
			{
				auto items = bm->availableItemsIds(EMarketMode::RESOURCE_ARTIFACT);
				for(const auto & item : items)
				{
					ArtifactID aid = item.as<ArtifactID>();
					if(!aid.hasValue())
						continue;
					if(aid.getNum() < 0 || aid.getNum() >= ARTIFACT_COUNT)
						continue;
					int toGive = 0;
					int toGet = 1;
					bm->getOffer(EGameResID::GOLD, aid.getNum(), toGive, toGet, EMarketMode::RESOURCE_ARTIFACT);
					if(toGive <= 0 || cc->getResourceAmount(EGameResID::GOLD) < toGive)
						continue;

					type_artifact art(static_cast<TArtifact>(aid.getNum()), -1);
					long val = aiGetValueOfArtifact(art, sh, 0, 1);
					if(val > toGive)
					{
						cc->trade(marketId, EMarketMode::RESOURCE_ARTIFACT, TradeItemSell(GameResID(EGameResID::GOLD)), item, 1, h);
					}
				}
			}
		}

		answerQuestion(questionID, 0);
	});
}

void RetailAdventureAI::showTavernWindow(const CGObjectInstance * /*object*/, const CGHeroInstance * /*visitor*/, QuestionID questionID)
{
	status.addQuestion(questionID, "TavernWindow");
	executeActionAsync("showTavernWindow", [this, questionID]() { answerQuestion(questionID, 0); });
}

void RetailAdventureAI::showRecruitmentDialog(const CGDwelling * dwelling, const CArmedInstance * dst, int /*level*/, QuestionID questionID)
{
	status.addQuestion(questionID, "RecruitmentDialog");
	ObjectInstanceID dwId = dwelling ? dwelling->id : ObjectInstanceID::NONE;
	ObjectInstanceID dstId = dst ? dst->id : ObjectInstanceID::NONE;

	executeActionAsync("showRecruitmentDialog", [this, dwId, dstId, questionID]()
	{
		const auto * dw = dynamic_cast<const CGDwelling *>(cc ? cc->getObjInstance(dwId) : nullptr);
		const auto * hero = dynamic_cast<const CGHeroInstance *>(cc ? cc->getObjInstance(dstId) : nullptr);

		if(dw && hero && hero->tempOwner == playerID)
		{
			RetailAdventureSession localSession;
			VCMIAdventureActionSink sink(*cc, playerID, localSession, nullptr);
			localSession.bindContext(&sink);
			ScopedRetailContext scope(localSession.ctx);
			RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, hero);

			shadow::hero * sh = localSession.gameState.getHero(localSession.getShadowHeroId(hero->id));
			auto it = localSession.vcmiToShadowGenerator.find(dw->id.getNum());
			if(sh && it != localSession.vcmiToShadowGenerator.end())
			{
				if(shadow::generator * gen = localSession.gameState.getGenerator(it->second))
					aiPurchaseCreatures(sh, gen);
			}
		}

		answerQuestion(questionID, 0);
	});
}

void RetailAdventureAI::showMapObjectSelectDialog(
	QuestionID questionID,
	const Component & /*icon*/,
	const MetaString & /*title*/,
	const MetaString & /*description*/,
	const std::vector<ObjectInstanceID> & objects)
{
	status.addQuestion(questionID, "MapObjectSelectDialog");
	ObjectInstanceID wanted;
	{
		std::lock_guard<std::mutex> lk(pendingMutex);
		wanted = pendingSelectedObject;
		pendingSelectedObject = ObjectInstanceID::NONE;
	}

	executeActionAsync("showMapObjectSelectDialog", [this, questionID, objects, wanted]()
	{
		if(wanted.hasValue() && vstd::contains(objects, wanted))
			answerQuestion(questionID, wanted.getNum());
		else if(cc)
			cc->sendQuestionAnswer(std::nullopt, questionID);
	});
}

void RetailAdventureAI::showTeleportDialog(
	const CGHeroInstance * /*hero*/,
	TeleportChannelID /*channel*/,
	TTeleportExitsList exits,
	bool impassable,
	QuestionID questionID)
{
	status.addQuestion(questionID, "TeleportDialog");
	int chosenExit = -1;
	if(!impassable && !exits.empty())
	{
		ObjectInstanceID wantExit;
		int3 wantPos(-1, -1, -1);
		{
			std::lock_guard<std::mutex> lk(pendingMutex);
			wantExit = pendingTeleportExit;
			wantPos = pendingTeleportPos;
		}
		if(wantExit.hasValue())
		{
			auto exact = std::make_pair(wantExit, wantPos);
			auto it = std::find(exits.begin(), exits.end(), exact);
			if(it != exits.end())
				chosenExit = static_cast<int>(std::distance(exits.begin(), it));
			else
			{
				auto byObj = std::find_if(exits.begin(), exits.end(), [&](const auto & e) { return e.first == wantExit; });
				if(byObj != exits.end())
					chosenExit = static_cast<int>(std::distance(exits.begin(), byObj));
			}
		}
		if(chosenExit < 0)
			chosenExit = 0;
	}

	executeActionAsync("showTeleportDialog", [this, questionID, chosenExit]()
	{
		answerQuestion(questionID, chosenExit);
	});
}

void RetailAdventureAI::showHillFortWindow(const CGObjectInstance * /*object*/, const CGHeroInstance * visitor)
{
	if(!visitor || visitor->tempOwner != playerID || !cc)
		return;
	ObjectInstanceID hid = visitor->id;
	executeActionAsync("showHillFortWindow", [this, hid]()
	{
		const CGHeroInstance * h = cc ? cc->getHero(hid) : nullptr;
		if(!h)
			return;
		RetailAdventureSession localSession;
		VCMIAdventureActionSink sink(*cc, playerID, localSession, nullptr);
		localSession.bindContext(&sink);
		ScopedRetailContext scope(localSession.ctx);
		RetailAdventureAdapter::syncFromVCMI(*cc, playerID, localSession, h);
		if(shadow::hero * sh = localSession.gameState.getHero(localSession.getShadowHeroId(hid)))
			aiVisitHillFort(sh);
	});
}

// ============================================================================
// Lifecycle Notifications & Battle Integration
// ============================================================================

void RetailAdventureAI::requestSent(const CPackForServer * pack, int requestID)
{
	if(const auto * reply = dynamic_cast<const QuestionAnswer *>(pack))
		status.attemptedAnsweringQuestion(reply->questionID, requestID);
}

void RetailAdventureAI::requestRealized(PackageApplied * pa)
{
	if(!pa)
		return;
	if(pa->packType == CTypeList::getInstance().getTypeID<EndTurn>(nullptr))
		lastEndTurnRejected.store(!pa->result, std::memory_order_relaxed);
	if(pa->packType == CTypeList::getInstance().getTypeID<QuestionAnswer>(nullptr))
		status.receivedAnswerConfirmation(pa->requestID, pa->result);
}

void RetailAdventureAI::playerBlocked(int reason, bool start)
{
	if(reason == PlayerBlocked::UPCOMING_BATTLE)
		status.setBattle(start ? RetailBattleState::UPCOMING_BATTLE : RetailBattleState::NO_BATTLE);
	else if(reason == PlayerBlocked::ONGOING_MOVEMENT)
		status.setMove(start);
}

void RetailAdventureAI::playerEndsTurn(PlayerColor player)
{
	if(player == playerID)
		status.madeTurn();
}

void RetailAdventureAI::heroVisit(const CGHeroInstance * /*visitor*/, const CGObjectInstance * visitedObj, bool start)
{
	if(start)
		questsOfferedThisVisit.clear();
	status.heroVisit(visitedObj, start);
}

void RetailAdventureAI::heroVisitsTown(const CGHeroInstance * hero, const CGTownInstance * town)
{
	if(!hero || !town || hero->tempOwner != playerID || town->tempOwner != playerID || !cc)
		return;
	// Town visit upgrades/purchases are orchestrated during makeTurn; no blocking dialog required
}

void RetailAdventureAI::heroMoved(const TryMoveHero & /*details*/, bool /*verbose*/)
{
}

void RetailAdventureAI::gameOver(PlayerColor player, const EVictoryLossCheckResult & victoryLossCheckResult)
{
	if(player == playerID && victoryLossCheckResult.loss())
	{
		session.ctx.gameOver = true;
		session.cancelFlag.store(true, std::memory_order_relaxed);
		status.notifyAll();
	}
}

void RetailAdventureAI::battleStart(
	const BattleID & battleID,
	const CCreatureSet * army1,
	const CCreatureSet * army2,
	int3 tile,
	const CGHeroInstance * hero1,
	const CGHeroInstance * hero2,
	BattleSide side,
	bool replayAllowed)
{
	status.setBattle(RetailBattleState::ONGOING_BATTLE);
	CAdventureAI::battleStart(battleID, army1, army2, tile, hero1, hero2, side, replayAllowed);

	// Wire retail adventure artifact valuation into the active RetailBattleAI instance
	if(auto * retailBattle = dynamic_cast<RetailBattleAI *>(battleAI.get()))
	{
		retailBattle->setArtifactValueHook([this](const shadow::type_artifact & art, long ownerPlayer) -> long
		{
			if(session.gameState.m_worldMap)
			{
				ScopedRetailContext advScope(session.ctx);
				return aiGetValueOfArtifactRetail(art, ownerPlayer);
			}
			return akArtifactTraits[std::clamp<int>(art.m_artifactId, 0, ARTIFACT_COUNT - 1)].m_cost / 2;
		});
	}
}

void RetailAdventureAI::battleEnd(const BattleID & battleID, const BattleResult * br, QuestionID questionID)
{
	status.setBattle(RetailBattleState::ENDING_BATTLE);
	CAdventureAI::battleEnd(battleID, br, questionID);

	if(questionID != QuestionID::NONE && cc && cc->getPlayerState(playerID)->isHuman())
	{
		status.addQuestion(questionID, "BattleEndConfirm");
		executeActionAsync("battleEnd", [this, questionID]() { answerQuestion(questionID, 0); });
	}
}

void RetailAdventureAI::battleResultsApplied()
{
}

void RetailAdventureAI::battleEnded()
{
	status.setBattle(RetailBattleState::NO_BATTLE);
}

std::optional<BattleAction> RetailAdventureAI::makeSurrenderRetreatDecision(
	const BattleID & battleID,
	const BattleStateInfoForRetreat & battleState)
{
	if(battleState.canFlee && battleState.isStalemate())
		return BattleAction::makeRetreat(battleState.ourSide);

	if(!battleState.ourHero || battleState.ourHero->patrol.patrolling)
		return std::nullopt;

	// RetailBattleAI already executes retail aiCheckRetreat inside doCompAI;
	// check tavern availability before allowing emergency retreat via adventure hook.
	if(battleState.canFlee && cc)
	{
		const CGTownInstance * besiegedTown = cc->getBattle(battleID)
			? cc->getBattle(battleID)->battleGetDefendedTown() : nullptr;
		bool hasTavern = false;
		for(const auto * t : cc->getTownsInfo())
		{
			if(t != besiegedTown && t->hasBuilt(BuildingID::TAVERN))
			{
				hasTavern = true;
				break;
			}
		}
		if(!hasTavern)
			return std::nullopt;
	}

	return std::nullopt;
}

} // namespace RetailAI
