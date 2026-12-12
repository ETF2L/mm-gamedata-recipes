// Copyright 2026 ETF2L Contributors, davenonymous
//
// The command line arguments that gamedata-check and gamedata-windows
// share: libraries, platforms, the binaries of the server folder and the
// functions in them.
#pragma once

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>

#include "gamedata_recipes/analysis.hpp"
#include "gamedata_recipes/elf.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/program.hpp"
#include "gamedata_recipes/server_binaries.hpp"

namespace gamedata_cli {

// The command line is wrong, or names something that is not there.
class UsageError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

// "engine" or "server"; throws UsageError for anything else.
gamedata_recipes::Library parse_library_argument(const std::string &text);

// One of the allowed platforms; throws UsageError for anything else,
// naming the argument as what ("platform", "Windows platform") and listing
// the allowed ones.
gamedata_recipes::Platform parse_platform_argument(const std::string &text,
                                                   std::initializer_list<gamedata_recipes::Platform> allowed,
                                                   const std::string &what = "platform");

// The binary, analyzed or as an ELF image; throws UsageError, naming the
// file, when it is not there, and what ServerBinaries throws.
const gamedata_recipes::AnalyzedBinary &require_analyzed(gamedata_recipes::ServerBinaries &binaries,
                                                         gamedata_recipes::Library library,
                                                         gamedata_recipes::Platform platform);
const gamedata_recipes::ElfImage &require_elf(gamedata_recipes::ServerBinaries &binaries,
                                              gamedata_recipes::Library library,
                                              gamedata_recipes::Platform linux_platform);

// The function an argument names, with the address it gave.
struct NamedFunction {
	const gamedata_recipes::Function *function;
	std::uint64_t address;
};

// Linux: a symbol, or an address in hex. Windows: an address in hex
// ("10398640", "0x10398640", "sub_10398640") or a signature ("\x55\x8B...")
// that matches once. The address may lie inside the function. Throws
// UsageError when it names no function.
NamedFunction parse_function_argument(const gamedata_recipes::AnalyzedBinary &binary, const std::string &text);

} // namespace gamedata_cli
