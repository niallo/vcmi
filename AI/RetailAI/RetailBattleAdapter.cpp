/*
 * RetailBattleAdapter.cpp, part of VCMI engine
 *
 * Translates VCMI battle state into RetailAI::shadow structs and converts
 * retail combatManager mailbox orders back into validated VCMI BattleActions.
 */
#include "StdInc.h"
#include "RetailBattleAdapter.h"

#include "lib/CCreatureHandler.h"
#include "lib/CRandomGenerator.h"
#include "lib/CStack.h"
#include "lib/GameLibrary.h"
#include "lib/battle/BattleInfo.h"
#include "lib/battle/CObstacleInstance.h"
#include "lib/bonuses/Bonus.h"
#include "lib/bonuses/BonusList.h"
#include "lib/entities/artifact/CArtifact.h"
#include "lib/entities/artifact/CArtifactInstance.h"
#include "lib/gameState/InfoAboutArmy.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/spells/CSpellHandler.h"
#include "lib/spells/ISpellMechanics.h"
#include "lib/spells/Problem.h"

namespace RetailAI
{

using namespace shadow;

CombatSession::CombatSession()
{
	bindContext();
}

void CombatSession::bindContext()
{
	ctx.gamePtr = &gameState;
	ctx.combatManagerPtr = &combat;
	ctx.searchArrayPtr = &search;
	ctx.mapWidth = 36;
	ctx.mapHeight = 36;
	combat.m_armyGroups[0] = &sideArmyGroups[0];
	combat.m_armyGroups[1] = &sideArmyGroups[1];
}

namespace
{

int mapBattlefieldToMagicTerrain(BattleField bf)
{
	// Match VCMI standard H3 battlefield IDs to retail EMagicTerrain
	int id = bf.getNum();
	switch(id)
	{
	case 9:  return MAGIC_TERRAIN_MAGIC_PLAINS;
	case 10: return MAGIC_TERRAIN_CURSED_GROUND;
	case 11: return MAGIC_TERRAIN_HOLY_GROUND;
	case 12: return MAGIC_TERRAIN_EVIL_FOG;
	case 13: return MAGIC_TERRAIN_CLOVER_FIELD;
	case 14: return MAGIC_TERRAIN_LUCID_POOLS;
	case 15: return MAGIC_TERRAIN_FIERY_FIELDS;
	case 16: return MAGIC_TERRAIN_ROCKLANDS;
	case 17: return MAGIC_TERRAIN_MAGIC_CLOUDS;
	default: return MAGIC_TERRAIN_INVALID;
	}
}

int mapVCMITerrainToRetail(TerrainId t)
{
	int id = t.getNum();
	if(id >= 0 && id < kNumTerrainTypes)
		return id;
	return eTerrainSand;
}

int mapVCMIArtSlotToRetail(ArtifactPosition pos)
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

void populateShadowHero(const CGHeroInstance * vcmiHero, shadow::hero & dst)
{
	dst = shadow::hero();
	if(!vcmiHero)
		return;

	int hid = vcmiHero->getHeroTypeID().getNum();
	dst.m_id = (hid >= 0 && hid < HERO_COUNT) ? hid : 0;
	int owner = vcmiHero->getOwner().getNum();
	dst.m_owner = (owner >= 0 && owner < NUM_PLAYERS) ? static_cast<signed char>(owner) : -1;
	dst.m_mana = static_cast<short>(vcmiHero->mana);
	dst.m_experience = static_cast<int>(vcmiHero->exp);
	dst.m_level = static_cast<short>(vcmiHero->level);

	dst.m_stats[PRIMARY_SKILL_ATTACK] = static_cast<signed char>(std::clamp(vcmiHero->getPrimSkillLevel(PrimarySkill::ATTACK), 0, 99));
	dst.m_stats[PRIMARY_SKILL_DEFENSE] = static_cast<signed char>(std::clamp(vcmiHero->getPrimSkillLevel(PrimarySkill::DEFENSE), 0, 99));
	dst.m_stats[PRIMARY_SKILL_SPELL_POWER] = static_cast<signed char>(std::clamp(vcmiHero->getPrimSkillLevel(PrimarySkill::SPELL_POWER), 0, 99));
	dst.m_stats[PRIMARY_SKILL_KNOWLEDGE] = static_cast<signed char>(std::clamp(vcmiHero->getPrimSkillLevel(PrimarySkill::KNOWLEDGE), 0, 99));

	for(int sk = 0; sk < kNumSecSkills; ++sk)
		dst.m_skillLevel[sk] = static_cast<signed char>(std::clamp<int>(vcmiHero->getSecSkillLevel(SecondarySkill(sk)), 0, 3));

	for(const auto & [slotPos, slotInfo] : vcmiHero->artifactsWorn)
	{
		if(!slotInfo.getArt() || slotInfo.locked)
			continue;
		int rSlot = mapVCMIArtSlotToRetail(slotPos);
		int artNum = slotInfo.getArt()->getTypeId().getNum();
		if(rSlot >= 0 && rSlot < kNumAllArtifactSlots && artNum >= 0 && artNum < ARTIFACT_COUNT)
		{
			dst.m_equipped[rSlot].m_artifactId = static_cast<TArtifact>(artNum);
			if(artNum == ARTIFACT_SPELL_SCROLL && slotInfo.getArt()->getScrollSpellID().hasValue())
				dst.m_equipped[rSlot].m_extra = slotInfo.getArt()->getScrollSpellID().getNum();
		}
	}

	int bpIdx = 0;
	for(const auto & slotInfo : vcmiHero->artifactsInBackpack)
	{
		if(bpIdx >= HERO_BACKPACK_CAPACITY)
			break;
		if(!slotInfo.getArt())
			continue;
		int artNum = slotInfo.getArt()->getTypeId().getNum();
		if(artNum >= 0 && artNum < ARTIFACT_COUNT)
			dst.m_backpack[bpIdx++].m_artifactId = static_cast<TArtifact>(artNum);
	}

	if(vcmiHero->hasSpellbook())
		dst.m_equipped[eArtifactSlotSpellbook].m_artifactId = ARTIFACT_SPELLBOOK;

	for(int sp = 0; sp < kNumSpells; ++sp)
	{
		const CSpell * spObj = ::SpellID(sp).toSpell();
		if(spObj && vcmiHero->canCastThisSpell(spObj))
			dst.m_availableSpells[sp] = 1;
	}

	for(int slot = 0; slot < ARMY_GROUP_SLOT_COUNT; ++slot)
	{
		const auto * stackInst = vcmiHero->getStackPtr(SlotID(slot));
		if(stackInst && stackInst->getCount() > 0)
		{
			dst.m_army.m_armies[slot] = stackInst->getCreatureID().getNum();
			dst.m_army.m_numTroops[slot] = stackInst->getCount();
		}
	}
}

void populateShadowTown(const CGTownInstance * vcmiTown, shadow::town & dst)
{
	dst = shadow::town();
	if(!vcmiTown)
		return;
	int faction = vcmiTown->getFactionID().getNum();
	dst.m_type = (faction >= 0 && faction < TOWN_TYPE_COUNT) ? static_cast<char>(faction) : TOWN_CASTLE;
	int owner = vcmiTown->getOwner().getNum();
	dst.m_owner = (owner >= 0 && owner < NUM_PLAYERS) ? static_cast<signed char>(owner) : -1;

	dst.m_legalBuildings = (1LL << MAX_BUILDING_TYPE) - 1;
	for(const auto & bid : vcmiTown->getBuildings())
	{
		int num = bid.getNum();
		if(num >= 0 && num < MAX_BUILDING_TYPE)
		{
			dst.m_populationMask |= g_bitNumber[num];
			dst.m_fullBuildingMask |= g_bitNumber[num];
		}
	}
}

void populateActiveSpells(const CStack * st, shadow::army & dst)
{
	// Gather active spell bonuses from SPELL_EFFECT bonuses
	auto spellBonuses = st->getBonuses(Selector::sourceType()(BonusSource::SPELL_EFFECT));
	for(const auto & bonus : *spellBonuses)
	{
		if(!bonus)
			continue;
		auto spId = bonus->sid.as<SpellWithMasteryID>().getSpellID();
		if(!spId.hasValue())
			continue;
		int id = spId.getNum();
		if(id < 0 || id >= kNumSpellsAndCreatureEffects)
			continue;

		int turns = bonus->turnsRemain > 0 ? bonus->turnsRemain : 1;
		if(turns > dst.m_spellInfluence[id])
		{
			if(dst.m_spellInfluence[id] == 0)
			{
				dst.m_numSpellInfluences++;
				dst.m_spellInfluenceQueue.push_back(id);
			}
			dst.m_spellInfluence[id] = turns;
		}
		int val = bonus->val;

		switch(id)
		{
		case SPELL_BLESS:
			if(bonus->type == BonusType::ALWAYS_MAXIMUM_DAMAGE)
				dst.m_blessAmount = std::max(dst.m_blessAmount, val);
			break;
		case SPELL_CURSE:
			if(bonus->type == BonusType::ALWAYS_MINIMUM_DAMAGE)
				dst.m_curseAmount = std::max(dst.m_curseAmount, val);
			break;
		case SPELL_BLOODLUST:
			if(bonus->type == BonusType::PRIMARY_SKILL)
				dst.m_bloodlustAmount = std::max(dst.m_bloodlustAmount, val);
			break;
		case SPELL_PRECISION:
			if(bonus->type == BonusType::PRIMARY_SKILL)
				dst.m_precisionAmount = std::max(dst.m_precisionAmount, val);
			break;
		case SPELL_WEAKNESS:
			if(bonus->type == BonusType::PRIMARY_SKILL)
				dst.m_weaknessPenalty = std::max(dst.m_weaknessPenalty, std::abs(val));
			break;
		case SPELL_STONE_SKIN:
			if(bonus->type == BonusType::PRIMARY_SKILL)
				dst.m_toughskinBonus = std::max(dst.m_toughskinBonus, val);
			break;
		case SPELL_PRAYER:
			if(bonus->type == BonusType::PRIMARY_SKILL)
				dst.m_prayerBonus = std::max(dst.m_prayerBonus, val);
			break;
		case SPELL_HASTE:
			if(bonus->type == BonusType::STACKS_SPEED)
				dst.m_tailwindBonus = std::max(dst.m_tailwindBonus, val);
			break;
		case SPELL_SLOW:
			if(bonus->type == BonusType::STACKS_SPEED)
				dst.m_slowFactor = std::clamp(1.0f + val / 100.0f, 0.25f, 1.0f);
			break;
		case SPELL_SHIELD:
			if(bonus->type == BonusType::GENERAL_DAMAGE_REDUCTION)
				dst.m_shieldFactor = std::clamp(1.0f - val / 100.0f, 0.5f, 1.0f);
			break;
		case SPELL_AIR_SHIELD:
			if(bonus->type == BonusType::GENERAL_DAMAGE_REDUCTION)
				dst.m_airShieldFactor = std::clamp(1.0f - val / 100.0f, 0.5f, 1.0f);
			break;
		case SPELL_FIRE_SHIELD:
			dst.m_fireShieldStrength = std::max(dst.m_fireShieldStrength, val > 0 ? val / 100.0f : 0.2f);
			break;
		case SPELL_PROTECTION_FROM_AIR:
			dst.m_protectionFromAirFactor = std::clamp(1.0f - val / 100.0f, 0.25f, 1.0f);
			break;
		case SPELL_PROTECTION_FROM_FIRE:
			dst.m_protectionFromFireFactor = std::clamp(1.0f - val / 100.0f, 0.25f, 1.0f);
			break;
		case SPELL_PROTECTION_FROM_WATER:
			dst.m_protectionFromWaterFactor = std::clamp(1.0f - val / 100.0f, 0.25f, 1.0f);
			break;
		case SPELL_PROTECTION_FROM_EARTH:
			dst.m_protectionFromEarthFactor = std::clamp(1.0f - val / 100.0f, 0.25f, 1.0f);
			break;
		case SPELL_ANTI_MAGIC:
			dst.m_antiMagicSpellLevel = std::max(dst.m_antiMagicSpellLevel, val + 1);
			break;
		case SPELL_MAGIC_MIRROR:
			dst.m_backlashChance = std::max(dst.m_backlashChance, static_cast<unsigned int>(std::max(0, val)));
			break;
		case SPELL_SLAYER:
			dst.m_slayerLevel = std::max(dst.m_slayerLevel, val);
			break;
		case SPELL_FRENZY:
			dst.m_frenzyFactor = std::max(dst.m_frenzyFactor, val / 100.0f);
			break;
		case SPELL_FORGETFULNESS:
			dst.m_forgetfulnessLevel = std::max(dst.m_forgetfulnessLevel, val >= 1 ? 2 : 1);
			break;
		case SPELL_BLIND:
			dst.m_blindFactor = 0.5f;
			break;
		case SPELL_POISON:
			dst.m_poisonPenalty = std::clamp(1.0f + val / 100.0f, 0.5f, 1.0f);
			break;
		case SPELL_DISEASE:
			if(bonus->type == BonusType::PRIMARY_SKILL)
			{
				dst.m_diseaseAttackPenalty = std::max(dst.m_diseaseAttackPenalty, std::abs(val));
				dst.m_diseaseDefensePenalty = std::max(dst.m_diseaseDefensePenalty, std::abs(val));
			}
			break;
		default:
			break;
		}
	}

	// Also mark activeSpells() in case a spell has no direct duration bonus
	for(const auto & swm : st->activeSpells())
	{
		int id = swm.getSpellID().getNum();
		if(id >= 0 && id < kNumSpellsAndCreatureEffects)
		{
			if(dst.m_spellInfluence[id] == 0)
			{
				dst.m_spellInfluence[id] = 1;
				dst.m_numSpellInfluences++;
				dst.m_spellInfluenceQueue.push_back(id);
			}
			dst.m_spellLevel[id] = std::max(dst.m_spellLevel[id], static_cast<int>(swm.getMastery()));
		}
	}
}

void populateShadowArmy(const CStack * st, int sideIdx, int slotIdx, const CBattleInfoCallback & cb, shadow::army & dst)
{
	dst.initClean();
	dst.group = sideIdx;
	dst.index = slotIdx;
	dst.vcmiUnitId = st->unitId();

	int creNum = st->creatureId().getNum();
	dst.m_creatureType = (creNum >= 0) ? static_cast<TCreatureType>(creNum) : CREATURE_PIKEMAN;
	if(st->isTurret())
		dst.m_creatureType = CREATURE_ARROW_TOWER;

	dst.m_monInfo = getCreatureTraits(dst.m_creatureType);

	// Overlay live VCMI stats (already includes hero skills, artifacts, terrain, spells)
	dst.m_monInfo.attackSkill = st->getAttack(false);
	dst.m_monInfo.defenseSkill = st->getDefense(false);
	dst.m_monInfo.hitPoints = std::max<int>(1, static_cast<int>(st->getMaxHealth()));
	dst.m_monInfo.speed = std::max<int>(0, st->getMovementRange(0));
	dst.m_monInfo.damageLowBound = std::max<int>(0, st->getMinDamage(st->canShoot()));
	dst.m_monInfo.damageHighBound = std::max<int>(dst.m_monInfo.damageLowBound, st->getMaxDamage(st->canShoot()));
	dst.m_monInfo.numShots = st->shots.available();
	dst.m_monInfo.m_hasSpell = st->casts.available();

	// Live dynamic flags from VCMI
	unsigned int attrs = dst.m_monInfo.attributes;
	if(st->doubleWide()) attrs |= creatureDoubleWide; else attrs &= ~creatureDoubleWide;
	if(st->hasBonusOfType(BonusType::FLYING)) attrs |= creatureFlyingArmy;
	if(st->hasBonusOfType(BonusType::SHOOTER)) attrs |= creatureShootingArmy;
	if(st->isClone()) attrs |= creatureClone;
	if(st->summoned) attrs |= creatureSummoned;
	if(st->hasBonusOfType(BonusType::SIEGE_WEAPON) || st->isTurret()) attrs |= creatureSiegeWeapon;
	if(st->waited(0)) attrs |= creatureWaiting;
	if(st->moved(0) && !st->waited(0)) attrs |= creatureDone;
	if(st->defended(0)) attrs |= creatureDefending;
	if(!st->alive()) attrs |= creatureImmobilized;
	dst.m_monInfo.attributes = attrs;

	dst.m_gridIndex = st->getPosition().isValid() ? st->getPosition().toInt() : -1;
	dst.m_facing = (sideIdx == 0) ? FACING_ATTACKER : FACING_DEFENDER;
	dst.m_numTroops = st->alive() ? st->getCount() : 0;
	dst.m_origNumTroops = std::max<int>(dst.m_numTroops, static_cast<int>(st->unitBaseAmount()));
	dst.m_topCreatureDamage = st->alive() ? std::max<int>(0, dst.m_monInfo.hitPoints - static_cast<int>(st->getFirstHPleft())) : 0;
	dst.m_origHitPoints = std::max<int>(1, st->unitType() ? st->unitType()->getBaseHitPoints() : dst.m_monInfo.hitPoints);
	dst.m_baseSpeed = std::max<int>(0, st->unitType() ? st->unitType()->getBaseSpeed() : dst.m_monInfo.speed);
	dst.m_allUnitsKilled = (!st->alive() && (st->isClone() || st->summoned || st->hasBonusOfType(BonusType::DISINTEGRATE))) ? 1 : 0;
	dst.m_morale = st->moraleVal();
	dst.m_luck = st->luckVal();
	dst.m_retaliationCount = st->ableToRetaliate() ? 1 : 0;

	// If stack is slowed in VCMI, st->getMovementRange() is already slowed, so keep m_slowFactor=1.0
	// to avoid double-applying slow in army::getSpeed() unless we restore base speed.
	populateActiveSpells(st, dst);
	if(dst.m_spellInfluence[SPELL_SLOW] > 0 && dst.m_slowFactor > 0.0f && dst.m_slowFactor < 1.0f)
	{
		// Undo VCMI's already-applied slow on m_monInfo.speed so army::getSpeed() computes the exact live speed
		dst.m_monInfo.speed = std::max(1, static_cast<int>(std::lround(dst.m_monInfo.speed / dst.m_slowFactor)));
	}
	if(dst.m_spellInfluence[SPELL_BLOODLUST] > 0)
		dst.m_monInfo.attackSkill = std::max(0, dst.m_monInfo.attackSkill - dst.m_bloodlustAmount);
	if(dst.m_spellInfluence[SPELL_PRECISION] > 0)
		dst.m_monInfo.attackSkill = std::max(0, dst.m_monInfo.attackSkill - dst.m_precisionAmount);

	if(dst.m_creatureType == CREATURE_FAERIE_DRAGON)
	{
		CRandomGenerator rng;
		rng.setSeed(ctx().msvcRand());
		auto sp = cb.getRandomCastedSpell(rng, st);
		if(sp.hasValue() && sp.getNum() < kNumSpells)
			dst.m_faerieDragonSpell = sp.getNum();
	}
}

int wallStateToRetailStrength(EWallState state)
{
	switch(state)
	{
	case EWallState::REINFORCED: return 3;
	case EWallState::INTACT:     return 2;
	case EWallState::DAMAGED:    return 1;
	default:                     return 0;
	}
}

} // namespace

BattleHex RetailBattleAdapter::retailWallTargetHexToVCMIHex(const CBattleInfoCallback & cb, int retailTargetHex)
{
	EWallPart part = EWallPart::INVALID;
	switch(retailTargetHex)
	{
	case 255: part = EWallPart::UPPER_TOWER;  break;
	case 29:  part = EWallPart::UPPER_WALL;   break;
	case 62:  part = EWallPart::OVER_GATE;    break;
	case 96:  part = EWallPart::GATE;         break;
	case 130: part = EWallPart::BELOW_GATE;   break;
	case 182: part = EWallPart::BOTTOM_WALL;  break;
	case 183: part = EWallPart::BOTTOM_TOWER; break;
	case 254: part = EWallPart::KEEP;         break;
	default:  return BattleHex(retailTargetHex);
	}
	return cb.wallPartToBattleHex(part);
}

void RetailBattleAdapter::snapshotFromVCMI(
	const CBattleInfoCallback & cb,
	const CStack * activeStack,
	BattleSide controllingSide,
	bool tacticsPhase,
	int tacticsDistance,
	CombatSession & session,
	std::function<long(const shadow::type_artifact &, long)> artifactValueHook)
{
	ensureTraitsInitialized();
	session.bindContext();
	ScopedRetailContext guard(session.ctx);

	combatManager & cm = session.combat;
	cm.m_nextAction = AI_ORDER_IDLE;
	cm.m_nextActionExtra = -1;
	cm.m_nextActionGridIndex = -1;
	cm.m_nextActionGridIndex2 = -1;
	cm.m_lastMovedArmy = nullptr;
	cm.artifactValueHook = std::move(artifactValueHook);
	cm.generateMap();
	cm.m_obstacles.clear();

	cm.m_terrainType = mapVCMITerrainToRetail(cb.battleTerrainType());
	cm.m_magicTerrain = mapBattlefieldToMagicTerrain(cb.battleGetBattlefieldType());
	cm.m_onAntiMagicGarrison = 0;

	int mySideIdx = (controllingSide == BattleSide::ATTACKER) ? 0 : 1;
	cm.m_currentSide = mySideIdx;
	cm.m_actingSide = mySideIdx;
	cm.m_actingSlot = 0;
	cm.m_creaturePlacement = tacticsPhase;
	if(tacticsPhase)
	{
		// Retail: group 0 max col = depth*2 + 1; group 1 min col = depth*2 + 15
		int skillApprox = std::max(1, (tacticsDistance - 1) / 2);
		cm.m_placementBoundaryDepth = (mySideIdx == 0) ? skillApprox : -skillApprox;
	}
	else
	{
		cm.m_placementBoundaryDepth = 0;
	}
	cm.m_inSecondPhase = 0;
	cm.m_autoCombatOn = 1;
	cm.IsHuman[0] = 0;
	cm.IsHuman[1] = 0;

	for(int s = 0; s < 2; ++s)
	{
		BattleSide bSide = (s == 0) ? BattleSide::ATTACKER : BattleSide::DEFENDER;
		PlayerColor pColor = cb.sideToPlayer(bSide);
		cm.m_playerIds[s] = (pColor.isValidPlayer() && pColor.getNum() < NUM_PLAYERS) ? pColor.getNum() : -1;
		cm.m_spellsCast[s] = 0;
		cm.m_summonedElemental[s] = -1;
		cm.m_numArmies[s] = 0;
		session.sideArmyGroups[s] = armyGroup();

		BattleSide myKnownSide = cb.battleGetMySide();
		bool knowSide = (myKnownSide == BattleSide::ALL_KNOWING || myKnownSide == bSide);
		const CGHeroInstance * h = knowSide ? cb.battleGetFightingHero(bSide) : nullptr;
		if(h)
		{
			populateShadowHero(h, session.sideHeroes[s]);
			cm.m_heroes[s] = &session.sideHeroes[s];
			cm.m_spellPower[s] = std::max(1, h->getPrimSkillLevel(PrimarySkill::SPELL_POWER));
			if(cb.battleCanCastSpell(h, spells::Mode::HERO) != ESpellCastProblem::OK)
				cm.m_spellsCast[s] = 1;
		}
		else if(cb.battleHasHero(bSide))
		{
			// Enemy hero info visible in battle without requiring full hero pointer access
			InfoAboutHero hInfo = cb.battleGetHeroInfo(bSide);
			shadow::hero & sh = session.sideHeroes[s];
			sh = shadow::hero();
			sh.m_owner = (cm.m_playerIds[s] >= 0) ? static_cast<signed char>(cm.m_playerIds[s]) : -1;
			sh.m_mana = hInfo.details ? static_cast<short>(hInfo.details->mana) : 0;
			if(hInfo.details)
			{
				for(int ps = 0; ps < 4; ++ps)
					sh.m_stats[ps] = static_cast<signed char>(std::clamp<int>(hInfo.details->primskills[ps], 0, 99));
			}
			cm.m_heroes[s] = &sh;
			cm.m_spellPower[s] = std::max(1, static_cast<int>(sh.m_stats[PRIMARY_SKILL_SPELL_POWER]));
			cm.m_spellsCast[s] = cb.battleCastSpells(bSide);
		}
		else
		{
			cm.m_heroes[s] = nullptr;
			cm.m_spellPower[s] = 0;
		}
	}

	// Town / fortifications / walls / moat
	const CGTownInstance * defTown = cb.battleGetDefendedTown();
	auto fort = cb.battleGetFortifications();
	if(defTown)
	{
		populateShadowTown(defTown, session.defendedTown);
		cm.m_defendingTown = &session.defendedTown;
	}
	else
	{
		cm.m_defendingTown = nullptr;
	}

	std::memset(cm.m_wallLevel, 0, sizeof(cm.m_wallLevel));
	if(fort.wallsHealth > 0)
	{
		if(fort.upperTowerHealth > 0 && fort.lowerTowerHealth > 0)
			cm.m_fortificationLevel = eFortificationCastle;
		else if(fort.citadelHealth > 0)
			cm.m_fortificationLevel = eFortificationCitadel;
		else
			cm.m_fortificationLevel = eFortificationFort;

		cm.m_wallLevel[5]  = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::UPPER_TOWER));
		cm.m_wallLevel[6]  = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::UPPER_WALL));
		cm.m_wallLevel[8]  = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::OVER_GATE));
		cm.m_wallLevel[9]  = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::GATE));
		cm.m_wallLevel[10] = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::BELOW_GATE));
		cm.m_wallLevel[12] = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::BOTTOM_WALL));
		cm.m_wallLevel[13] = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::BOTTOM_TOWER));
		cm.m_wallLevel[14] = wallStateToRetailStrength(cb.battleGetWallState(EWallPart::KEEP));

		cm.m_drawbridgeState = cb.battleIsGatePassable() ? DRAWBRIDGE_DOWN : DRAWBRIDGE_UP;
		cm.m_moatOn = fort.hasMoat ? 1 : 0;
		cm.m_moatIsWide = (fort.hasMoat && defTown && session.defendedTown.m_type == TOWN_FORTRESS) ? 1 : 0;

		// Mark intact wall columns as blocked hexes
		for(int row = 0; row < 11; ++row)
		{
			int wallHex = g_castleWallColumns[row];
			EWallPart part = cb.battleHexToWallPart(BattleHex(wallHex));
			if(part == EWallPart::INDESTRUCTIBLE_PART || part == EWallPart::INDESTRUCTIBLE_PART_OF_GATE)
			{
				cm.m_cells[wallHex].m_attributes |= hexcell::blocked;
			}
			else if(part != EWallPart::INVALID && part != EWallPart::GATE)
			{
				auto st = cb.battleGetWallState(part);
				if(st != EWallState::DESTROYED && st != EWallState::NONE)
					cm.m_cells[wallHex].m_attributes |= hexcell::blocked;
			}
		}
	}
	else
	{
		cm.m_fortificationLevel = eFortificationNone;
		cm.m_drawbridgeState = DRAWBRIDGE_DOWN;
		cm.m_moatOn = 0;
		cm.m_moatIsWide = 0;
	}

	// Obstacles (normal obstacles + spell-created quicksand, land mines, firewall, force field)
	for(const auto & obs : cb.battleGetAllObstacles(controllingSide))
	{
		if(!obs)
			continue;
		combatManager::TObstacle rObs;
		rObs.m_isVisible = obs->visibleForSide(controllingSide, cb.battleHasNativeStack(controllingSide)) ? 1 : 0;
		int attrBit = 0;

		if(const auto * spellObs = dynamic_cast<const SpellCreatedObstacle *>(obs.get()))
		{
			rObs.m_owner = (spellObs->casterSide == BattleSide::ATTACKER) ? 0 : 1;
			rObs.m_isVisible = (spellObs->revealed || spellObs->casterSide == controllingSide || !spellObs->hidden) ? 1 : 0;
			rObs.m_damage = std::max(0, spellObs->minimalDamage + spellObs->casterSpellPower * 10);
			if(spellObs->trigger == ::SpellID::QUICKSAND)
				attrBit = hexcell::quicksand;
			else if(spellObs->trigger == ::SpellID::LAND_MINE)
				attrBit = hexcell::landMine;
			else if(spellObs->trigger == ::SpellID::FIRE_WALL)
				attrBit = hexcell::fireWall;
			else if(!spellObs->passable)
				attrBit = hexcell::blocked | hexcell::stoneWall;
		}
		else if(obs->blocksTiles())
		{
			attrBit = hexcell::blocked;
		}

		int obsIdx = static_cast<int>(cm.m_obstacles.size());
		cm.m_obstacles.push_back(rObs);
		for(const auto & hex : obs->getAffectedTiles())
		{
			int h = hex.toInt();
			if(combatManager::validHex(h))
			{
				cm.m_cells[h].m_attributes |= attrBit;
				if(attrBit & hexcell::magicObstacleMask)
					cm.m_cells[h].m_obstacleIndex = obsIdx;
			}
		}
	}

	// Populate living stacks + corpses (up to 20 per side)
	auto allStacks = cb.battleGetStacksIf([](const CStack * s) { return s->alive(); });
	auto corpseStacks = cb.battleGetStacksIf([](const CStack * s) { return !s->alive(); });

	auto addStackToSide = [&](const CStack * st, bool isAlive)
	{
		if(!st)
			return;
		int sideIdx = (st->unitSide() == BattleSide::ATTACKER) ? 0 : 1;
		int slotIdx = cm.m_numArmies[sideIdx];
		if(slotIdx >= 20)
			return;

		army & a = cm.m_armies[sideIdx][slotIdx];
		populateShadowArmy(st, sideIdx, slotIdx, cb, a);
		cm.m_numArmies[sideIdx]++;

		if(isAlive && st->summoned && isBaseElemental(a.m_creatureType))
			cm.m_summonedElemental[sideIdx] = a.m_creatureType;

		if(activeStack && st->unitId() == activeStack->unitId())
		{
			cm.m_actingSide = sideIdx;
			cm.m_actingSlot = slotIdx;
			cm.m_currentSide = a.getControllingSide();
		}

		if(isAlive && combatManager::validHex(a.m_gridIndex))
		{
			hexcell & headCell = cm.m_cells[a.m_gridIndex];
			headCell.m_armySide = static_cast<signed char>(sideIdx);
			headCell.m_armySlot = static_cast<signed char>(slotIdx);
			headCell.m_partOfDouble = a.is(creatureDoubleWide) ? static_cast<signed char>(sideIdx == 0 ? 1 : 0) : -1;

			if(a.is(creatureDoubleWide))
			{
				int tail = a.getSecondGridIndex();
				if(combatManager::validHex(tail))
				{
					hexcell & tailCell = cm.m_cells[tail];
					tailCell.m_armySide = static_cast<signed char>(sideIdx);
					tailCell.m_armySlot = static_cast<signed char>(slotIdx);
					tailCell.m_partOfDouble = static_cast<signed char>(sideIdx == 0 ? 0 : 1);
				}
			}
		}
		else if(!isAlive && combatManager::validHex(a.m_gridIndex))
		{
			hexcell & headCell = cm.m_cells[a.m_gridIndex];
			if(headCell.m_bodiesInHex < 14)
			{
				int b = headCell.m_bodiesInHex++;
				headCell.m_deadArmySide[b] = static_cast<signed char>(sideIdx);
				headCell.m_deadArmySlot[b] = static_cast<signed char>(slotIdx);
				headCell.m_deadPartOfDouble[b] = a.is(creatureDoubleWide) ? static_cast<signed char>(sideIdx == 0 ? 1 : 0) : -1;
			}
			if(a.is(creatureDoubleWide))
			{
				int tail = a.getSecondGridIndex();
				if(combatManager::validHex(tail) && cm.m_cells[tail].m_bodiesInHex < 14)
				{
					int b = cm.m_cells[tail].m_bodiesInHex++;
					cm.m_cells[tail].m_deadArmySide[b] = static_cast<signed char>(sideIdx);
					cm.m_cells[tail].m_deadArmySlot[b] = static_cast<signed char>(slotIdx);
					cm.m_cells[tail].m_deadPartOfDouble[b] = static_cast<signed char>(sideIdx == 0 ? 0 : 1);
				}
			}
		}
	};

	for(const CStack * st : allStacks)
		addStackToSide(st, true);
	for(const CStack * st : corpseStacks)
		addStackToSide(st, false);

	// Check if active stack is in second (waited) phase
	if(activeStack && activeStack->waited(0))
		cm.m_inSecondPhase = 1;

	// Ensure standalone battles (without an attached Adventure AI game state) have
	// valid shadow player/town records for aiCheckRetreat() tavern and difficulty checks.
	if(session.gameState.m_towns.empty())
	{
		session.gameState.m_setup.m_difficulty = 2; // Hard (enables retail AI retreat logic)
		BattleSide myKnownSide = cb.battleGetMySide();
		for(int s = 0; s < 2; ++s)
		{
			BattleSide bSide = (s == 0) ? BattleSide::ATTACKER : BattleSide::DEFENDER;
			bool knowSide = (myKnownSide == BattleSide::ALL_KNOWING || myKnownSide == bSide);
			int pid = cm.m_playerIds[s];
			PlayerColor pColor = cb.sideToPlayer(bSide);
			if(knowSide && pid >= 0 && pid < NUM_PLAYERS && pColor.isValidPlayer())
			{
				auto & p = session.gameState.m_players[pid];
				p.m_numTowns = 0;
				if(cb.battleCanFlee(pColor))
				{
					shadow::town syntheticTown;
					syntheticTown.m_owner = static_cast<signed char>(pid);
					syntheticTown.m_fullBuildingMask = g_bitNumber[TAVERN_ID];
					syntheticTown.m_populationMask = g_bitNumber[TAVERN_ID];
					int tid = static_cast<int>(session.gameState.m_towns.size());
					session.gameState.m_towns.push_back(syntheticTown);
					p.m_townIds[p.m_numTowns++] = static_cast<signed char>(tid);
				}
			}
		}
	}

	// Build Unicorn Magic Resistance Aura links (m_auraSources)
	for(int side = 0; side < 2; ++side)
	{
		for(int i = 0; i < cm.m_numArmies[side]; ++i)
		{
			army & src = cm.m_armies[side][i];
			if(!src.isActive())
				continue;
			if(src.m_creatureType == CREATURE_UNICORN || src.m_creatureType == CREATURE_WAR_UNICORN)
			{
				for(int j = 0; j < cm.m_numArmies[side]; ++j)
				{
					if(i == j) continue;
					army & ally = cm.m_armies[side][j];
					if(ally.isActive() && src.isAdjacent(ally))
						ally.m_auraSources.push_back(&src);
				}
			}
		}
	}
}

