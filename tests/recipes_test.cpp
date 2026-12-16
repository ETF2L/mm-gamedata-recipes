// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/recipes.hpp"

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/elf.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"

using namespace gamedata_recipes;

namespace {

const MemberStep &member_of(const Step &step) {
	return std::get<MemberStep>(step.how);
}

const std::string &symbol_of(const FunctionRef &function) {
	return std::get<std::string>(function.by);
}

void parses_a_vtable_recipe() {
	const auto recipes = parse_recipes("[\"CNetChan::SendNetMsg\"]\n"
	                                   "library = \"engine\"\n"
	                                   "vtable = \"CNetChan\"\n"
	                                   "method = \"_ZN8CNetChan10SendNetMsgER11INetMessagebb\"\n"
	                                   "[\"Other\"]\n"
	                                   "library = \"server\"\n"
	                                   "vtable = \"_ZTV5Other\"\n"
	                                   "method = \"m\"\n");
	CHECK_EQ(recipes.size(), 2u);
	CHECK_EQ(recipes[0].name, std::string("CNetChan::SendNetMsg"));
	CHECK_EQ(recipes[0].platforms.size(), 2u);
	const Step &step = recipes[0].platforms.at(Platform::Linux).readings.front();
	CHECK(step.library == Library::Engine);
	CHECK(recipes[1].platforms.at(Platform::Linux).readings.front().library == Library::Server);
	CHECK_EQ(std::get<VtableStep>(step.how).vtable_symbol, std::string("_ZTV8CNetChan"));
	CHECK_EQ(std::get<VtableStep>(recipes[1].platforms.at(Platform::Linux64).readings.front().how).vtable_symbol,
	         std::string("_ZTV5Other"));
	CHECK(!recipes[0].games);
}

void parses_a_member_recipe_with_its_defaults() {
	const auto recipes = parse_recipes("[\"m_x\"]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"f\"\n"
	                                   "pattern = '^add \\w+, (0x[0-9a-f]+)$'\n");
	const MemberStep &member = member_of(recipes.front().platforms.at(Platform::Linux).readings.front());
	CHECK_EQ(symbol_of(member.function), std::string("f"));
	CHECK_EQ(member.pattern.source(), std::string("^add \\w+, (0x[0-9a-f]+)$"));
	CHECK(!member.nth);
	CHECK_EQ(member.add, 0L);
	CHECK(member.value == MemberStep::Value::Number);
}

void platform_subtables_override_and_limit_the_platforms() {
	const auto recipes = parse_recipes("[\"only64\"]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"f\"\n"
	                                   "pattern = '(x)'\n"
	                                   "linux64 = { add = 16, nth = 2 }\n"
	                                   "[\"both\"]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"f\"\n"
	                                   "pattern = '(x)'\n"
	                                   "value = \"position\"\n"
	                                   "linux = { function = \"g\" }\n"
	                                   "linux64 = {}\n");
	// A document's tables come in the order of their names.
	const Recipe &both = recipes[0];
	const Recipe &only64 = recipes[1];
	CHECK_EQ(only64.name, std::string("only64"));
	CHECK_EQ(only64.platforms.count(Platform::Linux), 0u);
	const MemberStep &only64_step = member_of(only64.platforms.at(Platform::Linux64).readings.front());
	CHECK_EQ(only64_step.add, 16L);
	CHECK(only64_step.nth == 2u);
	CHECK_EQ(symbol_of(member_of(both.platforms.at(Platform::Linux).readings.front()).function), std::string("g"));
	const MemberStep &both64 = member_of(both.platforms.at(Platform::Linux64).readings.front());
	CHECK_EQ(symbol_of(both64.function), std::string("f"));
	CHECK(both64.value == MemberStep::Value::Position);
}

void an_array_of_tables_gives_several_readings() {
	const auto recipes = parse_recipes("[[\"m_x\"]]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"f\"\n"
	                                   "pattern = '(1)'\n"
	                                   "[[\"m_x\"]]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"g\"\n"
	                                   "pattern = '(2)'\n"
	                                   "linux = {}\n");
	CHECK_EQ(recipes.size(), 1u);
	CHECK_EQ(recipes[0].platforms.at(Platform::Linux).readings.size(), 2u);
	CHECK_EQ(recipes[0].platforms.at(Platform::Linux64).readings.size(), 1u);
}

void games_of_the_file_apply_unless_a_recipe_has_its_own() {
	const auto recipes = parse_recipes("games = [\"tf\"]\n"
	                                   "[\"file_games\"]\n"
	                                   "library = \"engine\"\n"
	                                   "vtable = \"A\"\n"
	                                   "method = \"m\"\n"
	                                   "[[\"own_games\"]]\n"
	                                   "library = \"engine\"\n"
	                                   "vtable = \"A\"\n"
	                                   "method = \"m\"\n"
	                                   "games = [\"#default\"]\n"
	                                   "[[\"own_games\"]]\n"
	                                   "library = \"engine\"\n"
	                                   "vtable = \"B\"\n"
	                                   "method = \"m\"\n");
	CHECK(recipes[0].applies_to_game("tf"));
	CHECK(!recipes[0].applies_to_game("#default"));
	CHECK(recipes[1].applies_to_game("#default"));
	CHECK(!recipes[1].applies_to_game("tf"));
}

void rejects_games_that_do_not_fit() {
	const std::string vtable = "library = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n";
	CHECK_THROWS(parse_recipes("games = []\n"), RecipeError, "\"games\" must be a non-empty array");
	CHECK_THROWS(parse_recipes("games = [\"\"]\n"), RecipeError, "\"games\" must hold non-empty strings");
	CHECK_THROWS(parse_recipes("[\"a\"]\n" + vtable + "linux = { games = [\"tf\"] }\n"), RecipeError,
	             "recipe \"a\": \"games\" applies to the whole recipe");
	CHECK_THROWS(parse_recipes("[[\"a\"]]\n" + vtable + "games = [\"tf\"]\n[[\"a\"]]\n" + vtable +
	                           "games = [\"hl2mp\"]\n"),
	             RecipeError, "recipe \"a\" #2: \"games\" differs");
}

void names_the_recipe_and_key_of_an_error() {
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\n["), RecipeError, "line 3: ");
	CHECK_THROWS(parse_recipes("[\"a\"]\nvtable = \"A\"\nmethod = \"m\"\n"), RecipeError,
	             "recipe \"a\": \"library\" is missing");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\ncolour = 1\n"),
	             RecipeError, "recipe \"a\": unknown key \"colour\"");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nvtable = \"A\"\nfunction = \"f\"\n"), RecipeError,
	             "give either \"vtable\" and \"method\" or \"function\" and \"pattern\"");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nvtable = \"A::B\"\nmethod = \"m\"\n"), RecipeError,
	             "\"vtable\" must be a plain class name or a _ZTV symbol");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nfunction = \"f\"\n"), RecipeError,
	             "a member recipe needs \"function\" and \"pattern\"");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nfunction = \"f\"\npattern = '(x'\n"), RecipeError,
	             "\"pattern\" is not a valid regex");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nfunction = \"f\"\npattern = 'x'\n"), RecipeError,
	             "\"pattern\" needs a capture group");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nfunction = \"f\"\npattern = '(x)'\nnth = 0\n"),
	             RecipeError, "\"nth\" must be a whole number from 1");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nfunction = \"f\"\npattern = '(x)'\nvalue = \"x\"\n"),
	             RecipeError, "\"value\" must be \"number\", \"position\" or \"operand\"");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"\"\n"), RecipeError, "\"library\" must be a non-empty string");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"client\"\nvtable = \"A\"\nmethod = \"m\"\n"), RecipeError,
	             "recipe \"a\": unknown library \"client\" (known: engine, server)");
	CHECK_THROWS(parse_recipes("a = 1\n"), RecipeError, "recipe \"a\": must be a table or an array of tables");
	CHECK_THROWS(parse_recipes("[\"a\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\nlinux = 1\n"),
	             RecipeError, "\"linux\" must be a table");
}

