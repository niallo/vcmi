/*
 * RetailTraits.cpp, part of VCMI engine
 *
 * Retail Heroes III Complete static traits tables overlaid with VCMI LIBRARY
 * runtime data (and DATA/SPTRAITS.TXT AI values when present).
 */
#include "StdInc.h"
#include "RetailTraits.h"

#include "lib/CCreatureHandler.h"
#include "lib/GameLibrary.h"
#include "lib/entities/artifact/CArtifact.h"
#include "lib/entities/artifact/CArtHandler.h"
#include "lib/filesystem/ResourcePath.h"
#include "lib/modding/CModHandler.h"
#include "lib/spells/CSpellHandler.h"
#include "lib/texts/CLegacyConfigParser.h"

#include <mutex>

namespace RetailAI::shadow
{

const int64_t g_bitNumber[64] = {
	1LL << 0,  1LL << 1,  1LL << 2,  1LL << 3,  1LL << 4,  1LL << 5,  1LL << 6,  1LL << 7,
	1LL << 8,  1LL << 9,  1LL << 10, 1LL << 11, 1LL << 12, 1LL << 13, 1LL << 14, 1LL << 15,
	1LL << 16, 1LL << 17, 1LL << 18, 1LL << 19, 1LL << 20, 1LL << 21, 1LL << 22, 1LL << 23,
	1LL << 24, 1LL << 25, 1LL << 26, 1LL << 27, 1LL << 28, 1LL << 29, 1LL << 30, 1LL << 31,
	1LL << 32, 1LL << 33, 1LL << 34, 1LL << 35, 1LL << 36, 1LL << 37, 1LL << 38, 1LL << 39,
	1LL << 40, 1LL << 41, 1LL << 42, 1LL << 43, 1LL << 44, 1LL << 45, 1LL << 46, 1LL << 47,
	1LL << 48, 1LL << 49, 1LL << 50, 1LL << 51, 1LL << 52, 1LL << 53, 1LL << 54, 1LL << 55,
	1LL << 56, 1LL << 57, 1LL << 58, 1LL << 59, 1LL << 60, 1LL << 61, 1LL << 62, 1LL << 63
};

const unsigned char g_castleWallColumns[11] = {12, 29, 45, 62, 78, 96, 112, 130, 147, 165, 182};
const long g_castleWallGateTargets[5] = {6, 8, 9, 10, 12};
const unsigned char g_moatHexes[11] = {11, 28, 44, 61, 77, 95, 111, 129, 146, 164, 181};
const unsigned char g_innerMoatHexes[11] = {10, 27, 43, 60, 76, 94, 110, 128, 145, 163, 180};
const int g_moatDamage[TOWN_TYPE_COUNT] = {70, 70, 150, 90, 70, 90, 70, 90, 70};
const long g_wideDirectionRingIndex[8] = {0, 1, 2, 4, 5, 6, 7, 3};
const long g_wideDirectionRingOrder[8] = {0, 1, 2, 7, 3, 4, 5, 6};
const long g_hypnotizeTurns[kNumMasteries] = {1, 1, 2, 3};
const long g_chainLightningTargets[kNumMasteries] = {4, 4, 5, 5};
const TTerrainType g_townNativeTerrains[10] = {
	TERRAIN_NONE,
	eTerrainGrass,        // Castle
	eTerrainGrass,        // Rampart
	eTerrainSnow,         // Tower
	eTerrainLava,         // Inferno
	eTerrainDirt,         // Necropolis
	eTerrainSubterranean, // Dungeon
	eTerrainRough,        // Stronghold
	eTerrainSwamp,        // Fortress
	eTerrainGrass         // Conflux
};

// Exact retail static karma and flags from homm3-decomp/src/spelldefs.cpp
TSpellTraits g_spellTraits[kNumSpellsAndCreatureEffects] = {
	{ 0, 0x100002 }, { 0, 0x2 },      { 0, 0x2 },      { 0, 0x2 },      { 0, 0x2 },
	{ 0, 0x2 },      { 0, 0x100002 }, { 0, 0x100002 }, { 0, 0x100002 }, { 0, 0x100002 },
	{ 0, 0x81 },     { 0, 0x81 },     { 0, 0x81 },     { 0, 0x81 },     { 0, 0x100001 },
	{-1, 0x8211 },   {-1, 0x8211 },   {-1, 0x8211 },   {-1, 0x9211 },   { 0, 0x10211 },
	{ 0, 0x8281 },   { 0, 0x8281 },   { 0, 0x10281 },  { 0, 0x8281 },   { 0, 0x21201 },
	{ 0, 0x20201 },  { 0, 0x20201 },  { 1, 0x44845 },  { 1, 0x44845 },  { 1, 0x44815 },
	{ 1, 0x44845 },  { 1, 0x44845 },  { 1, 0x44845 },  { 1, 0x44845 },  { 1, 0x44815 },
	{ 0, 0x40041 },  { 1, 0x44815 },  { 1, 0x40841 },  { 1, 0x81011 },  { 1, 0x81011 },
	{ 1, 0x1011 },   { 1, 0x40845 },  {-1, 0x40045 },  { 1, 0x41845 },  { 1, 0x40845 },
	{-1, 0x40045 },  { 1, 0x44845 },  {-1, 0x40011 },  { 1, 0x40845 },  { 1, 0x40c45 },
	{-1, 0x40445 },  { 1, 0x40845 },  {-1, 0x40045 },  { 1, 0x41845 },  {-1, 0x41045 },
	{ 1, 0x40815 },  { 1, 0x40c15 },  {-1, 0x10a211 }, { 1, 0x45845 },  {-1, 0x41485 },
	{-1, 0x81415 },  {-1, 0x1425 },   {-1, 0x41415 },  { 1, 0x41011 },  { 0, 0x101 },
	{ 1, 0x41011 },  { 0, 0x80001 },  { 0, 0x80001 },  { 0, 0x80001 },  { 0, 0x80001 },
	{-1, 0x101c },   {-1, 0x101c },   {-1, 0x1018 },   {-1, 0x101c },   {-1, 0x101c },
	{-1, 0x101c },   { 0, 0x18 },     {-1, 0x218 },    {-1, 0x18 },     {-1, 0x18 },
	{-1, 0x18 }
};
const TSpellTraits (&akSpellTraits)[kNumSpellsAndCreatureEffects] = g_spellTraits;

// Exact retail static townType, level, attributes from homm3-decomp/src/creaturetype.cpp
TCreatureTypeTraits g_creatureTraits[kNumAllCreatureTypes] = {
	{ TOWN_CASTLE, 0, 0x10 },       { TOWN_CASTLE, 0, 0x10 },       { TOWN_CASTLE, 1, 0x14 },       { TOWN_CASTLE, 1, 0x8014 },
	{ TOWN_CASTLE, 2, 0x13 },       { TOWN_CASTLE, 2, 0x13 },       { TOWN_CASTLE, 3, 0x10 },       { TOWN_CASTLE, 3, 0x8010 },
	{ TOWN_CASTLE, 4, 0x14 },       { TOWN_CASTLE, 4, 0x1014 },     { TOWN_CASTLE, 5, 0x11 },       { TOWN_CASTLE, 5, 0x11 },
	{ TOWN_CASTLE, 6, 0x112 },      { TOWN_CASTLE, 6, 0x113 },      { TOWN_RAMPART, 0, 0x11 },      { TOWN_RAMPART, 0, 0x11 },
	{ TOWN_RAMPART, 1, 0x10 },      { TOWN_RAMPART, 1, 0x10 },      { TOWN_RAMPART, 2, 0x14 },      { TOWN_RAMPART, 2, 0x8014 },
	{ TOWN_RAMPART, 3, 0x13 },      { TOWN_RAMPART, 3, 0x13 },      { TOWN_RAMPART, 4, 0x10 },      { TOWN_RAMPART, 4, 0x10 },
	{ TOWN_RAMPART, 5, 0x11 },      { TOWN_RAMPART, 5, 0x11 },      { TOWN_RAMPART, 6, 0x8000009b },{ TOWN_RAMPART, 6, 0x8000009b },
	{ TOWN_TOWER, 0, 0x10 },        { TOWN_TOWER, 0, 0x14 },        { TOWN_TOWER, 1, 0x2 },         { TOWN_TOWER, 1, 0x2 },
	{ TOWN_TOWER, 2, 0x20400 },     { TOWN_TOWER, 2, 0x20400 },     { TOWN_TOWER, 3, 0x1014 },      { TOWN_TOWER, 3, 0x1814 },
	{ TOWN_TOWER, 4, 0x12 },        { TOWN_TOWER, 4, 0x12 },        { TOWN_TOWER, 5, 0x10011 },     { TOWN_TOWER, 5, 0x10011 },
	{ TOWN_TOWER, 6, 0x610 },       { TOWN_TOWER, 6, 0x1614 },      { TOWN_INFERNO, 0, 0x10 },      { TOWN_INFERNO, 0, 0x10 },
	{ TOWN_INFERNO, 1, 0x14 },      { TOWN_INFERNO, 1, 0x100014 },  { TOWN_INFERNO, 2, 0x11 },      { TOWN_INFERNO, 2, 0x90011 },
	{ TOWN_INFERNO, 3, 0x10 },      { TOWN_INFERNO, 3, 0x10 },      { TOWN_INFERNO, 4, 0x10 },      { TOWN_INFERNO, 4, 0x10 },
	{ TOWN_INFERNO, 5, 0x4012 },    { TOWN_INFERNO, 5, 0x4012 },    { TOWN_INFERNO, 6, 0x10110 },   { TOWN_INFERNO, 6, 0x10110 },
	{ TOWN_NECROPOLIS, 0, 0x60400 },{ TOWN_NECROPOLIS, 0, 0x60400 },{ TOWN_NECROPOLIS, 1, 0x60400 },{ TOWN_NECROPOLIS, 1, 0x60400 },
	{ TOWN_NECROPOLIS, 2, 0x60402 },{ TOWN_NECROPOLIS, 2, 0x60402 },{ TOWN_NECROPOLIS, 3, 0x70402 },{ TOWN_NECROPOLIS, 3, 0x70402 },
	{ TOWN_NECROPOLIS, 4, 0x160404},{ TOWN_NECROPOLIS, 4, 0x160404},{ TOWN_NECROPOLIS, 5, 0x60401 },{ TOWN_NECROPOLIS, 5, 0x60401 },
	{ TOWN_NECROPOLIS, 6, 0x80060483},{ TOWN_NECROPOLIS, 6, 0x80060483},{ TOWN_DUNGEON, 0, 0x10 },  { TOWN_DUNGEON, 0, 0x10 },
	{ TOWN_DUNGEON, 1, 0x12 },      { TOWN_DUNGEON, 1, 0x10012 },   { TOWN_DUNGEON, 2, 0x1814 },    { TOWN_DUNGEON, 2, 0x1814 },
	{ TOWN_DUNGEON, 3, 0x1015 },    { TOWN_DUNGEON, 3, 0x1015 },    { TOWN_DUNGEON, 4, 0x10 },      { TOWN_DUNGEON, 4, 0x10 },
	{ TOWN_DUNGEON, 5, 0x13 },      { TOWN_DUNGEON, 5, 0x13 },      { TOWN_DUNGEON, 6, 0x8000009b },{ TOWN_DUNGEON, 6, 0x8000049b },
	{ TOWN_STRONGHOLD, 0, 0x10 },   { TOWN_STRONGHOLD, 0, 0x10 },   { TOWN_STRONGHOLD, 1, 0x11 },   { TOWN_STRONGHOLD, 1, 0x8011 },
	{ TOWN_STRONGHOLD, 2, 0x14 },   { TOWN_STRONGHOLD, 2, 0x14 },   { TOWN_STRONGHOLD, 3, 0x10 },   { TOWN_STRONGHOLD, 3, 0x10 },
	{ TOWN_STRONGHOLD, 4, 0x13 },   { TOWN_STRONGHOLD, 4, 0x13 },   { TOWN_STRONGHOLD, 5, 0x34 },   { TOWN_STRONGHOLD, 5, 0x34 },
	{ TOWN_STRONGHOLD, 6, 0x91 },   { TOWN_STRONGHOLD, 6, 0x91 },   { TOWN_FORTRESS, 0, 0x10 },     { TOWN_FORTRESS, 0, 0x10 },
	{ TOWN_FORTRESS, 1, 0x14 },     { TOWN_FORTRESS, 1, 0x14 },     { TOWN_FORTRESS, 4, 0x11 },     { TOWN_FORTRESS, 4, 0x11 },
	{ TOWN_FORTRESS, 2, 0x12 },     { TOWN_FORTRESS, 2, 0x12 },     { TOWN_FORTRESS, 3, 0x11 },     { TOWN_FORTRESS, 3, 0x11 },
	{ TOWN_FORTRESS, 5, 0x13 },     { TOWN_FORTRESS, 5, 0x13 },     { TOWN_FORTRESS, 6, 0x90091 },  { TOWN_FORTRESS, 6, 0x90091 },
	{ TOWN_CONFLUX, 1, 0x20400 },   { TOWN_CONFLUX, 4, 0x20400 },   { TOWN_CONFLUX, 3, 0x24400 },   { TOWN_CONFLUX, 2, 0x20401 },
	{ eTownNeutral, 4, 0x20400 },   { eTownNeutral, 5, 0x20400 },   { TOWN_CONFLUX, 0, 0x12 },      { TOWN_CONFLUX, 0, 0x10012 },
	{ TOWN_CONFLUX, 5, 0xb0400 },   { TOWN_CONFLUX, 5, 0xb0400 },   { TOWN_CONFLUX, -1, 0x0 },      { TOWN_CONFLUX, 3, 0x20405 },
	{ TOWN_CONFLUX, -1, 0x0 },      { TOWN_CONFLUX, 2, 0x20400 },   { TOWN_CONFLUX, -1, 0x0 },      { TOWN_CONFLUX, 1, 0x20404 },
	{ TOWN_CONFLUX, -1, 0x0 },      { TOWN_CONFLUX, 4, 0x24402 },   { TOWN_CONFLUX, 6, 0x409b },    { TOWN_CONFLUX, 6, 0x409b },
	{ eTownNeutral, 6, 0x8000009b },{ eTownNeutral, 6, 0x80000091 },{ eTownNeutral, 6, 0x80000093 },{ eTownNeutral, 6, 0x8000009b },
	{ eTownNeutral, 5, 0x1014 },    { eTownNeutral, 3, 0x14 },      { eTownNeutral, 0, 0x14 },      { eTownNeutral, 0, 0x10 },
	{ eTownNeutral, 1, 0x11 },      { eTownNeutral, 2, 0x60400 },   { eTownNeutral, 2, 0x11 },      { eTownNeutral, 1, 0x10 },
	{ eTownNeutral, 4, 0x10 },      { eTownNeutral, 0, 0x20465 },   { eTownNeutral, 4, 0x31445 },   { eTownNeutral, 0, 0x20441 },
	{ eTownNeutral, 0, 0x20440 },   { eTownNeutral, 0, 0x20444 }
};
const TCreatureTypeTraits (&akCreatureTypeTraits)[kNumAllCreatureTypes] = g_creatureTraits;

TArtifactTraits g_artifactTraits[ARTIFACT_COUNT] = {};
const TArtifactTraits (&akArtifactTraits)[ARTIFACT_COUNT] = g_artifactTraits;

static std::bitset<ARTIFACT_COUNT> makeComboBits(std::initializer_list<int> ids)
{
	std::bitset<ARTIFACT_COUNT> bits;
	for(int id : ids)
		if(id >= 0 && id < ARTIFACT_COUNT)
			bits.set(static_cast<size_t>(id));
	return bits;
}

TCombinationArtifact g_combinationArtifactTable[12] = {
	{ 0x81, makeComboBits({0x24, 0x21, 0x23, 0x1f, 0x20, 0x22}) },
	{ 0x82, makeComboBits({0x36, 0x37, 0x38}) },
	{ 0x83, makeComboBits({0x5f, 0x60, 0x5e}) },
	{ 0x84, makeComboBits({0x14, 0x08, 0x1a, 0x0e}) },
	{ 0x85, makeComboBits({0x76, 0x77, 0x78, 0x79, 0x7a}) },
	{ 0x86, makeComboBits({0x2c, 0x2b, 0x2a, 0x26, 0x27, 0x25, 0x2d, 0x29, 0x28}) },
	{ 0x87, makeComboBits({0x18, 0x0c, 0x1e, 0x12}) },
	{ 0x88, makeComboBits({0x7b, 0x47}) },
	{ 0x89, makeComboBits({0x3c, 0x3d, 0x3e}) },
	{ 0x8a, makeComboBits({0x49, 0x4a, 0x4b}) },
	{ 0x8b, makeComboBits({0x4c, 0x4e, 0x4d}) },
	{ 0x8c, makeComboBits({0x6f, 0x6d, 0x6e, 0x71}) }
};
const TCombinationArtifact * g_combinationArtifacts = g_combinationArtifactTable;

THeroSpecificAbility g_heroSpecificAbilitiesStorage[HERO_COUNT] = {
	{ eHeroAbilitySecondarySkill, eSecSkillArchery },
	{ eHeroAbilityCreature, 2 },
	{ eHeroAbilityCreature, CREATURE_GRIFFIN },
	{ eHeroAbilitySecondarySkill, eSecSkillNavigation },
	{ eHeroAbilitySecondarySkill, eSecSkillEstates },
	{ eHeroAbilityCreature, 6 },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, CREATURE_CAVALIER },
	{ eHeroAbilitySecondarySkill, eSecSkillFirstAid },
	{ eHeroAbilitySpell, 41 },
	{ eHeroAbilitySpell, 45 },
	{ eHeroAbilitySpell, 20 },
	{ eHeroAbilityCreature, 8 },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilitySpell, 48 },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilitySecondarySkill, eSecSkillDefense },
	{ eHeroAbilityCreature, CREATURE_DWARF },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityCreature, CREATURE_DENDROID_GUARD },
	{ eHeroAbilitySecondarySkill, eSecSkillMagicResistance },
	{ eHeroAbilityCreature, CREATURE_WOOD_ELF },
	{ eHeroAbilityCreature, 24 },
	{ eHeroAbilitySecondarySkill, eSecSkillLogistics },
	{ eHeroAbilitySpell, 55 },
	{ eHeroAbilitySpell, 37 },
	{ eHeroAbilitySecondarySkill, eSecSkillIntelligence },
	{ eHeroAbilitySecondarySkill, eSecSkillFirstAid },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilitySpell, 51 },
	{ eHeroAbilitySpell, 16 },
	{ eHeroAbilityCreature, CREATURE_PEGASUS },
	{ eHeroAbilityCreature, CREATURE_STONE_GARGOYLE },
	{ eHeroAbilityCreature, 36 },
	{ eHeroAbilityCreature, CREATURE_STONE_GOLEM },
	{ eHeroAbilitySecondarySkill, eSecSkillDefense },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, CREATURE_NAGA_SENTINEL },
	{ eHeroAbilityResource, 1 },
	{ eHeroAbilityCreature, 36 },
	{ eHeroAbilitySpell, 60 },
	{ eHeroAbilitySecondarySkill, eSecSkillMysticism },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilitySpell, 51 },
	{ eHeroAbilityCreature, CREATURE_MAGE },
	{ eHeroAbilitySpell, 19 },
	{ eHeroAbilitySpell, 53 },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityCreature, 46 },
	{ eHeroAbilityCreature, 52 },
	{ eHeroAbilityCreature, 48 },
	{ eHeroAbilityCreature, CREATURE_IMP },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityCreature, 44 },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, 50 },
	{ eHeroAbilitySecondarySkill, eSecSkillIntelligence },
	{ eHeroAbilitySpell, 22 },
	{ eHeroAbilitySecondarySkill, eSecSkillMysticism },
	{ eHeroAbilitySpell, 45 },
	{ eHeroAbilityResource, 3 },
	{ eHeroAbilitySpell, 43 },
	{ eHeroAbilitySecondarySkill, eSecSkillSorcery },
	{ eHeroAbilitySpell, 21 },
	{ eHeroAbilityCreature, CREATURE_WALKING_DEAD },
	{ eHeroAbilityCreature, CREATURE_VAMPIRE },
	{ eHeroAbilityCreature, CREATURE_LICH },
	{ eHeroAbilityCreature, CREATURE_WIGHT },
	{ eHeroAbilityCreature, CREATURE_BLACK_KNIGHT },
	{ eHeroAbilitySecondarySkill, eSecSkillNecromancy },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityCreature, CREATURE_SKELETON },
	{ eHeroAbilitySpell, 24 },
	{ eHeroAbilitySpell, 23 },
	{ eHeroAbilitySecondarySkill, eSecSkillSorcery },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilitySpell, 39 },
	{ eHeroAbilitySpell, 46 },
	{ eHeroAbilitySecondarySkill, eSecSkillNecromancy },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityCreature, 72 },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, CREATURE_MINOTAUR },
	{ eHeroAbilityCreature, 74 },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilitySecondarySkill, eSecSkillLogistics },
	{ eHeroAbilityCreature, 80 },
	{ eHeroAbilityCreature, CREATURE_TROGLODYTE },
	{ eHeroAbilitySpell, 38 },
	{ eHeroAbilitySecondarySkill, eSecSkillMysticism },
	{ eHeroAbilitySecondarySkill, eSecSkillSorcery },
	{ eHeroAbilitySpell, 38 },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilitySpell, 23 },
	{ eHeroAbilityResource, 4 },
	{ eHeroAbilitySpell, 46 },
	{ eHeroAbilityCreature, CREATURE_CYCLOPS },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, 88 },
	{ eHeroAbilityCreature, 92 },
	{ eHeroAbilityCreature, 84 },
	{ eHeroAbilityCreature, 90 },
	{ eHeroAbilitySecondarySkill, eSecSkillOffense },
	{ eHeroAbilityCreature, 86 },
	{ eHeroAbilitySecondarySkill, eSecSkillSorcery },
	{ eHeroAbilityCreature, 90 },
	{ eHeroAbilitySecondarySkill, eSecSkillLogistics },
	{ eHeroAbilitySpell, 53 },
	{ eHeroAbilitySpell, 44 },
	{ eHeroAbilitySecondarySkill, eSecSkillOffense },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilityResource, 5 },
	{ eHeroAbilityCreature, CREATURE_BASILISK },
	{ eHeroAbilityCreature, 98 },
	{ eHeroAbilityCreature, 100 },
	{ eHeroAbilitySecondarySkill, eSecSkillDefense },
	{ eHeroAbilityCreature, 102 },
	{ eHeroAbilityCreature, 104 },
	{ eHeroAbilityCreature, CREATURE_BALLISTA },
	{ eHeroAbilityCreature, CREATURE_WYVERN },
	{ eHeroAbilitySpell, 45 },
	{ eHeroAbilitySecondarySkill, eSecSkillMysticism },
	{ eHeroAbilitySecondarySkill, eSecSkillNavigation },
	{ eHeroAbilitySecondarySkill, eSecSkillFirstAid },
	{ eHeroAbilitySpell, 46 },
	{ eHeroAbilitySecondarySkill, eSecSkillSorcery },
	{ eHeroAbilitySecondarySkill, eSecSkillIntelligence },
	{ eHeroAbilitySecondarySkill, eSecSkillEagleEye },
	{ eHeroAbilityCreatureUniversal, CREATURE_PSYCHIC_ELEMENTAL, 3, 3, 0 },
	{ eHeroAbilityCreatureUniversal, CREATURE_EARTH_ELEMENTAL, 2, 1, 5 },
	{ eHeroAbilityCreatureUniversal, CREATURE_FIRE_ELEMENTAL, 1, 2, 2 },
	{ eHeroAbilityCreatureUniversal, CREATURE_WATER_ELEMENTAL, 2, 0, 0 },
	{ eHeroAbilityCreatureUniversal, CREATURE_PSYCHIC_ELEMENTAL, 3, 3, 0 },
	{ eHeroAbilityCreatureUniversal, CREATURE_EARTH_ELEMENTAL, 2, 1, 5 },
	{ eHeroAbilityCreatureUniversal, CREATURE_FIRE_ELEMENTAL, 1, 2, 2 },
	{ eHeroAbilityCreatureUniversal, CREATURE_WATER_ELEMENTAL, 2, 0, 0 },
	{ eHeroAbilitySpell, 13 },
	{ eHeroAbilitySpell, 53 },
	{ eHeroAbilitySpell, 15 },
	{ eHeroAbilitySpell, 46 },
	{ eHeroAbilitySpell, 43 },
	{ eHeroAbilitySpell, 47 },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityResource, 6 },
	{ eHeroAbilityKind5, 2 },
	{ -1, 0 },
	{ eHeroAbilityCreature, 6 },
	{ eHeroAbilityCreatureUpgrade, 8, 0, 0, 0, CREATURE_MAGE, CREATURE_ENCHANTER },
	{ eHeroAbilityCreatureUpgrade, 2, 0, 0, 0, CREATURE_WOOD_ELF, CREATURE_SHARPSHOOTER },
	{ eHeroAbilityCreatureUniversal, 96, 5, 5, 10 },
	{ eHeroAbilityCreatureUniversal, CREATURE_BLACK_KNIGHT, 5, 5, 10 },
	{ eHeroAbilityDragons, 0, 5, 5, 0 },
	{ eHeroAbilityCreature, 7 },
	{ eHeroAbilityDragons, 0, 5, 5, 0 },
	{ eHeroAbilityCreature, 90 },
	{ eHeroAbilityCreatureUniversal, CREATURE_DEVIL, 4, 2, 0 }
};
const THeroSpecificAbility (&g_heroSpecificAbilities)[HERO_COUNT] = g_heroSpecificAbilitiesStorage;

