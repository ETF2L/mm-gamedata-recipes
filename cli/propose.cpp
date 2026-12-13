// Copyright 2026 ETF2L Contributors, davenonymous

#include "propose.hpp"

#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/proposals.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;

namespace gamedata_utils {

namespace {

// "windows and windows64" for the platforms without binaries; empty for none.
std::string missing_platforms(const std::set<Platform> &present) {
	std::string list;
	for (const Platform platform : {Platform::Linux, Platform::Linux64, Platform::Windows, Platform::Windows64}) {
		if (present.count(platform) == 0) {
			list += (list.empty() ? "" : " and ") + std::string(platform_key(platform));
		}
	}
	return list;
}

} // namespace

int propose(ServerBinaries &binaries, const std::string &server_dir, const std::string &gamedata_path) {
	const fs::path path(gamedata_path);
	const GamedataFile gamedata = read_gamedata_file(path);
	// A file without recipes gets its first ones.
	std::vector<Recipe> recipes;
	std::error_code error;
	if (fs::is_regular_file(required_recipes_path(path), error)) {
		recipes = read_recipe_file(path);
	}
	const std::set<Platform> platforms = platforms_with_binaries(binaries);
	unsigned proposed = 0;
	unsigned manual = 0;
	for (const Proposal &proposal : propose_recipes(gamedata, recipes, binaries, platforms)) {
		std::fputs(proposal_text(proposal).c_str(), stdout);
		proposed += static_cast<unsigned>(table_count(proposal));
		manual += static_cast<unsigned>(proposal.unprovable.size());
	}
	if (const std::string missing = missing_platforms(platforms); !missing.empty()) {
		std::printf("# No binaries for %s in %s: no recipes proposed for them.\n", missing.c_str(), server_dir.c_str());
	}
	std::printf("# %u recipes proposed, %u values without a recipe left to work out.\n", proposed, manual);
	return manual == 0 ? 0 : 1;
}

} // namespace gamedata_utils
