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
//                    function in the slot), part (a base class name or a
//                    _ZTI symbol: count in the vtable of the class's part
//                    that base starts, not in the primary one)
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
// A "windows" or "windows64" subtable makes the table apply to that
// Windows platform as well, with these differences (see
// windows_recipes.hpp for how they are computed):
//
//   - a function is named by the Linux symbol of its counterpart
//     ("function", usually inherited from the table), by "text": a string
//     that only this function refers to in the Windows binary, or by where
//     it is called: "via" (the Linux symbol of a function that calls it;
//     "via_text" names that one by a string, and a table as "via", with
//     these same keys, by a call in turn) with "via_pattern", whose capture
//     group begins in the line of the call, and "via_nth";
//   - a vtable index is that of the Linux slot of "method" (in the
//     vtable of "part"), translated;
//   - the pattern of a member value is matched against the Windows listing
//     of the function;
//   - a table without "vtable" and "pattern" is a signature: the value of
//     the "Signatures" entry of the recipe's name, a byte signature of the
//     function ("function", "text" or "via"; without them, the function of
//     the entry's Linux symbol). A recipe has at most one signature per
//     Windows platform.
//
// Windows subtables do not change which Linux platforms a table applies to,
// except that a table whose own keys form no Linux recipe (a signature)
// then applies to none.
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
#include <cstdint>
#include <map>
#include <memory>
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
	// The _ZTI symbol of the base whose part's vtable holds the slot; none:
	// the primary vtable.
	std::optional<std::string> part_typeinfo = {};
};

struct CallSite;

// Which function a step reads: by its Linux symbol (on Windows, its
// counterpart's), by a text only it refers to (Windows only), or by a call
// of it (Windows only). An empty symbol names the function of the
// "Signatures" entry's own Linux symbol (signatures only).
struct FunctionRef {
	struct Text {
		std::string text;
	};

	std::variant<std::string, Text, std::shared_ptr<const CallSite>> by;
};

// A call of a function, which names it in a Windows binary: the pattern's
// capture group begins in the line of the call or jump, in the listing of
// the calling function.
struct CallSite {
	FunctionRef caller;
	Pattern pattern;
	std::optional<unsigned> nth;
};

struct MemberStep {
	// What the match yields: the number its capture group captured, the
	// position of the instruction where the group begins, or the position of
	// the bytes in that instruction that hold the captured number.
	enum class Value { Number, Position, Operand };

	FunctionRef function; // on Linux always a symbol
	Pattern pattern;
	std::optional<unsigned> nth; // without it, the pattern must match once
	long add = 0;
	Value value = Value::Number;
};

// One reading of a value.
struct Step {
	Library library;
	std::variant<VtableStep, MemberStep> how;
};

// The byte signature of a Windows function, the value of the "Signatures"
// entry of the recipe's name.
struct SignatureRecipe {
	Library library;
	FunctionRef function;
};

// What a recipe computes on one platform: the readings of its value, which
// must all give one value, and on Windows the signature of its name. At
// least one of the two is there.
struct PlatformRecipe {
	std::vector<Step> readings;
	std::optional<SignatureRecipe> signature;
};

// A platform the recipe does not apply to has no entry in platforms.
struct Recipe {
	std::string name;
	std::map<Platform, PlatformRecipe> platforms;
	std::optional<std::vector<std::string>> games; // the game sections it applies to; none: all

	bool applies_to_game(const std::string &game) const {
		return !games || std::find(games->begin(), games->end(), game) != games->end();
	}
};

// The _ZTV symbol of a vtable as "vtable" names it: a _ZTV symbol as it
// is, a plain class name (letters, digits and "_") mangled; none for
// anything else.
std::optional<std::string> vtable_symbol_of(const std::string &vtable);

// The _ZTI symbol of a base as "part" names it, the same way.
std::optional<std::string> typeinfo_symbol_of(const std::string &part);

// Where the part of the vtable's class that the base starts lies in the
// class. Throws RecipeError when the base is no base of the class, a
// virtual one, or one the class holds more than once.
std::uint64_t part_offset(const ElfImage &image, const std::string &vtable_symbol, const std::string &part_typeinfo);

// Throws RecipeError naming the recipe and the key that is wrong.
std::vector<Recipe> parse_recipes(std::string_view toml_text);

// The index of the method's slot in the vtable, the primary one or that of
// the step's part, where a slot holds the method or a thunk to it, which
// adjusts "this" for the part. Throws RecipeError or
// ElfError when the binary does not have what the step looks for.
long evaluate_vtable(const VtableStep &step, const ElfImage &image);

// What the pattern finds in the listing, which is that of the function the
// step names. Throws RecipeError or PatternError when it finds nothing that
// fits.
long evaluate_member(const MemberStep &step, const FunctionListing &listing);

} // namespace gamedata_recipes