namespace
{

std::mutex g_traitsMutex;
bool g_traitsInitialized = false;
std::vector<TCreatureTypeTraits> g_extraCreatureTraits;
TCreatureTypeTraits g_defaultCreatureTraits;
TSpellTraits g_defaultSpellTraits;
TArtifactTraits g_defaultArtifactTraits;

unsigned int synthesizeCreatureAttributes(const CCreature * cre)
{
	unsigned int attr = 0;
	if(!cre)
		return attr;

	if(cre->isDoubleWide())
		attr |= creatureDoubleWide;
	if(cre->hasBonusOfType(BonusType::FLYING))
		attr |= creatureFlyingArmy;
	if(cre->hasBonusOfType(BonusType::SHOOTER))
		attr |= creatureShootingArmy;
	if(cre->hasBonusOfType(BonusType::TWO_HEX_ATTACK_BREATH))
		attr |= creatureHasExtendedAttack;
	if(cre->isLiving())
		attr |= creatureAlive;
	if(cre->hasBonusOfType(BonusType::CATAPULT))
		attr |= creatureCatapult;
	if(cre->hasBonusOfType(BonusType::SIEGE_WEAPON))
		attr |= creatureSiegeWeapon;
	if(cre->hasBonusOfType(BonusType::KING))
	{
		int kingVal = cre->valOfBonuses(BonusType::KING);
		if(kingVal >= 3) attr |= creatureKing3;
		else if(kingVal == 2) attr |= creatureKing2;
		else attr |= creatureKing1;
	}
	if(cre->hasBonusOfType(BonusType::MIND_IMMUNITY))
		attr |= creatureImmuneToMindSpells;
	if(cre->hasBonusOfType(BonusType::NO_MELEE_PENALTY))
		attr |= creatureNoMeleePenalty;
	if(cre->hasBonusOfType(BonusType::SPELL_SCHOOL_IMMUNITY, BonusSubtypeID(SpellSchool::FIRE)))
		attr |= creatureImmuneToFireSpells;
	if(cre->hasBonusOfType(BonusType::ADDITIONAL_ATTACK))
		attr |= creatureTwoAttacks;
	if(cre->hasBonusOfType(BonusType::BLOCKS_RETALIATION))
		attr |= creatureFreeAttack;
	if(cre->hasBonusOfType(BonusType::NO_MORALE))
		attr |= creatureNoMorale;
	if(cre->hasBonusOfType(BonusType::UNDEAD))
		attr |= creatureUndead;
	if(cre->hasBonusOfType(BonusType::ATTACKS_ALL_ADJACENT))
		attr |= creatureMultiHeaded;
	if(cre->hasBonusOfType(BonusType::DRAGON_NATURE))
		attr |= creatureDragon;

	return attr;
}

void fillCreatureRowFromVCMI(TCreatureTypeTraits & dst, const CCreature * cre, bool preserveRetailFlags)
{
	if(!cre)
		return;

	if(!preserveRetailFlags)
	{
		int faction = cre->getFactionID().getNum();
		dst.townType = (faction >= 0 && faction < TOWN_TYPE_COUNT) ? faction : eTownNeutral;
		dst.level = std::max(0, cre->getLevel() - 1);
		dst.attributes = synthesizeCreatureAttributes(cre);
	}

	const auto & fullCost = cre->getFullRecruitCost();
	for(int r = 0; r < NUM_RESOURCES; ++r)
		dst.cost[r] = fullCost[GameResID(r)];

	dst.baseFightValue = cre->getFightValue();
	dst.AI_value = cre->getAIValue();
	dst.growthRate = cre->getGrowth();
	dst.horde_growth_rate = static_cast<short>(cre->getHorde());
	dst.hitPoints = std::max(1, cre->getBaseHitPoints());
	dst.speed = std::max(0, cre->getBaseSpeed());
	dst.attackSkill = cre->getBaseAttack();
	dst.defenseSkill = cre->getBaseDefense();
	dst.damageLowBound = std::max(0, cre->getBaseDamageMin());
	dst.damageHighBound = std::max(dst.damageLowBound, cre->getBaseDamageMax());
	dst.numShots = cre->getBaseShots();
	dst.m_hasSpell = cre->getBaseSpellPoints();
	dst.wanderingLow = cre->getAdvMapAmountMin();
	dst.wanderingHigh = cre->getAdvMapAmountMax();
}

void loadRetailSpellAIValuesFromSptraits()
{
	if(!LIBRARY || !LIBRARY->modh.get())
		return;

	try
	{
		CLegacyConfigParser parser(TextPath::builtin("DATA/SPTRAITS.TXT"), *LIBRARY->modh, CLegacyConfigParser::EFormat::SPREADSHEET);
		auto skip = [&](int cnt)
		{
			for(int i = 0; i < cnt; ++i)
				parser.endLine();
		};
		int spellId = 0;
		auto readSection = [&]()
		{
			do
			{
				parser.readString(); // name
				parser.readString(); // abbrev
				parser.readNumber(); // level
				for(int s = 0; s < 4; ++s) parser.readString(); // schools
				parser.readNumArray<si32>(4); // mana costs
				parser.readNumber(); // power factor
				parser.readNumArray<si32>(4); // mastery bonuses
				for(int t = 0; t < TOWN_TYPE_COUNT; ++t) parser.readNumber(); // town chances
				auto aiVals = parser.readNumArray<si32>(4);
				if(spellId >= 0 && spellId < kNumSpellsAndCreatureEffects)
				{
					for(int m = 0; m < kNumMasteries; ++m)
						g_spellTraits[spellId].m_AI_value[m] = aiVals[m];
				}
				for(int d = 0; d < 4; ++d) parser.readString(); // descriptions
				parser.readString(); // attributes
				++spellId;
			}
			while(parser.endLine() && !parser.isNextEntryEmpty());
		};

		skip(5);
		readSection(); // adventure spells
		skip(3);
		readSection(); // combat spells
		skip(3);
		readSection(); // creature abilities
	}
	catch(...)
	{
		// Fallback defaults if SPTRAITS.TXT is unavailable in a custom data environment
		for(int i = 0; i < kNumSpells; ++i)
		{
			if(g_spellTraits[i].m_AI_value[0] == 0)
			{
				int base = (g_spellTraits[i].m_level + 1) * 10;
				for(int m = 0; m < kNumMasteries; ++m)
					g_spellTraits[i].m_AI_value[m] = base + m * 5;
			}
		}
	}
}

} // namespace