std::optional<BattleAction> RetailBattleAdapter::decideHeroSpell(
	const CBattleInfoCallback & cb,
	const CStack * activeStack,
	BattleSide side,
	CombatSession & session)
{
	BattleSide myKnownSide = cb.battleGetMySide();
	const CGHeroInstance * myHero = (myKnownSide == BattleSide::ALL_KNOWING || myKnownSide == side) ? cb.battleGetFightingHero(side) : nullptr;
	if(!myHero)
		return std::nullopt;
	if(cb.battleCanCastSpell(myHero, spells::Mode::HERO) != ESpellCastProblem::OK)
		return std::nullopt;

	snapshotFromVCMI(cb, activeStack, side, false, 0, session, session.artifactValueHook);
	ScopedRetailContext guard(session.ctx);

	if(!session.combat.doSpellAI())
		return std::nullopt;
	if(session.combat.m_nextAction != g_combatActionCastHeroSpell)
		return std::nullopt;

	int spNum = session.combat.m_nextActionExtra;
	if(spNum < 0 || spNum >= kNumSpells)
		return std::nullopt;

	::SpellID vcmiSpell(spNum);
	const CSpell * sp = vcmiSpell.toSpell();
	if(!sp || !sp->canBeCast(&cb, spells::Mode::HERO, myHero))
		return std::nullopt;

	battle::Target target;
	int h1 = session.combat.m_nextActionGridIndex;
	int h2 = session.combat.m_nextActionGridIndex2;
	if(combatManager::validHex(h1))
		target.emplace_back(BattleHex(h1));
	if(combatManager::validHex(h2))
		target.emplace_back(BattleHex(h2));

	// Validate spell target against VCMI mechanics before submitting
	spells::BattleCast cast(&cb, myHero, spells::Mode::HERO, sp);
	auto mechanics = sp->battleMechanics(&cast);
	if(mechanics)
	{
		const auto types = mechanics->getTargetTypes();
		spells::detail::ProblemImpl problem;
		if(types.empty() || types.front() == spells::AimType::NOTHING)
		{
			target = battle::Target{battle::Destination()};
			if(!mechanics->canBeCast(problem))
				return std::nullopt;
		}
		else if(!mechanics->canBeCastAt(target, problem))
		{
			return std::nullopt;
		}
	}

	return BattleAction::makeHeroSpell(side, target, vcmiSpell);
}

