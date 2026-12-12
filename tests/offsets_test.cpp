// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/offsets.hpp"

#include "gamedata_recipes/tf2_gamedata.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

// Parsed while the globals of this file are initialised, which the parsers
// allow: they need no global of their own initialised first.
const GamedataFile kGamedata = GamedataFile::parse(R"("Games"
{
	"tf"
	{
		"Offsets"
		{
			"vtable"   { "linux" "1"  "linux64" "2"  "windows" "3" }
			"only32"   { "linux" "4"  "linux64" "5" }
			"no_recipe" { "linux" "6" }
		}
		"Signatures"
		{
			"Func"  { "library" "server"  "linux" "@func"  "linux64" "\x55" }
		}
		"MemPatches"
		{
			"patch" { "signature" "Func"  "linux" { "offset" "10h" "verify" "\x74" "patch" "\x90\x90" }
			                              "linux64" { "offset" "11h" } }
		}
		"Addresses"
		{
			"address" { "linux" { "signature" "Func" "read" "8" } }
		}
	}
	"hl2mp"
	{
		"Offsets"
		{
			"tf_only" { "linux" "7" }
		}
	}
}
)");

const std::vector<Recipe> kRecipes = parse_recipes(R"(
["vtable"]
library = "engine"
vtable = "A"
method = "m"

["only32"]
library = "engine"
vtable = "A"
method = "m"
linux = {}

["tf_only"]
games = ["tf"]
library = "engine"
vtable = "A"
method = "m"
)");

// Plain strings, so that the reference returned binds to no temporary.
const OffsetEntry &entry_named(const char *name, const char *platform) {
	for (const auto &entry : kGamedata.entries()) {
		if (entry.name == name && entry.platform == platform) {
			return entry;
		}
	}
	throw std::logic_error(std::string("no entry ") + name + " for " + platform);
}

// The steps of a recipe of that name, parsed from the keys given.
std::vector<Step> steps_of(const std::string &keys) {
	return parse_recipes("[\"r\"]\n" + keys).front().platforms.at(Platform::Linux).readings;
}

// Why the steps cannot compute the entry, as evaluate_offsets asks it.
std::optional<std::string> problem_of(const OffsetEntry &entry, const std::vector<Step> &steps) {
	const Platform platform = parse_platform(entry.platform).value_or(Platform::Linux);
	const SignatureEntry *func = signature_named(tf2_signature_entries(kGamedata), "Func");
	const bool counts_from_func = entry.section() == Section::MemPatches || entry.section() == Section::Addresses;
	return recipe_problem(entry.section(), platform, steps, counts_from_func ? symbol_on(*func, platform) : "");
}

const std::string kPositionInFunc =
    "library = \"server\"\nfunction = \"func\"\nvalue = \"position\"\npattern = '(x)'\n";

void selects_the_entries_the_recipes_compute() {
	const auto selected = select_entries(kGamedata.entries(), kRecipes, {Platform::Linux, Platform::Linux64});
	std::vector<std::string> names;
	for (const auto &entry : selected) {
		names.push_back(entry.entry->name + "/" + platform_key(entry.platform));
	}
	// Not windows, not only32 on linux64, not tf_only in hl2mp, not what has no recipe.
	const std::vector<std::string> expected = {"vtable/linux", "vtable/linux64", "only32/linux"};
	CHECK(names == expected);
	CHECK_EQ(selected.front().steps->size(), 1u);
	CHECK_EQ(select_entries(kGamedata.entries(), kRecipes, {Platform::Linux64}).size(), 1u);
}

void selects_a_key_of_every_platform_on_each_platform() {
	const GamedataFile file = GamedataFile::parse(R"("Games" { "tf" { "Keys" { "every" "48"  "one" { "linux" "40" } } } })");
	const auto recipes = parse_recipes("[\"every\"]\n" + kPositionInFunc + "[\"one\"]\n" + kPositionInFunc);
	std::vector<std::string> names;
	for (const auto &entry : select_entries(file.entries(), recipes, {Platform::Linux, Platform::Linux64})) {
		names.push_back(entry.entry->name + "/" + platform_key(entry.platform));
	}
	const std::vector<std::string> expected = {"every/linux", "every/linux64", "one/linux"};
	CHECK(names == expected);
	CHECK_EQ(select_entries(file.entries(), recipes, {Platform::Linux64}).size(), 1u);
}

