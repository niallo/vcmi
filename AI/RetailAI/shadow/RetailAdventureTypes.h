/*
 * RetailAdventureTypes.h, part of VCMI engine
 *
 * Shadow adventure-map mirror structs, retail object/building/market tables,
 * Seer Hut / Grail puzzle structs, and the VCMI action sink interface.
 */
#pragma once

#include "../RetailContext.h"
#include "RetailShadowCore.h"
#include "RetailTraits.h"
#include "RetailTypes.h"

#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

namespace RetailAI::shadow
{

// Exact retail adventure object type enum (homm3-decomp/include/adventureobjecttype.h)
enum TAdventureObjectType : int
{
	NOTHING                    = 0,
	ALTAR_OF_SACRIFICE         = 2,
	ANCHOR_POINT               = 3,
	ARENA                      = 4,
	ARTIFACT                   = 5,
	BLACK_BOX                  = 6,
	BLACK_MARKET               = 7,
	BOAT                       = 8,
	BORDER_GUARD               = 9,
	BORDER_TENT                = 10,
	BUOY                       = 11,
	CAMPFIRE                   = 12,
	CARTOGRAPHER               = 13,
	CLOVER_FIELD               = 14,
	COVER_OF_DARKNESS          = 15,
	CREATURE_BANK              = 16,
	CREATURE_GENERATOR_1       = 17,
	CREATURE_GENERATOR_4       = 20,
	CURSED_GROUND              = 21,
	DEAD_GUY                   = 22,
	DEFENSE_TOWER              = 23,
	DERELICT_SHIP              = 24,
	DRAGON_CITY                = 25,
	EVENT                      = 26,
	EYE_OF_MAGI                = 27,
	FAERIE_RING                = 28,
	FLOTSAM                    = 29,
	FOUNTAIN_OF_FORTUNE        = 30,
	FOUNTAIN_OF_YOUTH          = 31,
	GARDEN_OF_REVELATION       = 32,
	GARRISON                   = 33,
	HERO                       = 34,
	HILL_FORT                  = 35,
	HOLY_GRAIL                 = 36,
	HUT_OF_MAGI                = 37,
	IDOL_OF_FORTUNE            = 38,
	LEAN_TO                    = 39,
	LIBRARY                    = 41,
	LIGHTHOUSE                 = 42,
	LITH_ONEWAY_ENTRANCE       = 43,
	LITH_ONEWAY_EXIT           = 44,
	LITH_TWOWAY                = 45,
	MAGIC_PLAINS               = 46,
	MAGIC_SCHOOL               = 47,
	MAGIC_SPRING               = 48,
	MAGIC_WELL                 = 49,
	MARKET_OF_TIME             = 50,
	MERC_CAMP                  = 51,
	MERMAID                    = 52,
	MINE                       = 53,
	MONSTER                    = 54,
	MYSTICAL_GARDEN            = 55,
	OASIS                      = 56,
	OBELISK                    = 57,
	OBSERVATORY                = 58,
	OCEAN_BOTTLE               = 59,
	PILLAR_OF_FIRE             = 60,
	POWER_SCHOOL               = 61,
	PRISON                     = 62,
	PYRAMID                    = 63,
	RALLY_FLAG                 = 64,
	REFUGEE_CAMP               = 78,
	RESOURCE                   = 79,
	SANCTUARY                  = 80,
	SCHOLAR                    = 81,
	SEA_CHEST                  = 82,
	SEER                       = 83,
	SEPULCHER                  = 84,
	SHIPWRECK                  = 85,
	SHIPWRECK_SURVIVOR         = 86,
	SHIPYARD                   = 87,
	SHRINE1                    = 88,
	SHRINE2                    = 89,
	SHRINE3                    = 90,
	SIGN                       = 91,
	SIREN                      = 92,
	SPELL_SCROLL               = 93,
	STABLES                    = 94,
	TAVERN                     = 95,
	TEMPLE                     = 96,
	THIEVES_DEN                = 97,
	TOWN                       = 98,
	TRADING_POST               = 99,
	TRAINING_GROUNDS           = 100,
	TREASURE_CHEST             = 101,
	TREE_OF_KNOWLEDGE          = 102,
	UNDERGROUND_GATE           = 103,
	UNIVERSITY                 = 104,
	WAGON                      = 105,
	WAR_MACHINE_FACTORY        = 106,
	WAR_SCHOOL                 = 107,
	WARRIOR_TOMB               = 108,
	WATER_WHEEL                = 109,
	WATERING_HOLE              = 110,
	WHIRLPOOL                  = 111,
	WINDMILL                   = 112,
	WITCH_HUT                  = 113,
	BORDER_GATE                = 212,
	QUEST_GUARD                = 215,
	CLOVER_FIELD_2             = 222,
	EVIL_FOG                   = 224,
	FAVORABLE_WINDS            = 225,
	FIERY_FIELDS               = 226,
	HOLY_GROUND                = 227,
	LUCID_POOLS                = 228,
	MAGIC_CLOUDS               = 229,
	ROCKLANDS                  = 231
};

enum EPersonality : int
{
	ePersonalityWarrior  = 0,
	ePersonalityBuilder  = 1,
	ePersonalityExplorer = 2
};

enum
{
	MAP_DIRECTION_COUNT = 8,
	MAP_EXTRA_MONSTER = 0x100,
	DAY_OF_WEEK_SUNDAY = 7,
	TOWN_DWELLING_SLOTS = 14,
	TOWN_HORDE_SLOTS = 4
};

// Retail 8-direction neighbor deltas (N, NE, E, SE, S, SW, W, NW)
struct TDirOffset { short m_x; short m_y; };
inline constexpr TDirOffset g_normalDirTable[MAP_DIRECTION_COUNT] = {
	{ 0, -1}, { 1, -1}, { 1,  0}, { 1,  1},
	{ 0,  1}, {-1,  1}, {-1,  0}, {-1, -1}
};

// Exact retail market & trading post tables (homm3-decomp/src/tradpost.cpp)
inline constexpr unsigned short g_marketValues[8] = {
	0, 250, 500, 250, 500, 500, 500, 1
};
inline constexpr float g_tradingPostEfficiency[11] = {
	0.0f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.5f
};
inline constexpr float g_artifactPurchaseEfficiency[11] = {
	0.0f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f, 0.6f
};
// Retail Hill Fort upgrade cost factor by creature level 0..6 (SoD/Complete)
inline constexpr float g_afUpgradeCostFactor[7] = {
	0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f, 1.0f
};
// Exact retail Grail puzzle uncovered-fraction thresholds by difficulty 0..4 (puzzlewindow.cpp:111)
inline constexpr double g_puzzleGuessThreshold[5] = {
	1.1, 0.5, 0.25, 0.0, 0.0
};
// Exact retail AI hero limits by difficulty 0..4 (ai_player.cpp:185-186)
inline constexpr int g_heroLimits[5]   = { 2, 3, 4, 5, 6 };
inline constexpr int g_globalLimits[5] = { 8, 11, 14, 17, 20 };

// Exact retail mine daily incomes by resource type (advmgr.cpp:115)
inline constexpr int g_mineCharacteristics[NUM_RESOURCES] = { 2, 1, 2, 1, 1, 1, 1000 };

// Exact retail blacksmith war machine by town type (townmgr.cpp:707)
inline constexpr TArtifact g_blacksmithArtifacts[TOWN_TYPE_COUNT] = {
	ARTIFACT_BALLISTA, ARTIFACT_FIRST_AID_TENT, ARTIFACT_AMMO_CART,
	ARTIFACT_AMMO_CART, ARTIFACT_FIRST_AID_TENT, ARTIFACT_BALLISTA,
	ARTIFACT_AMMO_CART, ARTIFACT_FIRST_AID_TENT, ARTIFACT_BALLISTA
};

// Exact retail resource silo income per faction (town.cpp:30)
inline constexpr int g_siloIncome[TOWN_TYPE_COUNT][NUM_RESOURCES] = {
	{ 1, 0, 1, 0, 0, 0, 0 }, // Castle
	{ 0, 0, 0, 0, 1, 0, 0 }, // Rampart
	{ 0, 0, 0, 0, 0, 1, 0 }, // Tower
	{ 0, 1, 0, 0, 0, 0, 0 }, // Inferno
	{ 1, 0, 1, 0, 0, 0, 0 }, // Necropolis
	{ 0, 0, 0, 1, 0, 0, 0 }, // Dungeon
	{ 1, 0, 1, 0, 0, 0, 0 }, // Stronghold
	{ 1, 0, 1, 0, 0, 0, 0 }, // Fortress
	{ 0, 1, 0, 0, 0, 0, 0 }  // Conflux
};

// Exact retail land movement table indexed by slowest creature speed 0..20
inline constexpr int g_moveConstantsLand[21] = {
	1300, 1360, 1430, 1500, 1560, 1630, 1700, 1760, 1830, 1900, 1960,
	2000, 2000, 2000, 2000, 2000, 2000, 2000, 2000, 2000, 2000
};

struct type_horde_effect
{
	TCreatureType m_creature = CREATURE_NONE;
	short m_bonus = 0;
	short m_dwelling = 0;
};

inline constexpr type_building_id g_hordeBuildings[TOWN_HORDE_SLOTS] = {
	HORDE_ID, HORDE_UPG_ID, HORDE_2_ID, HORDE_2_UPG_ID
};

inline constexpr type_horde_effect g_constHordeEffects[TOWN_TYPE_COUNT][TOWN_HORDE_SLOTS] = {
	{ { CREATURE_GRIFFIN, 3, 2 },       { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_DWARF, 4, 1 },         { CREATURE_NONE, 0, 0 }, { CREATURE_DENDROID_GUARD, 2, 4 }, { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_STONE_GARGOYLE, 4, 1 },{ CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_IMP, 8, 0 },           { CREATURE_NONE, 0, 0 }, { CREATURE_HELL_HOUND, 3, 2 },     { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_SKELETON, 6, 0 },      { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_TROGLODYTE, 7, 0 },    { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_GOBLIN, 8, 0 },        { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_GNOLL, 6, 0 },         { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } },
	{ { CREATURE_PIXIE, 10, 0 },        { CREATURE_NONE, 0, 0 }, { CREATURE_NONE, 0, 0 },           { CREATURE_NONE, 0, 0 } }
};

struct TAdvObjectTraits
{
	unsigned char m_enterableFromNorth = 0;
	unsigned char m_clearedOnVisit = 0;
	unsigned char m_blocksLanding = 0;
	unsigned char m_isDecoration = 0;
};

// Populated once by ensureAdventureTablesInitialized() from exact retail objnames.cpp & initialize.cpp
extern TAdvObjectTraits g_advObjectTraitsStorage[ADVENTURE_OBJECT_TRAIT_COUNT];
extern const TAdvObjectTraits (&akAdvObjectTypeTraits)[ADVENTURE_OBJECT_TRAIT_COUNT];
extern int64_t g_hierarchyMask[TOWN_TYPE_COUNT][MAX_BUILDING_TYPE];
extern int64_t g_townEligibleBuildMask[TOWN_TYPE_COUNT];
extern int g_heroClassSkillChances[18][kNumSecSkills];

void ensureAdventureTablesInitialized();
const std::bitset<TOWN_TYPE_COUNT> & getAngelicAllianceAlignments();
void getMonsterCost(int creatureType, int outCost[NUM_RESOURCES]);
void getUpgradeCost(TCreatureType baseType, TCreatureType upgradedType, int count, long outCost[NUM_RESOURCES]);
TCreatureType siegeArtifactToCreature(TArtifact engine);

// Exact retail town dwelling -> creature type table [9 factions][14 dwellings (7 base + 7 upgraded)]
inline constexpr TCreatureType g_dwellingType[TOWN_TYPE_COUNT][14] = {
	// Castle
	{ CREATURE_PIKEMAN, CREATURE_ARCHER, CREATURE_GRIFFIN, CREATURE_SWORDSMAN, CREATURE_MONK, CREATURE_CAVALIER, CREATURE_ANGEL,
	  CREATURE_HALBERDIER, CREATURE_MARKSMAN, CREATURE_ROYAL_GRIFFIN, CREATURE_CRUSADER, CREATURE_ZEALOT, CREATURE_CHAMPION, CREATURE_ARCHANGEL },
	// Rampart
	{ CREATURE_CENTAUR, CREATURE_DWARF, CREATURE_WOOD_ELF, CREATURE_PEGASUS, CREATURE_DENDROID_GUARD, CREATURE_UNICORN, CREATURE_GREEN_DRAGON,
	  CREATURE_CENTAUR_CAPTAIN, CREATURE_BATTLE_DWARF, CREATURE_GRAND_ELF, CREATURE_SILVER_PEGASUS, CREATURE_DENDROID_SOLDIER, CREATURE_WAR_UNICORN, CREATURE_GOLD_DRAGON },
	// Tower
	{ CREATURE_GREMLIN, CREATURE_STONE_GARGOYLE, CREATURE_STONE_GOLEM, CREATURE_MAGE, CREATURE_GENIE, CREATURE_NAGA_SENTINEL, CREATURE_GIANT,
	  CREATURE_MASTER_GREMLIN, CREATURE_OBSIDIAN_GARGOYLE, CREATURE_IRON_GOLEM, CREATURE_ARCH_MAGE, CREATURE_MASTER_GENIE, CREATURE_NAGA_QUEEN, CREATURE_TITAN },
	// Inferno
	{ CREATURE_IMP, CREATURE_GOG, CREATURE_HELL_HOUND, CREATURE_DEMON, CREATURE_PIT_FIEND, CREATURE_EFREETI, CREATURE_DEVIL,
	  CREATURE_FAMILIAR, CREATURE_MAGOG, CREATURE_CERBERUS, CREATURE_HORNED_DEMON, CREATURE_PIT_LORD, CREATURE_EFREET_SULTAN, CREATURE_ARCH_DEVIL },
	// Necropolis
	{ CREATURE_SKELETON, CREATURE_WALKING_DEAD, CREATURE_WIGHT, CREATURE_VAMPIRE, CREATURE_LICH, CREATURE_BLACK_KNIGHT, CREATURE_BONE_DRAGON,
	  CREATURE_SKELETON_WARRIOR, CREATURE_ZOMBIE, CREATURE_WRAITH, CREATURE_VAMPIRE_LORD, CREATURE_POWER_LICH, CREATURE_DREAD_KNIGHT, CREATURE_GHOST_DRAGON },
	// Dungeon
	{ CREATURE_TROGLODYTE, CREATURE_HARPY, CREATURE_BEHOLDER, CREATURE_MEDUSA, CREATURE_MINOTAUR, CREATURE_MANTICORE, CREATURE_RED_DRAGON,
	  CREATURE_INFERNAL_TROGLODYTE, CREATURE_HARPY_HAG, CREATURE_EVIL_EYE, CREATURE_MEDUSA_QUEEN, CREATURE_MINOTAUR_KING, CREATURE_SCORPICORE, CREATURE_BLACK_DRAGON },
	// Stronghold
	{ CREATURE_GOBLIN, CREATURE_WOLF_RIDER, CREATURE_ORC, CREATURE_OGRE, CREATURE_ROC, CREATURE_CYCLOPS, CREATURE_BEHEMOTH,
	  CREATURE_HOBGOBLIN, CREATURE_WOLF_RAIDER, CREATURE_ORC_CHIEFTAIN, CREATURE_OGRE_MAGE, CREATURE_THUNDERBIRD, CREATURE_CYCLOPS_KING, CREATURE_ANCIENT_BEHEMOTH },
	// Fortress
	{ CREATURE_GNOLL, CREATURE_LIZARDMAN, CREATURE_SERPENT_FLY, CREATURE_BASILISK, CREATURE_GORGON, CREATURE_WYVERN, CREATURE_HYDRA,
	  CREATURE_GNOLL_MARAUDER, CREATURE_LIZARD_WARRIOR, CREATURE_DRAGON_FLY, CREATURE_GREATER_BASILISK, CREATURE_MIGHTY_GORGON, CREATURE_WYVERN_MONARCH, CREATURE_CHAOS_HYDRA },
	// Conflux
	{ CREATURE_PIXIE, CREATURE_AIR_ELEMENTAL, CREATURE_WATER_ELEMENTAL, CREATURE_FIRE_ELEMENTAL, CREATURE_EARTH_ELEMENTAL, CREATURE_PSYCHIC_ELEMENTAL, CREATURE_FIREBIRD,
	  CREATURE_SPRITE, CREATURE_STORM_ELEMENTAL, CREATURE_ICE_ELEMENTAL, CREATURE_ENERGY_ELEMENTAL, CREATURE_MAGMA_ELEMENTAL, CREATURE_MAGIC_ELEMENTAL, CREATURE_PHOENIX }
};

inline long getMarketValue(EGameResource resource)
{
	int idx = static_cast<int>(resource) + 1;
	if(idx < 0 || idx >= 8)
		return 1;
	return g_marketValues[idx];
}

inline double getTradeRatio(EGameResource source, EGameResource dest, double efficiency)
{
	if(efficiency <= 0.0)
		return 1e9;
	double srcVal = static_cast<double>(getMarketValue(source));
	double dstVal = static_cast<double>(getMarketValue(dest));
	double ratio = dstVal / (srcVal * efficiency);
	if(ratio >= 1.0)
		ratio = static_cast<double>(static_cast<long>(ratio + 0.999));
	else
		ratio = 1.0 / static_cast<double>(static_cast<long>(1.0 / ratio));
	return ratio;
}

// ============================================================================
// Shadow Adventure Map Objects
// ============================================================================

struct mine
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	signed char m_playerOwner = -1;
	int m_resourceType = 0; // 0..6 (or -1 for lighthouse)
	int m_dailyIncome = 0;
	type_point m_pos;
	armyGroup m_guards;
};