// A step of a member recipe, as the parser makes it.
MemberStep member_step(const std::string &value, const std::string &pattern) {
	const auto recipes = parse_recipes("[\"m\"]\nlibrary = \"engine\"\nfunction = \"f\"\nvalue = \"" + value +
	                                   "\"\npattern = '" + pattern + "'\n");
	return member_of(recipes.front().platforms.at(Platform::Linux).readings.front());
}

const FunctionListing kListing("f", 0x1000,
                               {{0, 1, "push ebp", {}},
                                {1, 6, "mov eax, [ecx+0x5354]", {{2, 0x5354}}},
                                {7, 6, "cmp dword ptr [ecx+0x8], 0x8", {{2, 0x8}, {3, 0x8}}},
                                {13, 3, "mov edx, [ecx]", {}},
                                {16, 1, "ret", {}}});

void windows_tables_add_platforms_without_limiting_linux() {
	const auto recipes = parse_recipes("[\"m\"]\n"
	                                   "library = \"engine\"\n"
	                                   "function = \"_ZN1C1fEv\"\n"
	                                   "pattern = '(a)'\n"
	                                   "windows = { pattern = '(b)' }\n"
	                                   "windows64 = { text = \"only here\", pattern = '(c)', nth = 2 }\n");
	const auto &platforms = recipes[0].platforms;
	CHECK_EQ(platforms.size(), 4u);
	CHECK_EQ(member_of(platforms.at(Platform::Linux64).readings.front()).pattern.source(), std::string("(a)"));
	const MemberStep &windows = member_of(platforms.at(Platform::Windows).readings.front());
	CHECK_EQ(symbol_of(windows.function), std::string("_ZN1C1fEv"));
	CHECK_EQ(windows.pattern.source(), std::string("(b)"));
	// A text names the function in place of the inherited symbol.
	const MemberStep &windows64 = member_of(platforms.at(Platform::Windows64).readings.front());
	CHECK_EQ(std::get<FunctionRef::Text>(windows64.function.by).text, std::string("only here"));
	CHECK(windows64.nth == 2u);
}

