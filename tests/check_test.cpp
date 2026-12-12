// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/check.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "gamedata_recipes/files.hpp"
#include "gamedata_recipes/recipes.hpp"
#include "temporary_directory.hpp"

namespace fs = std::filesystem;
using namespace gamedata_recipes;
using gdr_test::TemporaryDirectory;

namespace {

const std::string kGamedata = R"("Games"
{
	"tf"
	{
		"Offsets"
		{
			"vtable" { "linux" "38"  "linux64" "0x27" }
		}
		"Signatures"
		{
			"Func" { "linux" "@func" }
		}
		"MemPatches"
		{
			"patch" { "signature" "Func"  "linux" { "offset" "48h" } }
		}
	}
}
)";

const std::string kRecipes = R"(
["vtable"]
library = "engine"
vtable = "A"
method = "m"

["patch"]
library = "server"
function = "other"
value = "position"
pattern = '(x)'

["gone"]
library = "engine"
vtable = "A"
method = "m"
)";

void write_text(const fs::path &path, const std::string &text) {
	std::ofstream(path, std::ios::binary) << text;
}

Binaries no_binaries() {
	return Binaries([](Library, Platform) -> std::optional<fs::path> { return std::nullopt; });
}

void pairs_gamedata_and_recipe_files() {
	CHECK(recipes_path_for("dir/x.games.txt") == fs::path("dir/x.games.recipes.toml"));
	CHECK(gamedata_path_for("dir/x.games.recipes.toml") == fs::path("dir/x.games.txt"));
	CHECK(!recipes_path_for("dir/.txt"));
	CHECK(!recipes_path_for("dir/x.cfg"));
	CHECK(!gamedata_path_for("dir/x.toml"));
	CHECK(!gamedata_path_for(".recipes.toml"));
}

void finds_no_binary_the_resolver_does_not_have() {
	const TemporaryDirectory directory;
	int resolved = 0;
	Binaries binaries([&](Library library, Platform) -> std::optional<fs::path> {
		++resolved;
		if (library == Library::Engine) {
			return std::nullopt;
		}
		return directory.path() / "missing.so";
	});
	CHECK(binaries.find(Library::Engine, Platform::Linux) == nullptr);
	CHECK(binaries.find(Library::Server, Platform::Linux) == nullptr);
	CHECK(binaries.find(Library::Server, Platform::Linux) == nullptr);
	CHECK_EQ(resolved, 2);
}

void a_binary_that_fails_to_load_fails_again_without_loading() {
	const TemporaryDirectory directory;
	const fs::path not_elf = directory.path() / "engine_srv.so";
	write_text(not_elf, "not a binary");
	int resolved = 0;
	Binaries binaries([&](Library, Platform) -> std::optional<fs::path> {
		++resolved;
		return not_elf;
	});
	CHECK_THROWS(binaries.find(Library::Engine, Platform::Linux), ElfError, not_elf.string());
	CHECK_THROWS(binaries.lookup()(Library::Engine, Platform::Linux), ElfError, not_elf.string());
	CHECK_EQ(resolved, 1);
}

// An outcome of the entry of that name in the file.
Outcome outcome_of(const GamedataFile &file, const std::string &name, Outcome::Status status, long value,
                   const std::string &message = {}) {
	for (const auto &entry : file.entries()) {
		if (entry.name == name) {
			return {&entry, Platform::Linux, status, value, message};
		}
	}
	throw std::logic_error("no entry " + name);
}

void judges_outcomes_against_the_file() {
	const GamedataFile file = GamedataFile::parse(kGamedata);
	const CheckedValue ok = judge(outcome_of(file, "vtable", Outcome::Status::Computed, 38));
	CHECK(ok.verdict == CheckedValue::Verdict::Ok && ok.computed == 38L);
	// SourceScramble reads "48h" as hex.
	CHECK(judge(outcome_of(file, "patch", Outcome::Status::Computed, 0x48)).verdict == CheckedValue::Verdict::Ok);
	const CheckedValue differs = judge(outcome_of(file, "vtable", Outcome::Status::Computed, 39));
	CHECK(differs.verdict == CheckedValue::Verdict::Differs && differs.computed == 39L);
	const CheckedValue skipped = judge(outcome_of(file, "vtable", Outcome::Status::MissingBinary, 0, "no binary"));
	CHECK(skipped.verdict == CheckedValue::Verdict::Skipped && !skipped.computed && skipped.message == "no binary");
	const CheckedValue failed = judge(outcome_of(file, "vtable", Outcome::Status::Failed, 0, "broken"));
	CHECK(failed.verdict == CheckedValue::Verdict::Failed && !failed.computed && failed.message == "broken");
}

void a_value_the_file_cannot_hold_fails_but_stays_computed() {
	const GamedataFile file = GamedataFile::parse(R"("Games" { "tf" { "Offsets" { "x" { "linux" "12h" } } } })");
	const CheckedValue value = judge(outcome_of(file, "x", Outcome::Status::Computed, 18));
	CHECK(value.verdict == CheckedValue::Verdict::Failed);
	CHECK(value.computed == 18L);
	CHECK_EQ(value.message, std::string("\"12h\" is not a whole number"));
}