struct garrison
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	signed char m_playerOwner = -1;
	bool m_removableTroops = true;
	bool m_antiMagic = false;
	type_point m_pos;
	armyGroup m_garrisonArmy;
};

struct generator
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	signed char m_playerOwner = -1;
	type_point m_pos;
	TCreatureType m_creatureTypes[4] = {CREATURE_NONE, CREATURE_NONE, CREATURE_NONE, CREATURE_NONE};
	short m_creatureCounts[4] = {0, 0, 0, 0};
	armyGroup m_guards;
	bool m_isFree = false;

	signed char getOwner() const { return m_playerOwner; }
};

struct boat
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	type_point m_pos;
	bool m_occupied = false;
};

struct TBlackMarket
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	TArtifact m_artifacts[7] = {
		ARTIFACT_NONE, ARTIFACT_NONE, ARTIFACT_NONE, ARTIFACT_NONE,
		ARTIFACT_NONE, ARTIFACT_NONE, ARTIFACT_NONE
	};
};

struct type_university
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	TSecondarySkill m_skills[4] = {
		eSecSkillInvalid, eSecSkillInvalid, eSecSkillInvalid, eSecSkillInvalid
	};

	void initializeMagicSkills()
	{
		m_skills[0] = eSecSkillSchoolOfAirMagic;
		m_skills[1] = eSecSkillSchoolOfFireMagic;
		m_skills[2] = eSecSkillSchoolOfWaterMagic;
		m_skills[3] = eSecSkillSchoolOfEarthMagic;
	}
};

