# Copyright 2026 ETF2L Contributors, davenonymous
#
# The Metamod:Source plugin for TF2, 32-bit or 64-bit after the compiler's
# target (configure with -m32 for 32-bit). MMS_PATH is a Metamod:Source
# checkout. The plugin uses no engine interface, so it builds with
# META_NO_HL2SDK and needs no hl2sdk.

set(MMS_PATH "" CACHE PATH "Metamod:Source checkout")
if(NOT IS_DIRECTORY "${MMS_PATH}/core")
	message(FATAL_ERROR "GDR_BUILD_PLUGIN needs MMS_PATH, a Metamod:Source checkout")
endif()

add_library(gamedata_recipes_mm SHARED plugin.cpp)
target_link_libraries(gamedata_recipes_mm PRIVATE gamedata_recipes dl)
target_include_directories(gamedata_recipes_mm SYSTEM PRIVATE ${MMS_PATH}/core ${MMS_PATH}/core/sourcehook)
target_compile_definitions(gamedata_recipes_mm PRIVATE META_NO_HL2SDK POSIX _LINUX
	GDR_VERSION="${PROJECT_VERSION}")

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
	set(GDR_PLUGIN_SUFFIX ".x64.so")
else()
	set(GDR_PLUGIN_SUFFIX "_i486.so")
endif()

target_compile_options(gamedata_recipes_mm PRIVATE
	-fvisibility=hidden -fvisibility-inlines-hidden -Wall -Wextra -Wno-unused-parameter)
# Only the plugin's entry point is exported; everything else, the static
# libstdc++ included, stays inside, so it cannot clash with other copies in
# the server process.
target_link_options(gamedata_recipes_mm PRIVATE -static-libstdc++ -static-libgcc
	-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map)
set_target_properties(gamedata_recipes_mm PROPERTIES PREFIX "" SUFFIX "${GDR_PLUGIN_SUFFIX}")

# The files to install below tf/ of a game server, in the component "plugin"
# (the fetched dependencies install their own files without one):
#   cmake --install <build> --component plugin --strip --prefix <dir>
# The notices are those of the third-party code built into the plugin; the .vdf
# makes Metamod:Source load it. The plugin's permissions are given, so that they do not depend on the
# distribution's CMAKE_INSTALL_SO_NO_EXE.
install(TARGETS gamedata_recipes_mm
	LIBRARY DESTINATION addons/gamedata_recipes/bin COMPONENT plugin
	PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
install(FILES "${PROJECT_BINARY_DIR}/THIRD-PARTY-NOTICES.txt"
	DESTINATION addons/gamedata_recipes COMPONENT plugin)
install(FILES gamedata_recipes.vdf DESTINATION addons/metamod COMPONENT plugin)