void a_windows_table_without_a_pattern_is_a_signature() {
	const auto recipes = parse_recipes("[\"CTFPlayer::Regenerate\"]\n"
	                                   "library = \"server\"\n"
	                                   "windows = {}\n"
	                                   "[\"Named\"]\n"
	                                   "library = \"server\"\n"
	                                   "windows = { function = \"_ZN1C1fEv\" }\n"
	                                   "windows64 = { via = \"_ZN1C1gEv\", via_pattern = '(call) ', via_nth = 3 }\n");
	// Its own keys form no Linux recipe: it applies to Windows alone.
	CHECK_EQ(recipes[0].platforms.size(), 1u);
	const PlatformRecipe &own = recipes[0].platforms.at(Platform::Windows);
	CHECK(own.readings.empty() && own.signature);
	CHECK(own.signature->library == Library::Server);
	CHECK_EQ(symbol_of(own.signature->function), std::string());
	CHECK_EQ(symbol_of(recipes[1].platforms.at(Platform::Windows).signature->function), std::string("_ZN1C1fEv"));
	const FunctionRef &by_call = recipes[1].platforms.at(Platform::Windows64).signature->function;
	const auto &site = *std::get<std::shared_ptr<const CallSite>>(by_call.by);
	CHECK_EQ(symbol_of(site.caller), std::string("_ZN1C1gEv"));
	CHECK_EQ(site.pattern.source(), std::string("(call) "));
	CHECK(site.nth == 3u);
	// The calling function can be named by a call in turn.
	const auto chained = parse_recipes("[\"s\"]\n"
	                                   "library = \"server\"\n"
	                                   "[\"s\".windows]\n"
	                                   "via = { via_text = \"outer\", via_pattern = '(call) a' }\n"
	                                   "via_pattern = '(call) b'\n");
	const auto &outer = *std::get<std::shared_ptr<const CallSite>>(
	    chained[0].platforms.at(Platform::Windows).signature->function.by);
	const auto &inner = *std::get<std::shared_ptr<const CallSite>>(outer.caller.by);
	CHECK_EQ(std::get<FunctionRef::Text>(inner.caller.by).text, std::string("outer"));
	CHECK_EQ(inner.pattern.source(), std::string("(call) a"));
	CHECK_THROWS(parse_recipes("[\"s\"]\nlibrary = \"server\"\n[\"s\".windows]\n"
	                           "via = { pattern = '(x)' }\nvia_pattern = '(call) b'\n"),
	             RecipeError, "a table as \"via\"");
}