struct type_creature_bank
{
	armyGroup m_guards;
	int m_resources[NUM_RESOURCES] = {0};
	TCreatureType m_rewardCreature = CREATURE_NONE;
	int m_rewardCreatures = 0;
	std::vector<TArtifact> m_artifacts;
	bool m_visited = false;
};

struct BlackBoxData
{
	bool m_hasCustomGuardians = false;
	armyGroup m_guardians;
	int m_experienceBonus = 0;
	int m_resQty[NUM_RESOURCES] = {0};
	int m_primarySkillBonus[kNumPrimarySkills] = {0};
	struct SecSkillGain { TSecondarySkill m_type = eSecSkillInvalid; int m_level = 1; };
	std::vector<SecSkillGain> m_secondarySkills;
	std::vector<TArtifact> m_artifacts;
	std::vector<SpellID> m_spells;
	armyGroup m_creatures;
};

struct TSeerReward
{
	enum ERewardType : int
	{
		eRewardNone = 0,
		eRewardExperience = 1,
		eRewardMana = 2,
		eRewardMorale = 3,
		eRewardLuck = 4,
		eRewardResource = 5,
		eRewardPrimarySkill = 6,
		eRewardSecondarySkill = 7,
		eRewardArtifact = 8,
		eRewardSpell = 9,
		eRewardCreature = 10
	};