BattleAction RetailBattleAdapter::decideTacticsAction(
	const CBattleInfoCallback & cb,
	BattleSide side,
	int tacticsDistance,
	CombatSession & session)
{
	auto myStacks = cb.battleGetStacksIf([side](const CStack * s)
	{
		return s->alive() && s->unitSide() == side && !s->hasBonusOfType(BonusType::SIEGE_WEAPON) && !s->isTurret() && !s->moved(0);
	});

	if(myStacks.empty() || session.tacticsActionsTaken >= 20)
		return BattleAction::makeEndTacticsPhase(side);

	// Retail places shooters first (minimizing open adjacent hexes), then ends tactics
	for(const CStack * st : myStacks)
	{
		if(!st->canShoot())
			continue;

		snapshotFromVCMI(cb, st, side, true, tacticsDistance, session);
		ScopedRetailContext guard(session.ctx);
		int mySideIdx = (side == BattleSide::ATTACKER) ? 0 : 1;
		session.combat.doCompAI(mySideIdx);

		if(session.combat.m_nextAction == g_combatActionMove)
		{
			BattleHex dest(session.combat.m_nextActionGridIndex);
			auto avail = cb.battleGetAvailableHexes(st, false);
			if(dest.isValid() && dest != st->getPosition() && vstd::contains(avail, dest))
			{
				session.tacticsActionsTaken++;
				return BattleAction::makeMove(st, dest);
			}
		}
	}

	return BattleAction::makeEndTacticsPhase(side);
}

