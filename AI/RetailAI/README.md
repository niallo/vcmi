# RetailAI (`RetailBattleAI` and `RetailAdventureAI`)

`AI/RetailAI/` integrates the decompiled Heroes of Might and Magic III Complete (4.0 / engine 3.2) tactical combat AI and adventure map AI into VCMI using a **Shadow-State Adapter** architecture.

## Architecture

Rather than rewriting HoMM3's heuristics onto VCMI native classes, `RetailAI` ports the retail decision routines directly onto lightweight shadow mirror structs (`combatManager`, `army`, `hero`, `town`, `playerData`, `game`, `NewfullMap`, `NewmapCell`, `searchArray`) and bridges them to VCMI at two clean boundaries:

1. **Thread-local re-entrant context (`RetailContext.h`)**
   - Replaces retail's global singletons (`g_combatManager`, `g_searchArray`, `g_game`, `g_aiPlayers`, `g_philAI`, `g_currentPlayer`, `g_netLocalGamePos`, `g_curPlayerBit`, CRT `rand()`) with per-battle / per-player `RetailContext` instances bound via RAII (`ScopedRetailContext`).
   - Uses an MSVC-compatible 15-bit LCG (`seed = seed * 214013u + 2531011u; (seed >> 16) & 0x7fff`) inside each context for deterministic `random()`/`sRandom()` rolls.
   - All immutable lookup tables (`g_constArtifactEffects`, `akAdvObjectTypeTraits`, `g_hierarchyMask`, `g_heroClassSkillChances`) are initialized once via `std::call_once`.

2. **Tactical Combat AI (`RetailBattleAI` + `RetailBattleAdapter`)**
   - Ported from `ai.cpp`, `ai_tactical.cpp`, combat pathfinding (`findpath.cpp`, `path.cpp`), and war-machine automation (`command.cpp`, `cmbtmgr.cpp`).
   - Supports concurrent `BattleID`s via per-battle `CombatSession` instances (`waitTillRealize == false`, non-blocking on `runNetwork`).
   - Snapshots VCMI's `CBattleInfoCallback` into shadow `combatManager` on every `activeStack` and `yourTacticPhase`, runs retail `doSpellAI()`, `aiCheckRetreat()`, war-machine automation, tactics placement, and `doCompAI()`, and translates the 4-field mailbox (`m_nextAction`, `m_nextActionExtra`, `m_nextActionGridIndex`, `m_nextActionGridIndex2`) into validated VCMI `BattleAction`s.

3. **Adventure AI (`RetailAdventureAI` + `RetailAdventureAdapter`)**
   - Ported from `philai.cpp`, `ai_player.cpp`, `ai_combat.cpp` (`aiValueOfCombat` / `aiApproximateStrength`), adventure pathfinding (`findpath.cpp`, `search.cpp`), Grail puzzle logic (`puzzlewindow.cpp`), and Seer Hut valuation (`seerhut.cpp`).
   - Implements `CAdventureAI`, paired with `RetailBattleAI` (`getBattleAIName() == "RetailBattleAI"`).
   - Runs turns asynchronously via `AsyncRunner` + `std::shared_lock<CGameState::mutex>` with `cc->waitTillRealize = true` (automatically suspended/restored across battles by `CAdventureAI`).
   - `RetailAdventureAdapter::syncFromVCMI` builds the shadow world snapshot behind a single adapter boundary and `VCMIAdventureActionSink` translates shadow mutations (movement, adventure spells, Grail digging, town construction, hero hiring, creature recruitment/upgrading/splitting/swapping, artifact equipping/swapping/assembly, resource trading, boat building) into `IGameActionCallback` requests with post-action resynchronization.
   - Evaluates blocking callbacks (`heroGotLevel`, `showBlockingDialog`, `showGarrisonDialog`, `heroExchangeStarted`, `showUniversityWindow`, `showMarketWindow`, `showRecruitmentDialog`, `showMapObjectSelectDialog`, `showTeleportDialog`, `showTavernWindow`, `showHillFortWindow`) on isolated shadow snapshots to prevent mutex deadlocks with active turn execution.
   - Persists retail's saved AI fields (`m_personality`, `m_puzzleGuess`, per-hero `m_pathTarget`/`m_targetDistance`/`m_isSleeping`, per-town `m_threateningHeroes`) via `cb->saveLocalState` under `PlayerState::playerLocalSettings["retailAI"]`.

## Building and Selecting

- Enable at CMake configure time with `-DENABLE_RETAIL_AI=ON` (enabled by default).
- In VCMI settings (`config/schemas/settings.json` or the Qt Launcher AI settings tab):
  - Adventure AI (`adventureAlliedAI`, `adventureEnemyAI`): `"RetailAdventureAI"`
  - Combat AI (`combatEnemyAI`, `combatAlliedAI`, `combatNeutralAI`): `"RetailBattleAI"`

## Intentional Deltas from Retail `HEROES3.EXE`

- **Server-side AI-vs-AI combat**: Retail resolves AI-vs-AI battles directly with `aiQuickCombat()` in `ai_combat.cpp`. In VCMI, all battles are executed by VCMI's server combat engine, so `RetailAdventureAI` delegates every battle to `RetailBattleAI`. `aiValueOfCombat()` and `aiApproximateStrength()` still run the ported retail `ai_combat.cpp` simulation for adventure target valuation, threat detection, and join/bribe decisions.
- **Difficulty cheats**: Retail difficulty-dependent economy/resource/mobility cheats handled outside the AI routines are not injected by `RetailAI`; VCMI's standard server difficulty rules and starting resources apply.
- **Authoritative VCMI/Lua combat rules**: Actual combat damage, luck/morale triggers, and spell effects are computed by VCMI's server and Lua scripts (`scripts/damage/damageCalculator.lua`, `scripts/spells/`). `RetailBattleAI` uses retail's combat formulas to score candidate actions and then validates every emitted `BattleAction` against VCMI's legal move/target checks.
- **Fog-of-war adapter boundary**: Retail `philai.cpp`/`ai_player.cpp` reads the full map directly while consulting per-player visibility bits (`m_visibility`) where retail checks Fog of War. `RetailAdventureAdapter::syncFromVCMI` preserves these exact semantics behind a single read-only `IGameInfoCallback::gameState()` boundary, while all executed movements and interactions respect VCMI's `CPathfinder` and simultaneous-turns `cb->isContactAllowed` rules.
- **Modded / non-vanilla entities**: Entities outside HoMM3 Complete's fixed tables (144 artifacts, 70 spells, 9 towns, 44 buildings, 232 object types) are handled with safe bounds-checked fallbacks so modded content never causes out-of-bounds table access.
- **Grail puzzle reveal mask**: `aiAttemptPuzzleGuess()` uses retail's exact difficulty thresholds (`{1.1, 0.5, 0.25, 0.0, 0.0}`) and `matchPuzzle()` terrain/object comparison, approximating retail's per-piece sprite masks with a deterministic outer-to-inner spiral across the 19x17 puzzle grid.
- **UI/audio/network stripping**: All Win32/UI/audio/cursor/network polling calls (`checkDoMain`, `pollSound`, `turnOffHighlighter`, hourglass, modal dialogs) are removed.
