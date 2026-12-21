set(retailAI_SRCS
	RetailAdventureAI.cpp
	RetailAdventureAdapter.cpp
	RetailBattleAI.cpp
	RetailBattleAdapter.cpp
	shadow/RetailAIPlayer.cpp
	shadow/RetailAdventureCombat.cpp
	shadow/RetailAdventurePath.cpp
	shadow/RetailAdventureState.cpp
	shadow/RetailCombatCore.cpp
	shadow/RetailCombatTactical.cpp
	shadow/RetailPath.cpp
	shadow/RetailPhilAI.cpp
	shadow/RetailShadowCore.cpp
	shadow/RetailSpellValue.cpp
	shadow/RetailTraits.cpp
)

set(retailAI_HEADERS
	StdInc.h
	RetailAdventureAI.h
	RetailAdventureAdapter.h
	RetailBattleAI.h
	RetailBattleAdapter.h
	RetailContext.h
	shadow/RetailAdventureAI.h
	shadow/RetailAdventureCombat.h
	shadow/RetailAdventureTypes.h
	shadow/RetailCombatAI.h
	shadow/RetailDecompCompat.h
	shadow/RetailShadowCore.h
	shadow/RetailSpellValue.h
	shadow/RetailTraits.h
	shadow/RetailTypes.h
)

assign_source_group(${retailAI_SRCS} ${retailAI_HEADERS})

add_library(RetailAI OBJECT ${retailAI_SRCS} ${retailAI_HEADERS})
target_compile_definitions(RetailAI PRIVATE VCMI_DLL=1)

# Relax legacy decomp port warnings that are harmless in verbatim retail algorithms
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
	target_compile_options(RetailAI PRIVATE
		-Wno-sign-compare
		-Wno-unused-parameter
		-Wno-unused-variable
		-Wno-unused-function
		-Wno-implicit-int-float-conversion
		-Wno-dangling-else
		-Wno-switch
	)
endif()

target_include_directories(RetailAI PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(RetailAI PRIVATE vcmiMain)

vcmi_set_output_dir(RetailAI "AI")
enable_pch(RetailAI)
