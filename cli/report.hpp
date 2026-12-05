// Copyright 2026 ETF2L Contributors, davenonymous
//
// What gamedata-check prints for a checked gamedata file and the exit code
// it ends with (see docs/gamedata-check.md).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "gamedata_recipes/check.hpp"

namespace gamedata_check {

constexpr int kExitEqual = 0;
constexpr int kExitDiffers = 1;
constexpr int kExitFailed = 2;

struct ReportLine {
	enum class Status { Ok, Differs, Written, Skipped, Failed };

	Status status;
	std::string platform; // "-" for a recipe without an entry
	std::string game;     // likewise
	std::string name;     // as in the file, "MemPatches/<name>" and "Addresses/<name>" for those sections
	std::string detail;
};

// "<status> <platform> <game> <name>: <detail>", the first three padded to
// eight characters, without a newline.
std::string format_line(const ReportLine &line);

struct Report {
	// The recipes without an entry first, then a line per checked value in
	// file order.
	std::vector<ReportLine> lines;
	// With --write, the file with the changed values, when there are any.
	std::optional<std::string> text_to_write;

	// kExitFailed when a line failed, else kExitDiffers when a value differs,
	// else kExitEqual; skipped values count for nothing.
	int exit_code() const;
};

// write: whether --write was given, so that changed values are written.
Report make_report(const gamedata_recipes::CheckResult &result, const std::string &gamedata_name, bool write);

// The report after its text_to_write could not be written: the written
// values fail, with the reason.
Report with_write_failure(Report report, const std::string &reason);

} // namespace gamedata_check