void a_vtable_recipe_takes_windows_tables() {
	const auto recipes = parse_recipes("[\"v\"]\n"
	                                   "library = \"engine\"\n"
	                                   "vtable = \"CNetChan\"\n"
	                                   "method = \"m\"\n"
	                                   "windows = {}\n");
	CHECK_EQ(recipes[0].platforms.size(), 3u);
	CHECK_EQ(std::get<VtableStep>(recipes[0].platforms.at(Platform::Windows).readings.front().how).method, std::string("m"));
}

void parses_the_part_of_a_vtable_recipe() {
	const auto recipes = parse_recipes("[\"a\"]\nlibrary = \"engine\"\nvtable = \"CBaseClient\"\npart = \"IClient\"\n"
	                                   "method = \"m\"\nwindows = {}\n"
	                                   "[\"b\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n"
	                                   "linux = { part = \"_ZTIN2ns1BE\" }\n");
	const auto &a = std::get<VtableStep>(recipes[0].platforms.at(Platform::Windows).readings.front().how);
	CHECK(a.part_typeinfo == std::optional<std::string>("_ZTI7IClient"));
	const auto &b = std::get<VtableStep>(recipes[1].platforms.at(Platform::Linux).readings.front().how);
	CHECK(b.part_typeinfo == std::optional<std::string>("_ZTIN2ns1BE"));
	CHECK(std::get<VtableStep>(recipes[0].platforms.at(Platform::Linux64).readings.front().how).part_typeinfo ==
	      std::optional<std::string>("_ZTI7IClient"));
	// Without "part" in its table, the primary vtable.
	const auto plain = parse_recipes("[\"c\"]\nlibrary = \"engine\"\nvtable = \"A\"\nmethod = \"m\"\n");
	CHECK(!std::get<VtableStep>(plain[0].platforms.at(Platform::Linux).readings.front().how).part_typeinfo);

	const std::string head = "[\"a\"]\nlibrary = \"engine\"\n";
	CHECK_THROWS(parse_recipes(head + "vtable = \"A\"\nmethod = \"m\"\npart = \"ns::B\"\n"), RecipeError,
	             "\"part\" must be a plain class name or a _ZTI symbol");
	CHECK_THROWS(parse_recipes(head + "part = \"B\"\nmethod = \"m\"\n"), RecipeError,
	             "a vtable recipe needs \"vtable\" and \"method\"");
	CHECK_THROWS(parse_recipes(head + "function = \"f\"\npattern = '(a)'\npart = \"B\"\n"), RecipeError,
	             "give either");
}