void an_offset_or_a_key_takes_any_recipe() {
	const auto vtable_steps = steps_of("library = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n");
	CHECK(!problem_of(entry_named("vtable", "linux"), vtable_steps));
	const GamedataFile keys = GamedataFile::parse(R"("Games" { "tf" { "Keys" { "every" "48" } } })");
	CHECK(!problem_of(keys.entries().front(), vtable_steps));
	CHECK(!problem_of(keys.entries().front(), steps_of(kPositionInFunc)));
}

void a_patch_needs_positions_in_its_signatures_function() {
	const OffsetEntry &patch = entry_named("patch", "linux");
	CHECK(!problem_of(patch, steps_of(kPositionInFunc)));
	CHECK(problem_of(patch, steps_of("library = \"server\"\nfunction = \"func\"\npattern = '(x)'\n")) ==
	      std::string("a patch's recipes must have value = \"position\""));
	CHECK(problem_of(patch, steps_of("library = \"server\"\nfunction = \"other\"\nvalue = \"position\"\n"
	                                     "pattern = '(x)'\n")) ==
	      std::string("a recipe reads other, the patch's signature is func"));
	CHECK(problem_of(entry_named("patch", "linux64"), steps_of(kPositionInFunc)) ==
	      std::string("the patch's signature is no @symbol on linux64, so its function is unknown"));
}

void an_address_needs_an_operand_or_a_position() {
	const OffsetEntry &address = entry_named("address", "linux");
	CHECK(!problem_of(address, steps_of("library = \"server\"\nfunction = \"func\"\nvalue = \"operand\"\n"
	                                        "pattern = '(x)'\n")));
	CHECK(problem_of(address, steps_of("library = \"server\"\nvtable = \"A\"\nmethod = \"m\"\n")) ==
	      std::string("an address's recipes must have value = \"operand\" or \"position\""));
}

void a_windows_patch_needs_positions_but_names_its_function_otherwise() {
	// Windows steps name their function by its Linux counterpart, a text or a
	// call: neither the entry nor its signature is needed to judge them.
	const auto other_function = steps_of("library = \"server\"\nfunction = \"other\"\nvalue = \"position\"\n"
	                                     "pattern = '(x)'\n");
	CHECK(!recipe_problem(Section::MemPatches, Platform::Windows, other_function, ""));
	CHECK(recipe_problem(Section::MemPatches, Platform::Windows64,
	                     steps_of("library = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n"), "") ==
	      std::string("a patch's recipes must have value = \"position\""));
}

void the_steps_of_a_patch_read_one_library() {
	std::vector<Step> steps = steps_of(kPositionInFunc);
	const std::vector<Step> engine =
	    steps_of("library = \"engine\"\nfunction = \"func\"\nvalue = \"position\"\npattern = '(y)'\n");
	steps.push_back(engine.front());
	CHECK(problem_of(entry_named("patch", "linux"), steps) ==
	      std::string("the patch's recipes read server and engine, its signature is in one of them"));
}

void a_recipe_problem_fails_without_a_binary() {
	const std::vector<Recipe> misread = parse_recipes("[\"patch\"]\nlibrary = \"server\"\nfunction = \"other\"\n"
	                                                  "value = \"position\"\npattern = '(x)'\nlinux = {}\n");
	int lookups = 0;
	const auto outcomes = evaluate_offsets(kGamedata, misread, {Platform::Linux},
	                                       [&](Library, Platform) -> const ElfImage * {
		                                       ++lookups;
		                                       return nullptr;
	                                       });
	CHECK_EQ(outcomes.size(), 1u);
	CHECK(outcomes.front().status == Outcome::Status::Failed);
	CHECK_EQ(outcomes.front().message, std::string("a recipe reads other, the patch's signature is func"));
	CHECK_EQ(lookups, 0);
}

Reading value(long number, std::uint64_t function = 0) {
	return {Reading::Status::Value, number, {}, function};
}

void combines_agreeing_readings_into_their_value() {
	const Reading combined = combine_readings({value(4, 0x100), value(4, 0x100)}, true);
	CHECK(combined.status == Reading::Status::Value);
	CHECK_EQ(combined.value, 4L);
	CHECK_EQ(combined.function, std::uint64_t{0x100});
}

void a_failed_reading_outweighs_a_missing_binary() {
	const Reading combined = combine_readings(
	    {{Reading::Status::MissingBinary, 0, "no engine binary for linux"}, {Reading::Status::Failed, 0, "broken"},
	     value(3)},
	    false);
	CHECK(combined.status == Reading::Status::Failed);
	CHECK_EQ(combined.message, std::string("#1: no engine binary for linux; #2: broken; #3: 3"));
}

