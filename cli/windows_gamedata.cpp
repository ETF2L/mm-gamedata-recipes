// Copyright 2026 ETF2L Contributors, davenonymous

#include "windows_gamedata.hpp"

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <vector>

#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/windows_proposals.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;

namespace gamedata_windows {

int propose(ServerBinaries &binaries, const std::string &gamedata_path) {
	const fs::path path(gamedata_path);
	const GamedataFile gamedata = read_gamedata_file(path);
	// A file without recipes gets its first ones.
	std::vector<Recipe> recipes;
	std::error_code error;
	if (fs::is_regular_file(required_recipes_path(path), error)) {
		recipes = read_recipe_file(path);
	}
	unsigned proposed = 0;
	unsigned manual = 0;
	for (const Proposal &proposal : propose_windows_recipes(gamedata, recipes, binaries)) {
		std::fputs(proposal_text(proposal).c_str(), stdout);
		proposed += proposal.provable.empty() ? 0 : 1;
		manual += static_cast<unsigned>(proposal.unprovable.size());
	}
	std::printf("# %u recipes proposed, %u values without a recipe left to work out.\n", proposed, manual);
	return manual == 0 ? 0 : 1;
}

} // namespace gamedata_windows
