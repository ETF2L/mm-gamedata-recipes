// Copyright 2026 ETF2L Contributors, davenonymous
//
// Evaluating the recipes of a gamedata file against its offsets, in four
// steps: selecting the entries the recipes compute (pure), validating each
// entry's recipe against the entry before any binary is looked up (pure),
// reading the steps' values from the binaries and combining them into one
// outcome (pure), and verifying a patch's bytes in the binary.
#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "gamedata_recipes/gamedata.hpp"
#include "gamedata_recipes/platform.hpp"
#include "gamedata_recipes/recipes.hpp"

namespace gamedata_recipes {

class ElfImage;

struct Outcome {
	enum class Status { Computed, MissingBinary, Failed };

	const OffsetEntry *entry;
	Platform platform;
	Status status;
	long value = 0;      // Computed
	std::string message; // MissingBinary, Failed
};

// The binary of a library on a platform, or nullptr when it is not there.
// May throw any std::exception (an ElfError for a file that is not a binary,
// std::bad_alloc when it does not fit in memory); that fails only the
// offsets that need it, as does any exception of evaluating a recipe.
using BinaryLookup = std::function<const ElfImage *(Library library, Platform platform)>;

// An entry the recipes compute, with the steps of its recipe for the entry's
// platform.
struct SelectedEntry {
	const OffsetEntry *entry;
	Platform platform;
	const std::vector<Step> *steps;
};

// The entries of the given platforms that have a recipe, in file order.
// Entries without a recipe, of other platforms, of platforms their recipe
// has no step for (a recipe with only a "linux" subtable) and of game
// sections their recipe does not apply to are left out. A key of every
// platform is selected once for each of the given platforms its recipe has
// steps for, linux first.
std::vector<SelectedEntry> select_entries(const std::vector<OffsetEntry> &entries, const std::vector<Recipe> &recipes,
                                          const std::set<Platform> &platforms);

// Why the steps cannot compute the entry, whatever the binaries hold; none
// when they can. Offsets and Keys take any recipe. The values of MemPatches
// and Addresses are positions in
// the function of their signature, so the signature must be an @symbol on
// the entry's platform, and every step must read that function, in one
// library, with value = "position" (a patch) or "position" or "operand" (an
// address).
std::optional<std::string> recipe_problem(const OffsetEntry &entry, const std::vector<Step> &steps);

// What one step of a recipe gave.
struct Reading {
	enum class Status { Value, MissingBinary, Failed };

	Status status;
	long value = 0;      // Value
	std::string message; // MissingBinary, Failed: why there is no value
};

// The outcome of an entry from the readings of all its steps, in order:
// Failed when a reading failed (listing every reading, numbered when there
// are several), else MissingBinary when a binary is missing (with the last
// such reading's message), else Failed when the values disagree, else
// Computed with their value. There must be at least one reading
// (std::invalid_argument otherwise).
Outcome combine_readings(const OffsetEntry &entry, Platform platform, const std::vector<Reading> &readings);

// One outcome per selected entry, in file order: an entry whose recipe has
// a problem fails without a binary being looked up; a computed MemPatches
// value fails as well when the patch's "verify" bytes are not at its
// position in the binary or its "patch" does not end on an instruction
// boundary. Each function is decoded once, however many steps read it.
std::vector<Outcome> evaluate_offsets(const std::vector<OffsetEntry> &entries, const std::vector<Recipe> &recipes,
                                      const std::set<Platform> &platforms, const BinaryLookup &find_binary);

// The names of the recipes that no entry of the file has, in the game
// sections they apply to.
std::vector<std::string> recipes_without_offset(const std::vector<OffsetEntry> &entries,
                                                const std::vector<Recipe> &recipes);

} // namespace gamedata_recipes
