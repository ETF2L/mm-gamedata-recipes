// Copyright 2026 ETF2L Contributors, davenonymous
//
// The command of gamedata-utils that reads a gamedata file: propose, which
// says which Linux and Windows values have no recipe yet and writes the
// recipe for those the tool can prove by itself.
#pragma once

#include <string>

#include "gamedata_recipes/server_binaries.hpp"

namespace gamedata_utils {

// Prints recipe text (TOML) for the values of the file that no recipe
// computes, on the platforms the server folder has binaries for: a recipe
// table where the tool can prove the value (the Windows signature of a
// Linux symbol's counterpart, the index of a virtual function, on Linux the
// offset a getter or setter shows), a comment that says what to look at
// otherwise, as propose_recipes decides (proposals.hpp), and a line naming
// the platforms without binaries. Returns 0 when every value on the
// platforms looked at has or gets a recipe, 1 when comments are left.
int propose(gamedata_recipes::ServerBinaries &binaries, const std::string &server_dir,
            const std::string &gamedata_path);

} // namespace gamedata_utils
