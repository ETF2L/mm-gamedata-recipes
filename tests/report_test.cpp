// Copyright 2026 ETF2L Contributors, davenonymous

#include "report.hpp"

#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;
using namespace gamedata_check;

namespace {

using Status = CheckLine::Status;

void formats_lines_in_columns() {
	CHECK_EQ(format_line({Status::Ok, Platform::Linux, "tf", "CNetChan::SendNetMsg", "38"}),
	         std::string("ok       linux    tf       CNetChan::SendNetMsg: 38"));
	CHECK_EQ(format_line({Status::Differs, Platform::Linux64, "#default", "MemPatches/p", "148h -> 149h"}),
	         std::string("differs  linux64  #default MemPatches/p: 148h -> 149h"));
	CHECK_EQ(format_line({Status::Missing, Platform::Windows, "tf", "Signatures/s", "\\x55"}),
	         std::string("missing  windows  tf       Signatures/s: \\x55"));
	CHECK_EQ(format_line({Status::Written, Platform::Windows64, "left4dead2", "n", "d"}),
	         std::string("written  windows64 left4dead2 n: d"));
	CHECK_EQ(format_line({Status::Skipped, Platform::Linux, "tf", "n", "no server binary for linux"}),
	         std::string("skipped  linux    tf       n: no server binary for linux"));
}

void a_recipe_without_an_entry_has_no_platform_and_game() {
	CHECK_EQ(format_line({Status::Failed, std::nullopt, {}, "gone", "has a recipe but no offset in x.txt"}),
	         std::string("failed   -        -        gone: has a recipe but no offset in x.txt"));
}

void exits_with_the_worst_status() {
	const CheckLine ok{Status::Ok, Platform::Linux, "tf", "a", "1"};
	const CheckLine written{Status::Written, Platform::Linux, "tf", "b", "1 -> 2"};
	const CheckLine skipped{Status::Skipped, Platform::Linux64, "tf", "c", "no server binary for linux64"};
	const CheckLine differs{Status::Differs, Platform::Linux, "tf", "d", "1 -> 2"};
	const CheckLine missing{Status::Missing, Platform::Windows, "tf", "e", "2"};
	const CheckLine failed{Status::Failed, Platform::Linux, "tf", "f", "why"};
	CHECK_EQ(exit_code({}), kExitEqual);
	CHECK_EQ(exit_code({ok, written, skipped}), kExitEqual);
	CHECK_EQ(exit_code({ok, differs, skipped}), kExitDiffers);
	// A missing value is one that differs: the file is not what the recipes compute.
	CHECK_EQ(exit_code({ok, missing}), kExitDiffers);
	CHECK_EQ(exit_code({differs, failed, missing}), kExitFailed);
}

} // namespace

int main() {
	RUN_TEST(formats_lines_in_columns);
	RUN_TEST(a_recipe_without_an_entry_has_no_platform_and_game);
	RUN_TEST(exits_with_the_worst_status);
	return gdr_test::exit_code();
}