	ERewardType m_rewardType = eRewardNone;
	int m_param1 = 0; // quantity / skillType / artId / spellId / creatureType / bonus
	int m_param2 = 0; // resourceType / bonus / level / count

	int getValue(const hero * currentHero) const;
};

struct TSeerHut
{
	int m_id = -1;
	int m_vcmiObjectId = -1;
	type_point m_pos;
	bool m_hasQuest = false;
	bool m_expired = false;
	bool m_completed = false;
	unsigned char m_visitedPlayers = 0;

	// Quest satisfaction & payment info populated from VCMI CQuest
	bool m_isSatisfiedByActiveHero = false;
	int m_questPaymentGoldEquiv = 0;
	int m_questPaymentResources[NUM_RESOURCES] = {0};
	std::vector<TArtifact> m_questArtifacts;
	armyGroup m_questCreatures;

	TSeerReward m_reward;

	bool playerHasInfo(int player) const { return player >= 0 && player < 8 && (m_visitedPlayers & (1u << player)) != 0; }
	int getPaymentValue(int playerId) const;
	int getValue(const hero * currentHero) const;
};

struct TeleportLink
{
	int m_channelId = -1;
	int m_vcmiObjectId = -1;
	type_point m_pos;
	bool m_isOneWayEntrance = false;
	bool m_isOneWayExit = false;
	bool m_isSubterraneanGate = false;
	bool m_isWhirlpool = false;
};