void a_missing_binary_outweighs_a_disagreement() {
	const Reading combined =
	    combine_readings({value(1), {Reading::Status::MissingBinary, 0, "no server binary for linux"}, value(2)}, false);
	CHECK(combined.status == Reading::Status::MissingBinary);
	CHECK_EQ(combined.message, std::string("no server binary for linux"));
}

void disagreeing_readings_fail() {
	const Reading combined = combine_readings({value(1), value(1), value(2)}, false);
	CHECK(combined.status == Reading::Status::Failed);
	CHECK_EQ(combined.message, std::string("the recipes disagree: #1: 1; #2: 1; #3: 2"));
	CHECK_THROWS(combine_readings({}, false), std::invalid_argument, "no reading to combine");
}

void places_in_different_functions_disagree() {
	const Reading places = combine_readings({value(13, 0x1000), value(13, 0x2000)}, true);
	CHECK(places.status == Reading::Status::Failed);
	CHECK_EQ(places.message, std::string("the recipes disagree: #1: 13 into the function at 0x1000; "
	                                     "#2: 13 into the function at 0x2000"));
	// Numbers read in different functions are just numbers.
	CHECK(combine_readings({value(13, 0x1000), value(13, 0x2000)}, false).status == Reading::Status::Value);
}

void a_single_failed_reading_is_not_numbered() {
	const Reading combined = combine_readings({{Reading::Status::Failed, 0, "broken"}}, false);
	CHECK_EQ(combined.message, std::string("broken"));
}

std::vector<std::string> names_of(const std::vector<RecipeWithoutEntry> &orphans) {
	std::vector<std::string> names;
	for (const auto &orphan : orphans) {
		names.push_back(orphan.name + (orphan.lacks == RecipeWithoutEntry::Lacks::Value ? "/value" : "/signature"));
	}
	return names;
}

void lists_recipes_without_an_entry() {
	const std::vector<Recipe> with_orphans =
	    parse_recipes("[\"vtable\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n"
	                  "[\"gone\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n"
	                  "[\"no_recipe\"]\ngames = [\"hl2mp\"]\nlibrary = \"engine\"\n"
	                  "vtable = \"A\"\nmethod = \"m\"\n"
	                  "[\"windows_only\"]\nlibrary = \"engine\"\n[\"windows_only\".windows]\nvtable = \"A\"\n"
	                  "method = \"m\"\n"
	                  "[\"Func\"]\nlibrary = \"server\"\nwindows = {}\n"
	                  "[\"NoSignature\"]\nlibrary = \"server\"\nwindows = {}\n");
	const std::set<Platform> linux_platforms = {Platform::Linux, Platform::Linux64};
	const std::vector<std::string> on_linux = {"gone/value", "no_recipe/value"};
	CHECK(names_of(recipes_without_entry(kGamedata, with_orphans, linux_platforms)) == on_linux);
	// Recipes come in the order of their names.
	const std::vector<std::string> everywhere = {"NoSignature/signature", "gone/value", "no_recipe/value",
	                                             "windows_only/value"};
	CHECK(names_of(recipes_without_entry(kGamedata, with_orphans,
	                                     {Platform::Linux, Platform::Linux64, Platform::Windows,
	                                      Platform::Windows64})) == everywhere);
}

} // namespace

int main() {
	RUN_TEST(selects_the_entries_the_recipes_compute);
	RUN_TEST(selects_a_key_of_every_platform_on_each_platform);
	RUN_TEST(an_offset_or_a_key_takes_any_recipe);
	RUN_TEST(a_patch_needs_positions_in_its_signatures_function);
	RUN_TEST(an_address_needs_an_operand_or_a_position);
	RUN_TEST(a_windows_patch_needs_positions_but_names_its_function_otherwise);
	RUN_TEST(the_steps_of_a_patch_read_one_library);
	RUN_TEST(a_recipe_problem_fails_without_a_binary);
	RUN_TEST(combines_agreeing_readings_into_their_value);
	RUN_TEST(a_failed_reading_outweighs_a_missing_binary);
	RUN_TEST(a_missing_binary_outweighs_a_disagreement);
	RUN_TEST(disagreeing_readings_fail);
	RUN_TEST(places_in_different_functions_disagree);
	RUN_TEST(a_single_failed_reading_is_not_numbered);
	RUN_TEST(lists_recipes_without_an_entry);
	return gdr_test::exit_code();
}