void gives_the_changed_and_the_computed_values() {
	GamedataFile file = GamedataFile::parse(kGamedata);
	std::vector<CheckedValue> values = {judge(outcome_of(file, "vtable", Outcome::Status::Computed, 38)),
	                                    judge(outcome_of(file, "patch", Outcome::Status::Computed, 0x49))};
	const CheckResult result(std::move(file), {}, std::move(values));
	const auto changed = result.changed_values();
	CHECK_EQ(changed.size(), 1u);
	CHECK(changed.front().entry->name == "patch" && changed.front().value == 0x49);
	CHECK_EQ(result.computed_values().size(), 2u);
	CHECK(result.gamedata.with_values(changed).find("\"offset\" \"49h\"") != std::string::npos);
}

void checks_a_file_against_its_recipes() {
	const TemporaryDirectory directory;
	const fs::path gamedata_path = directory.path() / "x.games.txt";
	write_text(gamedata_path, kGamedata);
	write_text(directory.path() / "x.games.recipes.toml", kRecipes);
	Binaries binaries = no_binaries();
	const CheckResult result = check_gamedata(gamedata_path, {Platform::Linux, Platform::Linux64}, binaries);
	CHECK(result.orphan_recipes == std::vector<std::string>{"gone"});
	CHECK_EQ(result.values.size(), 3u);
	CHECK(result.values[0].verdict == CheckedValue::Verdict::Skipped);
	CHECK_EQ(result.values[0].message, std::string("no engine binary for linux"));
	CHECK_EQ(result.values[1].entry->platform, std::string("linux64"));
	// A recipe that cannot fit fails, binaries or not.
	CHECK(result.values[2].verdict == CheckedValue::Verdict::Failed);
	CHECK_EQ(result.values[2].message, std::string("a recipe reads other, the patch's signature is func"));
	CHECK_EQ(check_gamedata(gamedata_path, {Platform::Linux64}, binaries).values.size(), 1u);
}

void checks_the_values_a_tf2_server_reads() {
	const TemporaryDirectory directory;
	const fs::path gamedata_path = directory.path() / "x.txt";
	// SourceMod reads Before, then skips the rest of the section.
	write_text(gamedata_path, "\"Games\" { \"#default\" { \"Offsets\" { \"Before\" { \"linux\" \"1\" } }\n"
	                          "\"#supported\" { \"engine\" \"bms\" }\n"
	                          "\"Offsets\" { \"After\" { \"linux\" \"2\" } } } }\n");
	write_text(directory.path() / "x.recipes.toml",
	           "games = [\"#default\"]\n[\"Before\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n"
	           "[\"After\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n");
	Binaries binaries = no_binaries();
	const CheckResult result = check_gamedata(gamedata_path, {Platform::Linux}, binaries);
	CHECK_EQ(result.values.size(), 1u);
	CHECK(!result.values.empty() && result.values.front().entry->name == "Before");
}

void names_the_file_of_an_error() {
	const TemporaryDirectory directory;
	const fs::path gamedata_path = directory.path() / "x.txt";
	const fs::path recipes_path = directory.path() / "x.recipes.toml";
	Binaries binaries = no_binaries();
	CHECK_THROWS(check_gamedata(directory.path() / "x.cfg", {Platform::Linux}, binaries), std::invalid_argument,
	             "x.cfg does not end in .txt");
	CHECK_THROWS(check_gamedata(gamedata_path, {Platform::Linux}, binaries), FileError,
	             "cannot read " + gamedata_path.string());
	write_text(gamedata_path, kGamedata);
	CHECK_THROWS(check_gamedata(gamedata_path, {Platform::Linux}, binaries), FileError,
	             "cannot read " + recipes_path.string());
	write_text(recipes_path, "[\"vtable\"]\nlibrary = \"engine\"\n");
	CHECK_THROWS(check_gamedata(gamedata_path, {Platform::Linux}, binaries), RecipeError,
	             recipes_path.string() + ": recipe \"vtable\": give either");
	write_text(gamedata_path, "\"Games\"\n{\n");
	CHECK_THROWS(check_gamedata(gamedata_path, {Platform::Linux}, binaries), GamedataError,
	             gamedata_path.string() + ": line 1: section \"Games\" is not closed");
}

} // namespace

int main() {
	RUN_TEST(pairs_gamedata_and_recipe_files);
	RUN_TEST(finds_no_binary_the_resolver_does_not_have);
	RUN_TEST(a_binary_that_fails_to_load_fails_again_without_loading);
	RUN_TEST(judges_outcomes_against_the_file);
	RUN_TEST(a_value_the_file_cannot_hold_fails_but_stays_computed);
	RUN_TEST(gives_the_changed_and_the_computed_values);
	RUN_TEST(checks_a_file_against_its_recipes);
	RUN_TEST(checks_the_values_a_tf2_server_reads);
	RUN_TEST(names_the_file_of_an_error);
	return gdr_test::exit_code();
}
