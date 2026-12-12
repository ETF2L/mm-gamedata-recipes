// Copyright 2026 ETF2L Contributors, davenonymous
//
// What gamedata-check prints for the lines of a checked gamedata file and
// the exit code it ends with (see docs/gamedata-check.md).
#pragma once

#include <string>
#include <vector>

#include "gamedata_recipes/check_file.hpp"

namespace gamedata_check {

constexpr int kExitEqual = 0;
constexpr int kExitDiffers = 1;
constexpr int kExitFailed = 2;

// "<status> <platform> <game> <name>: <detail>", the first three padded to
// eight characters, "-" for a platform or game that is not there (of a
// recipe without an entry); without a newline.
std::string format_line(const gamedata_recipes::CheckLine &line);

// kExitFailed when a line failed, else kExitDiffers when a value differs
// or is missing, else kExitEqual; skipped values count for nothing.
int exit_code(const std::vector<gamedata_recipes::CheckLine> &lines);

} // namespace gamedata_check