// In the test library, Client is laid out like CBaseClient: Listener's
// part first (~, ~, Fire, Heard, then Slot), then Interface's (~, ~,
// Start, a thunk to Slot), which starts where Handler's does.
void a_vtable_recipe_counts_in_a_part() {
	const ElfImage image = ElfImage::read_file(GDR_TEST_BINARY);
	const auto step = [](const char *vtable, const char *method, std::optional<std::string> part) {
		return VtableStep{vtable, method, std::move(part)};
	};
	CHECK_EQ(evaluate_vtable(step("_ZTV6Client", "_ZN6Client4SlotEv", std::nullopt), image), 4L);
	CHECK_EQ(evaluate_vtable(step("_ZTV6Client", "_ZN6Client4SlotEv", "_ZTI9Interface"), image), 3L);
	CHECK_EQ(evaluate_vtable(step("_ZTV6Client", "_ZN6Client4SlotEv", "_ZTI7Handler"), image), 3L);
	CHECK_EQ(evaluate_vtable(step("_ZTV6Client", "_ZN6Client4FireEv", "_ZTI8Listener"), image), 2L);
	// Through a class in between, and to a function the class overrides.
	CHECK_EQ(evaluate_vtable(step("_ZTV10GameClient", "_ZN6Client4SlotEv", "_ZTI9Interface"), image), 3L);
	CHECK_EQ(evaluate_vtable(step("_ZTV10GameClient", "_ZN10GameClient5StartEv", "_ZTI9Interface"), image), 2L);
	CHECK_EQ(evaluate_vtable(step("_ZTV10GameClient", "_ZN10GameClient5StartEv", std::nullopt), image), 5L);
}

void says_why_a_part_does_not_count() {
	const ElfImage image = ElfImage::read_file(GDR_TEST_BINARY);
	// Client does not override Start: only Interface's part has it.
	CHECK_THROWS(evaluate_vtable(VtableStep{"_ZTV6Client", "_ZN7Handler5StartEv"}, image), RecipeError,
	             "_ZN7Handler5StartEv is not in the primary vtable _ZTV6Client; it is at index 2 of the vtable of the "
	             "Interface part: add part = \"Interface\"");
	CHECK_THROWS(evaluate_vtable(VtableStep{"_ZTV6Client", "_ZN6Client4FireEv", "_ZTI9Interface"}, image),
	             RecipeError, "_ZN6Client4FireEv is not in the vtable of the Interface part of _ZTV6Client");
	CHECK_THROWS(evaluate_vtable(VtableStep{"_ZTV6Client", "m", "_ZTI4Base"}, image), RecipeError,
	             "Base is no base class of Client");
	CHECK_THROWS(evaluate_vtable(VtableStep{"_ZTV5Twice", "m", "_ZTI8Listener"}, image), RecipeError,
	             "Twice holds Listener more than once (at +0, +");
	CHECK_THROWS(evaluate_vtable(VtableStep{"_ZTV6Shared", "m", "_ZTI8Listener"}, image), RecipeError,
	             "Listener is a virtual base of Shared");
}

void rejects_windows_keys_that_do_not_fit() {
	const std::string head = "[\"m\"]\nlibrary = \"engine\"\n";
	CHECK_THROWS(parse_recipes(head + "function = \"f\"\npattern = '(a)'\ntext = \"t\"\n"), RecipeError,
	             "belong in a \"windows\"");
	CHECK_THROWS(parse_recipes(head + "windows = { via = \"f\" }\n"), RecipeError, "\"via_pattern\"");
	CHECK_THROWS(parse_recipes(head + "windows = { via = \"f\", via_pattern = 'x' }\n"), RecipeError,
	             "\"via_pattern\" needs a capture group");
	CHECK_THROWS(parse_recipes(head + "vtable = \"C\"\nmethod = \"m\"\nwindows = { text = \"t\" }\n"), RecipeError,
	             "give either");
	CHECK_THROWS(parse_recipes(head + "windows = { pattern = '(a)' }\n"), RecipeError, "\"function\", \"text\" or \"via\"");
	CHECK_THROWS(parse_recipes(head + "windows = 1\n"), RecipeError, "\"windows\" must be a table");
}

void a_member_recipe_reads_the_captured_number() {
	CHECK_EQ(evaluate_member(member_step("number", "^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]$"), kListing), 0x5354L);
	// Without displacement the group takes no part: 0.
	CHECK_EQ(evaluate_member(member_step("number", "^mov edx, \\[ecx(?:\\+(0x[0-9a-f]+))?\\]$"), kListing), 0L);
	MemberStep with_add = member_step("number", "^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]$");
	with_add.add = 4;
	CHECK_EQ(evaluate_member(with_add, kListing), 0x5358L);
	CHECK_THROWS(evaluate_member(member_step("number", "^(mov) eax"), kListing), RecipeError,
	             "captured \"mov\", not a whole number");
}