BattleAction RetailBattleAdapter::decideUnitAction(
	const CBattleInfoCallback & cb,
	const CStack * activeStack,
	BattleSide side,
	bool allowRetreatSurrender,
	CombatSession & session)
{
	if(!activeStack)
		return BattleAction::makeEndTacticsPhase(side);

	snapshotFromVCMI(cb, activeStack, side, false, 0, session, session.artifactValueHook);
	ScopedRetailContext guard(session.ctx);

	combatManager & cm = session.combat;
	int mySideIdx = (side == BattleSide::ATTACKER) ? 0 : 1;
	army * cur = cm.getCurrentArmy();

	// 1. Check Berserk first (retail calls army::goBerserk)
	if(cur->getSpellTime(SPELL_BERSERK) > 0)
	{
		cur->goBerserk();
		return translateMailboxToAction(cb, activeStack, side, false, cm);
	}

	// 2. War machine / Arrow Tower automation (homm3-decomp command.cpp / cmbtmgr.cpp)
	if(cur->m_creatureType == CREATURE_CATAPULT)
	{
		cm.automateCatapult();
		return translateMailboxToAction(cb, activeStack, side, false, cm);
	}
	if(cur->m_creatureType == CREATURE_FIRST_AID_TENT)
	{
		cm.automateFirstAidTent();
		return translateMailboxToAction(cb, activeStack, side, false, cm);
	}
	if(cur->m_creatureType == CREATURE_ARROW_TOWER)
	{
		cm.chooseArrowTowerAction();
		return translateMailboxToAction(cb, activeStack, side, false, cm);
	}

	// 3. Retreat / Surrender check (homm3-decomp command.cpp:checkGetAIMove -> aiCheckRetreat)
	if(allowRetreatSurrender && !activeStack->hasBonusOfType(BonusType::SIEGE_WEAPON) && cm.m_heroes[mySideIdx] != nullptr)
	{
		PlayerColor myPlayer = cb.sideToPlayer(side);
		if(cb.battleCanFlee(myPlayer) && cm.aiCheckRetreat())
		{
			int surrenderCost = cb.battleGetSurrenderCost(myPlayer);
			if(surrenderCost >= 0 && cm.m_playerIds[mySideIdx] >= 0
				&& session.gameState.m_players[cm.m_playerIds[mySideIdx]].m_resources[RESOURCE_GOLD] >= surrenderCost)
				return BattleAction::makeSurrender(side);
			return BattleAction::makeRetreat(side);
		}
	}

	// 4. Main retail tactical decision (doCompAI)
	cm.doCompAI(mySideIdx);
	return translateMailboxToAction(cb, activeStack, side, false, cm);
}

