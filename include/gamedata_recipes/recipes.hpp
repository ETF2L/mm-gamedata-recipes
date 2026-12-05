// Copyright 2026 ETF2L Contributors, davenonymous
//
// Recipes: how to compute the value of one gamedata offset from a binary.
//
// A recipe file is TOML with a table per offset, named like the offset (or
// the memory patch) in the gamedata file, or an array of such tables (["<name>"] repeated as
// [["<name>"]]) for several independent readings of one offset, which must
// all succeed and agree. Without a "linux" or "linux64" subtable a table
// applies to both platforms; with subtables it applies only to the platforms
// that have one, and their keys override the table's own. A table is either
//
//   a vtable index:  library ("engine" or "server"), vtable (a class name
//                    or a _ZTV symbol), method (the mangled name of the
//                    function in the slot)
//   a member value:  library, function (mangled name), pattern, nth (which
//                    match counts, from 1; without it the pattern must match
//                    exactly once), add (added to the value, default 0),
//                    value ("number", the default: the number the capture
//                    group captured; "position": the position from the
//                    function's start of the instruction in whose line the
//                    capture group begins, for MemPatches and Addresses;
//                    "operand": the position from the function's start of
//                    the bytes that hold the number the capture group
//                    captured, a displacement or an immediate of the
//                    instruction in whose line the group begins, for the
//                    "read" of an Address)
//
// A recipe applies to every game section of the gamedata file ("tf",
// "#default", ...), unless "games" names the sections it applies to: a
// top-level "games" array for every recipe of the file, or one in a recipe's
// table for that recipe (in an array of tables, the same in each table that
// gives one; never in a "linux" or "linux64" subtable). Names match section
// names literally.
//
// The pattern (see pattern.hpp) is matched against the function's
// disassembly (see disassembly.hpp). Its first capture group is the value;
// when that group does not take part in the match, the value is 0 (an
// access without displacement).
#pragma once

#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "gamedata_recipes/pattern.hpp"
#include "gamedata_recipes/platform.hpp"

namespace gamedata_recipes {

class ElfImage;
class FunctionListing;

class RecipeError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

struct VtableStep {
	std::string vtable_symbol; // _ZTV...
	std::string method;
};

struct MemberStep {
	// What the match yields: the number its capture group captured, the
	// position of the instruction where the group begins, or the position of
	// the bytes in that instruction that hold the captured number.
	enum class Value { Number, Position, Operand };

	std::string function;
	Pattern pattern;
	std::optional<unsigned> nth; // without it, the pattern must match once
	long add = 0;
	Value value = Value::Number;
};

struct Step {
	Library library;
	std::variant<VtableStep, MemberStep> how;
};

// All the steps of an offset, per platform; they must all give one value.
// A platform the recipe does not apply to has no entry in steps; one that it
// applies to has at least one step.
struct Recipe {
	std::string name;
	std::map<Platform, std::vector<Step>> steps;
	std::optional<std::vector<std::string>> games; // the game sections it applies to; none: all

	bool applies_to_game(const std::string &game) const {
		return !games || std::find(games->begin(), games->end(), game) != games->end();
	}
};

// Throws RecipeError naming the recipe and the key that is wrong.
std::vector<Recipe> parse_recipes(std::string_view toml_text);

// The index of the method's slot in the vtable. Throws RecipeError or
// ElfError when the binary does not have what the step looks for.
long evaluate_vtable(const VtableStep &step, const ElfImage &image);

// What the pattern finds in the listing of the step's function. Throws
// RecipeError or PatternError when it finds nothing that fits;
// std::invalid_argument when the listing is of another function.
long evaluate_member(const MemberStep &step, const FunctionListing &listing);

} // namespace gamedata_recipes
