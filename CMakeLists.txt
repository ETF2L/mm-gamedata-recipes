# Copyright 2026 ETF2L Contributors, davenonymous
cmake_minimum_required(VERSION 3.20)
# The version of the release, tagged v<version>; the plugin reports it.
project(mm-gamedata-recipes VERSION 1.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Read by scripts/build-release.sh, which prints it for release.yml to check
# the tag against.
file(WRITE "${PROJECT_BINARY_DIR}/VERSION" "${PROJECT_VERSION}\n")

option(GDR_BUILD_CLI "Build the gamedata-check command line tool" ON)
option(GDR_BUILD_PLUGIN "Build the Metamod:Source plugin (needs MMS_PATH, no hl2sdk)" OFF)
option(GDR_BUILD_TESTS "Build the library's tests, run by ctest" OFF)

# Dependencies are pinned by the SHA-256 of their release tarballs, so a
# moved tag cannot change what gets built.
include(FetchContent)
if(POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)
endif()

set(GDR_ZYCORE_VERSION 1.5.2)
set(GDR_ZYDIS_VERSION 4.1.1)
set(GDR_TOMLPLUSPLUS_VERSION 3.4.0)
set(GDR_PCRE2_VERSION 10.49)

# Zydis's tarball lacks its zycore submodule: zycore comes in on its own, at
# the version Zydis pins, and Zydis builds it from ZYAN_ZYCORE_PATH.
# SOURCE_SUBDIR names no CMake project, so zycore is only unpacked here.
FetchContent_Declare(zycore
	URL https://github.com/zyantific/zycore-c/archive/refs/tags/v${GDR_ZYCORE_VERSION}.tar.gz
	URL_HASH SHA256=943f91eb9ab2a8cc01ab9f8b785e769a273502071e0ee8011cdfcaad93947cec
	SOURCE_SUBDIR unpack-only)
FetchContent_MakeAvailable(zycore)

set(ZYAN_ZYCORE_PATH "${zycore_SOURCE_DIR}" CACHE PATH "" FORCE)
set(ZYDIS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_DOXYGEN OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
set(ZYDIS_FEATURE_ENCODER OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zydis
	URL https://github.com/zyantific/zydis/archive/refs/tags/v${GDR_ZYDIS_VERSION}.tar.gz
	URL_HASH SHA256=45c6d4d499a1cc80780f7834747c637509777c01dca1e98c5e7c0bfaccdb1514)
FetchContent_Declare(tomlplusplus
	URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v${GDR_TOMLPLUSPLUS_VERSION}.tar.gz
	URL_HASH SHA256=8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155)
# PCRE2: the 8-bit static library only, interpreted (no JIT), no Unicode.
set(PCRE2_BUILD_PCRE2_8 ON CACHE BOOL "" FORCE)
set(PCRE2_BUILD_PCRE2_16 OFF CACHE BOOL "" FORCE)
set(PCRE2_BUILD_PCRE2_32 OFF CACHE BOOL "" FORCE)
set(PCRE2_BUILD_PCRE2GREP OFF CACHE BOOL "" FORCE)
set(PCRE2_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PCRE2_SUPPORT_JIT OFF CACHE BOOL "" FORCE)
set(PCRE2_SUPPORT_UNICODE OFF CACHE BOOL "" FORCE)
set(PCRE2_STATIC_PIC ON CACHE BOOL "" FORCE)
set(PCRE2_SHOW_REPORT OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
FetchContent_Declare(pcre2
	URL https://github.com/PCRE2Project/pcre2/releases/download/pcre2-${GDR_PCRE2_VERSION}/pcre2-${GDR_PCRE2_VERSION}.tar.gz
	URL_HASH SHA256=929f0b20e62879252a15886b06c89f1edef61a363cbd5826fb041080a5e557ae)
FetchContent_MakeAvailable(zydis tomlplusplus pcre2)

# gamedata-check and the plugin have these dependencies built in, whose
# licences require their notices to ship with the binaries. They are taken
# from the fetched sources, so they always match the pinned versions, into
# THIRD-PARTY-NOTICES.txt in the build directory, which the release ships
# next to the binaries.
function(gdr_append_notice notices_var title licence_file)
	if(NOT EXISTS "${licence_file}")
		message(FATAL_ERROR "The licence of ${title} is not at ${licence_file}")
	endif()
	file(READ "${licence_file}" licence)
	set(${notices_var} "${${notices_var}}\n========================================\n${title}\n\n${licence}" PARENT_SCOPE)
endfunction()
set(notices "mm-gamedata-recipes ${PROJECT_VERSION} (gamedata-check and the gamedata_recipes_mm plugin) contains the\n")
string(APPEND notices "following third-party software, under the licences below.\n")
gdr_append_notice(notices "Zydis ${GDR_ZYDIS_VERSION} (https://github.com/zyantific/zydis)"
	"${zydis_SOURCE_DIR}/LICENSE")
gdr_append_notice(notices "Zycore ${GDR_ZYCORE_VERSION} (https://github.com/zyantific/zycore-c)"
	"${zycore_SOURCE_DIR}/LICENSE")
gdr_append_notice(notices "toml++ ${GDR_TOMLPLUSPLUS_VERSION} (https://github.com/marzer/tomlplusplus)"
	"${tomlplusplus_SOURCE_DIR}/LICENSE")
gdr_append_notice(notices "PCRE2 ${GDR_PCRE2_VERSION} (https://github.com/PCRE2Project/pcre2)"
	"${pcre2_SOURCE_DIR}/LICENCE.md")
file(WRITE "${PROJECT_BINARY_DIR}/THIRD-PARTY-NOTICES.txt" "${notices}")

add_library(gamedata_recipes STATIC
	src/binary.cpp
	src/check.cpp
	src/check_file.cpp
	src/classes.cpp
	src/counterparts.cpp
	src/disassembly.cpp
	src/elf.cpp
	src/files.cpp
	src/formatter.cpp
	src/gamedata.cpp
	src/instruction.cpp
	src/listing.cpp
	src/offsets.cpp
	src/overrides.cpp
	src/pairing.cpp
	src/pattern.cpp
	src/pe.cpp
	src/platform.cpp
	src/program.cpp
	src/recipes.cpp
	src/server_binaries.cpp
	src/signature.cpp
	src/tf2_gamedata.cpp
	src/windows_check.cpp
	src/windows_proposals.cpp
	src/windows_recipes.cpp)
target_include_directories(gamedata_recipes PUBLIC include)
target_link_libraries(gamedata_recipes PRIVATE Zydis tomlplusplus::tomlplusplus pcre2-8-static)
target_compile_options(gamedata_recipes PRIVATE -Wall -Wextra)

# What the command line tools share and the report of gamedata-check, apart
# from their mains, for the tests.
if(GDR_BUILD_CLI OR GDR_BUILD_TESTS)
	add_library(gamedata_cli_arguments STATIC cli/arguments.cpp)
	target_include_directories(gamedata_cli_arguments PUBLIC cli)
	target_link_libraries(gamedata_cli_arguments PUBLIC gamedata_recipes)
	target_compile_options(gamedata_cli_arguments PRIVATE -Wall -Wextra)

	add_library(gamedata_check_report STATIC cli/report.cpp)
	target_include_directories(gamedata_check_report PUBLIC cli)
	target_link_libraries(gamedata_check_report PUBLIC gamedata_recipes)
	target_compile_options(gamedata_check_report PRIVATE -Wall -Wextra)
endif()

if(GDR_BUILD_CLI)
	add_executable(gamedata-check cli/main.cpp)
	target_link_libraries(gamedata-check PRIVATE gamedata_check_report gamedata_cli_arguments)
	target_compile_options(gamedata-check PRIVATE -Wall -Wextra)

	add_executable(gamedata-windows cli/windows_main.cpp cli/windows_gamedata.cpp)
	target_link_libraries(gamedata-windows PRIVATE gamedata_cli_arguments)
	target_compile_options(gamedata-windows PRIVATE -Wall -Wextra)
endif()

if(GDR_BUILD_PLUGIN)
	add_subdirectory(plugin)
endif()

if(GDR_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()