BattleAction RetailBattleAdapter::translateMailboxToAction(
	const CBattleInfoCallback & cb,
	const CStack * activeStack,
	BattleSide side,
	bool tacticsPhase,
	const shadow::combatManager & cm)
{
	if(tacticsPhase)
	{
		if(cm.m_nextAction == g_combatActionMove && combatManager::validHex(cm.m_nextActionGridIndex))
		{
			BattleHex dest(cm.m_nextActionGridIndex);
			auto avail = cb.battleGetAvailableHexes(activeStack, false);
			if(vstd::contains(avail, dest))
				return BattleAction::makeMove(activeStack, dest);
		}
		return BattleAction::makeEndTacticsPhase(side);
	}

	switch(cm.m_nextAction)
	{
	case g_combatActionMove:
	{
		if(combatManager::validHex(cm.m_nextActionGridIndex))
		{
			BattleHex dest(cm.m_nextActionGridIndex);
			auto avail = cb.battleGetAvailableHexes(activeStack, false);
			if(vstd::contains(avail, dest) && dest != activeStack->getPosition())
				return BattleAction::makeMove(activeStack, dest);
			// Fallback to closest reachable hex to dest if retail/VCMI path costs differed by 1
			BattleHex bestHex = BattleHex::INVALID;
			int bestDist = 9999;
			for(const auto & h : avail)
			{
				if(h == activeStack->getPosition())
					continue;
				int d = BattleHex::getDistance(h, dest);
				if(d < bestDist)
				{
					bestDist = d;
					bestHex = h;
				}
			}
			if(bestHex.isValid())
				return BattleAction::makeMove(activeStack, bestHex);
		}
		return BattleAction::makeDefend(activeStack);
	}

	case AI_ORDER_MOVE_AND_ATTACK:
	{
		BattleHex targetHex(cm.m_nextActionGridIndex);
		BattleHex standHex = combatManager::validHex(cm.m_nextActionExtra)
			? BattleHex(cm.m_nextActionExtra)
			: activeStack->getPosition();

		const CStack * targetStack = cb.battleGetStackByPos(targetHex, true);
		if(targetStack && targetStack->unitId() != activeStack->unitId())
		{
			auto avail = cb.battleGetAvailableHexes(activeStack, false);
			auto attackable = targetStack->getAttackableHexes(activeStack);

			// Verify standHex is legal (either current pos or reachable) and can attack targetStack
			bool standReachable = (standHex == activeStack->getPosition()) || vstd::contains(avail, standHex);
			bool standAttacksTarget = vstd::contains(attackable, standHex);

			if(!standReachable || !standAttacksTarget)
			{
				// Pick nearest legal attack hex to retail's chosen standHex
				BattleHex fallback = BattleHex::INVALID;
				int bestDist = 9999;
				for(const auto & ah : attackable)
				{
					if(ah != activeStack->getPosition() && !vstd::contains(avail, ah))
						continue;
					int d = standHex.isValid() ? BattleHex::getDistance(ah, standHex) : 0;
					if(d < bestDist)
					{
						bestDist = d;
						fallback = ah;
					}
				}
				if(fallback.isValid())
					standHex = fallback;
				else
					standReachable = false;
			}

			if(standReachable)
			{
				// Ensure targetHex is adjacent to standHex (or tail of 2-hex attacker)
				BattleHex finalTarget = targetHex;
				if(!cb.isMeleeAttackPossible(activeStack, targetStack, standHex))
				{
					// Should not happen since standHex is in attackable, fall through cleanly
					return BattleAction::makeDefend(activeStack);
				}
				// Ensure finalTarget is one of targetStack's hexes adjacent to standHex
				auto attackerHexes = activeStack->getHexes(standHex);
				bool adj = false;
				for(const auto & ah : attackerHexes)
					if(BattleHex::mutualPosition(ah, finalTarget) != BattleHex::NONE)
						adj = true;
				if(!adj && targetStack->doubleWide())
				{
					BattleHex other = (finalTarget == targetStack->getPosition())
						? targetStack->occupiedHex()
						: targetStack->getPosition();
					if(other.isValid())
						finalTarget = other;
				}
				return BattleAction::makeMeleeAttack(activeStack, finalTarget, standHex);
			}
		}
		return BattleAction::makeDefend(activeStack);
	}

	case AI_ORDER_SHOOT:
	{
		if(combatManager::validHex(cm.m_nextActionGridIndex))
		{
			BattleHex targetHex(cm.m_nextActionGridIndex);
			if(cb.battleCanShoot(activeStack, targetHex))
				return BattleAction::makeRangedAttack(activeStack, targetHex);
		}
		return BattleAction::makeDefend(activeStack);
	}

	case g_combatActionWait:
	{
		if(!activeStack->waited(0))
			return BattleAction::makeWait(activeStack);
		return BattleAction::makeDefend(activeStack);
	}

	case g_combatActionDefend:
		return BattleAction::makeDefend(activeStack);

	case g_combatActionRetreat:
		return BattleAction::makeRetreat(side);

	case g_combatActionSurrender:
		return BattleAction::makeSurrender(side);

	case g_combatActionAttackWall:
	{
		BattleHex vcmiWallHex = retailWallTargetHexToVCMIHex(cb, cm.m_nextActionGridIndex);
		if(activeStack->creatureId() == CreatureID::CATAPULT)
		{
			BattleAction ba = BattleAction::makeCatapultShot(activeStack);
			if(vcmiWallHex.isValid())
				ba.aimToHex(vcmiWallHex);
			return ba;
		}
		// Cyclops wall attack
		if(vcmiWallHex.isValid() && cb.battleCanShoot(activeStack, vcmiWallHex))
			return BattleAction::makeRangedAttack(activeStack, vcmiWallHex);
		return BattleAction::makeDefend(activeStack);
	}

	case g_combatActionCastCreatureSpell:
	{
		BattleHex targetHex(cm.m_nextActionGridIndex);
		if(targetHex.isValid() && activeStack->canCast())
		{
			if(activeStack->hasBonusOfType(BonusType::RANDOM_SPELLCASTER))
				return BattleAction::makeRandomSpell(activeStack, targetHex);

			::SpellID spId = ::SpellID::NONE;
			if(activeStack->creatureId().getNum() == CREATURE_FAERIE_DRAGON)
			{
				spId = ::SpellID(cm.getCurrentArmy()->m_faerieDragonSpell);
			}
			else
			{
				auto bl = activeStack->getBonusesOfType(BonusType::SPELLCASTER);
				for(const auto & bonus : *bl)
				{
					if(bonus && !bonus->parameters && bonus->subtype.as<::SpellID>().hasValue())
					{
						spId = bonus->subtype.as<::SpellID>();
						break;
					}
				}
			}

			if(spId.hasValue())
			{
				const CSpell * sp = spId.toSpell();
				if(sp && sp->canBeCast(&cb, spells::Mode::CREATURE_ACTIVE, activeStack))
				{
					battle::Target target;
					target.emplace_back(targetHex);
					spells::BattleCast cast(&cb, activeStack, spells::Mode::CREATURE_ACTIVE, sp);
					auto mech = sp->battleMechanics(&cast);
					spells::detail::ProblemImpl problem;
					if(!mech || mech->canBeCastAt(target, problem))
						return BattleAction::makeUnitSpell(activeStack, target, spId);
				}
			}
		}
		return BattleAction::makeDefend(activeStack);
	}

	case g_combatActionFirstAid:
	{
		if(combatManager::validHex(cm.m_nextActionGridIndex))
		{
			const CStack * wounded = cb.battleGetStackByPos(BattleHex(cm.m_nextActionGridIndex), true);
			if(wounded && wounded->unitSide() == side)
				return BattleAction::makeHeal(activeStack, wounded);
		}
		return BattleAction::makeHeal(activeStack);
	}

	case AI_ORDER_NONE:
		return BattleAction::makeSkipTurn(activeStack);

	default:
		return BattleAction::makeDefend(activeStack);
	}
}

} // namespace RetailAI