void a_position_recipe_gives_the_instruction_of_the_group() {
	CHECK_EQ(evaluate_member(member_step("position", "^push ebp\\n(mov) "), kListing), 1L);
	CHECK_EQ(evaluate_member(member_step("position", "(ret)"), kListing), 16L);
	CHECK_THROWS(evaluate_member(member_step("position", "^mov edx, \\[ecx(\\+0x10)?\\]$"), kListing),
	             RecipeError, "matched without its capture group");
}

void an_operand_recipe_gives_the_bytes_of_the_number() {
	CHECK_EQ(evaluate_member(member_step("operand", "^mov eax, \\[ecx\\+(0x[0-9a-f]+)\\]$"), kListing), 3L);
	CHECK_THROWS(evaluate_member(member_step("operand", "^cmp dword ptr \\[ecx\\+(0x8)\\]"), kListing),
	             RecipeError, "which holds it 2 time(s) as displacement or immediate");
	CHECK_THROWS(evaluate_member(member_step("operand", "^(push) ebp"), kListing), RecipeError,
	             "not a whole number");
	CHECK_THROWS(evaluate_member(member_step("operand", "^mov eax, \\[ecx\\+0x(5354)\\]$"), kListing),
	             RecipeError, "captured 5354 in \"mov eax, [ecx+0x5354]\", which holds it 0 time(s)");
}

void a_recipe_has_one_signature_per_platform() {
	// A value and a signature of one name: one table each.
	const auto both = parse_recipes("[[\"F\"]]\nlibrary = \"server\"\nwindows = {}\n"
	                                "[[\"F\"]]\nlibrary = \"server\"\nfunction = \"f\"\npattern = '(x)'\n"
	                                "windows = { text = \"t\" }\n");
	const PlatformRecipe &windows = both[0].platforms.at(Platform::Windows);
	CHECK(windows.signature.has_value());
	CHECK_EQ(windows.readings.size(), 1u);
	CHECK_THROWS(parse_recipes("[[\"F\"]]\nlibrary = \"server\"\nwindows = {}\n"
	                           "[[\"F\"]]\nlibrary = \"server\"\nwindows = { text = \"t\" }\n"),
	             RecipeError, "recipe \"F\" #2: a second signature for \"windows\": a name has one signature per platform");
}

} // namespace

int main() {
	RUN_TEST(parses_a_vtable_recipe);
	RUN_TEST(parses_a_member_recipe_with_its_defaults);
	RUN_TEST(platform_subtables_override_and_limit_the_platforms);
	RUN_TEST(an_array_of_tables_gives_several_readings);
	RUN_TEST(games_of_the_file_apply_unless_a_recipe_has_its_own);
	RUN_TEST(rejects_games_that_do_not_fit);
	RUN_TEST(names_the_recipe_and_key_of_an_error);
	RUN_TEST(windows_tables_add_platforms_without_limiting_linux);
	RUN_TEST(a_windows_table_without_a_pattern_is_a_signature);
	RUN_TEST(a_vtable_recipe_takes_windows_tables);
	RUN_TEST(parses_the_part_of_a_vtable_recipe);
	RUN_TEST(a_vtable_recipe_counts_in_a_part);
	RUN_TEST(says_why_a_part_does_not_count);
	RUN_TEST(rejects_windows_keys_that_do_not_fit);
	RUN_TEST(a_member_recipe_reads_the_captured_number);
	RUN_TEST(a_position_recipe_gives_the_instruction_of_the_group);
	RUN_TEST(an_operand_recipe_gives_the_bytes_of_the_number);
	RUN_TEST(a_recipe_has_one_signature_per_platform);
	return gdr_test::exit_code();
}