void ensureTraitsInitialized()
{
	std::lock_guard<std::mutex> lock(g_traitsMutex);
	if(g_traitsInitialized || !LIBRARY)
		return;

	// 1. Spells from LIBRARY->spellh
	if(LIBRARY->spellh.get())
	{
		for(int i = 0; i < kNumSpellsAndCreatureEffects && i < static_cast<int>(LIBRARY->spellh->size()); ++i)
		{
			const CSpell * sp = static_cast<const CSpell *>(LIBRARY->spellh->getById(::SpellID(i)));
			if(!sp)
				continue;

			auto & row = g_spellTraits[i];
			row.m_level = sp->getLevel();

			unsigned int schoolMask = 0;
			if(sp->hasSchool(SpellSchool::AIR))   schoolMask |= eSchoolAir;
			if(sp->hasSchool(SpellSchool::FIRE))  schoolMask |= eSchoolFire;
			if(sp->hasSchool(SpellSchool::WATER)) schoolMask |= eSchoolWater;
			if(sp->hasSchool(SpellSchool::EARTH)) schoolMask |= eSchoolEarth;
			row.m_school = static_cast<TSpellSchool>(schoolMask);

			row.m_power_factor = sp->getBasePower();
			for(int m = 0; m < kNumMasteries; ++m)
			{
				row.m_manaCost[m] = sp->getCost(m);
				row.m_mastery_bonus[m] = sp->getLevelPower(m);
			}
			for(int t = 0; t < TOWN_TYPE_COUNT; ++t)
				row.m_townGetsItChance[t] = sp->getProbability(FactionID(t));
		}
		loadRetailSpellAIValuesFromSptraits();
	}

	// 2. Creatures from LIBRARY->creh
	if(LIBRARY->creh.get())
	{
		for(int i = 0; i < kNumAllCreatureTypes && i < static_cast<int>(LIBRARY->creh->size()); ++i)
		{
			const CCreature * cre = static_cast<const CCreature *>(LIBRARY->creh->getById(CreatureID(i)));
			fillCreatureRowFromVCMI(g_creatureTraits[i], cre, true);
		}
		// Keep extra storage for modded creatures >= kNumAllCreatureTypes
		size_t totalCreatures = LIBRARY->creh->size();
		if(totalCreatures > kNumAllCreatureTypes)
		{
			g_extraCreatureTraits.resize(totalCreatures - kNumAllCreatureTypes);
			for(size_t i = kNumAllCreatureTypes; i < totalCreatures; ++i)
			{
				const CCreature * cre = static_cast<const CCreature *>(LIBRARY->creh->getById(CreatureID(static_cast<int>(i))));
				fillCreatureRowFromVCMI(g_extraCreatureTraits[i - kNumAllCreatureTypes], cre, false);
			}
		}
	}

	// 3. Artifacts from LIBRARY->arth + combination recipes
	for(int i = 0; i < ARTIFACT_COUNT; ++i)
	{
		g_artifactTraits[i].m_comboType = -1;
		g_artifactTraits[i].m_targetCombo = -1;
	}
	for(int c = 0; c < 12; ++c)
	{
		int assembledId = g_combinationArtifactTable[c].m_artifactId;
		if(assembledId >= 0 && assembledId < ARTIFACT_COUNT)
			g_artifactTraits[assembledId].m_comboType = c;
		for(int i = 0; i < ARTIFACT_COUNT; ++i)
		{
			if(g_combinationArtifactTable[c].m_components.test(static_cast<size_t>(i)))
				g_artifactTraits[i].m_targetCombo = c;
		}
	}
	if(LIBRARY->arth.get())
	{
		for(int i = 0; i < ARTIFACT_COUNT && i < static_cast<int>(LIBRARY->arth->size()); ++i)
		{
			const CArtifact * art = static_cast<const CArtifact *>(LIBRARY->arth->getById(ArtifactID(i)));
			if(!art)
				continue;
			g_artifactTraits[i].m_cost = static_cast<int>(art->getPrice());
			g_artifactTraits[i].m_class = static_cast<int>(art->aClass);
		}
	}

	g_traitsInitialized = true;
}

const TCreatureTypeTraits & getCreatureTraits(int type)
{
	if(type >= 0 && type < kNumAllCreatureTypes)
		return g_creatureTraits[type];
	if(type >= kNumAllCreatureTypes)
	{
		size_t idx = static_cast<size_t>(type - kNumAllCreatureTypes);
		if(idx < g_extraCreatureTraits.size())
			return g_extraCreatureTraits[idx];
	}
	return g_defaultCreatureTraits;
}

const TSpellTraits & getSpellTraits(int spell)
{
	if(spell >= 0 && spell < kNumSpellsAndCreatureEffects)
		return g_spellTraits[spell];
	return g_defaultSpellTraits;
}

const TArtifactTraits & getArtifactTraits(int artId)
{
	if(artId >= 0 && artId < ARTIFACT_COUNT)
		return g_artifactTraits[artId];
	return g_defaultArtifactTraits;
}

} // namespace RetailAI::shadow
