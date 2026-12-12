// Copyright 2026 ETF2L Contributors, davenonymous
//
// The command of gamedata-windows that reads a gamedata file: propose,
// which says which Windows values have no recipe yet and writes the recipe
// for those the tool can prove by itself.
#pragma once

#include <string>

#include "gamedata_recipes/server_binaries.hpp"

namespace gamedata_windows {

// Prints recipe text (TOML) for the Windows values of the file that no
// recipe computes: a recipe table where the tool can prove the value (the
// signature of a Linux symbol's counterpart, the Windows index of a virtual
// function), a comment that says what to look at otherwise, as
// propose_windows_recipes decides (windows_proposals.hpp). Returns 0 when
// every value has or gets a recipe, 1 when comments are left.
int propose(gamedata_recipes::ServerBinaries &binaries, const std::string &gamedata_path);

} // namespace gamedata_windows