struct NewmapCell
{
	int m_groundSet = eTerrainGrass;
	int m_roadSet = 0;       // 0=none, 1=dirt, 2=gravel, 3=cobblestone
	int m_riverSet = 0;
	int m_specialTerrain = -1; // MAGIC_PLAINS, CURSED_GROUND, etc. or -1
	unsigned char m_passable = 1;
	unsigned char m_isTrigger = 0;
	unsigned char m_isCoast = 0;
	unsigned char m_diggable = 1;
	unsigned char m_canBuildShip = 0;
	unsigned char m_isGuardedByMonster = 0;
	type_point m_guardMonsterPos;

	int m_type = NOTHING;     // TAdventureObjectType
	int m_extraInfo = 0;      // heroId / townId / mineId / garrisonId / generatorId / seerId / artId / etc.
	int m_objectIndex = 0;    // sub-index (border color, monster type, resource type, etc.)
	int m_vcmiObjectId = -1;  // VCMI ObjectInstanceID for direct interaction/lookup
	int m_objectAnchorX = -1;
	int m_objectAnchorY = -1;
	int m_itemId = 0;         // unique per-type bit index (0..31) for visit flags
	unsigned char m_playerKnowsMask = 0;

	// Object-specific attributes populated from VCMI CGObjectInstance
	int m_owner = -1;
	TCreatureType m_monsterType = CREATURE_NONE;
	int m_monsterCount = 0;
	int m_resourceType = 0;
	int m_resourceAmount = 0;
	TArtifact m_artifactId = ARTIFACT_NONE;
	int m_artifactPriceMode = 0; // 0=free, 1=2000g, 2=2500g+3res, 3=3000g+5res, 4=wisdom, 5=leadership
	int m_artifactPriceRes = 0;
	SpellID m_shrineSpell = SPELL_NONE;
	TSecondarySkill m_witchHutSkill = eSecSkillInvalid;
	int m_teleportChannel = -1;
	int m_campfireSize = 4;
	int m_campfireResource = WOOD;
	int m_fountainLuck = 1;
	int m_wheelGold = 1000;
	int m_windmillAmount = 3;
	int m_treePrice = 0; // 0=free, 1=2000g, 2=10gems
	bool m_gardenIsFull = true;
	bool m_magicSpringIsFull = true;
	bool m_pyramidGuarded = true;
	int m_shipyardBoatX = -1;
	int m_shipyardBoatY = -1;
	bool m_questGuardSatisfied = false;
	bool m_questGuardExpired = false;
	int m_questGuardPayment = 0;
	bool m_visitedByCurrentPlayer = false;
	bool m_visitedByActiveHero = false;
	bool m_hasGuardians = false;
	armyGroup m_guardians;
	type_creature_bank m_bankData;
	BlackBoxData m_blackBox;

