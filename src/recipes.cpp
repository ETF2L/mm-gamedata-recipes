// Copyright 2026 ETF2L Contributors, davenonymous

#include "gamedata_recipes/recipes.hpp"

#include "gamedata_recipes/disassembly.hpp"
#include "gamedata_recipes/elf.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>

#define TOML_ENABLE_FORMATTERS 0
#include <toml++/toml.hpp>

namespace gamedata_recipes {

namespace {

// Constant-initialised, so that recipes can be parsed while the globals of
// other translation units are initialised.
constexpr std::array<std::string_view, 13> kStepKeys = {"library", "vtable",   "method",      "function", "text",
                                                        "pattern", "nth",      "add",         "value",    "via",
                                                        "via_text", "via_pattern", "via_nth"};
constexpr std::string_view kGamesKey = "games";

bool is_step_key(std::string_view key) {
	return std::find(kStepKeys.begin(), kStepKeys.end(), key) != kStepKeys.end();
}

struct Fields {
	std::optional<std::string> library, vtable, method, function, text, pattern, value, via, via_text, via_pattern;
	std::optional<unsigned> nth, via_nth;
	std::optional<std::int64_t> add;
	// "via" as a table: the calling function is itself named by a call.
	std::shared_ptr<const Fields> via_call;
};

// label: the recipe as an error names it, "<name>" or "<name>" #<n>
[[noreturn]] void fail(const std::string &label, const std::string &message) {
	throw RecipeError("recipe " + label + ": " + message);
}

std::string string_field(const std::string &recipe, const std::string &key, const toml::node &node) {
	const auto value = node.value<std::string>();
	if (!value || value->empty()) {
		fail(recipe, "\"" + key + "\" must be a non-empty string");
	}
	return *value;
}

// The names of a "games" array; throws RecipeError with the message given
// to fail when it is not a non-empty array of non-empty strings.
std::vector<std::string> parse_games(const toml::node &node, const std::function<void(const std::string &)> &fail) {
	const auto *array = node.as_array();
	if (array == nullptr || array->empty()) {
		fail("\"games\" must be a non-empty array of game section names");
	}
	std::vector<std::string> games;
	for (const auto &element : *array) {
		const auto game = element.value<std::string>();
		if (!game || game->empty()) {
			fail("\"games\" must hold non-empty strings, the names of game sections");
		}
		games.push_back(*game);
	}
	return games;
}

// The "games" of one table of a recipe, if it has its own.
std::optional<std::vector<std::string>> recipe_games(const std::string &label, const toml::table &table) {
	const toml::node *node = table.get(kGamesKey);
	if (node == nullptr) {
		return std::nullopt;
	}
	return parse_games(*node, [&](const std::string &message) { fail(label, message); });
}

// in_platform_table: the table is a "linux" or "linux64" subtable, where
// "games" does not belong.
void read_fields(const std::string &recipe, const toml::table &table, Fields &fields, bool in_platform_table) {
	for (const auto &[key_node, node] : table) {
		const std::string key(key_node.str());
		if (parse_platform(key)) {
			continue;
		}
		if (key == kGamesKey) {
			if (in_platform_table) {
				fail(recipe, "\"games\" applies to the whole recipe, not to one platform");
			}
			continue;
		}
		if (!is_step_key(key)) {
			fail(recipe, "unknown key \"" + key + "\"");
		}
		if (key == "nth" || key == "via_nth") {
			const auto nth = node.value<std::int64_t>();
			if (!nth || *nth < 1 || *nth > std::numeric_limits<unsigned>::max()) {
				fail(recipe, "\"" + key + "\" must be a whole number from 1 to " +
				                 std::to_string(std::numeric_limits<unsigned>::max()));
			}
			(key == "nth" ? fields.nth : fields.via_nth) = static_cast<unsigned>(*nth);
			continue;
		}
		if (key == "via" && node.is_table()) {
			Fields nested;
			read_fields(recipe, *node.as_table(), nested, true);
			const bool only_names_a_call = !nested.library && !nested.vtable && !nested.method && !nested.function &&
			                               !nested.text && !nested.pattern && !nested.nth && !nested.add &&
			                               !nested.value;
			if (!only_names_a_call) {
				fail(recipe, "a table as \"via\" takes \"via\", \"via_text\", \"via_pattern\" and \"via_nth\" only");
			}
			fields.via.reset();
			fields.via_call = std::make_shared<const Fields>(std::move(nested));
			continue;
		}
		if (key == "add") {
			const auto add = node.value<std::int64_t>();
			if (!add) {
				fail(recipe, "\"add\" must be a whole number");
			}
			fields.add = *add;
			continue;
		}
		auto &field = key == "library" ? fields.library
		              : key == "vtable" ? fields.vtable
		              : key == "method" ? fields.method
		              : key == "function" ? fields.function
		              : key == "text" ? fields.text
		              : key == "via" ? fields.via
		              : key == "via_text" ? fields.via_text
		              : key == "via_pattern" ? fields.via_pattern
		              : key == "value" ? fields.value
		                                  : fields.pattern;
		field = string_field(recipe, key, node);
	}
}

std::string vtable_symbol(const std::string &recipe, const std::string &vtable) {
	const auto symbol = vtable_symbol_of(vtable);
	if (!symbol) {
		fail(recipe, "\"vtable\" must be a plain class name or a _ZTV symbol, not \"" + vtable + "\"");
	}
	return *symbol;
}

// key: the pattern's key, for errors.
Pattern compile_pattern(const std::string &recipe, const std::string &source, const std::string &key = "pattern") {
	try {
		return Pattern::compile(source);
	} catch (const PatternError &error) {
		fail(recipe, "\"" + key + "\" " + error.what());
	}
}

bool has_call_site_keys(const Fields &fields) {
	return fields.via || fields.via_call || fields.via_text || fields.via_pattern || fields.via_nth;
}

// The function a call names: the target of the call that the
// "via_pattern" marks in the function "via" (a Linux symbol, or a table
// naming it by a call in turn) or "via_text" names.
std::shared_ptr<const CallSite> make_call_site(const std::string &recipe, const Fields &fields) {
	if ((!fields.via && !fields.via_call && !fields.via_text) || !fields.via_pattern) {
		fail(recipe, "a function named by its call needs \"via\" or \"via_text\", and \"via_pattern\"");
	}
	FunctionRef caller = fields.via        ? FunctionRef{*fields.via}
	                     : fields.via_call ? FunctionRef{make_call_site(recipe, *fields.via_call)}
	                                       : FunctionRef{FunctionRef::Text{*fields.via_text}};
	return std::make_shared<const CallSite>(
	    CallSite{std::move(caller), compile_pattern(recipe, *fields.via_pattern, "via_pattern"), fields.via_nth});
}

// The function the fields name: by a call, else by a text, else by the
// symbol of "function" (empty without one). A call or a text replaces an
// inherited symbol.
FunctionRef make_function_ref(const std::string &recipe, const Fields &fields) {
	if (has_call_site_keys(fields)) {
		return {make_call_site(recipe, fields)};
	}
	if (fields.text) {
		return {FunctionRef::Text{*fields.text}};
	}
	return {fields.function.value_or("")};
}

// Whether the fields are those of a vtable recipe, or of a member recipe.
bool has_vtable_keys(const Fields &fields) {
	return fields.vtable || fields.method;
}

bool has_member_keys(const Fields &fields) {
	return fields.pattern || fields.nth || fields.add || fields.value;
}

// Whether the fields of a Windows table form a signature recipe: they name
// a function, and nothing else.
bool is_signature(const Fields &fields) {
	return !has_vtable_keys(fields) && !has_member_keys(fields);
}

Library library_of(const std::string &recipe, const Fields &fields) {
	if (!fields.library) {
		fail(recipe, "\"library\" is missing");
	}
	const auto library = parse_library(*fields.library);
	if (!library) {
		fail(recipe, "unknown library \"" + *fields.library + "\" (known: engine, server)");
	}
	return *library;
}

Step make_step(const std::string &recipe, const Fields &fields, Platform platform) {
	const Library library = library_of(recipe, fields);
	const bool is_vtable = has_vtable_keys(fields);
	if (is_windows(platform)) {
		if (is_vtable && (has_member_keys(fields) || fields.text)) {
			fail(recipe, "give either \"vtable\" and \"method\" or a function with or without a \"pattern\"");
		}
		if (is_vtable && has_call_site_keys(fields)) {
			fail(recipe, "\"via\" names a function, which a vtable recipe does not need");
		}
	} else if (fields.text || has_call_site_keys(fields)) {
		fail(recipe, "\"text\" and \"via\" name a function of a Windows binary: they belong in a \"windows\" or "
		             "\"windows64\" table");
	}
	const bool is_member = fields.function || fields.text || has_call_site_keys(fields) || has_member_keys(fields);
	if (is_vtable == is_member) {
		fail(recipe, "give either \"vtable\" and \"method\" or \"function\" and \"pattern\"");
	}
	if (is_vtable) {
		if (!fields.vtable || !fields.method) {
			fail(recipe, "a vtable recipe needs \"vtable\" and \"method\"");
		}
		return {library, VtableStep{vtable_symbol(recipe, *fields.vtable), *fields.method}};
	}
	if ((!fields.function && !fields.text && !has_call_site_keys(fields)) || !fields.pattern) {
		fail(recipe, is_windows(platform) ? "a member recipe needs \"function\", \"text\" or \"via\", and \"pattern\""
		                                  : "a member recipe needs \"function\" and \"pattern\"");
	}
	Pattern pattern = compile_pattern(recipe, *fields.pattern);
	const std::int64_t add = fields.add.value_or(0);
	if (add < std::numeric_limits<long>::min() || add > std::numeric_limits<long>::max()) {
		fail(recipe, "\"add\" is out of range");
	}
	const std::string value_kind = fields.value.value_or("number");
	const std::map<std::string, MemberStep::Value> kinds = {{"number", MemberStep::Value::Number},
	                                                        {"position", MemberStep::Value::Position},
	                                                        {"operand", MemberStep::Value::Operand}};
	const auto kind = kinds.find(value_kind);
	if (kind == kinds.end()) {
		fail(recipe, "\"value\" must be \"number\", \"position\" or \"operand\"");
	}
	return {library, MemberStep{make_function_ref(recipe, fields), std::move(pattern), fields.nth,
	                            static_cast<long>(add), kind->second}};
}

// Adds what one recipe table computes on a platform to the recipe.
void add_to_platform(Recipe &recipe, const std::string &label, const Fields &fields, Platform platform) {
	PlatformRecipe &on_platform = recipe.platforms[platform];
	if (!is_windows(platform) || !is_signature(fields)) {
		on_platform.readings.push_back(make_step(label, fields, platform));
		return;
	}
	if (on_platform.signature) {
		fail(label, std::string("a second signature for \"") + platform_key(platform) +
		                "\": a name has one signature per platform");
	}
	on_platform.signature = SignatureRecipe{library_of(label, fields), make_function_ref(label, fields)};
}

// Adds the readings and signatures of one recipe table to the recipe.
void add_steps(Recipe &recipe, const std::string &label, const toml::table &table) {
	Fields shared;
	read_fields(label, table, shared, false);

	bool has_linux_table = false;
	bool has_windows_table = false;
	for (const Platform platform : {Platform::Linux, Platform::Linux64, Platform::Windows, Platform::Windows64}) {
		const toml::node *node = table.get(platform_key(platform));
		if (node == nullptr) {
			continue;
		}
		if (!node->is_table()) {
			fail(label, std::string("\"") + platform_key(platform) + "\" must be a table");
		}
		Fields fields = shared;
		read_fields(label, *node->as_table(), fields, true);
		add_to_platform(recipe, label, fields, platform);
		(is_windows(platform) ? has_windows_table : has_linux_table) = true;
	}
	// Without a Linux table, the table's own keys are the recipe of both
	// Linux platforms; next to Windows tables only when they form one.
	const bool is_linux_recipe = has_vtable_keys(shared) || has_member_keys(shared);
	if (!has_linux_table && (!has_windows_table || is_linux_recipe)) {
		for (const Platform platform : kLinuxPlatforms) {
			add_to_platform(recipe, label, shared, platform);
		}
	}
}

// file_games: the file's own "games", for a recipe without its own.
Recipe make_recipe(const std::string &name, const toml::node &node,
                   const std::optional<std::vector<std::string>> &file_games) {
	const std::string quoted_name = "\"" + name + "\"";
	Recipe recipe{name, {}, file_games};
	if (const auto *table = node.as_table()) {
		add_steps(recipe, quoted_name, *table);
		if (auto games = recipe_games(quoted_name, *table)) {
			recipe.games = std::move(games);
		}
		return recipe;
	}
	const auto *array = node.as_array();
	if (array == nullptr || array->empty()) {
		fail(quoted_name, "must be a table or an array of tables");
	}
	std::optional<std::vector<std::string>> own_games;
	for (std::size_t i = 0; i < array->size(); ++i) {
		const std::string label = quoted_name + " #" + std::to_string(i + 1);
		const auto *table = array->get(i)->as_table();
		if (table == nullptr) {
			fail(label, "must be a table");
		}
		add_steps(recipe, label, *table);
		auto games = recipe_games(label, *table);
		if (!games) {
			continue;
		}
		if (own_games && *own_games != *games) {
			fail(label, "\"games\" differs from that of an earlier table of the recipe");
		}
		own_games = std::move(games);
	}
	if (own_games) {
		recipe.games = std::move(own_games);
	}
	return recipe;
}

// The names of what the pointer at that address points to once loaded:
// the symbols at a target inside the object, or the undefined symbol it
// names. None when no relocation fills it.
std::vector<std::string> relocated_names_at(const ElfImage &image, std::uint64_t address) {
	const RelocationTarget *target = image.relocation_at(address);
	if (target == nullptr) {
		return {};
	}
	return target->address ? image.names_at(*target->address) : std::vector<std::string>{target->undefined_symbol};
}

bool is_typeinfo_pointer(const std::vector<std::string> &names) {
	return std::any_of(names.begin(), names.end(), [](const std::string &name) { return name.rfind("_ZTI", 0) == 0; });
}

// An access without displacement ("[eax]") leaves the capture group
// unmatched: that is an offset of 0.
long parse_captured(const PatternMatch &match, const std::string &pattern) {
	if (!match || match->text.empty()) {
		return 0;
	}
	errno = 0;
	char *end = nullptr;
	const long value = std::strtol(match->text.c_str(), &end, 0);
	if (*end != '\0' || errno == ERANGE) {
		throw RecipeError("pattern " + pattern + " captured \"" + match->text + "\", not a whole number");
	}
	return value;
}

// The instruction in whose line the match's capture group begins.
const Instruction &instruction_of_group(const PatternMatch &match, const FunctionListing &listing,
                                        const std::string &pattern) {
	if (!match) {
		throw RecipeError("pattern " + pattern + " matched without its capture group, which marks the instruction");
	}
	return listing.instruction_at(match->start);
}

// The position, from the function's start, of the displacement or immediate
// of the instruction in whose line the capture group begins that holds the
// captured number; it must be exactly one of them.
long operand_position_of(const PatternMatch &match, const FunctionListing &listing, const std::string &pattern) {
	const Instruction &instruction = instruction_of_group(match, listing, pattern);
	const long captured = parse_captured(match, pattern);
	std::vector<unsigned> offsets;
	for (const auto &number : instruction.numbers) {
		if (number.value == captured) {
			offsets.push_back(number.offset);
		}
	}
	if (offsets.size() != 1) {
		throw RecipeError("pattern " + pattern + " captured " + match->text + " in \"" + instruction.text +
		                  "\", which holds it " + std::to_string(offsets.size()) +
		                  " time(s) as displacement or immediate, once for \"operand\"");
	}
	return static_cast<long>(instruction.position + offsets.front());
}

} // namespace

std::optional<std::string> vtable_symbol_of(const std::string &vtable) {
	if (vtable.rfind("_ZTV", 0) == 0) {
		return vtable;
	}
	if (vtable.empty() ||
	    vtable.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) {
		return std::nullopt;
	}
	return "_ZTV" + std::to_string(vtable.size()) + vtable;
}

std::vector<Recipe> parse_recipes(std::string_view toml_text) {
	toml::table document;
	try {
		document = toml::parse(toml_text);
	} catch (const toml::parse_error &error) {
		throw RecipeError("line " + std::to_string(error.source().begin.line) + ": " + std::string(error.description()));
	}
	std::optional<std::vector<std::string>> file_games;
	if (const toml::node *node = document.get(kGamesKey)) {
		file_games = parse_games(*node, [](const std::string &message) { throw RecipeError(message); });
	}
	std::vector<Recipe> recipes;
	for (const auto &[key, node] : document) {
		if (key.str() != kGamesKey) {
			recipes.push_back(make_recipe(std::string(key.str()), node, file_games));
		}
	}
	return recipes;
}

// Itanium ABI: a vtable group starts with the primary vtable: vcall and
// vbase offsets (virtual bases only), offset-to-top, the typeinfo pointer,
// then the virtual function slots from the address point on. Secondary
// vtables follow the same way, each with its own typeinfo pointer. A slot
// without a relocation (a null entry) matches nothing.
long evaluate_vtable(const VtableStep &step, const ElfImage &image) {
	const Symbol &vtable = image.symbol(step.vtable_symbol);
	const unsigned pointer = image.pointer_size();
	const std::uint64_t word_count = vtable.size / pointer;
	const auto word_address = [&](std::uint64_t word) { return vtable.address + word * pointer; };

	std::uint64_t typeinfo_word = 0;
	while (typeinfo_word < word_count && !is_typeinfo_pointer(relocated_names_at(image, word_address(typeinfo_word)))) {
		++typeinfo_word;
	}
	if (typeinfo_word == word_count) {
		throw RecipeError(step.vtable_symbol + " has no typeinfo pointer, so its slots cannot be told apart");
	}
	const std::uint64_t address_point = typeinfo_word + 1;

	std::vector<long> found;
	for (std::uint64_t word = address_point; word < word_count; ++word) {
		const auto names = relocated_names_at(image, word_address(word));
		if (is_typeinfo_pointer(names)) {
			break; // the next (secondary) vtable
		}
		if (std::find(names.begin(), names.end(), step.method) != names.end()) {
			found.push_back(static_cast<long>(word - address_point));
		}
	}
	if (found.empty()) {
		throw RecipeError(step.method + " is not in the primary vtable " + step.vtable_symbol);
	}
	if (found.size() > 1) {
		std::string slots;
		for (const long slot : found) {
			slots += (slots.empty() ? "" : ", ") + std::to_string(slot);
		}
		throw RecipeError(step.method + " fills slots " + slots + " of " + step.vtable_symbol +
		                  " (functions folded into one); use the vtable of a class that overrides it");
	}
	return found.front();
}

long evaluate_member(const MemberStep &step, const FunctionListing &listing) {
	const PatternMatch match = step.pattern.find_nth(listing.text(), listing.function(), step.nth);
	const std::string &pattern = step.pattern.source();
	switch (step.value) {
	case MemberStep::Value::Position:
		return static_cast<long>(instruction_of_group(match, listing, pattern).position) + step.add;
	case MemberStep::Value::Operand:
		return operand_position_of(match, listing, pattern) + step.add;
	case MemberStep::Value::Number:
		break;
	}
	return parse_captured(match, pattern) + step.add;
}

} // namespace gamedata_recipes