	int getSpecialTerrain() const { return m_specialTerrain; }
	bool isWater() const { return m_groundSet == eTerrainWater; }
	bool isDiggable() const { return m_diggable != 0; }
	bool isPassable() const { return m_passable != 0; }
	bool cellIsTrigger() const { return m_isTrigger != 0; }
	int getMapObject() const { return m_type; }
	bool playerKnowsCell(int player) const { return player >= 0 && player < 8 && (m_playerKnowsMask & (1u << player)) != 0; }
	bool blocksLanding() const
	{
		if(m_type >= 0 && m_type < ADVENTURE_OBJECT_TRAIT_COUNT)
			return akAdvObjectTypeTraits[m_type].m_blocksLanding != 0;
		return m_type == TOWN || m_type == HERO || m_type == MONSTER || m_type == GARRISON
			|| m_type == BORDER_GUARD || m_type == QUEST_GUARD || m_type == BOAT;
	}
};

struct NewfullMap
{
	int m_size = 0;
	int m_levels = 1;
	std::vector<NewmapCell> m_cells;
	std::vector<unsigned char> m_visibility; // bitmask per player (bit p = visible to player p)

	void resize(int size, int levels)
	{
		m_size = size;
		m_levels = levels;
		size_t total = static_cast<size_t>(size) * static_cast<size_t>(size) * static_cast<size_t>(levels);
		m_cells.assign(total, NewmapCell{});
		m_visibility.assign(total, 0);
	}

	bool inBounds(int x, int y, int z) const
	{
		return x >= 0 && x < m_size && y >= 0 && y < m_size && z >= 0 && z < m_levels;
	}

	size_t indexOf(int x, int y, int z) const
	{
		return (static_cast<size_t>(z) * static_cast<size_t>(m_size) + static_cast<size_t>(y)) * static_cast<size_t>(m_size) + static_cast<size_t>(x);
	}

	NewmapCell * cell(int x, int y, int z)
	{
		if(!inBounds(x, y, z))
			return nullptr;
		return &m_cells[indexOf(x, y, z)];
	}

	const NewmapCell * cell(int x, int y, int z) const
	{
		if(!inBounds(x, y, z))
			return nullptr;
		return &m_cells[indexOf(x, y, z)];
	}

	unsigned char getVisibility(type_point pt) const
	{
		if(!inBounds(pt.m_x, pt.m_y, pt.m_z))
			return 0;
		return m_visibility[indexOf(pt.m_x, pt.m_y, pt.m_z)];
	}
};

// ============================================================================
// VCMI Adventure Action Sink (bridging shadow mutations -> VCMI IGameActionCallback)
// ============================================================================

class IRetailAdventureActionSink
{
public:
	virtual ~IRetailAdventureActionSink() = default;

	virtual bool isCancelled() const = 0;
	virtual bool isContactAllowed(int otherPlayerId) const = 0;

	// Resynchronize shadow state from VCMI's authoritative CGameState after a realized action
	virtual void resyncFromVCMI() = 0;

	// Movement & adventure spells
	// Returns true if the hero made progress (moved at least 1 tile, fought, visited, or teleported)
	virtual bool moveHero(int heroId, type_point dest, const std::vector<type_point> & retailPath, bool allowSpells) = 0;
	virtual bool castAdventureSpell(int heroId, SpellID spell, type_point targetPos, int targetTownVcmiId = -1) = 0;
	virtual bool digForGrail(int heroId) = 0;

	// Town & hero economy actions
	virtual bool buyBuilding(int townId, int retailBuildingId) = 0;
	virtual bool hireHero(int townId, int recruitSlot) = 0;
	virtual bool swapGarrisonHero(int townId) = 0;
	virtual bool recruitCreatures(int sourceVcmiObjId, int dstVcmiObjId, TCreatureType creature, int count, int level = -1) = 0;
	virtual bool upgradeCreature(int armedVcmiObjId, int slot, TCreatureType upgradedType) = 0;
	virtual bool buyWarMachineOrSpellbook(int heroId, TArtifact artifactId) = 0;
	virtual bool tradeResources(int sellRes, int buyRes, int sellAmount) = 0;
	virtual bool buildBoat(int shipyardVcmiObjId) = 0;

	// Army & artifact synchronization (diffs shadow result against live VCMI hero/garrison)
	virtual bool syncHeroArmyArrangement(int heroId, const armyGroup & desiredArmy) = 0;
	virtual bool syncArmySwap(int dstVcmiObjId, int srcVcmiObjId, const armyGroup & desiredDst, const armyGroup & desiredSrc) = 0;
	virtual bool syncHeroArtifacts(int heroId, const hero & desiredHero) = 0;
	virtual bool syncArtifactSwap(int srcHeroId, int dstHeroId, const hero & desiredSrc, const hero & desiredDst) = 0;
};

} // namespace RetailAI::shadow
